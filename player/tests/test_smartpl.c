/*
 * test_smartpl.c — Unit tests for Smart Dynamic Playlists.
 */
#include <stdio.h>
#include <string.h>

#include "smartpl.h"

static int fails = 0;

static void check(int cond, const char *msg)
{
    if (cond) printf("PASS %s\n", msg);
    else { printf("FAIL %s\n", msg); fails++; }
}

static int mock_plays(const char *path, void *ctx)
{
    (void)ctx;
    if (strstr(path, "track_a")) return 12;
    if (strstr(path, "track_c")) return 4;
    return 0;
}

int main(void)
{
    idx_track_t tracks[4] = {
        { "/card/track_a.flac", "A", "Alb", "Alpha", "", "", 100, 1000, 1, 1 },
        { "/card/track_b.flac", "B", "Alb", "Beta",  "", "", 100, 3000, 2, 1 },
        { "/card/track_c.flac", "C", "Alb", "Gamma", "", "", 100, 2000, 3, 1 },
        { "/card/track_d.flac", "D", "Alb", "Delta", "", "", 100, 4000, 4, 1 },
    };
    idx_t idx = { tracks, 4, NULL };
    int out[SMART_PL_MAX];

    int n_rec = smart_pl_build(&idx, SMART_RECENT_ADDED, mock_plays, NULL, out, SMART_PL_MAX);
    check(n_rec == 4 && out[0] == 3 && out[1] == 1 && out[2] == 2 && out[3] == 0,
          "Recently Added sorts by mtime descending");

    int n_unp = smart_pl_build(&idx, SMART_UNPLAYED, mock_plays, NULL, out, SMART_PL_MAX);
    check(n_unp == 2 && out[0] == 3 && out[1] == 1,
          "Unplayed keeps only 0-play tracks newest first");

    int n_top = smart_pl_build(&idx, SMART_TOP_25, mock_plays, NULL, out, SMART_PL_MAX);
    check(n_top == 4 && out[0] == 0 && out[1] == 2,
          "Top 25 ranks highest play count first");

    check(strcmp(smart_pl_name(SMART_RECENT_ADDED), "Recently Added") == 0, "names SMART_RECENT_ADDED");
    check(strcmp(smart_pl_name(SMART_UNPLAYED), "Unplayed") == 0, "names SMART_UNPLAYED");
    check(strcmp(smart_pl_name(SMART_TOP_25), "Top 25") == 0, "names SMART_TOP_25");

    printf("smartpl: %s\n", fails == 0 ? "all checks OK" : "FAILED");
    return fails ? 1 : 0;
}
