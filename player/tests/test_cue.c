#include "cue.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed = 0;

static void check(int ok, const char *msg)
{
    if (ok)
        printf("PASS %s\n", msg);
    else {
        printf("FAIL %s\n", msg);
        failed++;
    }
}

int main(void)
{
    uint64_t ms = 0;
    check(cue_parse_time("00:00:00", &ms) == 0 && ms == 0, "00:00:00 -> 0 ms");
    check(cue_parse_time("03:45:37", &ms) == 0 && ms == 225493, "03:45:37 -> 225493 ms");
    check(cue_parse_time("105:00:00", &ms) == 0 && ms == 6300000, "105:00:00 > 99 min");
    check(cue_parse_time("01:60:00", &ms) == -1, "invalid seconds rejected");
    check(cue_parse_time("01:00:75", &ms) == -1, "invalid frames (>=75) rejected");

    const char *sample =
        "\xEF\xBB\xBF"
        "PERFORMER \"Shoji Meguro\"\r\n"
        "TITLE \"Midnight Channel OST\"\r\n"
        "FILE \"Midnight.flac\" WAVE\r\n"
        "  TRACK 01 AUDIO\r\n"
        "    TITLE \"Burn My Dread\"\r\n"
        "    INDEX 01 00:00:00\r\n"
        "  TRACK 02 AUDIO\r\n"
        "    TITLE \"Iwatodai Dorm\"\r\n"
        "    PERFORMER \"Lotus Juice\"\r\n"
        "    INDEX 00 01:35:00\r\n"
        "    INDEX 01 01:36:00\r\n"
        "  TRACK 03 AUDIO\r\n"
        "    TITLE \"Heartbeat, Heartbreak\"\r\n"
        "    INDEX 01 04:10:00\r\n";

    cue_sheet_t s;
    check(cue_parse(sample, 420000, &s) == 0, "parses UTF-8 BOM CUE sheet");
    check(strcmp(s.file, "Midnight.flac") == 0, "extracts FILE name");
    check(strcmp(s.title, "Midnight Channel OST") == 0, "extracts album TITLE");
    check(s.ntracks == 3, "parses 3 tracks");
    check(strcmp(s.tracks[0].title, "Burn My Dread") == 0, "track 1 title");
    check(strcmp(s.tracks[0].performer, "Shoji Meguro") == 0, "track 1 inherits album performer");
    check(s.tracks[0].start_ms == 0 && s.tracks[0].end_ms == 96000, "track 1 bounds 0..96000 ms");
    check(strcmp(s.tracks[1].performer, "Lotus Juice") == 0, "track 2 overrides performer");
    check(s.tracks[1].start_ms == 96000 && s.tracks[1].end_ms == 250000, "track 2 uses INDEX 01");
    check(s.tracks[2].start_ms == 250000 && s.tracks[2].end_ms == 420000, "track 3 ends at total_ms");
    check(cue_track_at_ms(&s, 0) == 0, "lookup 0ms -> track 0");
    check(cue_track_at_ms(&s, 96000) == 1, "lookup 96000ms -> track 1");
    check(cue_track_at_ms(&s, 300000) == 2, "lookup 300000ms -> track 2");
    check(cue_parse("", 0, &s) == -1, "empty sheet rejected");

    if (failed) {
        printf("cue: %d failed\n", failed);
        return 1;
    }
    printf("cue: all checks OK.\n");
    return 0;
}
