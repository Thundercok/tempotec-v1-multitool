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
