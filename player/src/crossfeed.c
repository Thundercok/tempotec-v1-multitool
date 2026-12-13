#include "crossfeed.h"

#include <string.h>

#include "eq.h"

#define PI 3.14159265358979323846
#define LN10 2.30258509299404568402
#define XQ 12                /* sample fraction bits */

const int xf_sep_db10[XF_LEVELS] = {0, 120, 90, 60};

void xf_init(xf_t *x)
{
    memset(x, 0, sizeof *x);
    x->s = XF_ONE;
}

void xf_reset(xf_t *x)
{
    x->lp[0] = x->lp[1] = 0;
}

int xf_active(const xf_t *x)
{
    return x->level || x->target || x->mix;
}

/* S and S G for a level, with S + S G = XF_ONE exactly. */
static void gains(int level, int32_t *s, int32_t *sg)
{
    if (level <= 0) {
        *s = XF_ONE;
        *sg = 0;
        return;
    }
    double g = eq_exp(-LN10 * xf_sep_db10[level] / 200.0);   /* 10^(-dB/20) */
    *s = (int32_t)(XF_ONE / (1 + g) + 0.5);
    *sg = XF_ONE - *s;
}

void xf_set(xf_t *x, int level, unsigned rate)
{
    x->target = level < 0 ? 0 : level >= XF_LEVELS ? XF_LEVELS - 1 : level;
    if (rate && rate != x->rate) {
        double a = 1 - eq_exp(-2 * PI * XF_FC / rate);
        x->a = (int32_t)(a * (1 << 30) + 0.5);
        unsigned frames = rate * XF_RAMP_MS / 1000;
        x->step = (int)((XF_ONE + frames - 1) / (frames ? frames : 1));
        if (x->step < 1)
            x->step = 1;
        x->rate = rate;
    }
}

static int16_t clip16(int64_t v)
{
    return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

void xf_process(xf_t *x, int16_t *buf, unsigned frames)
{
    if (!xf_active(x) || !x->rate)
        return;
    const int64_t a = x->a;
    int32_t l0 = x->lp[0], l1 = x->lp[1];
    for (unsigned i = 0; i < frames; i++) {
        /* Fades: out to dry before a change of level, then in. */
        if (x->target != x->level) {
            if (x->mix > 0) {
                x->mix -= x->step;
                if (x->mix < 0)
                    x->mix = 0;
            }
            if (x->mix == 0) {
                x->level = x->target;
                gains(x->level, &x->s, &x->sg);
                l0 = l1 = 0;
            }
        } else if (x->level && x->mix < XF_ONE) {
            x->mix += x->step;
            if (x->mix > XF_ONE)
                x->mix = XF_ONE;
        }
        if (!x->level) {
            if (x->target == 0)
                break;            /* off and faded out: the rest stays dry */
            continue;
        }
        int32_t xl = (int32_t)buf[i * 2] * (1 << XQ), xr = (int32_t)buf[i * 2 + 1] * (1 << XQ);
        l0 += (int32_t)(((int64_t)(xl - l0) * a + (1 << 29)) >> 30);
        l1 += (int32_t)(((int64_t)(xr - l1) * a + (1 << 29)) >> 30);
        int64_t wl = ((int64_t)x->s * xl + (int64_t)x->sg * ((int64_t)xl - l0 + l1) + (1 << 14)) >> 15;
        int64_t wr = ((int64_t)x->s * xr + (int64_t)x->sg * ((int64_t)xr - l1 + l0) + (1 << 14)) >> 15;
        if (x->mix < XF_ONE) {
            wl = xl + (((wl - xl) * x->mix) >> 15);
            wr = xr + (((wr - xr) * x->mix) >> 15);
        }
        buf[i * 2] = clip16((wl + (1 << (XQ - 1))) >> XQ);
        buf[i * 2 + 1] = clip16((wr + (1 << (XQ - 1))) >> XQ);
    }
    x->lp[0] = l0;
    x->lp[1] = l1;
}
