/* AutoEQ import: parser, fold onto the bands, preamp, names, folder search.
 * Sample profiles in tests/autoeq are written by hand in AutoEQ's format
 * (not measurements of real headphones). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "autoeq.h"
#include "eq.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

static int parse_str(const char *s, aeq_profile_t *p)
{
    return aeq_parse(s, strlen(s), p);
}

static int same_band(const eq_band_t *b, int type, int freq, int hd, int q)
{
    return b->type == type && b->freq == freq && b->gain_hd == hd && b->q100 == q;
}

static void write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "tests/autoeq";
    char path[1024], what[512];
    aeq_profile_t p;
    aeq_report_t r;
    eq_params_t e;

    /* ---- The math the fit stands on ---- */
    double worst = 0;
    for (double x = 1e-6; x < 1e6; x *= 1.37) {
        double d = fabs(eq_ln(x) - log(x));
        if (d > worst)
            worst = d;
    }
    snprintf(what, sizeof what, "eq_ln within 1e-12 of log (worst %.2g)", worst);
    check(worst < 1e-12, what);
    {
        eq_band_t b = {EQ_PEAK, 2500, 7, 141};
        double c1[5], c2[5];
        eq_design(&b, 48000, c1);
        eq_design_exact(EQ_PEAK, 2500, 3.5, 1.41, 48000, c2);
        double d = 0;
        for (int i = 0; i < 5; i++)
            d = fmax(d, fabs(c1[i] - c2[i]));
        check(d < 1e-12, "eq_design_exact matches eq_design on the menu's values");
    }

    /* ---- 10 filters: folded onto 5 bands ---- */
    snprintf(path, sizeof path, "%s/Synthetic Over-Ear ParametricEQ.txt", dir);
    check(aeq_load(path, &p) == 0 && p.n == 10 && p.has_preamp && fabs(p.preamp_db + 6.4) < 1e-9,
          "10-filter profile: 10 filters, preamp -6.4 dB");
    check(p.f[0].type == EQ_LOW_SHELF && fabs(p.f[0].fc - 105) < 1e-9 && fabs(p.f[0].gain_db - 6.2) < 1e-9 &&
          fabs(p.f[0].q - 0.70) < 1e-9 && p.f[9].type == EQ_HIGH_SHELF,
          "filter 1 LSC 105 Hz +6.2 dB Q 0.70, filter 10 HSC");
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int rc = aeq_fit(&p, &e, &r);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    check(rc == 0 && r.folded && r.used == EQ_BANDS && e.on, "folded: 5 of 10 used, EQ on");
    int sorted = 1, has_ls = 0;
    for (int b = 0; b < EQ_BANDS; b++) {
        if (b && e.band[b].freq < e.band[b - 1].freq)
            sorted = 0;
        has_ls |= e.band[b].type == EQ_LOW_SHELF && e.band[b].freq == 105;
    }
    check(sorted, "bands sorted by frequency");
    check(has_ls, "the +6.2 dB low shelf is kept");
    snprintf(what, sizeof what, "fold error rms %.2f dB, max %.2f dB (limits 1.5 / 4.5)", r.rms_db, r.max_db);
    check(r.rms_db < 1.5 && r.max_db < 4.5, what);
    check(e.preamp_hd <= -13, "preamp at or under the file's -6.4 dB (as -6.5)");
    check(!eq_boosts(&e, 44100) && !eq_boosts(&e, 96000), "no lift above 0 dB: the menu does not warn");
    printf("INFO host fit time %.2f ms; bands:", ms);
    for (int b = 0; b < EQ_BANDS; b++)
        printf(" [%d %d %+.1f %.2f]", e.band[b].type, e.band[b].freq, e.band[b].gain_hd / 2.0,
               e.band[b].q100 / 100.0);
    printf(" preamp %.1f\n", e.preamp_hd / 2.0);

    /* The fold beats keeping the first five as written. */
    {
        aeq_profile_t first = p;
        first.n = EQ_BANDS;
        eq_params_t e5;
        aeq_report_t r5;
        aeq_fit(&first, &e5, &r5);
        /* r5 measures first five vs themselves; measure them vs the whole file */
        aeq_profile_t all = p;
        double c[5];
        double se_fold = 0, se_first = 0;
        for (int k = 0; k < 200; k++) {
            double f = 20 * pow(1000, k / 199.0), w = 2 * M_PI * f / 48000;
            double t = 0, a = 0, b5 = 0;
            for (int i = 0; i < all.n; i++)
                if (!eq_design_exact(all.f[i].type, all.f[i].fc, all.f[i].gain_db, all.f[i].q, 48000, c))
                    t += 10 * log10(eq_mag2(c, w));
            for (int i = 0; i < EQ_BANDS; i++) {
                if (!eq_design(&e.band[i], 48000, c))
                    a += 10 * log10(eq_mag2(c, w));
                if (!eq_design(&e5.band[i], 48000, c))
                    b5 += 10 * log10(eq_mag2(c, w));
            }
            se_fold += (t - a) * (t - a);
            se_first += (t - b5) * (t - b5);
        }
        snprintf(what, sizeof what, "fold rms %.2f dB vs first-five rms %.2f dB (200 points)",
                 sqrt(se_fold / 200), sqrt(se_first / 200));
        check(se_fold < se_first, what);
    }

    /* Five strong filters and five of 0.3 dB: the strong ones are picked. */
    {
        const char *t =
            "Preamp: -7 dB\n"
            "Filter 1: ON PK Fc 300 Hz Gain 0.3 dB Q 1\n"
            "Filter 2: ON LSC Fc 80 Hz Gain 7 dB Q 0.7\n"
            "Filter 3: ON PK Fc 600 Hz Gain -0.3 dB Q 1\n"
            "Filter 4: ON PK Fc 1000 Hz Gain -5 dB Q 1\n"
            "Filter 5: ON PK Fc 2000 Hz Gain 0.3 dB Q 2\n"
            "Filter 6: ON PK Fc 3000 Hz Gain 6 dB Q 2\n"
            "Filter 7: ON PK Fc 5000 Hz Gain -0.3 dB Q 2\n"
            "Filter 8: ON PK Fc 6000 Hz Gain -6 dB Q 4\n"
            "Filter 9: ON PK Fc 14000 Hz Gain 0.3 dB Q 1\n"
            "Filter 10: ON HSC Fc 9000 Hz Gain 4 dB Q 0.7\n";
        check(parse_str(t, &p) == 0 && p.n == 10, "strong/weak: 10 filters");
        aeq_fit(&p, &e, &r);
        static const int want[EQ_BANDS] = {80, 1000, 3000, 6000, 9000};
        int ok = 1;
        for (int b = 0; b < EQ_BANDS; b++)
            ok &= e.band[b].freq == want[b];
        snprintf(what, sizeof what, "the five strong filters are kept (rms %.2f dB)", r.rms_db);
        check(ok, what);
    }

    /* ---- 3 filters: one to one, decimal commas, CRLF ---- */
    snprintf(path, sizeof path, "%s/Comma Decimal ParametricEQ.txt", dir);
    check(aeq_load(path, &p) == 0 && p.n == 3 && fabs(p.preamp_db + 4.5) < 1e-9,
          "comma decimals and CRLF: 3 filters, preamp -4.5");
    aeq_fit(&p, &e, &r);
    check(!r.folded && !r.clamped && r.used == 3, "3 filters: no fold, nothing clamped");
    check(same_band(&e.band[0], EQ_LOW_SHELF, 105, 9, 70) && same_band(&e.band[1], EQ_PEAK, 3000, -6, 200) &&
          same_band(&e.band[2], EQ_HIGH_SHELF, 10000, 4, 70),
          "bands 1-3 are the file's filters as written");
    check(e.band[3].gain_hd == 0 && e.band[4].gain_hd == 0, "bands 4-5 flat");
    snprintf(what, sizeof what, "one-to-one error %.4f dB rms", r.rms_db);
    check(r.rms_db < 0.01, what);
    check(e.preamp_hd == -9, "preamp -4.5 dB");

    snprintf(path, sizeof path, "%s/Bom Single.txt", dir);
    check(aeq_load(path, &p) == 0 && p.n == 1, "UTF-8 BOM, no ParametricEQ in the name: read");
    aeq_fit(&p, &e, &r);
    check(same_band(&e.band[0], EQ_PEAK, 1000, 6, 100) && e.preamp_hd == -6, "PK 1 kHz +3 dB, preamp -3 dB");

    /* ---- What is skipped ---- */
    snprintf(path, sizeof path, "%s/Mixed APO.txt", dir);
    check(aeq_load(path, &p) == 0, "APO file with other lines: read");
    snprintf(what, sizeof what, "n=%d off=%d unsupported=%d bad=%d (2 1 2 2)", p.n, p.off, p.unsupported, p.bad);
    check(p.n == 2 && p.off == 1 && p.unsupported == 2 && p.bad == 2, what);
    check(p.f[0].type == EQ_PEAK && fabs(p.f[0].q - sqrt(2)) < 1e-9, "BW Oct 1.0 is Q 1.414");
    check(p.f[1].type == EQ_HIGH_SHELF && fabs(p.f[1].q - 0.71) < 1e-9, "\"Filter:\" with no number, shelf with no Q: 0.71");
    aeq_fit(&p, &e, &r);
    check(e.band[0].q100 == 141 && e.band[0].freq == 250, "BW Oct band: 250 Hz Q 1.41");

    snprintf(path, sizeof path, "%s/Notes.txt", dir);
    check(aeq_load(path, &p) == -1, "a .txt that is not a profile is refused");
    check(aeq_load("/nonexistent/x.txt", &p) == -1, "a missing file is refused");
    check(parse_str("", &p) == -1, "empty text refused");

    check(parse_str("Preamp: -3 dB\n", &p) == 0 && p.n == 0 && aeq_fit(&p, &e, &r) == 0 &&
          e.preamp_hd == -6 && e.band[0].gain_hd == 0,
          "preamp alone: flat bands, preamp kept");

    check(parse_str("Filter 1: ON PK Fc 1000 Hz Gain 50 dB Q 1\n", &p) == -1 && p.bad == 1,
          "a 50 dB filter is refused");
    check(parse_str("Filter 1: ON PK Fc 1000 Hz Gain 15 dB Q 9\n", &p) == 0 && aeq_fit(&p, &e, &r) == 0 &&
          r.clamped && e.band[0].gain_hd == EQ_GAIN_MAX_HD && e.band[0].q100 == 600 &&
          e.preamp_hd == EQ_PRE_MIN_HD,
          "+15 dB Q 9: clamped to +12 dB, Q 6, preamp -12 dB, reported");
    check(parse_str("Filter 1: ON PK Fc 1e3 Hz Gain 1 dB Q 1\nFilter 2: ON PK Fc 1000 Hz Gain .5 dB Q 1\n"
                    "Filter 3: ON PK Fc 1000 Hz Gain -.5 dB Q 1\n", &p) == 0 &&
          p.n == 2 && p.bad == 1 && fabs(p.f[1].gain_db + 0.5) < 1e-9,
          "exponents refused, \".5\" and \"-.5\" read");
    check(parse_str("filter 2: on pk fc 500 hz gain -2 db q 1\n", &p) == 0 && p.n == 1, "any case");
    check(parse_str("Filter 1: ON PK Fc 1000 Hz Gain 1 dB Q 1 # comment\nFilter12: ON PK Fc 2000 Hz Gain 1 dB Q 1\n",
                    &p) == 0 && p.n == 2, "comments, \"Filter12:\"");
    {
        static char big[8192];
        size_t n = 0;
        for (int i = 0; i < 40; i++)
            n += (size_t)snprintf(big + n, sizeof big - n, "Filter %d: ON PK Fc %d Hz Gain 1 dB Q 1\n", i + 1,
                                  100 + i * 100);
        check(aeq_parse(big, n, &p) == 0 && p.n == AEQ_MAX && p.dropped == 40 - AEQ_MAX,
              "40 filters: 32 kept, 8 counted as dropped");
        check(aeq_fit(&p, &e, &r) == 0 && r.used == EQ_BANDS, "32 filters fold to 5");
        memset(big, 'x', sizeof big);
        memcpy(big + 7000, "\nPreamp: -1 dB\n", 15);
        check(aeq_parse(big, sizeof big, &p) == 0 && p.has_preamp, "a 7000-byte line does not hide the next one");
        const char nul[] = "Preamp: -1 dB\0Filter 1: ON PK Fc 1000 Hz Gain 1 dB Q 1\n";
        check(aeq_parse(nul, sizeof nul - 1, &p) == 0 && p.n == 1, "a NUL ends a line, not the text");
    }

    /* ---- Names ---- */
    char name[LIB_NAME];
    aeq_name("/mnt/sd/EQ/Sennheiser HD 650 ParametricEQ.txt", name, sizeof name);
    check(strcmp(name, "Sennheiser HD 650") == 0, "name: \"... ParametricEQ.txt\" -> model");
    aeq_name("Foo.TXT", name, sizeof name);
    check(strcmp(name, "Foo") == 0, "name: Foo.TXT -> Foo");
    aeq_name("/x/Moondrop_Aria_PEQ.txt", name, sizeof name);
    check(strcmp(name, "Moondrop_Aria") == 0, "name: _PEQ suffix dropped");
    {   /* a short buffer gives the same name as a long one, cut, never a cut "ParametricEQ" or UTF-8 */
        const char *path = "/x/Sennheiser HD 800 S (2020, Oratory1990 measurement) ParametricEQ.txt";
        char full[LIB_NAME], small[64];
        aeq_name(path, full, sizeof full);
        aeq_name(path, small, sizeof small);
        check(strcmp(full, "Sennheiser HD 800 S (2020, Oratory1990 measurement)") == 0, "name: long tail dropped");
        check(strncmp(full, small, strlen(small)) == 0 && strstr(small, "Param") == NULL,
              "name: 64-byte buffer is a prefix of the full name");
        char tiny[8];
        aeq_name("/x/\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9 PEQ.txt", tiny, sizeof tiny);
        check(strcmp(tiny, "\xc3\xa9\xc3\xa9\xc3\xa9") == 0, "name: cut on a UTF-8 boundary");
        aeq_name("/x/abc.txt", tiny, 4);
        check(strcmp(tiny, "abc") == 0, "name: fits exactly");
    }

    /* ---- Folder search ---- */
    {
        char tmpl[] = "/tmp/aeqXXXXXX";
        char *root = mkdtemp(tmpl);
        char f[1024];
        static char found[AEQ_FILES][LIB_PATH];
        char folder[LIB_PATH];
        check(root && aeq_find(root, found, AEQ_FILES, folder, sizeof folder) == 0 && !folder[0],
              "no EQ folder: nothing listed");
        snprintf(f, sizeof f, "%s/autoeq", root);
        mkdir(f, 0755);
        snprintf(f, sizeof f, "%s/autoeq/b", root);
        mkdir(f, 0755);
        snprintf(f, sizeof f, "%s/autoeq/b/c", root);
        mkdir(f, 0755);
        snprintf(f, sizeof f, "%s/autoeq/b/c/d", root);
        mkdir(f, 0755);
        const char *files[] = {"autoeq/Zed ParametricEQ.txt", "autoeq/b/alpha ParametricEQ.txt",
                               "autoeq/b/c/Mid.txt", "autoeq/b/c/d/TooDeep.txt", "autoeq/readme.md",
                               "autoeq/.hidden.txt", "Root.txt"};
        for (unsigned i = 0; i < sizeof files / sizeof files[0]; i++) {
            snprintf(f, sizeof f, "%s/%s", root, files[i]);
            write_file(f, "Preamp: -1 dB\n");
        }
        int n = aeq_find(root, found, AEQ_FILES, folder, sizeof folder);
        char a[LIB_NAME], b[LIB_NAME], c[LIB_NAME];
        aeq_name(found[0], a, sizeof a);
        aeq_name(found[1], b, sizeof b);
        aeq_name(found[2], c, sizeof c);
        snprintf(what, sizeof what, "AutoEQ folder (any case), 2 levels down, sorted: %d [%s, %s, %s]", n, a, b, c);
        check(n == 3 && strcmp(a, "alpha") == 0 && strcmp(b, "Mid") == 0 && strcmp(c, "Zed") == 0, what);
        check(strstr(folder, "/autoeq") != NULL, "the folder found is reported");
        snprintf(f, sizeof f, "%s/autoeq/Big.txt", root);
        FILE *fp = fopen(f, "w");
        for (int i = 0; fp && i < AEQ_FILE_MAX / 10 + 10; i++)
            fputs("# padding\n", fp);
        if (fp)
            fclose(fp);
        check(aeq_load(f, &p) == -2, "a file over 16 KB is refused as too big");
        char cmd[1100];
        snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
        if (system(cmd) != 0)
            printf("INFO could not remove %s\n", root);
    }

    printf(fails ? "autoeq: %d FAILED\n" : "autoeq: all checks OK\n", fails);
    return fails ? 1 : 0;
}
