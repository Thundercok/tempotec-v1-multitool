#include "tagwatch.h"

#include <string.h>

#define FORGET_MS (25 * 3600000L)  /* a tag away from its owner has a new address every 24 h */

void tagwatch_init(tagwatch_t *w)
{
    memset(w, 0, sizeof *w);
}

/* Keeps its address, so hearing it again means the same place. */
static int is_fixed(const ble_dev_t *d)
{
    return !ble_is_tag(d->kind) && d->kind != BLE_FINDMY && (!d->random || (d->addr[5] & 0xc0) == 0xc0);
}

static void fix_add(tagwatch_t *w, const uint8_t addr[6])
{
    int k = w->nfix;
    for (int i = 0; i < w->nfix; i++)
        if (memcmp(w->fix[i].addr, addr, 6) == 0) {
            if (w->fix[i].hits < 255)
                w->fix[i].hits++;
            return;
        }
    if (k == TW_FIXED) {           /* full: one heard only once makes room */
        for (k = 0; k < TW_FIXED && w->fix[k].hits > 1; k++)
            ;
        if (k == TW_FIXED)
            return;
    } else {
        w->nfix++;
    }
    memcpy(w->fix[k].addr, addr, 6);
    w->fix[k].hits = 1;
}

/* Moves w->place on when this check was heard somewhere else. */
static void find_place(tagwatch_t *w, const blescan_t *b)
{
    int known = 0, here = 0;
    for (int i = 0; i < w->nfix; i++)
        if (w->fix[i].hits > 1) {
            known++;
            here += blescan_find(b, w->fix[i].addr) >= 0;
        }
    if (known >= 3 && here * 3 <= known) {
        if (++w->gone < 2)
            return;                /* one bad check is not a journey */
        w->place++;
        w->nfix = 0;
    }
    w->gone = 0;
    for (int i = 0; i < b->n; i++)
        if (is_fixed(&b->d[i]))
            fix_add(w, b->d[i].addr);
}

static void start_over(tagwatch_t *w, tw_tag_t *t, long now)
{
    t->alert = 0;
    t->places = 1;
    /* First heard in the check that may be the first one elsewhere: it belongs
     * there, it did not come along. */
    t->place = w->place + (w->gone > 0);
    t->checks = t->missed = 0;
    t->first_ms = t->last_ms = now;
}

static tw_tag_t *tag_get(tagwatch_t *w, const ble_dev_t *d, long now)
{
    int k = -1;
    for (int i = 0; i < w->n; i++)
        if (memcmp(w->t[i].addr, d->addr, 6) == 0)
            return &w->t[i];
    if (w->n < TW_TAGS) {
        k = w->n++;
    } else {                       /* full: the one not heard for longest goes */
        for (int i = 0; i < w->n; i++)
            if (!w->t[i].mine && !w->t[i].alert && w->t[i].missed &&
                (k < 0 || w->t[i].last_ms < w->t[k].last_ms))
                k = i;
        if (k < 0)
            return NULL;
    }
    memset(&w->t[k], 0, sizeof w->t[k]);
    memcpy(w->t[k].addr, d->addr, 6);
    start_over(w, &w->t[k], now);
    return &w->t[k];
}

int tagwatch_check(tagwatch_t *w, const blescan_t *b, long now)
{
    int fresh = 0, k = 0;
    find_place(w, b);
    for (int i = 0; i < w->n; i++) {
        if (now - w->t[i].last_ms > FORGET_MS)
            continue;
        if (k != i)
            w->t[k] = w->t[i];
        w->t[k++].missed++;        /* back to 0 below when it is heard */
    }
    w->n = k;
    for (int i = 0; i < b->n; i++) {
        const ble_dev_t *d = &b->d[i];
        if (!ble_is_tag(d->kind) || !d->away)
            continue;
        tw_tag_t *t = tag_get(w, d, now);
        if (!t)
            continue;
        if (t->missed > TW_MISSED + 1)            /* this check is counted too */
            start_over(w, t, now);
        t->missed = 0;
        t->kind = d->kind;
        t->dbm = (int8_t)ble_dbm(d);
        t->last_ms = now;
        t->checks++;
        if (t->place < w->place)
            t->places++;
        if (t->place < w->place || !w->gone)
            t->place = w->place;
        if (!t->mine && !t->alert && t->places > 1 && t->checks >= TW_MIN_CHECKS &&
            now - t->first_ms >= TW_MIN_MS) {
            t->alert = 1;
            fresh++;
        }
    }
    return fresh;
}

void tagwatch_mine(tagwatch_t *w, int i, int on, long now)
{
    if (i < 0 || i >= w->n)
        return;
    start_over(w, &w->t[i], now);
    w->t[i].mine = on != 0;
}

int tagwatch_alerts(const tagwatch_t *w)
{
    int n = 0;
    for (int i = 0; i < w->n; i++)
        n += w->t[i].alert;
    return n;
}
