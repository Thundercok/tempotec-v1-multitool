#include "resample.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PHASES_MAX 640
#define BETA 7.857                 /* Kaiser window, 80 dB */

static unsigned gcd(unsigned a, unsigned b)
{
    while (b) {
        unsigned t = a % b;
        a = b;
        b = t;
    }
    return a;
}

/* Modified Bessel function, by its series. */
static double bessel0(double x)
{
    double s = 1, t = 1, q = x * x / 4;
    for (int k = 1; k < 40; k++) {
        t *= q / ((double)k * k);
        s += t;
    }
    return s;
}

void rs_free(rs_t *r)
{
    free(r->tab);
    memset(r, 0, sizeof *r);
}

void rs_reset(rs_t *r)
{
    memset(r->hist, 0, sizeof r->hist);
    r->phase = 0;
    r->skip = 1;
}

int rs_setup(rs_t *r, unsigned in, unsigned out)
{
    if (r->tab && r->in == in && r->out == out)
        return 0;
    rs_free(r);
    if (!in || !out)
        return -1;
    unsigned g = gcd(in, out), L = out / g, M = in / g;
    if (L > PHASES_MAX || M > 64 * L)
        return -1;
    /* Keep up to 20 kHz; what lands above that after folding may stay. */
    double low = in < out ? in : out;
    double pass = low * 0.4535 < 20000 ? low * 0.4535 : 20000;
    double width = (low - 2 * pass) / in;      /* transition, of the input rate */
    unsigned taps = (unsigned)(72 / (14.357 * width)) + 1;
    taps = (taps + 3) & ~3u;
    if (taps > RS_TAPS_MAX)
        taps = RS_TAPS_MAX;
    float *tab = malloc(sizeof *tab * L * taps);
    if (!tab)
        return -1;
    double fc = low / 2 / in;                  /* cut-off, cycles per input frame */
    double half = taps / 2.0, i0 = bessel0(BETA);
    for (unsigned p = 0; p < L; p++) {
        double sum = 0;
        float *t = tab + p * taps;
        for (unsigned k = 0; k < taps; k++) {
            /* hist runs old to new; the output sits p/L past frame taps/2-1. */
            double x = (double)k - (half - 1) - (double)p / L;
            double w = 1 - x / half * (x / half);
            double s = x == 0 ? 2 * fc : sin(2 * M_PI * fc * x) / (M_PI * x);
            double v = w <= 0 ? 0 : s * bessel0(BETA * sqrt(w)) / i0;
            t[k] = (float)v;
            sum += v;
        }
        for (unsigned k = 0; k < taps; k++)    /* the same level at every phase */
            t[k] = (float)(t[k] / sum);
    }
    r->tab = tab;
    r->in = in;
    r->out = out;
    r->L = L;
    r->M = M;
    r->taps = taps;
    rs_reset(r);
    return 0;
}

unsigned rs_max_out(const rs_t *r, unsigned n)
{
    return r->M ? (unsigned)((unsigned long long)n * r->L / r->M) + 2 : 0;
}

static int32_t to32(float v)
{
    return v >= 2147483520.0f ? INT32_MAX : v <= -2147483648.0f ? INT32_MIN : (int32_t)v;
}

unsigned rs_process(rs_t *r, const int32_t *in, unsigned n, int32_t *out)
{
    unsigned made = 0, taps = r->taps;
    while (n) {
        unsigned c = n < RS_BLOCK ? n : RS_BLOCK;
        float *h = r->hist;                    /* taps old frames, then c new */
        for (unsigned i = 0; i < c * 2; i++)
            h[taps * 2 + i] = (float)in[i];
        unsigned pos = r->skip;                /* window is h[pos .. pos+taps) */
        while (pos <= c) {
            const float *t = r->tab + r->phase * taps, *x = h + pos * 2;
            float a = 0, b = 0;
            for (unsigned k = 0; k < taps; k += 4) {
                a += t[k] * x[k * 2] + t[k + 1] * x[k * 2 + 2] +
                     t[k + 2] * x[k * 2 + 4] + t[k + 3] * x[k * 2 + 6];
                b += t[k] * x[k * 2 + 1] + t[k + 1] * x[k * 2 + 3] +
                     t[k + 2] * x[k * 2 + 5] + t[k + 3] * x[k * 2 + 7];
            }
            out[made * 2] = to32(a);
            out[made * 2 + 1] = to32(b);
            made++;
            r->phase += r->M;
            pos += r->phase / r->L;
            r->phase %= r->L;
        }
        r->skip = pos - c;
        memmove(h, h + c * 2, sizeof *h * taps * 2);
        in += c * 2;
        n -= c;
    }
    return made;
}
