/* AutoEQ import: a "ParametricEQ.txt" profile (the text Equalizer APO reads)
 * from the card, mapped onto the player's EQ_BANDS bands.
 *
 *   Preamp: -6.4 dB
 *   Filter 1: ON LSC Fc 105 Hz Gain 6.2 dB Q 0.70
 *   Filter 2: ON PK Fc 2512 Hz Gain -3.5 dB Q 1.41
 *
 * Peaks (PK, PEQ), low shelves (LS, LSC, LSQ) and high shelves (HS, HSC, HSQ)
 * are read; OFF filters and other types (LP, HP, BP, NO, AP...) are skipped
 * and counted. "BW Oct n" is taken in place of Q. Decimal comma or point.
 *
 * A profile with more filters than bands (AutoEQ writes 10) is folded: the
 * EQ_BANDS filters whose curves together come closest to the whole file's
 * curve are kept (least squares in dB over 96 log-spaced points, 20 Hz to
 * 20 kHz, designed at 48 kHz, chosen one at a time), then their gains are
 * moved in the menu's 0.5 dB steps while that brings the curve closer. The
 * fit error is reported. The preamp is the more negative of the file's and
 * the one that keeps the bands' curve at or under 0 dB (at 44.1 and 96 kHz).
 *
 * Parse and fit are pure (no file, no allocation); aeq_find reads folders. */
#ifndef PLAYER_AUTOEQ_H
#define PLAYER_AUTOEQ_H

#include <stddef.h>

#include "eq.h"
#include "library.h"

#define AEQ_MAX 32            /* filters kept from one file; more are counted */
#define AEQ_FILE_MAX 16384    /* bytes read from a profile */
#define AEQ_FILES 128         /* profiles listed */
#define AEQ_GRID 96           /* fit points, 20 Hz..20 kHz */
#define AEQ_FIT_RATE 48000

typedef struct {
    int type;                 /* EQ_PEAK, EQ_LOW_SHELF, EQ_HIGH_SHELF */
    double fc, gain_db, q;
} aeq_filter_t;

typedef struct {
    int has_preamp;
    double preamp_db;
    int n;
    aeq_filter_t f[AEQ_MAX];
    int off;                  /* OFF filters skipped */
    int unsupported;          /* types the EQ cannot do, skipped */
    int dropped;              /* filters past AEQ_MAX */
    int bad;                  /* Filter lines that could not be read */
} aeq_profile_t;

typedef struct {
    int used;                 /* filters of the file in the bands */
    int folded;               /* 1: more filters than bands */
    int clamped;              /* a value was outside the menu's range */
    int preamp_hd;            /* preamp set, half-dB */
    double rms_db, max_db;    /* bands vs the file's curve on the fit grid */
} aeq_report_t;

/* `len` bytes of `text` (need not end in NUL). 0 with *p filled, or -1 when
 * the text has no usable filter and no preamp. */
int aeq_parse(const char *text, size_t len, aeq_profile_t *p);

/* The profile onto the bands of *out (on, preamp, bands; sorted by
 * frequency, unused bands flat). Returns 0, or -1 when p is empty. */
int aeq_fit(const aeq_profile_t *p, eq_params_t *out, aeq_report_t *r);

/* "Sennheiser HD 650 ParametricEQ.txt" -> "Sennheiser HD 650". */
void aeq_name(const char *path, char *out, unsigned size);

/* Profiles: .txt files in a folder named EQ or AutoEQ (any case) at the top
 * of `root`, and two folder levels under it, sorted by name. Returns the
 * count; *folder gets the folder found ("" when none). */
int aeq_find(const char *root, char out[][LIB_PATH], int max, char *folder, unsigned fsize);

/* Reads the file and parses it: 0, -1 (unreadable or no filter), -2 (bigger
 * than AEQ_FILE_MAX). */
int aeq_load(const char *path, aeq_profile_t *p);

#endif
