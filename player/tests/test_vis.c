/* Spectrum and meters: bands, FFT against a plain DFT, calibration in dBFS,
 * the ring (decimation, order) and the meters. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "vis.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

static int16_t x[VIS_N];

static void sine(double f, double amp, unsigned rate)
{
    for (int i = 0; i < VIS_N; i++)
        x[i] = (int16_t)lrint(amp * sin(2 * M_PI * f * i / rate + 0.3));
}

static int loudest(const int *db)
{
    int best = 0;
    for (int k = 1; k < VIS_BANDS; k++)
        if (db[k] > db[best])
            best = k;
    return best;
}

int main(void)
{
    char what[256];
    int db[VIS_BANDS];
    vis_init();

    /* Band centres: the axis labels sit on bands 2, 6, 10, 14, 18. */
    check(vis_band_hz(0) == 31 && vis_band_hz(2) == 63 && vis_band_hz(6) == 250 &&
              vis_band_hz(10) == 1000 && vis_band_hz(14) == 4000 && vis_band_hz(18) == 16000 &&
              vis_band_hz(19) == 22627,
          "band centres 31, 63, 250, 1k, 4k, 16k, 22.6k Hz");
    check(vis_db10(1) == 0 && vis_db10(0.01) == -200 && vis_db10(2) == 30 && vis_db10(0) == -2000,
          "10 log10: 1 -> 0, 0.01 -> -20.0, 2 -> 3.0 dB");

    /* FFT against a DFT in double. */
    {
        static int32_t re[VIS_N], im[VIS_N];
        srand(3);
        for (int i = 0; i < VIS_N; i++) {
            re[i] = (rand() % 65536) - 32768;
            im[i] = 0;
            x[i] = (int16_t)re[i];
        }
        vis_fft(re, im);
        double worst = 0, scale = 0;
        for (int k = 0; k < VIS_N; k += 37) {
            double sr = 0, si = 0;
            for (int n = 0; n < VIS_N; n++) {
                double a = -2 * M_PI * (double)k * n / VIS_N;
                sr += x[n] * cos(a);
                si += x[n] * sin(a);
            }
            double e = hypot(re[k] - sr, im[k] - si);
            if (e > worst)
                worst = e;
            if (hypot(sr, si) > scale)
                scale = hypot(sr, si);
        }
        snprintf(what, sizeof what, "FFT vs DFT on noise: largest error %.0f of bins up to %.0f (%.1e)", worst,
                 scale, worst / scale);
        check(worst / scale < 2e-4, what);
    }

    /* Calibration: a full-scale sine reads 0 dB in its band, at each rate. */
    static const unsigned rates[] = {44100, 48000};
    for (unsigned r = 0; r < 2; r++) {
        sine(1000, 32767, rates[r]);
        vis_spectrum(x, rates[r], db);
        snprintf(what, sizeof what, "%u Hz: 1 kHz full scale -> band 10 %.1f dB, neighbours %.1f / %.1f dB",
                 rates[r], db[10] / 10.0, db[9] / 10.0, db[11] / 10.0);
        check(loudest(db) == 10 && abs(db[10]) <= 3 && db[9] < -400 && db[11] < -400, what);
        sine(1000, 3277, rates[r]);
        vis_spectrum(x, rates[r], db);
        snprintf(what, sizeof what, "%u Hz: 1 kHz at -20 dB -> %.1f dB", rates[r], db[10] / 10.0);
        check(abs(db[10] + 200) <= 3, what);
    }
    sine(440, 16000, 44100);
    vis_spectrum(x, 44100, db);
    snprintf(what, sizeof what, "440 Hz lands in band 8 (420-595 Hz): %.1f dB (-6.2 expected)", db[8] / 10.0);
    check(loudest(db) == 8 && abs(db[8] + 62) <= 5, what);
    sine(31, 32767, 44100);
    vis_spectrum(x, 44100, db);
    snprintf(what, sizeof what, "31 Hz in band 0 (one bin wide): %.1f dB, 1.8 to 3.2 dB low", db[0] / 10.0);
    check(loudest(db) == 0 && db[0] <= -15 && db[0] >= -35, what);
    sine(15000, 32767, 44100);
    vis_spectrum(x, 44100, db);
    snprintf(what, sizeof what, "15 kHz in band 18 (13.5-19 kHz): %.1f dB", db[18] / 10.0);
    check(loudest(db) == 18 && abs(db[18]) <= 3, what);

    /* Bands above Nyquist; silence. */
    sine(1000, 1000, 32000);
    vis_spectrum(x, 32000, db);
    check(db[19] == VIS_DB_NONE && db[18] != VIS_DB_NONE, "32 kHz: band 19 above Nyquist, band 18 still shown");
    memset(x, 0, sizeof x);
    vis_spectrum(x, 48000, db);
    int quiet = 1;
    for (int k = 0; k < VIS_BANDS; k++)
        quiet &= db[k] <= -1000;
    check(quiet, "silence: every band at the floor");

    /* White noise: the bands add up to the noise's power. */
    {
        srand(11);
        double ss = 0;
        for (int i = 0; i < VIS_N; i++) {
            double u = 0;
            for (int j = 0; j < 12; j++)
                u += rand() / (double)RAND_MAX;
            x[i] = (int16_t)lrint((u - 6) * 3000);
            ss += (double)x[i] * x[i];
        }
        vis_spectrum(x, 48000, db);
        double sum = 0;
        for (int k = 0; k < VIS_BANDS; k++)
            if (db[k] > -1000)
                sum += pow(10, db[k] / 100.0);
        double want = 10 * log10(ss / VIS_N / (32768.0 * 32768.0 / 2));
        snprintf(what, sizeof what, "noise: bands add to %.2f dB, its power %.2f dB (Hann weights the middle)",
                 10 * log10(sum), want);
        check(fabs(10 * log10(sum) - want) < 1.0, what);
    }

    /* The ring: 96 kHz is averaged in twos to 48 kHz, oldest first. */
    {
        static int16_t buf[4096 * 2], snap[VIS_N];
        unsigned rate;
        vis_clear();
        check(vis_snapshot(snap, &rate) == 0, "cleared: nothing held");
        for (int i = 0; i < 4096; i++) {
            buf[i * 2] = (int16_t)(i * 4);
            buf[i * 2 + 1] = (int16_t)(i * 4 + 2);
        }
        vis_feed(buf, 4096, 96000);
        int n = vis_snapshot(snap, &rate);
        /* Ring sample j: the mean of L and R over frames 2j and 2j+1 = 8j + 3. */
        int ok = n == VIS_N && rate == 48000;
        for (int j = 0; j < VIS_N && ok; j++)
            ok = snap[j] == 8 * j + 3;
        int ok2 = n == VIS_N && rate == 48000 && snap[0] == 3 && snap[1] == 11 && snap[VIS_N - 1] == 3 + 8 * (VIS_N - 1);
        snprintf(what, sizeof what, "96 kHz: ring at 48 kHz, full, oldest first (%d %d .. %d)", snap[0], snap[1],
                 snap[VIS_N - 1]);
        check(ok && ok2, what);
        for (int i = 0; i < 100; i++)
            buf[i * 2] = buf[i * 2 + 1] = 7;
        vis_feed(buf, 100, 96000);
        vis_snapshot(snap, &rate);
        check(snap[VIS_N - 1] == 7 && snap[VIS_N - 50] == 7 && snap[VIS_N - 51] == 3 + 8 * (VIS_N - 1),
              "new samples go on the end, the oldest drop off");
        vis_feed(buf, 10, 192000);
        check(vis_snapshot(snap, &rate) == 2 && rate == 48000, "a new rate starts the ring again (192 kHz: in fours)");
        vis_feed(buf, 10, 44100);
        check(vis_snapshot(snap, &rate) == 10 && rate == 44100, "44.1 kHz: kept as is");
    }

    /* Nobody looks: only how loud it is, close to what every sample says. */
    {
        static int16_t b16[4096 * 2], snap[VIS_N];
        static int32_t b32[4096 * 2];
        unsigned rate;
        vis_meter_t full, light;
        for (int i = 0; i < 4096; i++) {
            b16[i * 2] = (int16_t)(9000 * sin(i * 0.0627) + 3000 * sin(i * 0.9));
            b16[i * 2 + 1] = (int16_t)(b16[i * 2] / 4);
            b32[i * 2] = b16[i * 2] * 65536;
            b32[i * 2 + 1] = b16[i * 2 + 1] * 65536;
        }
        vis_clear();
        vis_feed(b16, 4096, 44100);
        vis_meters(&full);
        vis_look(0);
        check(!vis_looked() && vis_snapshot(snap, &rate) == 0 && snap[VIS_N - 1] == 0, "nobody looks: nothing old is kept");
        vis_loud(b32, 4096, 44100);
        vis_meters(&light);
        double a = (double)full.sumsq[0] / full.frames, c = (double)light.sumsq[0] / light.frames;
        double ar = (double)full.sumsq[1] / full.frames, cr = (double)light.sumsq[1] / light.frames;
        snprintf(what, sizeof what, "nobody looks: loudness from %u of %u frames, %.2f dB off", light.frames, full.frames,
                 10 * log10(c / a));
        check(light.frames == 512 && fabs(10 * log10(c / a)) < 0.3 && fabs(10 * log10(cr / ar)) < 0.3, what);
        vis_feed(b16, 4096, 44100);               /* the engine was in the middle of a block */
        check(vis_snapshot(snap, &rate) == 0, "and still nothing for a spectrum");
        vis_look(1);
        vis_feed(b16, 4096, 44100);
        check(vis_snapshot(snap, &rate) == VIS_N, "somebody looks again: full in 46 ms of music");
    }

    /* Meters. */
    {
        static int16_t buf[1000 * 2];
        vis_meter_t m;
        vis_clear();
        for (int i = 0; i < 1000; i++) {
            buf[i * 2] = (int16_t)(i & 1 ? 16384 : -16384);
            buf[i * 2 + 1] = (int16_t)(i == 500 ? -32768 : i == 501 ? -32768 : 100);
        }
        vis_feed(buf, 1000, 48000);
        vis_meters(&m);
        double rms_l = sqrt((double)m.sumsq[0] / m.frames);
        snprintf(what, sizeof what, "meters: L peak %d rms %.0f, R peak %d, frames %u", m.peak[0], rms_l, m.peak[1],
                 m.frames);
        check(m.frames == 1000 && m.peak[0] == 16384 && fabs(rms_l - 16384) < 1 && m.peak[1] == 32768, what);
        check(!m.over[0] && !m.over[1], "two samples at the rail: not an over");
        for (int i = 0; i < 3; i++)
            buf[(10 + i) * 2] = 32767;
        vis_feed(buf, 1000, 48000);
        vis_meters(&m);
        check(m.over[0] && !m.over[1], "three in a row: over on the left");
        vis_meters(&m);
        check(m.frames == 0 && m.peak[0] == 0 && !m.over[0], "read clears the meters");
    }

    /* Host cost of one spectrum (the UI runs it about 9 times a second). */
    {
        sine(1000, 10000, 48000);
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        for (int i = 0; i < 200; i++)
            vis_spectrum(x, 48000, db);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double us = ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / 200 / 1000;
        printf("INFO host: %.0f us per spectrum (%.2f%% of a core at 9 per second)\n", us, us * 9 / 1e4);
    }

    printf(fails ? "vis: %d FAILED\n" : "vis: all checks OK\n", fails);
    return fails ? 1 : 0;
}
