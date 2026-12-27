/* Host check of the LRC parser and of finding lyrics for a track. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "lyrics.h"

static int fails;

#define CHECK(cond, ...)                         \
    do {                                         \
        if (cond) {                              \
            printf("PASS ");                     \
        } else {                                 \
            printf("FAIL ");                     \
            fails++;                             \
        }                                        \
        printf(__VA_ARGS__);                     \
        printf("\n");                            \
    } while (0)

static lyrics_t L;

int main(void)
{
    const char *lrc =
        "\xEF\xBB\xBF[ti:Song]\r\n"
        "[ar:Someone]\r\n"
        "[00:12.50]Second line\r\n"
        "[00:01.00][00:30.000]Chorus here\r\n"
        "[00:05]Third\r\n"
        "[01:02.3]  Last one  \r\n"
        "[00:20.00]\r\n";
    int n = lrc_parse(lrc, &L);
    CHECK(n == 6 && L.synced, "synced: %d lines", n);
    CHECK(L.line[0].ms == 1000 && strcmp(lrc_text(&L, 0), "Chorus here") == 0, "first line at 1000 ms: %ld \"%s\"", L.line[0].ms, lrc_text(&L, 0));
    CHECK(L.line[1].ms == 5000 && strcmp(lrc_text(&L, 1), "Third") == 0, "[00:05] with no fraction: %ld", L.line[1].ms);
    CHECK(L.line[2].ms == 12500, "[00:12.50] = 12500: %ld", L.line[2].ms);
    CHECK(L.line[3].ms == 20000 && lrc_text(&L, 3)[0] == '\0', "an empty timed line clears the text");
    CHECK(L.line[4].ms == 30000 && strcmp(lrc_text(&L, 4), "Chorus here") == 0, "repeat time on one line");
    CHECK(L.line[5].ms == 62300 && strcmp(lrc_text(&L, 5), "Last one") == 0, "[01:02.3] = 62300, spaces trimmed: %ld \"%s\"", L.line[5].ms, lrc_text(&L, 5));
    CHECK(lrc_at(&L, 0) == -1 && lrc_at(&L, 999) == -1, "nothing before the first line");
    CHECK(lrc_at(&L, 1000) == 0 && lrc_at(&L, 4999) == 0 && lrc_at(&L, 5000) == 1, "line changes at its time");
    CHECK(lrc_at(&L, 29999) == 3 && lrc_at(&L, 30000) == 4 && lrc_at(&L, 999999) == 5, "last line stays");

    n = lrc_parse("[offset:+500]\n[00:02.00]a\n[00:00.20]b\n", &L);
    CHECK(n == 2 && L.line[0].ms == 0 && L.line[1].ms == 1500, "offset +500 shows lines sooner: %ld %ld", L.line[0].ms, L.line[1].ms);
    n = lrc_parse("[offset:-250]\n[00:01.00]a\n", &L);
    CHECK(n == 1 && L.line[0].ms == 1250, "offset -250: %ld", L.line[0].ms);

    n = lrc_parse("Verse one\r\nline two\r\n\r\n\r\nVerse two\n\n", &L);
    CHECK(n == 4 && !L.synced && L.line[0].ms == -1, "unsynced: %d lines, blank runs merged", n);
    CHECK(strcmp(lrc_text(&L, 2), "") == 0 && strcmp(lrc_text(&L, 3), "Verse two") == 0, "one blank between verses");
    CHECK(lrc_at(&L, 5000) == -1, "unsynced has no current line");

    n = lrc_parse("[00:01.00]timed\nplain text\n", &L);
    CHECK(n == 1 && L.synced, "timed lines win over plain ones");
    n = lrc_parse("[99:99]bad\n[ab:cd]bad\n", &L);
    CHECK(!L.synced, "bad times are not synced (%d plain lines)", n);
    n = lrc_parse("", &L);
    CHECK(n == 0, "empty text");

    /* A line longer than LRC_LINE_MAX is cut, and not inside UTF-8. */
    char big[600];
    strcpy(big, "[00:01.00]");
    size_t at = strlen(big);
    while (at + 2 < 520) {
        big[at++] = '\xC3';
        big[at++] = '\xA0';  /* "à" */
    }
    big[at] = '\0';
    n = lrc_parse(big, &L);
    size_t len = strlen(lrc_text(&L, 0));
    CHECK(n == 1 && len <= LRC_LINE_MAX && len % 2 == 0, "long line cut at %zu bytes on a character edge", len);

    /* Many lines: stops at LRC_LINES without overflowing. */
    char *many = malloc(LRC_LINES * 2 * 16);
    size_t m = 0;
    for (int i = 0; i < LRC_LINES * 2; i++)
        m += (size_t)sprintf(many + m, "[%02d:%02d.00]x%d\n", i / 60 % 100, i % 60, i);
    n = lrc_parse(many, &L);
    CHECK(n == LRC_LINES, "capped at %d lines", n);
    free(many);

    char path[64];
    CHECK(lrc_path_for("/m/A/01 Song.flac", path, sizeof path) == 0 && strcmp(path, "/m/A/01 Song.lrc") == 0, "lrc path: %s", path);
    CHECK(lrc_path_for("/m/A.b/noext", path, sizeof path) == 0 && strcmp(path, "/m/A.b/noext.lrc") == 0, "no extension: %s", path);
    CHECK(lrc_path_for("/m/x.flac", path, 6) == -1, "too long for the buffer");

    /* An .lrc beside a track is found; the track itself need not be read. */
    char dir[] = "/tmp/lyrXXXXXX";
    if (mkdtemp(dir)) {
        char audio[128], side[128];
        snprintf(audio, sizeof audio, "%s/Song.mp3", dir);
        snprintf(side, sizeof side, "%s/Song.lrc", dir);
        FILE *f = fopen(side, "w");
        fputs("[00:03.00]From the file\n", f);
        fclose(f);
        n = lyrics_load(audio, &L);
        CHECK(n == 1 && strcmp(lrc_text(&L, 0), "From the file") == 0, "loads Song.lrc beside Song.mp3");
        unlink(side);
        snprintf(side, sizeof side, "%s/Song.LRC", dir);
        f = fopen(side, "w");
        fputs("[00:03.00]Upper\n", f);
        fclose(f);
        n = lyrics_load(audio, &L);
        CHECK(n == 1 && strcmp(lrc_text(&L, 0), "Upper") == 0, "loads Song.LRC");
        unlink(side);
        n = lyrics_load(audio, &L);
        CHECK(n == 0, "no lyrics: 0 lines");
        rmdir(dir);
    }
    {
        lyrics_t H;
        int n = lrc_parse("[offset:-99999999999999999999]\n[00:01.00]A\n[00:02.00]B\n", &H);
        int at = lrc_at(&H, 1500);
        CHECK(n == 2 && at < 2, "a huge [offset:] is clamped, no overflow");
    }
    printf("%s: %d failed\n", fails ? "FAIL" : "OK", fails);
    return fails ? 1 : 0;
}
