#include "battlog.h"

#include <stdio.h>
#include <string.h>

#define GAP_MS 120000            /* a longer silence was not use */
#define RECENT 10                /* steps the present rate is taken from */
#define SURE 3                   /* steps before the present rate counts */
#define AVG_MAX 30

void battlog_init(battlog_t *b)
{
    memset(b, 0, sizeof *b);
    b->last_ms = -1;
}

static void run_begin(battlog_t *b, int pct)
{
    b->seen = b->live = 1;
    b->n = 1;
    b->pct[0] = pct;
    b->t[0] = 0;
    b->use_s = b->screen_s = b->play_s = b->wifi_s = b->frac_ms = 0;
}

int battlog_tick(battlog_t *b, long now_ms, const battnow_t *s)
{
    int first = b->last_ms < 0;
    long d = first ? 0 : now_ms - b->last_ms;
    b->last_ms = now_ms;
    if (s->pct < 0)
        return 0;
    if (s->charging) {
        int was = b->live;
        b->live = 0;
        return was;
    }
    int low = b->n ? b->pct[b->n - 1] : -1;
    if (!b->live || low < 0 || s->pct >= low + 3) {      /* 1-2 up is the gauge, not a charger */
        run_begin(b, s->pct);
        return 1;
    }
    if (d > 0 && d <= GAP_MS) {
        b->frac_ms += d;
        long sec = b->frac_ms / 1000;
        b->frac_ms %= 1000;
        b->use_s += sec;
        b->screen_s += s->screen ? sec : 0;
        b->play_s += s->playing ? sec : 0;
        b->wifi_s += s->wifi ? sec : 0;
    }
    if (s->pct >= low)
        return 0;
    if (first || b->n == BL_POINTS) {      /* fell while off: no time known for it */
        b->pct[b->n - 1] = s->pct;
        b->t[b->n - 1] = b->use_s;
        return 1;
    }
    if (b->n > 1) {                        /* the first step began part way */
        long step = (b->use_s - b->t[b->n - 1]) / (low - s->pct);
        if (b->avg_n < AVG_MAX)
            b->avg_n++;
        b->avg_s += (step - b->avg_s) / b->avg_n;
    }
    b->pct[b->n] = s->pct;
    b->t[b->n] = b->use_s;
    b->n++;
    return 1;
}

int battlog_left_min(const battlog_t *b)
{
    if (!b->live || !b->n)
        return -1;
    int end = b->n - 1, from = end - RECENT < 1 ? 1 : end - RECENT;
    long per = 0;
    if (end - from >= SURE) {
        int steps = b->pct[from] - b->pct[end];
        long t = b->t[end] - b->t[from], open = b->use_s - b->t[end];
        per = steps > 0 ? t / steps : 0;
        if (open > per)                    /* slower than before already */
            per = (t + open) / (steps + 1);
    } else if (b->avg_n >= SURE) {
        per = b->avg_s;
    }
    return per > 0 ? (int)(per * b->pct[end] / 60) : -1;
}

void battlog_save(const battlog_t *b, char *out, size_t cap)
{
    size_t at = (size_t)snprintf(out, cap, "1 %d %d %ld %ld %ld %ld %ld %d %d\n", b->seen, b->live,
                                 b->use_s, b->screen_s, b->play_s, b->wifi_s, b->avg_s, b->avg_n,
                                 b->n);
    for (int i = 0; i < b->n && at < cap; i++)
        at += (size_t)snprintf(out + at, cap - at, "%d %ld\n", b->pct[i], b->t[i]);
}

int battlog_load(battlog_t *b, const char *text)
{
    int used = 0, ver = 0, n = 0;
    battlog_init(b);
    if (sscanf(text, "%d %d %d %ld %ld %ld %ld %ld %d %d%n", &ver, &b->seen, &b->live, &b->use_s,
               &b->screen_s, &b->play_s, &b->wifi_s, &b->avg_s, &b->avg_n, &n, &used) != 10 ||
        ver != 1 || n < 0 || n > BL_POINTS || b->use_s < 0 || b->avg_s < 0 || b->avg_n < 0 ||
        b->avg_n > AVG_MAX)
        goto bad;
    for (int i = 0; i < n; i++) {
        text += used;
        if (sscanf(text, "%d %ld%n", &b->pct[i], &b->t[i], &used) != 2 || b->pct[i] < 0 ||
            b->pct[i] > 100 || b->t[i] < 0 || (i && b->t[i] < b->t[i - 1]))
            goto bad;
        b->n = i + 1;
    }
    return 0;
bad:
    battlog_init(b);
    return -1;
}

void battlog_time(long m, char *out, size_t cap)
{
    if (m < 60)
        snprintf(out, cap, "%ld min", m);
    else if (m % 60)
        snprintf(out, cap, "%ld h %ld min", m / 60, m % 60);
    else
        snprintf(out, cap, "%ld h", m / 60);
}
