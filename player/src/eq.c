#include "eq.h"

#include "pcm.h"

#include <stdio.h>
#include <string.h>

#define PI 3.14159265358979323846
#define LN2 0.69314718055994530942
#define LN10 2.30258509299404568402

const int eq_freqs[EQ_N_FREQS] = {
    20, 25, 32, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630,
    800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000,
    12500, 16000, 20000};

const int eq_qs[EQ_N_QS] = {30, 50, 71, 100, 141, 200, 300, 400, 600};

/* The five slots every preset keeps: a low shelf, three peaks, a high shelf.
 * Presets move a slot's frequency only where the shape needs it. The preamp
 * takes off the largest boost, so a full-scale track does not clip. */
#define LS(f, g) {EQ_LOW_SHELF, f, g, 71}
#define PK(f, g) {EQ_PEAK, f, g, 100}
#define HS(f, g) {EQ_HIGH_SHELF, f, g, 71}
const eq_preset_t eq_presets[EQ_N_PRESETS] = {
    {"Flat", 0, {LS(100, 0), PK(250, 0), PK(1000, 0), PK(4000, 0), HS(10000, 0)}},
    {"Bass", -12, {LS(100, 12), PK(250, 0), PK(1000, 0), PK(4000, 0), HS(10000, 0)}},
    {"Treble", -8, {LS(100, 0), PK(250, 0), PK(1000, 0), PK(4000, 0), HS(10000, 8)}},
    {"V-shape", -8, {LS(100, 8), PK(250, 0), PK(1000, -4), PK(4000, 0), HS(10000, 8)}},
    {"Vocal", -6, {LS(100, -4), PK(250, -2), PK(1000, 0), PK(2500, 6), HS(10000, 0)}},
    {"Warm", -4, {LS(200, 4), PK(250, 0), PK(1000, 0), PK(4000, 0), HS(8000, -6)}},
};

void eq_defaults(eq_params_t *p)
{
    memset(p, 0, sizeof *p);
    eq_apply_preset(p, 0);
}

void eq_apply_preset(eq_params_t *p, int i)
{
    if (i < 0 || i >= EQ_N_PRESETS)
        return;
    p->preamp_hd = eq_presets[i].preamp_hd;
    memcpy(p->band, eq_presets[i].band, sizeof p->band);
}

int eq_preset_of(const eq_params_t *p)
{
    for (int i = 0; i < EQ_N_PRESETS; i++) {
        if (p->preamp_hd != eq_presets[i].preamp_hd)
            continue;
        int same = 1;
        for (int b = 0; b < EQ_BANDS && same; b++) {
            const eq_band_t *x = &p->band[b], *y = &eq_presets[i].band[b];
            same = x->type == y->type && x->freq == y->freq && x->gain_hd == y->gain_hd &&
                   x->q100 == y->q100;
        }
        if (same)
            return i;
    }
    return -1;
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

void eq_clamp(eq_params_t *p)
{
    p->on = p->on != 0;
    p->preamp_hd = clampi(p->preamp_hd, EQ_PRE_MIN_HD, 0);
    for (int b = 0; b < EQ_BANDS; b++) {
        eq_band_t *x = &p->band[b];
        x->type = clampi(x->type, 0, EQ_N_TYPES - 1);
        x->freq = clampi(x->freq, eq_freqs[0], eq_freqs[EQ_N_FREQS - 1]);
        x->gain_hd = clampi(x->gain_hd, -EQ_GAIN_MAX_HD, EQ_GAIN_MAX_HD);
        x->q100 = clampi(x->q100, eq_qs[0], eq_qs[EQ_N_QS - 1]);
    }
}

int eq_format(const eq_params_t *p, char *out, unsigned size)
{
    int n = snprintf(out, size, "%d %d\n", p->on, p->preamp_hd);
    for (int b = 0; b < EQ_BANDS && n > 0 && (unsigned)n < size; b++) {
        const eq_band_t *x = &p->band[b];
        n += snprintf(out + n, size - (unsigned)n, "%d %d %d %d\n", x->type, x->freq,
                      x->gain_hd, x->q100);
    }
    return n > 0 && (unsigned)n < size ? 0 : -1;
}

int eq_parse(const char *text, eq_params_t *p)
{
    eq_params_t t;
    int used;
    if (sscanf(text, "%d %d%n", &t.on, &t.preamp_hd, &used) != 2)
        return -1;
    text += used;
    for (int b = 0; b < EQ_BANDS; b++) {
        eq_band_t *x = &t.band[b];
        if (sscanf(text, "%d %d %d %d%n", &x->type, &x->freq, &x->gain_hd, &x->q100, &used) != 4)
            return -1;
        text += used;
    }
    eq_clamp(&t);
    *p = t;
    return 0;
}

/* ---- Math without libm ---- */

double eq_exp(double x)
{
    if (x > 700)
        x = 700;
    if (x < -700)
        x = -700;
    double kf = x / LN2;
    int k = (int)(kf < 0 ? kf - 0.5 : kf + 0.5);
    double r = x - k * LN2;               /* |r| <= ln2 / 2 */
    double sum = 1, term = 1;
    for (int n = 1; n < 30; n++) {
        term *= r / n;
        sum += term;
        if (term < 1e-18 && term > -1e-18)
            break;
    }
    for (; k > 0; k--)
        sum *= 2;
    for (; k < 0; k++)
        sum *= 0.5;
    return sum;
}

/* Taylor series, |y| <= pi/2. */
static double sin_series(double y)
{
    double y2 = y * y, sum = y, term = y;
    for (int n = 1; n < 20; n++) {
        term *= -y2 / ((2.0 * n) * (2.0 * n + 1));
        sum += term;
        if (term < 1e-18 && term > -1e-18)
            break;
    }
    return sum;
}

double eq_sin(double x)
{
    return sin_series(x > PI / 2 ? PI - x : x);
}

double eq_cos(double x)
{
    return sin_series(PI / 2 - x);
}

/* Natural log, x > 0: x = m 2^k with m in [0.75, 1.5), then
 * ln m = 2 atanh((m - 1) / (m + 1)). */
double eq_ln(double x)
{
    if (!(x > 0))
        return -1e300;
    int k = 0;
    while (x >= 1.5) {
        x *= 0.5;
        k++;
    }
    while (x < 0.75) {
        x *= 2;
        k--;
    }
    double t = (x - 1) / (x + 1), t2 = t * t, term = t, sum = 0;
    for (int n = 1; n < 60; n += 2) {
        sum += term / n;
        term *= t2;
        if (term < 1e-18 && term > -1e-18)
            break;
    }
    return 2 * sum + k * LN2;
}

/* ---- Design ---- */

/* RBJ cookbook biquad, normalised (a0 = 1), from cos(w), alpha, A and sqrt(A). */
static void rbj(int type, double cs, double alpha, double A, double sa, double c[5])
{
    double b0, b1, b2, a0, a1, a2;

    if (type == EQ_LOW_SHELF) {
        double k = 2 * sa * alpha;
        b0 = A * ((A + 1) - (A - 1) * cs + k);
        b1 = 2 * A * ((A - 1) - (A + 1) * cs);
        b2 = A * ((A + 1) - (A - 1) * cs - k);
        a0 = (A + 1) + (A - 1) * cs + k;
        a1 = -2 * ((A - 1) + (A + 1) * cs);
        a2 = (A + 1) + (A - 1) * cs - k;
    } else if (type == EQ_HIGH_SHELF) {
        double k = 2 * sa * alpha;
        b0 = A * ((A + 1) + (A - 1) * cs + k);
        b1 = -2 * A * ((A - 1) + (A + 1) * cs);
        b2 = A * ((A + 1) + (A - 1) * cs - k);
        a0 = (A + 1) - (A - 1) * cs + k;
        a1 = 2 * ((A - 1) - (A + 1) * cs);
        a2 = (A + 1) - (A - 1) * cs - k;
    } else {
        b0 = 1 + alpha * A;
        b1 = -2 * cs;
        b2 = 1 - alpha * A;
        a0 = 1 + alpha / A;
        a1 = -2 * cs;
        a2 = 1 - alpha / A;
    }
    c[0] = b0 / a0;
    c[1] = b1 / a0;
    c[2] = b2 / a0;
    c[3] = a1 / a0;
    c[4] = a2 / a0;
}

int eq_design(const eq_band_t *b, unsigned rate, double c[5])
{
    c[0] = 1;
    c[1] = c[2] = c[3] = c[4] = 0;
    if (b->gain_hd == 0 || rate == 0)
        return 1;
    double f = b->freq < 10 ? 10 : b->freq;
    if (f > 0.45 * rate)
        f = 0.45 * rate;
    int q100 = clampi(b->q100, eq_qs[0], eq_qs[EQ_N_QS - 1]);
    if (b->type != EQ_PEAK && q100 > EQ_SHELF_Q_MAX)
        q100 = EQ_SHELF_Q_MAX;
    double gain_hd = clampi(b->gain_hd, -EQ_GAIN_MAX_HD, EQ_GAIN_MAX_HD);

    double w = 2 * PI * f / rate;
    double sn = eq_sin(w), cs = eq_cos(w);
    double alpha = sn / (2 * (q100 / 100.0));
    double A = eq_exp(LN10 * gain_hd / 80);     /* 10^(dB/40), dB = hd / 2 */
    double sa = eq_exp(LN10 * gain_hd / 160);   /* sqrt(A) */
    rbj(b->type, cs, alpha, A, sa, c);
    return 0;
}

int eq_design_exact(int type, double freq, double gain_db, double q, unsigned rate, double c[5])
{
    c[0] = 1;
    c[1] = c[2] = c[3] = c[4] = 0;
    if (gain_db == 0 || rate == 0 || q <= 0)
        return 1;
    double f = freq < 10 ? 10 : freq;
    if (f > 0.45 * rate)
        f = 0.45 * rate;
    double w = 2 * PI * f / rate;
    double alpha = eq_sin(w) / (2 * q);
    rbj(type, eq_cos(w), alpha, eq_exp(LN10 * gain_db / 40), eq_exp(LN10 * gain_db / 80), c);
    return 0;
}

/* |H|^2 of one band at w (0..pi). */
double eq_mag2(const double c[5], double w)
{
    double cs = eq_cos(w), sn = eq_sin(w);
    double c2 = 2 * cs * cs - 1, s2 = 2 * sn * cs;
    double nr = c[0] + c[1] * cs + c[2] * c2, ni = c[1] * sn + c[2] * s2;
    double dr = 1 + c[3] * cs + c[4] * c2, di = c[3] * sn + c[4] * s2;
    return (nr * nr + ni * ni) / (dr * dr + di * di);
}

static double total_mag2(const double c[EQ_BANDS][5], int n, double pre2, double f, unsigned rate)
{
    double w = 2 * PI * f / rate, m = pre2;
    for (int b = 0; b < n; b++)
        m *= eq_mag2(c[b], w);
    return m;
}

int eq_boosts(const eq_params_t *p, unsigned rate)
{
    if (!p->on || !rate)
        return 0;
    double c[EQ_BANDS][5];
    int n = 0;
    for (int b = 0; b < EQ_BANDS; b++)
        if (!eq_design(&p->band[b], rate, c[n]))
            n++;
    double pre2 = eq_exp(LN10 * clampi(p->preamp_hd, EQ_PRE_MIN_HD, 0) / 20);  /* 10^(dB/10) */
    const double limit = 1.01158;                                             /* +0.05 dB */
    for (double f = 10; f < 0.4999 * rate; f *= 1.02)
        if (total_mag2(c, n, pre2, f, rate) > limit)
            return 1;
    for (int b = 0; b < EQ_BANDS; b++) {
        double f = p->band[b].freq > 0.45 * rate ? 0.45 * rate : p->band[b].freq;
        if (total_mag2(c, n, pre2, f, rate) > limit)
            return 1;
    }
    return 0;
}

/* ln of the 1000 between 20 Hz and 20 kHz */
#define CURVE_SPAN 6.90775527898213705205

void eq_curve(const eq_params_t *p, unsigned rate, int *tenth_db, int n)
{
    double c[EQ_BANDS][5];
    int nb = 0;
    for (int b = 0; b < EQ_BANDS; b++)
        if (!eq_design(&p->band[b], rate, c[nb]))
            nb++;
    for (int i = 0; i < n; i++) {
        double f = 20 * eq_exp(n > 1 ? CURVE_SPAN * i / (n - 1) : 0);
        double top = 0.4999 * rate;
        double db = nb ? 100 * eq_ln(total_mag2(c, nb, 1, f < top ? f : top, rate)) / LN10 : 0;
        tenth_db[i] = (int)(db < 0 ? db - 0.5 : db + 0.5);
    }
}

int eq_curve_at(int freq, int n)
{
    double x = eq_ln((freq < 20 ? 20 : freq) / 20.0) / CURVE_SPAN;
    return x >= 1 ? n - 1 : (int)(x * (n - 1) + 0.5);
}

double eq_max_db(const eq_params_t *p, unsigned rate)
{
    if (!rate)
        return 0;
    double c[EQ_BANDS][5];
    int n = 0;
    for (int b = 0; b < EQ_BANDS; b++)
        if (!eq_design(&p->band[b], rate, c[n]))
            n++;
    double best = 1;
    for (double f = 10; f < 0.4999 * rate; f *= 1.02) {
        double m = total_mag2(c, n, 1, f, rate);
        if (m > best)
            best = m;
    }
    for (int b = 0; b < EQ_BANDS; b++) {
        double f = p->band[b].freq > 0.45 * rate ? 0.45 * rate : p->band[b].freq;
        double m = total_mag2(c, n, 1, f, rate);
        if (m > best)
            best = m;
    }
    return 10 * eq_ln(best) / LN10;
}

/* ---- Fixed-point filter ---- */

#define ONE_Q16 65536

/* v in Q`q`, rounded; -1 when it does not fit an int32. */
static int to_fixed(double v, int q, int32_t *out)
{
    double s = v * (double)(1LL << q);
    s = s < 0 ? s - 0.5 : s + 0.5;
    if (s >= 2147483647.0 || s <= -2147483647.0)
        return -1;
    *out = (int32_t)s;
    return 0;
}

void eq_init(eq_t *e)
{
    memset(e, 0, sizeof *e);
    e->pre_q16 = ONE_Q16;
}

void eq_reset(eq_t *e)
{
    memset(e->s, 0, sizeof e->s);
}

int eq_active(const eq_t *e)
{
    return e->active;
}

void eq_setup(eq_t *e, const eq_params_t *p, unsigned rate)
{
    int keep = rate == e->rate;
    int32_t c[EQ_BANDS][5], s[EQ_BANDS][2][6];
    int key[EQ_BANDS];
    int n = 0;
    int pre = ONE_Q16;

    memset(c, 0, sizeof c);
    memset(s, 0, sizeof s);
    memset(key, -1, sizeof key);
    if (p->on && rate) {
        int hd = clampi(p->preamp_hd, EQ_PRE_MIN_HD, 0);
        pre = (int)(eq_exp(LN10 * hd / 40) * ONE_Q16 + 0.5);   /* 10^(dB/20) */
        for (int b = 0; b < EQ_BANDS; b++) {
            double d[5];
            if (eq_design(&p->band[b], rate, d))
                continue;                       /* 0 dB: nothing to do */
            int bad = d[0] <= 0 || to_fixed(d[0], EQ_GQ, &c[n][0]);
            if (!bad) {
                bad |= to_fixed(d[1] / d[0], EQ_Q, &c[n][1]);
                bad |= to_fixed(d[2] / d[0], EQ_Q, &c[n][2]);
                bad |= to_fixed(-d[3], EQ_Q, &c[n][3]);
                bad |= to_fixed(-d[4], EQ_Q, &c[n][4]);
            }
            if (bad)
                continue;                       /* out of range: left out */
            key[n] = b;
            for (int j = 0; keep && j < e->nact; j++)
                if (e->key[j] == b)
                    memcpy(s[n], e->s[j], sizeof s[n]);
            n++;
        }
    }
    memcpy(e->c, c, sizeof c);
    memcpy(e->s, s, sizeof s);
    memcpy(e->key, key, sizeof key);
    e->nact = n;
    e->pre_q16 = pre;
    e->rate = rate;
    e->active = n > 0 || pre != ONE_Q16;
}

/* One band over n samples of one channel, in place. The input is scaled by
 * b0, then Direct Form I with b1/b0 and b2/b0. The low EQ_Q bits dropped
 * from each output (e) come back as 2 e[n-1] - e[n-2]. x1 and x2 hold
 * scaled inputs. */
static void biquad(int32_t *x, unsigned n, const int32_t *c, int32_t *s)
{
    const int32_t g = c[0], b1 = c[1], b2 = c[2], a1 = c[3], a2 = c[4];
    int32_t x1 = s[0], x2 = s[1], y1 = s[2], y2 = s[3], e1 = s[4], e2 = s[5];
    for (unsigned i = 0; i < n; i++) {
        int32_t in = (int32_t)(((int64_t)g * x[i] + (1 << (EQ_GQ - 1))) >> EQ_GQ);
        int64_t acc = (int64_t)in * (1LL << EQ_Q) + (int64_t)b1 * x1 + (int64_t)b2 * x2 +
                      (int64_t)a1 * y1 + (int64_t)a2 * y2 + 2 * (int64_t)e1 - e2;
        int32_t y = (int32_t)(acc >> EQ_Q);
        int32_t e = (int32_t)(acc & ((1LL << EQ_Q) - 1));
        if (y > EQ_STAGE_MAX) {
            y = EQ_STAGE_MAX;
            e = 0;
        } else if (y < -EQ_STAGE_MAX) {
            y = -EQ_STAGE_MAX;
            e = 0;
        }
        x2 = x1;
        x1 = in;
        y2 = y1;
        y1 = y;
        e2 = e1;
        e1 = e;
        x[i] = y;
    }
    s[0] = x1;
    s[1] = x2;
    s[2] = y1;
    s[3] = y2;
    s[4] = e1;
    s[5] = e2;
}

#define EQ_BLOCK 256   /* frames per pass: 2 KB of stack */

void eq_process(eq_t *e, int32_t *buf, unsigned frames)
{
    if (!e->active)
        return;
    int32_t w[2][EQ_BLOCK];
    const int64_t pre = e->pre_q16;
    while (frames) {
        unsigned n = frames < EQ_BLOCK ? frames : EQ_BLOCK;
        for (unsigned i = 0; i < n; i++) {
            w[0][i] = (int32_t)((buf[i * 2] >> 8) * pre >> 16);   /* 24-bit, x preamp */
            w[1][i] = (int32_t)((buf[i * 2 + 1] >> 8) * pre >> 16);
        }
        for (int b = 0; b < e->nact; b++) {
            biquad(w[0], n, e->c[b], e->s[b][0]);
            biquad(w[1], n, e->c[b], e->s[b][1]);
        }
        for (unsigned i = 0; i < n; i++) {
            for (int ch = 0; ch < 2; ch++) {
                buf[i * 2 + ch] = pcm_clip32((int64_t)w[ch][i] * 256);
            }
        }
        buf += n * 2;
        frames -= n;
    }
}

void eq_process_wide(eq_t *e, const int32_t *buf, float *out, unsigned frames)
{
    if (!e->active) {
        for (unsigned i = 0; i < frames * 2; i++)
            out[i] = buf[i] * (1.0f / 2147483648.0f);
        return;
    }
    int32_t w[2][EQ_BLOCK];
    const int64_t pre = e->pre_q16;
    while (frames) {
        unsigned n = frames < EQ_BLOCK ? frames : EQ_BLOCK;
        for (unsigned i = 0; i < n; i++) {
            w[0][i] = (int32_t)((buf[i * 2] >> 8) * pre >> 16);
            w[1][i] = (int32_t)((buf[i * 2 + 1] >> 8) * pre >> 16);
        }
        for (int b = 0; b < e->nact; b++) {
            biquad(w[0], n, e->c[b], e->s[b][0]);
            biquad(w[1], n, e->c[b], e->s[b][1]);
        }
        for (unsigned i = 0; i < n; i++) {
            out[i * 2] = w[0][i] * (1.0f / 8388608.0f);
            out[i * 2 + 1] = w[1][i] * (1.0f / 8388608.0f);
        }
        buf += n * 2;
        out += n * 2;
        frames -= n;
    }
}
