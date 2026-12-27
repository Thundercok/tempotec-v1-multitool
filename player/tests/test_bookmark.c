/*
 * test_bookmark.c — Unit tests for per-folder podcast & DJ mix bookmarks.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bookmark.h"
#include "settings.h"

static int failures = 0;

static void check(int cond, const char *msg)
{
    if (cond) printf("PASS %s\n", msg);
    else { printf("FAIL %s\n", msg); failures++; }
}

int main(void)
{
    v1_bookmark_store_t s;
    v1_bm_init(&s);

    check(v1_bm_set(&s, "/card/Podcasts/Darknet_Ep42.flac", 125000, 1700000100) == 0,
          "insert first folder bookmark");
    check(v1_bm_set(&s, "/card/Mixes/LateNight_Tape.flac", 942500, 1700000200) == 0,
          "insert second folder bookmark");
    check(s.count == 2 && strcmp(s.items[0].folder_label, "Mixes") == 0,
          "most recent folder promoted to slot 0");

    /* Update existing folder replaces track & timestamp without duplicating folder */
    check(v1_bm_set(&s, "/card/Podcasts/Darknet_Ep43.flac", 310000, 1700000300) == 0,
          "upsert existing folder bookmark");
    check(s.count == 2 && strcmp(s.items[0].folder_label, "Podcasts") == 0 &&
          s.items[0].pos_ms == 310000,
          "upsert keeps 2 folders and updates position/MRU");

    /* Reject traversal / control chars */
    check(v1_bm_set(&s, "/card/../etc/passwd", 1000, 1) == -1,
          "rejects path traversal in bookmark");
    check(v1_bm_set(&s, "/card/Podcasts/Bad\nLine.mp3", 1000, 1) == -1,
          "rejects newline injection in bookmark");

    /* Names with dots are not traversal; long (UTF-8) paths are kept whole */
    check(v1_bm_set(&s, "/card/Live... at Home/01.flac", 5000, 2) == 0 &&
          strcmp(s.items[0].folder, "/card/Live... at Home") == 0,
          "a folder named Live... can be bookmarked");
    check(v1_bm_set(&s, "/card/a/..", 1, 2) == -1 && v1_bm_set(&s, "../x.mp3", 1, 2) == -1,
          "a .. path part is still refused");
    {
        char longp[V1_BM_PATH_MAX], deep[V1_BM_PATH_MAX + 8];
        snprintf(longp, sizeof longp, "/card/%0300d/Nhạc Trịnh Công Sơn.flac", 7);
        check(v1_bm_set(&s, longp, 42, 3) == 0 && strcmp(s.items[0].track_path, longp) == 0,
              "a 300-byte path is kept whole (was cut at 255)");
        memset(deep, 'x', sizeof deep - 1);
        deep[0] = '/';
        deep[sizeof deep - 1] = '\0';
        check(v1_bm_set(&s, deep, 1, 3) == -1, "a path that cannot fit is refused, not cut");
        char tsvl[4 * V1_BM_PATH_MAX];
        v1_bm_format(&s, tsvl, sizeof tsvl);
        v1_bookmark_store_t back;
        check(v1_bm_parse(&back, tsvl, "/card") >= 1 && strcmp(back.items[0].track_path, longp) == 0,
              "a long path survives the file");
        v1_bm_remove(&s, 0);
        v1_bm_remove(&s, 0);
    }

    /* Round-trip TSV serialize + parse with root confinement */
    char tsv[4096];
    size_t len = v1_bm_format(&s, tsv, sizeof tsv);
    check(len > 20, "formats TSV text");

    /* Append an out-of-root spoofed line to test confinement */
    strncat(tsv, "/etc\t/etc/shadow\t1000\t1\n", sizeof tsv - strlen(tsv) - 1);

    v1_bookmark_store_t loaded;
    int n = v1_bm_parse(&loaded, tsv, "/card");
    check(n == 2, "parser loads 2 valid entries and drops out-of-root spoof");
    check(strcmp(loaded.items[0].track_label, "Darknet_Ep43") == 0 &&
          loaded.items[1].pos_ms == 942500,
          "round-trip preserves labels and millisecond positions");

    /* Remove index 0 */
    check(v1_bm_remove(&loaded, 0) == 0 && loaded.count == 1 &&
          strcmp(loaded.items[0].folder_label, "Mixes") == 0,
          "remove deletes bookmark cleanly");

    printf("bookmark: %s\n", failures == 0 ? "all checks OK" : "FAILED");
    return failures ? 1 : 0;
}
