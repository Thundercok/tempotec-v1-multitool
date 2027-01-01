/*
 * smartpl.c — Smart Dynamic Playlists computed from the indexed microSD library.
 */
#include "smartpl.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    int idx;
    long mtime;
    int plays;
    const char *title;
} smart_row_t;

const char *smart_pl_name(smart_pl_kind_t kind)
{
    switch (kind) {
    case SMART_RECENT_ADDED: return "Recently Added";
    case SMART_UNPLAYED:     return "Unplayed";
    case SMART_TOP_25:       return "Top 25";
    case SMART_RATED:        return "Rated songs";
    default:                 return "Smart Playlist";
    }
}

static int cmp_recent(const void *a, const void *b)
{
    const smart_row_t *x = (const smart_row_t *)a;
    const smart_row_t *y = (const smart_row_t *)b;
    if (x->mtime != y->mtime)
        return x->mtime > y->mtime ? -1 : 1;
    return strcmp(x->title ? x->title : "", y->title ? y->title : "");
}

static int cmp_unplayed(const void *a, const void *b)
{
    const smart_row_t *x = (const smart_row_t *)a;
    const smart_row_t *y = (const smart_row_t *)b;
    if (x->mtime != y->mtime)
        return x->mtime > y->mtime ? -1 : 1;
    return strcmp(x->title ? x->title : "", y->title ? y->title : "");
}

static int cmp_top25(const void *a, const void *b)
{
    const smart_row_t *x = (const smart_row_t *)a;
    const smart_row_t *y = (const smart_row_t *)b;
    if (x->plays != y->plays)
        return x->plays > y->plays ? -1 : 1;
    if (x->mtime != y->mtime)
        return x->mtime > y->mtime ? -1 : 1;
    return strcmp(x->title ? x->title : "", y->title ? y->title : "");
}

int smart_pl_build(const idx_t *idx, smart_pl_kind_t kind,
                   smart_playcount_fn get_plays, void *ctx,
                   int *out_idx, int max_out)
{
    /* Rated songs use the player's rating store and are built by the UI. */
    if (kind == SMART_RATED || !idx || !idx->t || idx->n <= 0 || !out_idx || max_out <= 0)
        return 0;

    int cap = idx->n;
    smart_row_t *rows = (smart_row_t *)malloc((size_t)cap * sizeof *rows);
    if (!rows)
        return 0;

    int n = 0;
    for (int i = 0; i < idx->n; i++) {
        int plays = get_plays ? get_plays(idx->t[i].path, ctx) : 0;
        if (plays < 0) plays = 0;
        if (kind == SMART_UNPLAYED && plays > 0)
            continue;
        rows[n].idx = i;
        rows[n].mtime = idx->t[i].mtime;
        rows[n].plays = plays;
        rows[n].title = idx->t[i].title;
        n++;
    }

    if (n > 1) {
        if (kind == SMART_RECENT_ADDED)
            qsort(rows, (size_t)n, sizeof rows[0], cmp_recent);
        else if (kind == SMART_UNPLAYED)
            qsort(rows, (size_t)n, sizeof rows[0], cmp_unplayed);
        else
            qsort(rows, (size_t)n, sizeof rows[0], cmp_top25);
    }

    int limit = max_out < SMART_PL_MAX ? max_out : SMART_PL_MAX;
    if (n > limit)
        n = limit;
    for (int i = 0; i < n; i++)
        out_idx[i] = rows[i].idx;

    free(rows);
    return n;
}
