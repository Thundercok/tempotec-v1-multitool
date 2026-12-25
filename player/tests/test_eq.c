/* Parametric EQ (src/eq.c) on the host: the math without libm against libm,
 * the coefficients against the RBJ cookbook, exact bypass, the fixed-point
 * filter against a double one, the measured response against |H|, clipping,
 * state across calls, settings text, presets. Prints PASS/FAIL per check. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "eq.h"
#include "pcm.h"

/* The filters work on 32-bit samples; these checks compare 16-bit ones. */
static void eq16(eq_t *x, int16_t *b, unsigned frames)
{
    static int32_t t[2048];
    while (frames) {
        unsigned n = frames < 1024 ? frames : 1024;
        for (unsigned i = 0; i < n * 2; i++)
            t[i] = b[i] * 65536;
        eq_process(x, t, n);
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

static const unsigned rates[] = {44100, 48000, 88200, 96000, 176400, 192000};
#define N_RATES (sizeof rates / sizeof rates[0])

/* RBJ cookbook with libm, the reference for eq_design. */
static void ref_design(const eq_band_t *b, unsigned rate, double c[5])
{
    double f = b->freq < 10 ? 10 : b->freq;
    if (f > 0.45 * rate)
        f = 0.45 * rate;
    int q100 = b->q100;
    if (b->type != EQ_PEAK && q100 > EQ_SHELF_Q_MAX)
        q100 = EQ_SHELF_Q_MAX;
    double A = pow(10, b->gain_hd / 2.0 / 40), w = 2 * M_PI * f / rate;
    double cs = cos(w), al = sin(w) / (2 * q100 / 100.0), k = 2 * sqrt(A) * al;
    double b0, b1, b2, a0, a1, a2;
    if (b->type == EQ_LOW_SHELF) {
        b0 = A * ((A + 1) - (A - 1) * cs + k);
        b1 = 2 * A * ((A - 1) - (A + 1) * cs);
        b2 = A * ((A + 1) - (A - 1) * cs - k);
        a0 = (A + 1) + (A - 1) * cs + k;
        a1 = -2 * ((A - 1) + (A + 1) * cs);
        a2 = (A + 1) + (A - 1) * cs - k;
    } else if (b->type == EQ_HIGH_SHELF) {
        b0 = A * ((A + 1) + (A - 1) * cs + k);
        b1 = -2 * A * ((A - 1) + (A + 1) * cs);
        b2 = A * ((A + 1) + (A - 1) * cs - k);
        a0 = (A + 1) - (A - 1) * cs + k;
        a1 = 2 * ((A - 1) - (A + 1) * cs);
        a2 = (A + 1) - (A - 1) * cs - k;
    } else {
        b0 = 1 + al * A;
        b1 = -2 * cs;
        b2 = 1 - al * A;
        a0 = 1 + al / A;
        a1 = -2 * cs;
        a2 = 1 - al / A;
    }
    c[0] = b0 / a0;
    c[1] = b1 / a0;
    c[2] = b2 / a0;
    c[3] = a1 / a0;
    c[4] = a2 / a0;
}

/* |H(f)| in dB of the whole EQ, from eq_design's coefficients. */
static double response_db(const eq_params_t *p, unsigned rate, double f)
{
    if (!p->on)
        return 0;
    double db = p->preamp_hd / 2.0, w = 2 * M_PI * f / rate;
    for (int b = 0; b < EQ_BANDS; b++) {
        double c[5];
        if (eq_design(&p->band[b], rate, c))
            continue;
        double nr = c[0] + c[1] * cos(w) + c[2] * cos(2 * w), ni = -c[1] * sin(w) - c[2] * sin(2 * w);
        double dr = 1 + c[3] * cos(w) + c[4] * cos(2 * w), di = -c[3] * sin(w) - c[4] * sin(2 * w);
        db += 10 * log10((nr * nr + ni * ni) / (dr * dr + di * di));
    }
    return db;
}

static eq_params_t one_band(int type, int freq, int gain_hd, int q100, int pre)
{
    eq_params_t p;
    eq_defaults(&p);
    p.on = 1;
    p.preamp_hd = pre;
    for (int b = 0; b < EQ_BANDS; b++)
        p.band[b].gain_hd = 0;
    p.band[0] = (eq_band_t){type, freq, gain_hd, q100};
    return p;
}

static void sine(int16_t *buf, unsigned frames, double f, unsigned rate, double amp)
{
    for (unsigned i = 0; i < frames; i++) {
        double v = amp * sin(2 * M_PI * f * i / rate);
        buf[i * 2] = (int16_t)lrint(v);
        buf[i * 2 + 1] = (int16_t)lrint(-v);    /* the right differs from the left */
    }
}

static double rms(const int16_t *buf, unsigned from, unsigned to, int ch)
{
    double s = 0;
    for (unsigned i = from; i < to; i++)
        s += (double)buf[i * 2 + ch] * buf[i * 2 + ch];
    return sqrt(s / (to - from));
}

static void test_math(void)
{
    double worst = 0;
    for (double x = -6; x <= 6; x += 0.001) {
        double e = fabs(eq_exp(x) - exp(x)) / exp(x);
        worst = e > worst ? e : worst;
    }
    check(worst < 1e-14, "eq_exp matches exp on [-6, 6] (relative 1e-14)");
    worst = 0;
    for (double x = 0; x <= M_PI; x += 0.0001) {
        double e = fabs(eq_sin(x) - sin(x)) + fabs(eq_cos(x) - cos(x));
        worst = e > worst ? e : worst;
    }
    check(worst < 1e-14, "eq_sin and eq_cos match libm on [0, pi]");
}

static void test_design(void)
{
    static const int gains[] = {-24, -13, -1, 1, 7, 24};
    double worst = 0;
    int stable = 1, fits = 1, count = 0;
    for (unsigned r = 0; r < N_RATES; r++)
        for (int t = 0; t < EQ_N_TYPES; t++)
            for (int f = 0; f < EQ_N_FREQS; f++)
                for (int q = 0; q < EQ_N_QS; q++)
                    for (unsigned g = 0; g < sizeof gains / sizeof gains[0]; g++) {
                        eq_band_t b = {t, eq_freqs[f], gains[g], eq_qs[q]};
                        double c[5], d[5];
                        if (eq_design(&b, rates[r], c) != 0) {
                            fits = 0;
                            continue;
                        }
                        ref_design(&b, rates[r], d);
                        for (int k = 0; k < 5; k++) {
                            double e = fabs(c[k] - d[k]);
                            worst = e > worst ? e : worst;
                            fits &= fabs(c[k]) < 7.99;
                        }
                        /* Poles inside the unit circle (triangle test). */
                        stable &= fabs(c[4]) < 1 && fabs(c[3]) < 1 + c[4];
                        /* Every table value makes it into the filter. */
                        eq_params_t p = one_band(t, eq_freqs[f], gains[g], eq_qs[q], 0);
                        static eq_t e;
                        eq_init(&e);
                        eq_setup(&e, &p, rates[r]);
                        fits &= e.nact == 1;
                        count++;
                    }
    char what[96];
    snprintf(what, sizeof what, "coefficients match the cookbook (%d bands, worst %.1e)", count, worst);
    check(worst < 1e-12, what);
    check(fits, "every table band fits Q28 (under 8) and is used");
    check(stable, "every table band is stable at 44.1 to 192 kHz");
    double c[5];
    eq_band_t flat = {EQ_PEAK, 1000, 0, 100};
    check(eq_design(&flat, 44100, c) == 1 && c[0] == 1 && c[1] == 0 && c[4] == 0,
          "a 0 dB band is flat and says so");
}

static void test_bypass(void)
{
    enum { N = 4096 };
    static int16_t a[N * 2], b[N * 2];
    srand(7);
    for (int i = 0; i < N * 2; i++)
        a[i] = (int16_t)(rand() & 0xffff);
    eq_t e;
    eq_params_t p;
    eq_defaults(&p);
    eq_init(&e);
    eq_setup(&e, &p, 44100);
    memcpy(b, a, sizeof a);
    eq16(&e, b, N);
    check(!eq_active(&e) && memcmp(a, b, sizeof a) == 0, "off: output is bit-exact");

    p.on = 1;
    eq_setup(&e, &p, 44100);
    memcpy(b, a, sizeof a);
    eq16(&e, b, N);
    check(!eq_active(&e) && memcmp(a, b, sizeof a) == 0, "on, Flat, preamp 0: bit-exact");

    eq_apply_preset(&p, 3);
    p.preamp_hd = 0;
    for (int k = 0; k < EQ_BANDS; k++)
        p.band[k].gain_hd = 0;      /* other freqs and Qs, still 0 dB */
    eq_setup(&e, &p, 96000);
    memcpy(b, a, sizeof a);
    eq16(&e, b, N);
    check(!eq_active(&e) && memcmp(a, b, sizeof a) == 0, "on, every band 0 dB: bit-exact");

    /* Preamp alone: one rounding of s x 10^(dB/20). */
    p.preamp_hd = -12;
    eq_setup(&e, &p, 44100);
    memcpy(b, a, sizeof a);
    eq16(&e, b, N);
    int ok = eq_active(&e) && e.nact == 0;
    double k = pow(10, -6.0 / 20);
    for (int i = 0; i < N * 2; i++)
        ok &= fabs(b[i] - a[i] * k) <= 0.75;   /* rounding, plus the Q16 preamp */
    check(ok, "preamp -6 dB: every sample within 0.75 LSB of s x 0.501");
}

/* Exact (double) coefficients of the bands in use, in eq_t slot order. */
static int exact_coefs(const eq_params_t *p, unsigned rate, double c[EQ_BANDS][5])
{
    int n = 0;
    for (int b = 0; b < EQ_BANDS; b++)
        if (!eq_design(&p->band[b], rate, c[n]))
            n++;
    return n;
}

/* The coefficients eq_t really uses, back in b0 b1 b2 a1 a2 form. */
static int fixed_coefs(const eq_t *e, double c[EQ_BANDS][5])
{
    for (int b = 0; b < e->nact; b++) {
        double g = e->c[b][0] / (double)(1 << EQ_GQ), one = (double)(1LL << EQ_Q);
        c[b][0] = g;
        c[b][1] = g * e->c[b][1] / one;
        c[b][2] = g * e->c[b][2] / one;
        c[b][3] = -e->c[b][3] / one;
        c[b][4] = -e->c[b][4] / one;
    }
    return e->nact;
}

/* A double Direct Form I cascade, preamp first. */
static void ref_cascade(double pre, double c[EQ_BANDS][5], int nb, const int16_t *in,
                        double *out, unsigned frames, int ch)
{
    double st[EQ_BANDS][4] = {{0}};
    for (unsigned i = 0; i < frames; i++) {
        double x = in[i * 2 + ch] * pre;
        for (int b = 0; b < nb; b++) {
            double y = c[b][0] * x + c[b][1] * st[b][0] + c[b][2] * st[b][1] -
                       c[b][3] * st[b][2] - c[b][4] * st[b][3];
            st[b][1] = st[b][0];
            st[b][0] = x;
            st[b][3] = st[b][2];
            st[b][2] = y;
            x = y;
        }
        out[i] = x;
    }
}

static void ref_filter(const eq_params_t *p, unsigned rate, const int16_t *in, double *out,
                       unsigned frames, int ch)
{
    double c[EQ_BANDS][5];
    int nb = exact_coefs(p, rate, c);
    ref_cascade(pow(10, p->preamp_hd / 2.0 / 20), c, nb, in, out, frames, ch);
}

static double h_db(const double *c, double w)
{
    double nr = c[0] + c[1] * cos(w) + c[2] * cos(2 * w), ni = -c[1] * sin(w) - c[2] * sin(2 * w);
    double dr = 1 + c[3] * cos(w) + c[4] * cos(2 * w), di = -c[3] * sin(w) - c[4] * sin(2 * w);
    return 10 * log10((nr * nr + ni * ni) / (dr * dr + di * di));
}

/* Arithmetic: the fixed-point output against a double filter with the very
 * same (rounded) coefficients and preamp, so only the sample arithmetic is
 * measured. */
static void test_precision(void)
{
    enum { N = 96000 };
    static int16_t in[N * 2], buf[N * 2];
    static double ref[N];
    struct { eq_params_t p; unsigned rate; const char *name; } cases[] = {
        {one_band(EQ_LOW_SHELF, 20, 24, 71, -24), 192000, "low shelf 20 Hz +12 dB at 192 kHz"},
        {one_band(EQ_PEAK, 32, -24, 600, 0), 192000, "peak 32 Hz -12 dB Q6 at 192 kHz"},
        {one_band(EQ_HIGH_SHELF, 20000, 24, 200, -24), 44100, "high shelf 20 kHz +12 dB at 44.1 kHz"},
        {one_band(EQ_PEAK, 1000, 12, 141, -12), 48000, "peak 1 kHz +6 dB at 48 kHz"},
        {{0}, 96000, "V-shape preset at 96 kHz"},
    };
    eq_defaults(&cases[4].p);
    cases[4].p.on = 1;
    eq_apply_preset(&cases[4].p, 3);
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        double worst = 0;
        for (int sig = 0; sig < 2; sig++) {
            /* A two-tone, then full-band noise, about -12 dBFS. */
            srand(11);
            for (unsigned i = 0; i < N; i++) {
                double v = sig ? (rand() % 16001 - 8000)
                               : 4000 * sin(2 * M_PI * 37.0 * i / cases[c].rate) +
                                     4000 * sin(2 * M_PI * 5003.0 * i / cases[c].rate);
                in[i * 2] = (int16_t)lrint(v);
                in[i * 2 + 1] = (int16_t)lrint(-v / 2);
            }
            eq_t e;
            eq_init(&e);
            eq_setup(&e, &cases[c].p, cases[c].rate);
            double fc[EQ_BANDS][5];
            int nb = fixed_coefs(&e, fc);
            memcpy(buf, in, sizeof in);
            eq16(&e, buf, N);
            for (int ch = 0; ch < 2; ch++) {
                ref_cascade(e.pre_q16 / 65536.0, fc, nb, in, ref, N, ch);
                for (unsigned i = 0; i < N; i++) {
                    double d = fabs(buf[i * 2 + ch] - ref[i]);
                    worst = d > worst ? d : worst;
                }
            }
        }
        char what[128];
        snprintf(what, sizeof what, "%s: final rounding only vs double math (worst %.2f)",
                 cases[c].name, worst);
        check(worst <= 0.75, what);
    }
}

/* Rounding the coefficients: |H| of what runs against the exact design,
 * every table band (all gains), 10 Hz to Nyquist. */
static void test_coef_rounding(void)
{
    double worst_hi = 0, worst_lo = 0;
    char where[96] = "";
    for (unsigned r = 0; r < N_RATES; r++)
        for (int t = 0; t < EQ_N_TYPES; t++)
            for (int f = 0; f < EQ_N_FREQS; f++)
                for (int q = 0; q < EQ_N_QS; q++)
                    for (int g = -EQ_GAIN_MAX_HD; g <= EQ_GAIN_MAX_HD; g += 3) {
                        if (!g)
                            continue;
                        eq_params_t p = one_band(t, eq_freqs[f], g, eq_qs[q], 0);
                        double ex[EQ_BANDS][5], fx[EQ_BANDS][5];
                        static eq_t e;
                        eq_init(&e);
                        eq_setup(&e, &p, rates[r]);
                        if (exact_coefs(&p, rates[r], ex) != 1 || fixed_coefs(&e, fx) != 1)
                            continue;
                        for (double fr = 10; fr < rates[r] / 2.0; fr *= 1.04) {
                            double w = 2 * M_PI * fr / rates[r];
                            double d = fabs(h_db(ex[0], w) - h_db(fx[0], w));
                            double *worst = rates[r] <= 48000 ? &worst_lo : &worst_hi;
                            if (d > *worst) {
                                *worst = d;
                                if (rates[r] > 48000)
                                    snprintf(where, sizeof where, "type %d, %d Hz, Q %.2f, %+.1f dB at %u",
                                             t, eq_freqs[f], eq_qs[q] / 100.0, g / 2.0, rates[r]);
                            }
                        }
                    }
    char what[192];
    snprintf(what, sizeof what, "rounded coefficients at 44.1/48 kHz: |H| within 0.01 dB (worst %.4f)",
             worst_lo);
    check(worst_lo < 0.01, what);
    snprintf(what, sizeof what, "at 88.2-192 kHz within 0.1 dB (worst %.4f: %s)", worst_hi, where);
    check(worst_hi < 0.1, what);
}

static void test_response(void)
{
    enum { N = 48000 };
    static int16_t buf[N * 2];
    static const double probe[] = {40, 100, 250, 1000, 3000, 8000, 15000};
    double worst = 0;
    int runs = 0;
    for (int pr = 1; pr < EQ_N_PRESETS; pr++) {
        eq_params_t p;
        eq_defaults(&p);
        p.on = 1;
        eq_apply_preset(&p, pr);
        for (unsigned r = 0; r < N_RATES; r += 2)
            for (unsigned k = 0; k < sizeof probe / sizeof probe[0]; k++) {
                eq_t e;
                eq_init(&e);
                eq_setup(&e, &p, rates[r]);
                sine(buf, N, probe[k], rates[r], 6000);
                double before = rms(buf, N / 2, N, 0);
                eq16(&e, buf, N);
                double got = 20 * log10(rms(buf, N / 2, N, 0) / before);
                double d = fabs(got - response_db(&p, rates[r], probe[k]));
                worst = d > worst ? d : worst;
                runs++;
            }
    }
    char what[96];
    snprintf(what, sizeof what, "presets: measured gain = |H| (%d sines, worst %.3f dB)", runs, worst);
    check(worst < 0.05, what);

    /* Simple sanity on a known band. */
    eq_params_t p = one_band(EQ_PEAK, 1000, 12, 100, 0);
    eq_t e;
    eq_init(&e);
    eq_setup(&e, &p, 44100);
    sine(buf, N, 1000, 44100, 6000);
    eq16(&e, buf, N);
    double g = 20 * log10(rms(buf, N / 2, N, 0) / (6000 / sqrt(2)));
    check(fabs(g - 6) < 0.05, "peak +6 dB at its own frequency gives +6 dB");
    double gr = 20 * log10(rms(buf, N / 2, N, 1) / (6000 / sqrt(2)));
    check(fabs(gr - 6) < 0.05, "the right channel gets the same");
}

static void test_presets(void)
{
    int ok = 1;
    double peak = -99;
    for (int i = 0; i < EQ_N_PRESETS; i++) {
        eq_params_t p;
        eq_defaults(&p);
        p.on = 1;
        eq_apply_preset(&p, i);
        ok &= eq_preset_of(&p) == i;
        for (double f = 20; f <= 20000; f *= 1.02)
            for (unsigned r = 0; r < N_RATES; r++) {
                double d = response_db(&p, rates[r], f);
                peak = d > peak ? d : peak;
            }
    }
    check(ok, "every preset is recognised as itself");
    char what[96];
    snprintf(what, sizeof what, "no preset boosts above 0 dB overall (max %+.2f dB)", peak);
    check(peak < 0.01, what);
    eq_params_t p;
    eq_defaults(&p);
    eq_apply_preset(&p, 1);
    p.band[2].gain_hd = 1;
    check(eq_preset_of(&p) == -1, "a changed band is Custom");
    check(!strcmp(eq_presets[0].name, "Flat") && eq_presets[0].preamp_hd == 0, "preset 0 is Flat");
}

static void test_boost_warning(void)
{
    int ok = 1, warned = 0, n = 0;
    srand(5);
    for (int i = 0; i < 400; i++) {
        eq_params_t p;
        eq_defaults(&p);
        p.on = 1;
        p.preamp_hd = -(rand() % 25);
        for (int b = 0; b < EQ_BANDS; b++)
            p.band[b] = (eq_band_t){rand() % EQ_N_TYPES, eq_freqs[rand() % EQ_N_FREQS],
                                    rand() % 49 - 24, eq_qs[rand() % EQ_N_QS]};
        unsigned rate = rates[rand() % N_RATES];
        double peak = -99;
        for (double f = 10; f < rate / 2.0; f *= 1.005) {
            double d = response_db(&p, rate, f);
            peak = d > peak ? d : peak;
        }
        int w = eq_boosts(&p, rate);
        /* Clear cases must agree; within 0.03 dB of the limit either is fine. */
        if (peak > 0.08 || peak < 0.02)
            ok &= w == (peak > 0.05), n++;
        warned += w;
    }
    char what[96];
    snprintf(what, sizeof what, "boost warning agrees with |H| (%d settings, %d warned)", n, warned);
    check(ok && warned > 0 && warned < n, what);
    eq_params_t p;
    eq_defaults(&p);
    p.on = 1;
    int none = 1;
    for (int i = 0; i < EQ_N_PRESETS; i++) {
        eq_apply_preset(&p, i);
        for (unsigned r = 0; r < N_RATES; r++)
            none &= !eq_boosts(&p, rates[r]);
    }
    check(none, "no preset warns");
}

static void test_clip_and_state(void)
{
    enum { N = 9000 };
    static int16_t a[N * 2], b[N * 2];
    /* Full-scale square, +12 dB peak, no preamp: clips, never wraps. */
    for (int i = 0; i < N; i++)
        a[i * 2] = a[i * 2 + 1] = (i / 50) & 1 ? 32767 : -32768;
    eq_params_t p = one_band(EQ_PEAK, 500, 24, 71, 0);
    eq_t e;
    eq_init(&e);
    eq_setup(&e, &p, 44100);
    memcpy(b, a, sizeof a);
    eq16(&e, b, N);
    static double ref[N];
    ref_filter(&p, 44100, a, ref, N, 0);
    int ok = 1, clipped = 0;
    for (int i = 0; i < N; i++) {
        if (ref[i] > 32767.5)
            ok &= b[i * 2] == 32767, clipped++;
        else if (ref[i] < -32768.5)
            ok &= b[i * 2] == -32768, clipped++;
        else
            ok &= fabs(b[i * 2] - ref[i]) <= 1;
    }
    check(ok && clipped > 0, "overload clips to the rails, no wrap");

    /* Split calls, odd sizes, and a re-setup with the same values = one call. */
    p = one_band(EQ_LOW_SHELF, 63, 18, 71, -18);
    sine(a, N, 70, 48000, 9000);
    memcpy(b, a, sizeof a);
    eq_init(&e);
    eq_setup(&e, &p, 48000);
    eq16(&e, b, N);
    static int16_t c[N * 2];
    memcpy(c, a, sizeof a);
    eq_t f;
    eq_init(&f);
    eq_setup(&f, &p, 48000);
    eq16(&f, c, 1);
    eq16(&f, c + 2, 999);
    eq_setup(&f, &p, 48000);
    eq16(&f, c + 2000, 3001);
    eq16(&f, c + 8002, N - 4001);
    check(memcmp(b, c, sizeof b) == 0, "1 + 999 + re-setup + 3001 + rest = one call");

    /* Silence after a burst: back to exact zero, no limit cycle. */
    p = one_band(EQ_LOW_SHELF, 20, 24, 71, -24);
    eq_init(&e);
    eq_setup(&e, &p, 192000);
    static int16_t z[192000 * 2];
    sine(z, 4800, 25, 192000, 20000);
    memset(z + 4800 * 2, 0, sizeof z - 4800 * 2 * sizeof z[0]);
    for (int i = 0; i < 10; i++) {
        eq16(&e, z, 192000);
        memset(z, 0, sizeof z);
    }
    eq16(&e, z, 192000);
    int zero = 1;
    for (int i = 0; i < 192000 * 2; i++)
        zero &= z[i] == 0;
    check(zero, "low shelf 20 Hz at 192 kHz: silence stays silent after a burst");

    eq_setup(&e, &p, 44100);
    int cleared = 1;
    for (int k = 0; k < 6; k++)
        cleared &= e.s[0][0][k] == 0 && e.s[0][1][k] == 0;
    check(cleared, "a new rate clears the filter state");
}

static void test_text(void)
{
    eq_params_t p, q;
    eq_defaults(&p);
    p.on = 1;
    eq_apply_preset(&p, 4);
    p.band[3].q100 = 300;
    char t[256];
    check(eq_format(&p, t, sizeof t) == 0, "settings text fits");
    eq_defaults(&q);
    check(eq_parse(t, &q) == 0 && memcmp(&p, &q, sizeof p) == 0, "settings text round trip");
    eq_defaults(&q);
    check(eq_parse("1 -4\n0 100 3\n", &q) == -1 && q.on == 0, "a short file is refused, values kept");
    check(eq_parse("1 9\n7 5 99 9000\n0 100 0 71\n0 100 0 71\n0 100 0 71\n0 100 0 71\n", &q) == 0 &&
              q.preamp_hd == 0 && q.band[0].type == EQ_N_TYPES - 1 && q.band[0].freq == 20 &&
              q.band[0].gain_hd == EQ_GAIN_MAX_HD && q.band[0].q100 == 600,
          "out-of-range values are clamped");
}

static void bench(void)
{
    enum { N = 192000 };
    static int16_t buf[N * 2];
    eq_params_t p;
    eq_defaults(&p);
    p.on = 1;
    p.preamp_hd = -12;
    int gains[EQ_BANDS] = {8, -4, 4, -4, 8};
    for (int b = 0; b < EQ_BANDS; b++)
        p.band[b].gain_hd = gains[b];
    eq_t e;
    eq_init(&e);
    eq_setup(&e, &p, 192000);
    sine(buf, N, 1000, 192000, 8000);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int i = 0; i < 5; i++)
        eq16(&e, buf, N);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double s = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;
    printf("INFO host: 5 bands, stereo, %.1f ns/frame (%.2f%% of one core at 192 kHz)\n",
           s / (5.0 * N) * 1e9, s / 5 * 100);
}

static void test_curve(void)
{
    enum { N = 109 };
    int c[N];
    eq_params_t p;
    eq_defaults(&p);
    eq_curve(&p, 44100, c, N);
    int flat = 1;
    for (int i = 0; i < N; i++)
        flat = flat && c[i] == 0;
    check(flat, "curve: flat bands draw a flat line");
    check(eq_curve_at(20, N) == 0 && eq_curve_at(20000, N) == N - 1, "curve: 20 Hz and 20 kHz are the ends");
    int m = eq_curve_at(632, N);
    check(m >= N / 2 - 1 && m <= N / 2 + 1, "curve: 632 Hz is the middle");

    p.band[2].gain_hd = 12;                 /* +6 dB at 1 kHz */
    p.preamp_hd = -12;
    eq_curve(&p, 44100, c, N);
    int k = eq_curve_at(1000, N), best = 0;
    for (int i = 0; i < N; i++)
        if (c[i] > c[best])
            best = i;
    check(c[k] >= 58 && c[k] <= 60 && best >= k - 1 && best <= k + 1, "curve: a +6 dB peak tops out at its note, preamp left out");
    check(c[0] < 3 && c[N - 1] < 3, "curve: the peak leaves the ends alone");

    eq_apply_preset(&p, 1);                 /* Bass: +6 dB low shelf */
    eq_curve(&p, 44100, c, N);
    check(c[0] >= 55 && c[0] <= 62 && c[N - 1] == 0, "curve: Bass lifts the left and not the right");
}

int main(void)
{
    test_curve();
    test_math();
    test_design();
    test_bypass();
    test_precision();
    test_coef_rounding();
    test_response();
    test_presets();
    test_boost_warning();
    test_clip_and_state();
    test_text();
    bench();
    printf(fails ? "%d FAILED\n" : "eq: all checks OK\n", fails);
    return fails ? 1 : 0;
}
