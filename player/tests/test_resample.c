/* resample: level, phase continuity, noise, images, block sizes, limits. */
#include "resample.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int pass, fail;
#define OK(c, ...) do { if (c) pass++; else { fail++; printf("FAIL "); printf(__VA_ARGS__); printf(" (line %d)\n", __LINE__); } } while (0)

static rs_t r;

/* Everything in v that is not the sine at f, in dB below the sine. */
static double rest_db(const int32_t *v, unsigned n, double f, double rate, double *amp)
{
    double cc = 0, ss = 0, cs = 0, yc = 0, ys = 0;
    for (unsigned i = 0; i < n; i++) {
        double p = 2 * M_PI * f * i / rate, c = cos(p), s = sin(p), y = v[i * 2];
        cc += c * c; ss += s * s; cs += c * s; yc += y * c; ys += y * s;
    }
    double d = cc * ss - cs * cs, a = (yc * ss - ys * cs) / d, b = (ys * cc - yc * cs) / d, e = 0;
    for (unsigned i = 0; i < n; i++) {
        double p = 2 * M_PI * f * i / rate, x = v[i * 2] - a * cos(p) - b * sin(p);
        e += x * x;
    }
    *amp = sqrt(a * a + b * b);
    return 10 * log10((*amp * *amp / 2) / (e / n + 1e-9));
}

static unsigned convert(const int32_t *in, unsigned n, int32_t *out, unsigned block)
{
    unsigned made = 0;
    for (unsigned at = 0; at < n; at += block) {
        unsigned c = n - at < block ? n - at : block;
        unsigned m = rs_process(&r, in + at * 2, c, out + made * 2);
        OK(m <= rs_max_out(&r, c), "more out than rs_max_out said");
        made += m;
    }
    return made;
}

int main(void)
{
    static const unsigned pairs[][2] = {{44100, 48000}, {48000, 44100}, {88200, 48000}, {96000, 48000},
                                        {176400, 48000}, {192000, 48000}, {96000, 44100}, {192000, 44100},
                                        {48000, 96000}, {44100, 96000}, {22050, 48000}, {8000, 44100}};
    static const double freq[] = {997, 6000, 15000, 19500};
    const double A = 1.2e9;
    for (unsigned i = 0; i < sizeof pairs / sizeof pairs[0]; i++) {
        unsigned in = pairs[i][0], out = pairs[i][1], n = in / 2;
        int32_t *a = malloc(n * 8), *b = malloc((size_t)((unsigned long long)n * out / in + 4096) * 8);
        for (unsigned k = 0; k < 4; k++) {
            if (freq[k] > 0.45 * (in < out ? in : out))
                continue;
            for (unsigned j = 0; j < n; j++) {
                a[j * 2] = (int32_t)(A * sin(2 * M_PI * freq[k] * j / in));
                a[j * 2 + 1] = -a[j * 2];
            }
            OK(rs_setup(&r, in, out) == 0, "setup %u->%u", in, out);
            rs_reset(&r);
            unsigned m = convert(a, n, b, 1024);
            long want = (long)((double)n * out / in);
            OK(labs((long)m - want) <= 1, "%u->%u: %u frames, want %ld", in, out, m, want);
            int same = 1;
            for (unsigned j = 0; j < m; j++)
                same &= labs((long)b[j * 2] + b[j * 2 + 1]) < 1024;
            OK(same, "%u->%u: channels differ", in, out);
            double amp, db = rest_db(b + 2000, m - 2000, freq[k], out, &amp);
            OK(db > 75, "%u->%u at %.0f Hz: rest only %.1f dB down", in, out, freq[k], db);
            OK(fabs(20 * log10(amp / A)) < 0.1, "%u->%u at %.0f Hz: level %.2f dB", in, out, freq[k],
               20 * log10(amp / A));
        }
        free(a);
        free(b);
    }

    /* 30 kHz in a 96 kHz file must not come back as 18 kHz. */
    static int32_t a[96000 * 2], b[96000 * 2], c[96000 * 2];
    for (int j = 0; j < 96000; j++)
        a[j * 2] = a[j * 2 + 1] = (int32_t)(A * sin(2 * M_PI * 30000 * j / 96000));
    OK(rs_setup(&r, 96000, 48000) == 0, "setup");
    unsigned m = convert(a, 96000, b, 1000);
    double peak = 0;
    for (unsigned j = 1000; j < m - 1000; j++)
        peak = fabs((double)b[j * 2]) > peak ? fabs((double)b[j * 2]) : peak;
    OK(20 * log10(peak / A) < -70, "30 kHz folds back at %.1f dB", 20 * log10(peak / A));

    /* The same samples whatever the block size. */
    OK(rs_setup(&r, 44100, 48000) == 0, "setup");
    rs_reset(&r);
    unsigned m1 = convert(a, 20000, b, 1024);
    rs_reset(&r);
    unsigned m2 = convert(a, 20000, c, 7);
    OK(m1 == m2 && memcmp(b, c, m1 * 8) == 0, "block size changes the sound");

    /* Full scale does not wrap round. */
    for (int j = 0; j < 4000; j++)
        a[j * 2] = a[j * 2 + 1] = (j / 40) & 1 ? INT32_MAX : INT32_MIN;
    rs_reset(&r);
    m = convert(a, 4000, b, 512);
    int jump = 0;
    for (unsigned j = 1; j < m; j++)
        jump += llabs((long long)b[j * 2] - b[j * 2 - 2]) > 4294000000ll;
    OK(!jump, "wraps at full scale");

    OK(rs_setup(&r, 44101, 48000) == -1, "44101 Hz is refused");
    OK(rs_setup(&r, 0, 48000) == -1 && rs_setup(&r, 48000, 0) == -1, "0 Hz is refused");
    rs_free(&r);
    printf("test_resample: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
