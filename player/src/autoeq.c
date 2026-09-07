#include "autoeq.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define PI 3.14159265358979323846
#define LN2 0.69314718055994530942
#define LN10 2.30258509299404568402

/* ---- Parser ---- */

static int is_space(int c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

/* A whole token as a decimal number: [+-]digits[.|,digits]. No exponent,
 * no locale. 0 and *v, or -1. */
static int read_num(const char *t, double *v)
{
    int neg = 0, digits = 0;
    double x = 0, scale = 1;
    if (*t == '+' || *t == '-')
        neg = *t++ == '-';
    for (; *t >= '0' && *t <= '9'; t++, digits++)
        x = x * 10 + (*t - '0');
    if (*t == '.' || *t == ',') {
        for (t++; *t >= '0' && *t <= '9'; t++, digits++) {
            scale *= 0.1;
            x += (*t - '0') * scale;
        }
    }
    if (*t || !digits)
        return -1;
    *v = neg ? -x : x;
    return 0;
}

#define MAX_TOK 24

/* Splits `line` in place on spaces and ':' . Returns the token count. */
static int split(char *line, char *tok[], int max)
{
    int n = 0;
    char *s = line;
    while (*s) {
        while (*s && (is_space((unsigned char)*s) || *s == ':'))
            *s++ = '\0';
        if (!*s)
            break;
        if (n < max)
            tok[n++] = s;
        while (*s && !is_space((unsigned char)*s) && *s != ':')
            s++;
    }
    return n;
}

static int filter_type(const char *t)
{
    static const struct { const char *name; int type; } tab[] = {
        {"PK", EQ_PEAK}, {"PEQ", EQ_PEAK},
        {"LS", EQ_LOW_SHELF}, {"LSC", EQ_LOW_SHELF}, {"LSQ", EQ_LOW_SHELF},
        {"HS", EQ_HIGH_SHELF}, {"HSC", EQ_HIGH_SHELF}, {"HSQ", EQ_HIGH_SHELF},
    };
    for (unsigned i = 0; i < sizeof tab / sizeof tab[0]; i++)
        if (strcasecmp(t, tab[i].name) == 0)
            return tab[i].type;
    return -1;
}

/* Q of a peak "n octaves" wide: sqrt(2^n) / (2^n - 1). */
static double q_of_octaves(double n)
{
    double p = eq_exp(n * LN2);
    return eq_exp(0.5 * n * LN2) / (p - 1);
}

/* One "Filter ..." line, tokens after the word Filter. */
static void filter_line(char *tok[], int nt, aeq_profile_t *p)
{
    int i = 0;
    double num;
    if (i < nt && read_num(tok[i], &num) == 0)
        i++;                                   /* "Filter 3:" */
    if (i >= nt) {
        p->bad++;
        return;
    }
    if (strcasecmp(tok[i], "OFF") == 0) {
        p->off++;
        return;
    }
    if (strcasecmp(tok[i], "ON") != 0) {
        p->bad++;
        return;
    }
    if (++i >= nt) {
        p->bad++;
        return;
    }
    int type = filter_type(tok[i]);
    if (type < 0) {
        p->unsupported++;
        return;
    }
    double fc = -1, gain = 0, q = -1;
    int has_gain = 0;
    for (i++; i < nt; i++) {
        const char *k = tok[i];
        if (strcasecmp(k, "Fc") == 0 && i + 1 < nt && read_num(tok[i + 1], &num) == 0) {
            fc = num;
            i++;
        } else if (strcasecmp(k, "Gain") == 0 && i + 1 < nt && read_num(tok[i + 1], &num) == 0) {
            gain = num;
            has_gain = 1;
            i++;
        } else if (strcasecmp(k, "Q") == 0 && i + 1 < nt && read_num(tok[i + 1], &num) == 0) {
            q = num;
            i++;
        } else if (strcasecmp(k, "BW") == 0 && i + 2 < nt && strcasecmp(tok[i + 1], "Oct") == 0 &&
                   read_num(tok[i + 2], &num) == 0) {
            if (num > 0.01 && num < 10)
                q = q_of_octaves(num);
            i += 2;
        }
        /* "Hz", "dB", a shelf's slope: nothing to take. */
    }
    if (q < 0 && type != EQ_PEAK)
        q = 0.71;                              /* a shelf with no Q: RBJ's S = 1 */
    if (fc < 10 || fc > 40000 || !has_gain || gain < -40 || gain > 40 || q < 0.05 || q > 50) {
        p->bad++;
        return;
    }
    if (p->n >= AEQ_MAX) {
        p->dropped++;
        return;
    }
    aeq_filter_t *f = &p->f[p->n++];
    f->type = type;
    f->fc = fc;
    f->gain_db = gain;
    f->q = q;
}

int aeq_parse(const char *text, size_t len, aeq_profile_t *p)
{
    memset(p, 0, sizeof *p);
    size_t at = 0;
    if (len >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
        at = 3;
    while (at < len) {
        char line[256];
        size_t k = 0;
        while (at < len && text[at] != '\n' && text[at] != '\r' && text[at] != '\0') {
            if (k + 1 < sizeof line)
                line[k++] = text[at];
            at++;
        }
        while (at < len && (text[at] == '\n' || text[at] == '\r' || text[at] == '\0'))
            at++;
        line[k] = '\0';
        char *hash = strchr(line, '#');
        if (hash)
            *hash = '\0';
        char *tok[MAX_TOK];
        int nt = split(line, tok, MAX_TOK);
        if (!nt)
            continue;
        double v;
        if (strcasecmp(tok[0], "Preamp") == 0) {
            if (nt >= 2 && read_num(tok[1], &v) == 0 && v >= -40 && v <= 40) {
                p->has_preamp = 1;
                p->preamp_db = v;
            }
        } else if (strncasecmp(tok[0], "Filter", 6) == 0) {
            /* "Filter", "Filter1", "Filter 1" */
            if (tok[0][6] && read_num(tok[0] + 6, &v) != 0) {
                p->bad++;
                continue;
            }
            filter_line(tok + 1, nt - 1, p);
        }
        /* Anything else (Channel:, Device:, Include:...) is not ours. */
    }
    return p->n || p->has_preamp ? 0 : -1;
}

/* ---- Fit ---- */

typedef struct {
    double cs[AEQ_GRID], sn[AEQ_GRID], c2[AEQ_GRID], s2[AEQ_GRID];
} grid_t;

static void grid_init(grid_t *g)
{
    for (int k = 0; k < AEQ_GRID; k++) {
        /* 20 Hz x 1000^(k / (AEQ_GRID - 1)) */
        double f = 20 * eq_exp(k * 3 * LN10 / (AEQ_GRID - 1));
        double w = 2 * PI * f / AEQ_FIT_RATE;
        g->cs[k] = eq_cos(w);
        g->sn[k] = eq_sin(w);
        g->c2[k] = 2 * g->cs[k] * g->cs[k] - 1;
        g->s2[k] = 2 * g->sn[k] * g->cs[k];
    }
}

/* dB curve of one designed biquad on the grid (all 0 when flat). */
static void curve(const grid_t *g, int flat, const double c[5], double out[AEQ_GRID])
{
    for (int k = 0; k < AEQ_GRID; k++) {
        if (flat) {
            out[k] = 0;
            continue;
        }
        double nr = c[0] + c[1] * g->cs[k] + c[2] * g->c2[k], ni = c[1] * g->sn[k] + c[2] * g->s2[k];
        double dr = 1 + c[3] * g->cs[k] + c[4] * g->c2[k], di = c[3] * g->sn[k] + c[4] * g->s2[k];
        out[k] = 10 * eq_ln((nr * nr + ni * ni) / (dr * dr + di * di)) / LN10;
    }
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static int round_i(double v)
{
    return (int)(v < 0 ? v - 0.5 : v + 0.5);
}

/* The menu's nearest band to a file filter; *clamped set when out of range. */
static eq_band_t band_of(const aeq_filter_t *f, int *clamped)
{
    eq_band_t b;
    int fr = round_i(f->fc), g = round_i(f->gain_db * 2), q = round_i(f->q * 100);
    b.type = f->type;
    b.freq = clampi(fr, eq_freqs[0], eq_freqs[EQ_N_FREQS - 1]);
    b.gain_hd = clampi(g, -EQ_GAIN_MAX_HD, EQ_GAIN_MAX_HD);
    b.q100 = clampi(q, eq_qs[0], eq_qs[EQ_N_QS - 1]);
    if (b.type != EQ_PEAK && b.q100 > EQ_SHELF_Q_MAX)
        b.q100 = EQ_SHELF_Q_MAX;
    if (b.freq != fr || b.gain_hd != g || b.q100 != q)
        *clamped = 1;
    return b;
}

static void band_curve(const grid_t *g, const eq_band_t *b, double out[AEQ_GRID])
{
    double c[5];
    int flat = eq_design(b, AEQ_FIT_RATE, c);
    curve(g, flat, c, out);
}

static double sq_err(const double *t, const double *r, const double *add)
{
    double e = 0;
    for (int k = 0; k < AEQ_GRID; k++) {
        double d = t[k] - r[k] - (add ? add[k] : 0);
        e += d * d;
    }
    return e;
}

static double sqrt_pos(double x)
{
    return x > 0 ? eq_exp(0.5 * eq_ln(x)) : 0;
}

static int by_freq(const void *a, const void *b)
{
    const eq_band_t *x = a, *y = b;
    return (x->freq > y->freq) - (x->freq < y->freq);
}

/* Every way to choose EQ_BANDS of n, while there are at most this many. */
#define AEQ_COMBOS_MAX 2002   /* C(14, 5) */

static double combos(int n, int k)
{
    double c = 1;
    for (int i = 0; i < k; i++)
        c = c * (n - i) / (i + 1);
    return c;
}

/* Best subset by squared error, over all subsets of size EQ_BANDS. */
static void best_subset(int n, const double *target, double cand[][AEQ_GRID], int *pick)
{
    int idx[EQ_BANDS];
    double best = -1;
    for (int i = 0; i < EQ_BANDS; i++)
        idx[i] = i;
    for (;;) {
        double e = 0;
        for (int k = 0; k < AEQ_GRID; k++) {
            double d = target[k];
            for (int i = 0; i < EQ_BANDS; i++)
                d -= cand[idx[i]][k];
            e += d * d;
        }
        if (best < 0 || e < best) {
            best = e;
            memcpy(pick, idx, sizeof idx);
        }
        int i = EQ_BANDS - 1;
        while (i >= 0 && idx[i] == n - EQ_BANDS + i)
            i--;
        if (i < 0)
            break;
        idx[i]++;
        for (int j = i + 1; j < EQ_BANDS; j++)
            idx[j] = idx[j - 1] + 1;
    }
}

/* Chooses EQ_BANDS of the n filters and fits their gains. band[] holds the
 * menu's version of each filter and gets the new gains; pick[] the choice;
 * sum[] the chosen curve. Small files: every subset is tried; larger ones
 * start from a greedy choice. Then, until nothing helps: gains move in 0.5 dB
 * steps, and a chosen filter is swapped for one left out. */
static void fold(const grid_t *g, int n, const double *target, eq_band_t *band, int *pick,
                 double *sum)
{
    static double orig[AEQ_MAX][AEQ_GRID], cur[EQ_BANDS][AEQ_GRID];
    eq_band_t first[AEQ_MAX];
    int used[AEQ_MAX] = {0};

    for (int i = 0; i < n; i++) {
        band_curve(g, &band[i], orig[i]);
        first[i] = band[i];
    }
    if (combos(n, EQ_BANDS) <= AEQ_COMBOS_MAX) {
        best_subset(n, target, orig, pick);
    } else {
        double acc[AEQ_GRID] = {0};
        for (int j = 0; j < EQ_BANDS; j++) {
            int best = -1;
            double best_e = 0;
            for (int i = 0; i < n; i++) {
                if (used[i])
                    continue;
                double e = sq_err(target, acc, orig[i]);
                if (best < 0 || e < best_e) {
                    best = i;
                    best_e = e;
                }
            }
            used[best] = 1;
            pick[j] = best;
            for (int k = 0; k < AEQ_GRID; k++)
                acc[k] += orig[best][k];
        }
    }
    memset(used, 0, sizeof used);
    memset(sum, 0, AEQ_GRID * sizeof *sum);
    for (int j = 0; j < EQ_BANDS; j++) {
        used[pick[j]] = 1;
        memcpy(cur[j], orig[pick[j]], sizeof cur[j]);
        for (int k = 0; k < AEQ_GRID; k++)
            sum[k] += cur[j][k];
    }

    double err = sq_err(target, sum, NULL);
    for (int round = 0; round < 32; round++) {
        int changed = 0;
        /* Gains, half-dB at a time. */
        for (int pass = 0; pass < 64; pass++) {
            int moved = 0;
            for (int j = 0; j < EQ_BANDS; j++) {
                eq_band_t *b = &band[pick[j]];
                for (int d = -1; d <= 1; d += 2) {
                    int gh = b->gain_hd + d;
                    if (gh < -EQ_GAIN_MAX_HD || gh > EQ_GAIN_MAX_HD)
                        continue;
                    eq_band_t t = *b;
                    double cv[AEQ_GRID], rest[AEQ_GRID];
                    t.gain_hd = gh;
                    band_curve(g, &t, cv);
                    for (int k = 0; k < AEQ_GRID; k++)
                        rest[k] = sum[k] - cur[j][k];
                    double e = sq_err(target, rest, cv);
                    if (e < err - 1e-9) {
                        err = e;
                        *b = t;
                        memcpy(cur[j], cv, sizeof cv);
                        for (int k = 0; k < AEQ_GRID; k++)
                            sum[k] = rest[k] + cv[k];
                        moved = changed = 1;
                    }
                }
            }
            if (!moved)
                break;
        }
        /* Swaps: a filter left out, as written, for a chosen one. */
        int swapped = 0;
        for (int j = 0; j < EQ_BANDS && !swapped; j++) {
            for (int i = 0; i < n && !swapped; i++) {
                if (used[i])
                    continue;
                double rest[AEQ_GRID];
                for (int k = 0; k < AEQ_GRID; k++)
                    rest[k] = sum[k] - cur[j][k];
                double e = sq_err(target, rest, orig[i]);
                if (e < err - 1e-9) {
                    err = e;
                    band[pick[j]] = first[pick[j]];
                    used[pick[j]] = 0;
                    used[i] = 1;
                    pick[j] = i;
                    memcpy(cur[j], orig[i], sizeof cur[j]);
                    for (int k = 0; k < AEQ_GRID; k++)
                        sum[k] = rest[k] + orig[i][k];
                    swapped = changed = 1;
                }
            }
        }
        if (!changed)
            break;
    }
}

int aeq_fit(const aeq_profile_t *p, eq_params_t *out, aeq_report_t *r)
{
    static grid_t g;                 /* 3 KB: off the stack */
    static double cand[AEQ_MAX][AEQ_GRID];
    static int grid_ready;
    double target[AEQ_GRID], sum[AEQ_GRID];
    eq_band_t band[AEQ_MAX];
    int pick[EQ_BANDS];
    int npick = 0;

    memset(r, 0, sizeof *r);
    if (p->n == 0 && !p->has_preamp)
        return -1;
    if (!grid_ready) {
        grid_init(&g);
        grid_ready = 1;
    }

    /* The file's own curve, exact values. */
    memset(target, 0, sizeof target);
    for (int i = 0; i < p->n; i++) {
        double c[5], cv[AEQ_GRID];
        const aeq_filter_t *f = &p->f[i];
        int flat = eq_design_exact(f->type, f->fc, f->gain_db, f->q, AEQ_FIT_RATE, c);
        curve(&g, flat, c, cv);
        for (int k = 0; k < AEQ_GRID; k++)
            target[k] += cv[k];
        band[i] = band_of(f, &r->clamped);
        band_curve(&g, &band[i], cand[i]);
    }

    memset(sum, 0, sizeof sum);
    if (p->n <= EQ_BANDS) {
        for (int i = 0; i < p->n; i++) {
            pick[npick++] = i;
            for (int k = 0; k < AEQ_GRID; k++)
                sum[k] += cand[i][k];
        }
    } else {
        r->folded = 1;
        fold(&g, p->n, target, band, pick, sum);
        npick = EQ_BANDS;
    }

    double se = 0, mx = 0;
    for (int k = 0; k < AEQ_GRID; k++) {
        double d = target[k] - sum[k];
        se += d * d;
        if (d > mx)
            mx = d;
        if (-d > mx)
            mx = -d;
    }
    r->rms_db = sqrt_pos(se / AEQ_GRID);
    r->max_db = mx;
    r->used = npick;

    eq_params_t e;
    eq_defaults(&e);
    e.on = 1;
    for (int j = 0; j < npick; j++)
        e.band[j] = band[pick[j]];
    qsort(e.band, (size_t)npick, sizeof e.band[0], by_freq);
    for (int j = npick; j < EQ_BANDS; j++) {
        e.band[j] = eq_presets[0].band[j];
        e.band[j].gain_hd = 0;
    }

    /* Preamp: the file's, or lower when the bands lift more than it allows. */
    double lift = eq_max_db(&e, 44100);
    double lift96 = eq_max_db(&e, 96000);
    if (lift96 > lift)
        lift = lift96;
    /* -ceil(2 (lift - 0.05)): the menu warns above +0.05 dB (eq_boosts). */
    double over = (lift - 0.05) * 2;
    int need = 0;
    if (over > 0) {
        need = -(int)over;
        if (need > -over)
            need--;
    }
    int file = 0;
    if (p->has_preamp) {
        file = (int)(p->preamp_db * 2);
        if (file > p->preamp_db * 2)
            file--;                            /* floor */
    }
    int pre = need < file ? need : file;
    if (pre > 0)
        pre = 0;
    if (pre < EQ_PRE_MIN_HD) {
        pre = EQ_PRE_MIN_HD;
        r->clamped = 1;
    }
    e.preamp_hd = pre;
    r->preamp_hd = pre;
    *out = e;
    return 0;
}

/* ---- Files ---- */

void aeq_name(const char *path, char *out, unsigned size)
{
    if (!size)
        return;
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    size_t n = strlen(base);   /* tails come off the whole name, then it is cut to fit */
    if (n > 4 && strcasecmp(base + n - 4, ".txt") == 0)
        n -= 4;
    static const char *const tails[] = {"ParametricEQ", "Parametric EQ", "PEQ"};
    for (unsigned t = 0; t < sizeof tails / sizeof tails[0]; t++) {
        size_t l = strlen(tails[t]);
        if (n > l && strncasecmp(base + n - l, tails[t], l) == 0) {
            n -= l;
            while (n > 0 && (base[n - 1] == ' ' || base[n - 1] == '_' || base[n - 1] == '-'))
                n--;
            break;
        }
    }
    if (n >= size) {
        n = size - 1;
        while (n > 0 && ((unsigned char)base[n] & 0xC0) == 0x80)   /* no split UTF-8 */
            n--;
    }
    memcpy(out, base, n);
    out[n] = '\0';
}

static int has_txt(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && strcasecmp(name + n - 4, ".txt") == 0 && name[0] != '.';
}

static void walk(const char *dir, int depth, char out[][LIB_PATH], int max, int *n)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d)) && *n < max) {
        if (e->d_name[0] == '.')
            continue;
        char p[LIB_PATH];
        if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p)
            continue;
        struct stat st;
        if (stat(p, &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth < 2)
                walk(p, depth + 1, out, max, n);
        } else if (S_ISREG(st.st_mode) && has_txt(e->d_name)) {
            memcpy(out[(*n)++], p, sizeof p);
        }
    }
    closedir(d);
}

static int cmp_name(const void *a, const void *b)
{
    char x[LIB_NAME], y[LIB_NAME];
    aeq_name(a, x, sizeof x);
    aeq_name(b, y, sizeof y);
    int c = strcasecmp(x, y);
    return c ? c : strcmp(a, b);
}

int aeq_find(const char *root, char out[][LIB_PATH], int max, char *folder, unsigned fsize)
{
    int n = 0;
    if (fsize)
        folder[0] = '\0';
    DIR *d = opendir(root);
    if (!d)
        return 0;
    struct dirent *e;
    char found[LIB_PATH] = "";
    while ((e = readdir(d))) {
        if (strcasecmp(e->d_name, "EQ") != 0 && strcasecmp(e->d_name, "AutoEQ") != 0)
            continue;
        char p[LIB_PATH];
        struct stat st;
        if (snprintf(p, sizeof p, "%s/%s", root, e->d_name) >= (int)sizeof p)
            continue;
        if (stat(p, &st) != 0 || !S_ISDIR(st.st_mode))
            continue;
        /* Both there: EQ first, for a stable answer. */
        if (!found[0] || strcasecmp(e->d_name, "EQ") == 0)
            memcpy(found, p, sizeof p);
    }
    closedir(d);
    if (!found[0])
        return 0;
    snprintf(folder, fsize, "%s", found);
    walk(found, 0, out, max, &n);
    qsort(out, (size_t)n, LIB_PATH, cmp_name);
    return n;
}

int aeq_load(const char *path, aeq_profile_t *p)
{
    static char buf[AEQ_FILE_MAX + 1];
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    if (n > AEQ_FILE_MAX)
        return -2;
    return aeq_parse(buf, n, p);
}
