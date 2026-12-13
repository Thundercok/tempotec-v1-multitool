/* Host check of tag reading.
 * Usage: test_tags FILE EXPECTED_TITLE EXPECTED_ARTIST [EXPECTED_TRACK [EXPECTED_DISC]]
 * RG="TRACK ALBUM" (hundredths of a dB) also checks the ReplayGain tags;
 * without it the file must have none. GENRE, AARTIST and LYRICS (text the
 * lyrics must hold, "\n" for a line break) check those when set. */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "tags.h"

int main(int argc, char **argv)
{
    if (argc < 4 || argc > 6) {
        fprintf(stderr, "usage: %s FILE TITLE ARTIST [TRACK [DISC]]\n", argv[0]);
        return 2;
    }
    tags_t t;
    int r = tags_read(argv[1], &t);
    /* An empty expected pair means: no tags at all (r == 0). */
    int none = argv[2][0] == '\0' && argv[3][0] == '\0';
    int ok = (none ? r == 0 : r == 1) && strcmp(t.title, argv[2]) == 0 && strcmp(t.artist, argv[3]) == 0;
    if (argc > 4)
        ok = ok && t.track == atoi(argv[4]);
    if (argc > 5)
        ok = ok && t.disc == atoi(argv[5]);
    const char *rg = getenv("RG");
    int want_t = 0, want_a = 0;
    if (rg && sscanf(rg, "%d %d", &want_t, &want_a) == 2)
        ok = ok && t.has_rg_track && t.has_rg_album && t.rg_track == want_t && t.rg_album == want_a;
    else
        ok = ok && !t.has_rg_track && !t.has_rg_album;
    const char *g = getenv("GENRE"), *aa = getenv("AARTIST"), *ly = getenv("LYRICS");
    if (g)
        ok = ok && strcmp(t.genre, g) == 0;
    if (aa)
        ok = ok && strcmp(t.albumartist, aa) == 0;
    char lyr[4096] = "";
    int nl = tags_lyrics(argv[1], lyr, sizeof lyr);
    if (ly) {
        char want[512];
        size_t w = 0;
        for (const char *p = ly; *p && w + 1 < sizeof want; p++) {
            if (p[0] == '\\' && p[1] == 'n') {
                want[w++] = '\n';
                p++;
            } else {
                want[w++] = *p;
            }
        }
        want[w] = '\0';
        ok = ok && nl > 0 && strstr(lyr, want) != NULL;
    }
    if (g || aa || ly)
        printf("  genre=\"%s\" albumartist=\"%s\" lyrics=%d bytes\n", t.genre, t.albumartist, nl);
    printf("%s title=\"%s\" artist=\"%s\" track=%d disc=%d rg=%d/%d\n", ok ? "PASS" : "FAIL",
           t.title, t.artist, t.track, t.disc, t.has_rg_track ? t.rg_track : 0,
           t.has_rg_album ? t.rg_album : 0);
    return ok ? 0 : 1;
}
