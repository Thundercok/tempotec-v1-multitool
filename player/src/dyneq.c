#include "dyneq.h"

#include <string.h>

#include "eq.h"

#define PI 3.14159265358979323846

/* Center, Q, threshold (power), detector and gain time constants in ms.
 * The thresholds are starting points for band limited RMS, not calibration
 * for a particular headphone or recording. */
static const struct {
    double hz, q, threshold;
    double env_up, env_down, gain_up, gain_down;
} design[DYNEQ_BANDS] = {
    {85,   0.8, 0.0100, 8, 140, 5, 80},
    {3200, 1.4, 0.0025, 4, 100, 3, 60},
    {8000, 1.1, 0.0010, 2,  90, 2, 50},
};

static float time_coeff(double ms, unsigned rate)
{
    return (float)(1 - eq_exp(-1000.0 / (ms * rate)));
}

void dyneq_init(dyneq_t *d)
{
    memset(d, 0, sizeof *d);
}

void dyneq_reset(dyneq_t *d)
{
    for (int i = 0; i < DYNEQ_BANDS; i++) {
        dyneq_band_t *b = &d->band[i];
        memset(b->z1, 0, sizeof b->z1);
        memset(b->z2, 0, sizeof b->z2);
        b->power = 0;
        b->gain = 1;
    }
    d->mix = 0;
}

void dyneq_set(dyneq_t *d, int mode, unsigned rate)
{
    if (rate < 8000 || rate > 192000) {
        dyneq_init(d);
        return;
    }
    if (mode < 0 || mode >= DYNEQ_MODES)
        mode = 0;
    if (rate != d->rate && (mode || d->mix > 0)) {
        d->rate = rate;
        for (int i = 0; i < DYNEQ_BANDS; i++) {
            dyneq_band_t *b = &d->band[i];
            double hz = design[i].hz < rate * 0.45 ? design[i].hz : rate * 0.45;
            double w = 2 * PI * hz / rate;
            double g = eq_sin(w) / (1 + eq_cos(w));
            double k = 1 / design[i].q;
            double a1 = 1 / (1 + g * (g + k));
            b->a1 = (float)a1;
            b->a2 = (float)(g * a1);
            b->a3 = (float)(g * g * a1);
            b->k = (float)k;
            b->threshold = (float)design[i].threshold;
            b->env_up = time_coeff(design[i].env_up, rate);
            b->env_down = time_coeff(design[i].env_down, rate);
            b->gain_up = time_coeff(design[i].gain_up, rate);
            b->gain_down = time_coeff(design[i].gain_down, rate);
        }
        dyneq_reset(d);
        d->step = 1.0f / (0.04f * rate);
    } else if (mode && !d->mode && d->mix == 0) {
        dyneq_reset(d);             /* start with clean history */
    }
    d->mode = mode;
    d->target = mode == 2 ? 1.0f : mode == 1 ? 0.45f : 0.0f;
}

int dyneq_active(const dyneq_t *d)
{
    return d->mode != 0 || d->mix > 0;
}

void dyneq_process(dyneq_t *d, float *buf, unsigned frames)
{
    float mix = d->mix;
    for (unsigned n = 0; n < frames; n++) {
        if (mix < d->target) {
            mix += d->step;
            if (mix > d->target) mix = d->target;
        } else if (mix > d->target) {
            mix -= d->step;
            if (mix < d->target) mix = d->target;
        }
        if (mix == 0 && d->target == 0)
            break;
        float l = buf[2 * n], r = buf[2 * n + 1];
        for (int i = 0; i < DYNEQ_BANDS; i++) {
            dyneq_band_t *b = &d->band[i];
            float in[2] = {l, r}, bp[2];
            for (int ch = 0; ch < 2; ch++) {
                float v3 = in[ch] - b->z2[ch];
                float v1 = b->a1 * b->z1[ch] + b->a2 * v3;
                float v2 = b->z2[ch] + b->a2 * b->z1[ch] + b->a3 * v3;
                b->z1[ch] = 2 * v1 - b->z1[ch];
                b->z2[ch] = 2 * v2 - b->z2[ch];
                bp[ch] = b->k * v1;   /* unity at the center frequency */
            }
            /* One detector and gain for both channels, using the louder ear. */
            float p = bp[0] * bp[0], pr = bp[1] * bp[1];
            if (pr > p) p = pr;
            b->power += (p - b->power) * (p > b->power ? b->env_up : b->env_down);
            /* A smooth, bounded cut curve: 0 dB below threshold, at most
             * 6 dB of reduction far above it. No logarithms in the loop. */
            float cut = 0;
            if (b->power > b->threshold) {
                float u = (b->power - b->threshold) / (b->power + b->threshold);
                cut = 0.5f * u * u;
            }
            float want = 1 - cut;
            b->gain += (want - b->gain) * (want < b->gain ? b->gain_up : b->gain_down);
            float g = mix * (b->gain - 1);
            l += g * bp[0];
            r += g * bp[1];
        }
        buf[2 * n] = l;
        buf[2 * n + 1] = r;
    }
    d->mix = mix;
    /* Avoid expensive denormal arithmetic in the tails of silent passages. */
    for (int i = 0; i < DYNEQ_BANDS; i++) {
        dyneq_band_t *b = &d->band[i];
        for (int ch = 0; ch < 2; ch++) {
            if (b->z1[ch] < 1e-15f && b->z1[ch] > -1e-15f) b->z1[ch] = 0;
            if (b->z2[ch] < 1e-15f && b->z2[ch] > -1e-15f) b->z2[ch] = 0;
        }
        if (b->power < 1e-20f) b->power = 0;
    }
}
