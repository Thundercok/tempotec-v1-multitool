/*
 * smartpl.h — Smart Dynamic Playlists computed directly from the microSD index.
 *
 * Generates live "Recently Added", "Unplayed", and "Top 25" track lists without
 * requiring manual .m3u playlist authoring on a PC.
 */
#ifndef PLAYER_SMARTPL_H
#define PLAYER_SMARTPL_H

#include "index.h"

#define SMART_PL_MAX 100

typedef enum {
    SMART_RECENT_ADDED = 0,
    SMART_UNPLAYED     = 1,
    SMART_TOP_25       = 2,
    SMART_RATED        = 3,
    SMART_KIND_COUNT   = 4
} smart_pl_kind_t;

typedef int (*smart_playcount_fn)(const char *path, void *ctx);

const char *smart_pl_name(smart_pl_kind_t kind);

/* Populate `out_idx[0..max_out-1]` with indices into `idx->t[]` matching `kind`.
 * Returns number of matching tracks written (0..max_out). */
int smart_pl_build(const idx_t *idx, smart_pl_kind_t kind,
                   smart_playcount_fn get_plays, void *ctx,
                   int *out_idx, int max_out);

#endif /* PLAYER_SMARTPL_H */
