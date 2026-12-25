/* lm: command line for lm.c. See README.md. */
#include "lm.h"

#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static volatile sig_atomic_t stopped;   /* Ctrl-C */

static void on_int(int s)
{
    (void)s;
    stopped = 1;
}

static double secs(clockid_t c)
{
    struct timespec t;
    clock_gettime(c, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

/* "VmHWM:   1234 kB" from /proc/self/status, or -1 (not Linux) */
static long status_kb(const char *key)
{
    char line[128];
    long kb = -1;
    FILE *f = fopen("/proc/self/status", "r");

    if (!f)
        return -1;
    while (fgets(line, sizeof line, f))
        if (strncmp(line, key, strlen(key)) == 0)
            kb = strtol(line + strlen(key), NULL, 10);
    fclose(f);
    return kb;
}

static int print_token(void *user, int id, const char *piece)
{
    (void)user;
    if (id >= 0) {
        fputs(piece, stdout);
        fflush(stdout);
    }
    return stopped;
}

static int run_prompt(lm_t *m, const char *text, int max_new)
{
    static const char *const why[] = { "eos", "max", "context full", "cancelled" };
    lm_info in;
    int *ids, n, got, stop = 0;
    double t = secs(CLOCK_MONOTONIC);

    lm_get_info(m, &in);
    if (!(ids = malloc((size_t)in.ctx * sizeof *ids)))
        return 1;
    n = lm_encode_prompt(m, text, ids, in.ctx);
    got = lm_generate(m, ids, n, max_new, print_token, NULL, &stop);
    free(ids);
    printf("\n");
    if (got < 0)
        return 1;
    fprintf(stderr, "%d prompt + %d new tokens in %.0f ms, stop: %s\n", n, got,
            (secs(CLOCK_MONOTONIC) - t) * 1e3, why[stop]);
    return 0;
}

static void speed(const char *what, int n, double wall, double cpu)
{
    printf("%-9s %4d tokens  wall %8.1f ms  %7.2f tok/s   cpu %8.1f ms  %7.2f tok/s\n",
           what, n, wall * 1e3, n / wall, cpu * 1e3, n / cpu);
}

/* Reads the prompt, then generates a fixed number of tokens, going on after
 * <eos>, so that runs compare. "cpu" leaves out time taken by other programs. */
static int bench(lm_t *m, const char *text, double load, int rounds)
{
    enum { NEW = 64 };
    lm_info in;
    const float *l = NULL;
    int *ids, n, i, r;

    lm_get_info(m, &in);
    if (!(ids = malloc((size_t)in.ctx * sizeof *ids)))
        return 1;
    n = lm_encode_prompt(m, text, ids, in.ctx);
    if (n + NEW > in.ctx)
        n = in.ctx - NEW;
    if (n < 1) {
        free(ids);
        return 1;
    }
    printf("load      %.1f ms (read, checksum, tables)\n", load * 1e3);
    for (r = 0; r < rounds && !stopped; r++) {
        double w0 = secs(CLOCK_MONOTONIC), c0 = secs(CLOCK_PROCESS_CPUTIME_ID), w1, c1;
        lm_reset(m);
        for (i = 0; i < n; i++)
            l = lm_step(m, ids[i]);
        w1 = secs(CLOCK_MONOTONIC);
        c1 = secs(CLOCK_PROCESS_CPUTIME_ID);
        speed("prompt", n, w1 - w0, c1 - c0);
        for (i = 0; i < NEW; i++)
            l = lm_step(m, lm_argmax(l, in.vocab));
        w0 = secs(CLOCK_MONOTONIC);
        c0 = secs(CLOCK_PROCESS_CPUTIME_ID);
        speed("generate", NEW, w0 - w1, c0 - c1);
    }
    printf("allocated %zu kB\n", in.alloc_bytes / 1024);
    printf("peak RSS  %ld kB (VmHWM)\n", status_kb("VmHWM:"));
    free(ids);
    return 0;
}

struct sink {
    char buf[4096];
    size_t len;
};

static int collect(void *user, int id, const char *piece)
{
    struct sink *s = user;
    size_t n;

    if (id >= 0) {
        n = strlen(piece);
        if (s->len + n < sizeof s->buf) {
            memcpy(s->buf + s->len, piece, n + 1);
            s->len += n;
        }
    }
    return stopped;
}

/* Lines "largest logit after the prompt <TAB> prompt <TAB> expected text",
 * made with PyTorch by tests/compare.py. */
static int selftest(lm_t *m, const char *path)
{
    char line[8192];
    lm_info in;
    int *ids, n, i, count = 0, bad = 0;
    float worst = 0;
    FILE *f = fopen(path, "r");

    if (!f) {
        fprintf(stderr, "%s: cannot open\n", path);
        return 1;
    }
    lm_get_info(m, &in);
    if (!(ids = malloc((size_t)in.ctx * sizeof *ids))) {
        fclose(f);
        return 1;
    }
    while (!stopped && fgets(line, sizeof line, f)) {
        struct sink s = { "", 0 };
        const float *l = NULL;
        char *prompt = strchr(line, '\t'), *want;
        float diff;

        line[strcspn(line, "\n")] = 0;
        if (!prompt || !(want = strchr(prompt + 1, '\t')))
            continue;
        *prompt++ = 0;
        *want++ = 0;
        n = lm_encode_prompt(m, prompt, ids, in.ctx);
        lm_reset(m);
        for (i = 0; i < n; i++)
            l = lm_step(m, ids[i]);
        diff = fabsf(l[lm_argmax(l, in.vocab)] - strtof(line, NULL));
        if (!(diff <= worst))
            worst = diff;
        lm_generate(m, ids, n, 160, collect, &s, NULL);
        count++;
        if (strcmp(s.buf, want) != 0) {
            bad++;
            printf("DIFFERS  %s\n  want %s\n  got  %s\n", prompt, want, s.buf);
        }
    }
    fclose(f);
    free(ids);
    printf("selftest: %d of %d outputs equal PyTorch's, top logit off by at most %.6f\n",
           count - bad, count, worst);
    return stopped || bad || !count;
}

static int usage(void)
{
    fprintf(stderr,
            "usage: lm [--mmap] [-n MAX] MODEL PROMPT\n"
            "       lm [--mmap] --bench [ROUNDS] MODEL [PROMPT]\n"
            "       lm [--mmap] --selftest FILE MODEL\n"
            "       lm --info MODEL\n");
    return 2;
}

int main(int argc, char **argv)
{
    const char *gold = NULL, *path;
    int i, err, max_new = 160, rounds = 0, info = 0, rc;
    unsigned flags = 0;
    lm_info in;
    double t;
    lm_t *m;

    for (i = 1; i < argc && argv[i][0] == '-'; i++) {
        if (strcmp(argv[i], "--mmap") == 0) {
            flags = LM_MMAP;
        } else if (strcmp(argv[i], "--info") == 0) {
            info = 1;
        } else if (strcmp(argv[i], "--bench") == 0) {
            rounds = 2;
            if (i + 1 < argc && argv[i + 1][0] > '0' && argv[i + 1][0] <= '9' &&
                !argv[i + 1][1])
                rounds = argv[++i][0] - '0';
        } else if (strcmp(argv[i], "--selftest") == 0 && i + 1 < argc) {
            gold = argv[++i];
        } else if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            max_new = atoi(argv[++i]);
        } else {
            return usage();
        }
    }
    if (i >= argc)
        return usage();
    path = argv[i++];
    if (!info && !rounds && !gold && i >= argc)
        return usage();

    signal(SIGINT, on_int);
    t = secs(CLOCK_MONOTONIC);
    m = lm_open(path, flags, &err);
    t = secs(CLOCK_MONOTONIC) - t;
    if (!m) {
        fprintf(stderr, "%s: %s\n", path, lm_strerror(err));
        return 1;
    }
    lm_get_info(m, &in);
    if (info || rounds)
        printf("model     %s, %d layers, d %d, ff %d, %d heads, context %d, vocab %d, file %zu bytes\n",
               in.dtype == LM_Q8 ? "int8" : "float32", in.n_layers, in.d_model,
               in.d_ff, in.n_heads, in.ctx, in.vocab, in.file_bytes);
    if (info)
        rc = 0;
    else if (gold)
        rc = selftest(m, gold);
    else if (rounds)
        rc = bench(m, i < argc ? argv[i] : "fix the failing test in rat/intent.py", t, rounds);
    else
        rc = run_prompt(m, argv[i], max_new);
    lm_close(m);
    return rc;
}
