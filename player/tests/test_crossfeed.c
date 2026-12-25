/* Crossfeed: bypass, mono, levels by frequency, fades, overflow, cost. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "crossfeed.h"
#include "pcm.h"

/* The filters work on 32-bit samples; these checks compare 16-bit ones. */
static void xf16(xf_t *x, int16_t *b, unsigned frames)
{
    static int32_t t[2048];
    while (frames) {
        unsigned n = frames < 1024 ? frames : 1024;
        for (unsigned i = 0; i < n * 2; i++)
            t[i] = b[i] * 65536;
        xf_process(x, t, n);
        for (unsigned i = 0; i < n * 2; i++)
            b[i] = pcm_s16(t[i]);
        b += n * 2;
        frames -= n;
    }
}

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

#define N 96000
static int16_t buf[N * 2], ref[N * 2];

/* A sine of amplitude amp in the left (and the right when both). */
static void sine(unsigned rate, double f, double amp, int both)
{
    for (int i = 0; i < N; i++) {
        double v = amp * sin(2 * M_PI * f * i / rate);
        buf[i * 2] = (int16_t)lrint(v);
        buf[i * 2 + 1] = both ? buf[i * 2] : 0;
    }
}

/* RMS of a channel over the second half (settled). */
static double rms(int ch)
{
    double s = 0;
    for (int i = N / 2; i < N; i++)
        s += (double)buf[i * 2 + ch] * buf[i * 2 + ch];
    return sqrt(s / (N / 2));
}

static void run(xf_t *x, unsigned chunk)
{
    for (unsigned i = 0; i < N; i += chunk)
        xf16(x, buf + i * 2, i + chunk <= N ? chunk : N - i);
}

int main(void)
{
    xf_t x;
    char what[200];
    static const unsigned rates[] = {44100, 48000, 96000, 192000};

    /* Off: untouched. */
    srand(7);
    for (int i = 0; i < N * 2; i++)
        buf[i] = (int16_t)(rand() & 0xffff);
    memcpy(ref, buf, sizeof buf);
    xf_init(&x);
    xf_set(&x, 0, 44100);
    run(&x, 1024);
    check(memcmp(buf, ref, sizeof buf) == 0 && !xf_active(&x), "off: every sample untouched");

    /* L = R: unchanged at every level, while fading in too. */
    for (int lv = 1; lv < XF_LEVELS; lv++) {
        for (int i = 0; i < N; i++)
            buf[i * 2] = buf[i * 2 + 1] = (int16_t)(rand() & 0xffff);
        memcpy(ref, buf, sizeof buf);
        xf_init(&x);
        xf_set(&x, lv, 48000);
        run(&x, 1000);
        snprintf(what, sizeof what, "level %d: L = R noise passes bit for bit (fade included)", lv);
        check(memcmp(buf, ref, sizeof buf) == 0, what);
    }

    /* Left only: the right gets the separation at low frequencies, little
     * at high ones; the left keeps its treble. */
    for (unsigned r = 0; r < sizeof rates / sizeof rates[0]; r++) {
        for (int lv = 1; lv < XF_LEVELS; lv++) {
            double sep = xf_sep_db10[lv] / 10.0;
            xf_init(&x);
            xf_set(&x, lv, rates[r]);
            sine(rates[r], 50, 16000, 0);
            run(&x, 1024);
            double low = 20 * log10(rms(1) / rms(0));
            sine(rates[r], 10000, 16000, 0);
            xf_reset(&x);
            run(&x, 1024);
            double hi_far = 20 * log10(rms(1) / (16000 / sqrt(2)));
            double hi_near = 20 * log10(rms(0) / (16000 / sqrt(2)));
            snprintf(what, sizeof what,
                     "%u Hz level %d: far ear at 50 Hz %.2f dB (want -%.1f +-0.3), at 10 kHz %.1f dB, near ear %.2f dB",
                     rates[r], lv, low, sep, hi_far, hi_near);
            check(fabs(low + sep) < 0.3 && hi_far < -sep - 18 && fabs(hi_near) < 0.3, what);
        }
    }

    /* Delay of the crossed sound at low frequencies: phase of the far ear vs
     * the near one at 100 Hz, as time. */
    {
        xf_init(&x);
        xf_set(&x, 3, 48000);
        sine(48000, 100, 16000, 0);
        run(&x, 1024);
        /* Cross-correlate the second half over lags 0..40 samples. */
        int best = 0;
        double bv = -1e300;
        for (int lag = 0; lag <= 40; lag++) {
            double s = 0;
            for (int i = N / 2; i < N - 50; i++)
                s += (double)buf[i * 2] * buf[(i + lag) * 2 + 1];
            if (s > bv) {
                bv = s;
                best = lag;
            }
        }
        snprintf(what, sizeof what, "far ear lags %d samples at 48 kHz (%.2f ms; 0.1..0.35 expected)", best,
                 best / 48.0);
        check(best >= 5 && best <= 17, what);
    }

    /* Fades: turning on, off and changing level on a playing sine makes no
     * step larger than the sine's own largest step (plus 2 LSB). */
    {
        unsigned rate = 44100;
        double maxd_in = 2 * M_PI * 1000 / rate * 20000 + 2;
        xf_init(&x);
        xf_set(&x, 0, rate);
        int16_t prev[2] = {0, 0};
        int worst = 0, n = 0;
        static const int seq[] = {3, 0, 1, 3, 2, 0};
        for (int k = 0; k < 6; k++) {
            xf_set(&x, seq[k], rate);
            for (int c = 0; c < 20; c++, n += 512) {
                int16_t b[1024];
                for (int i = 0; i < 512; i++) {
                    b[i * 2] = (int16_t)lrint(20000 * sin(2 * M_PI * 1000 * (n + i) / rate));
                    b[i * 2 + 1] = (int16_t)lrint(5000 * sin(2 * M_PI * 1000 * (n + i) / rate + 1));
                }
                xf16(&x, b, 512);
                for (int i = 0; i < 512; i++) {
                    for (int ch = 0; ch < 2; ch++) {
                        int d = abs(b[i * 2 + ch] - prev[ch]);
                        if ((n || i) && d > worst)
                            worst = d;
                        prev[ch] = b[i * 2 + ch];
                    }
                }
            }
        }
        snprintf(what, sizeof what, "on/off/level changes: largest step %d (the sine's own %.0f)", worst, maxd_in);
        check(worst <= maxd_in, what);
        check(!xf_active(&x), "after the last Off has faded: bypass");
        for (int i = 0; i < 256; i++)
            buf[i] = (int16_t)(i * 97);
        memcpy(ref, buf, 512);
        xf16(&x, buf, 128);
        check(memcmp(buf, ref, 512) == 0, "and samples are untouched again");
    }

    /* Full-scale opposite channels: clipped, not wrapped (UBSan run). */
    {
        xf_init(&x);
        xf_set(&x, 3, 44100);
        int wrapped = 0;
        for (int i = 0; i < N; i++) {
            int16_t v = (i / 40) & 1 ? 32767 : -32768;
            buf[i * 2] = v;
            buf[i * 2 + 1] = (int16_t)(v == 32767 ? -32768 : 32767);
        }
        run(&x, 1024);
        for (int i = 1; i < N; i++)
            if ((i / 40) == ((i - 1) / 40) && abs(buf[i * 2] - buf[(i - 1) * 2]) > 30000)
                wrapped = 1;
        check(!wrapped, "full-scale square, opposite channels: no wrap-around");
    }

    /* Rate change while on keeps the level. */
    xf_init(&x);
    xf_set(&x, 2, 44100);
    sine(44100, 50, 16000, 0);
    run(&x, 1024);
    xf_set(&x, 2, 96000);
    sine(96000, 50, 16000, 0);
    run(&x, 1024);
    snprintf(what, sizeof what, "44.1 -> 96 kHz, level kept: far ear %.2f dB", 20 * log10(rms(1) / rms(0)));
    check(fabs(20 * log10(rms(1) / rms(0)) + 9) < 0.3, what);

    /* Host cost. */
    {
        xf_init(&x);
        xf_set(&x, 3, 192000);
        sine(192000, 1000, 16000, 0);
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        for (int k = 0; k < 20; k++)
            run(&x, 1024);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double ns = ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / (20.0 * N);
        printf("INFO host: %.1f ns/frame (%.2f%% of one core at 192 kHz)\n", ns, ns * 192000 / 1e7);
    }

    printf(fails ? "crossfeed: %d FAILED\n" : "crossfeed: all checks OK\n", fails);
    return fails ? 1 : 0;
}
