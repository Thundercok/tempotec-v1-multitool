/* Parametric EQ: up to EQ_BANDS biquads (peak, low shelf, high shelf) and a
 * preamp, on interleaved stereo 32-bit samples (pcm.h) at the track's own rate.
 *
 * Fixed point, so the cost does not depend on an FPU. Samples are carried
 * at 24 bits (8 bits of headroom) between the bands. Each band scales its input by b0
 * (Q28), then runs Direct Form I with the numerator divided by b0, so all
 * four other coefficients are under 2 and kept Q30. The rounding error of
 * each output is fed back, shaped by (1 - z^-1)^2 (second-order error
 * feedback): low bands with poles near z = 1 at 192 kHz otherwise lift
 * their own rounding by about 1/w, 2 to 3 LSB in the tests.
 * Q30 rather than Q28 matters for low bands at high rates: |H| stays within
 * 0.1 dB of the exact design for every table band at 192 kHz (0.005 dB at
 * 44.1/48 kHz), where plain Q28 b0..a2 was off by up to 0.37 dB. Only the coefficient design uses double,
 * once per change, through the series below instead of libm (the V1's glibc
 * is 2.22; newer toolchains bind pow/exp to later symbol versions).
 *
 * Bypass is exact: off, or on with every band at 0 dB and the preamp at
 * 0 dB, leaves the buffer untouched. A band at 0 dB costs nothing. */
#ifndef PLAYER_EQ_H
#define PLAYER_EQ_H

#include <stdint.h>

#define EQ_BANDS 5
#define EQ_GAIN_MAX_HD 24        /* a band: -12..+12 dB, in half-dB steps */
#define EQ_PRE_MIN_HD (-24)      /* preamp: -12..0 dB, in half-dB steps */

enum { EQ_PEAK, EQ_LOW_SHELF, EQ_HIGH_SHELF, EQ_N_TYPES };

typedef struct {
    int type;      /* EQ_PEAK, EQ_LOW_SHELF, EQ_HIGH_SHELF */
    int freq;      /* Hz: centre (peak) or corner (shelf) */
    int gain_hd;   /* half-dB, -EQ_GAIN_MAX_HD..EQ_GAIN_MAX_HD */
    int q100;      /* Q x 100 */
} eq_band_t;

typedef struct {
    int on;
    int preamp_hd;                /* EQ_PRE_MIN_HD..0 */
    eq_band_t band[EQ_BANDS];
} eq_params_t;

/* The values the menu steps through: ISO 1/3-octave frequencies, and Qs. */
#define EQ_N_FREQS 31
extern const int eq_freqs[EQ_N_FREQS];
#define EQ_N_QS 9
extern const int eq_qs[EQ_N_QS];          /* x 100 */
#define EQ_SHELF_Q_MAX 200                /* shelves above Q 2 ring; clamped */

typedef struct {
    const char *name;
    int preamp_hd;
    eq_band_t band[EQ_BANDS];
} eq_preset_t;
#define EQ_N_PRESETS 6
extern const eq_preset_t eq_presets[EQ_N_PRESETS];   /* [0] is Flat */

/* Flat, off. */
void eq_defaults(eq_params_t *p);
/* Copies preset i (bands and preamp) into p; `on` is left as it is. */
void eq_apply_preset(eq_params_t *p, int i);
/* The preset p matches (bands and preamp), or -1: Custom. */
int eq_preset_of(const eq_params_t *p);
/* Puts every field back in range. */
void eq_clamp(eq_params_t *p);
/* Settings file text: "on preamp" then "type freq gain q" per band. */
int eq_format(const eq_params_t *p, char *out, unsigned size);
/* Parses eq_format's text. 0 and *p set, or -1 and *p left as it was. */
int eq_parse(const char *text, eq_params_t *p);

/* Normalised RBJ cookbook coefficients b0 b1 b2 a1 a2 (a0 = 1) for `b` at
 * `rate`. The frequency is held under 0.45 x rate. Returns 1 when the band
 * is exactly flat (0 dB), else 0. */
int eq_design(const eq_band_t *b, unsigned rate, double c[5]);

/* The same cookbook design from exact values (an AutoEQ filter before it is
 * rounded to the menu's steps): type EQ_*, Hz, dB, Q. Returns 1 when flat. */
int eq_design_exact(int type, double freq, double gain_db, double q, unsigned rate, double c[5]);
/* |H(e^jw)|^2 of one designed band, w in 0..pi. */
double eq_mag2(const double c[5], double w);

/* 1 when the whole EQ (preamp included) lifts some frequency more than
 * 0.05 dB above 0 dB at `rate`: a full-scale track may clip. The menu warns. */
int eq_boosts(const eq_params_t *p, unsigned rate);

/* The bands' largest lift in dB at `rate` (0 when nothing lifts), on the
 * same frequencies eq_boosts looks at; the preamp and `on` are left out. */
double eq_max_db(const eq_params_t *p, unsigned rate);

/* What the bands do to each note: n points in tenths of a dB, evenly spread
 * by octave from 20 Hz to 20 kHz (0 everywhere without a band in use). The
 * preamp and `on` are left out. For the picture on the equaliser's page. */
void eq_curve(const eq_params_t *p, unsigned rate, int *tenth_db, int n);
/* Where a frequency falls on eq_curve's points, 0..n-1. */
int eq_curve_at(int freq, int n);

/* Filter state for one stream. Plain data: a static or a member, nothing to
 * free, no allocation. */
typedef struct {
    unsigned rate;
    int nact;                      /* bands in use */
    int pre_q16;                   /* preamp, Q16; 65536 = 0 dB */
    int active;                    /* 0: bypass */
    int32_t c[EQ_BANDS][5];        /* b0 (Q28), b1/b0 b2/b0 -a1 -a2 (Q30) */
    int32_t s[EQ_BANDS][2][6];     /* per channel: x1 x2 y1 y2, two errors */
    int key[EQ_BANDS];             /* which band each slot holds (state kept) */
} eq_t;

#define EQ_GQ 28                 /* b0 */
#define EQ_Q 30                  /* the other four */
/* Stages are held under 16x full scale (Q8 samples), b0 under 8 and the
 * others under 2, so the 64-bit sum stays under 2^62.2. */
#define EQ_STAGE_MAX (1 << 27)

void eq_init(eq_t *e);
/* (Re)computes for p at rate. Keeps the filter state of bands that stay in
 * use at the same rate, so a change while playing does not click from a
 * reset; clears it when the rate changes. */
void eq_setup(eq_t *e, const eq_params_t *p, unsigned rate);
/* Clears the filter state (a new track, a seek). */
void eq_reset(eq_t *e);
int eq_active(const eq_t *e);
/* In place, interleaved stereo. Does nothing when bypassed. */
void eq_process(eq_t *e, int32_t *buf, unsigned frames);
/* Same filter state and coefficients, with headroom preserved at the output.
 * `out` holds interleaved floats, where 1.0 is full scale. */
void eq_process_wide(eq_t *e, const int32_t *buf, float *out, unsigned frames);

/* The series eq_design uses, exposed for the tests. */
double eq_exp(double x);
double eq_sin(double x);   /* 0 <= x <= pi */
double eq_cos(double x);   /* 0 <= x <= pi */
double eq_ln(double x);    /* x > 0 */

#endif
