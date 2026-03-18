/* Host check of tag reading.
 * Usage: test_tags FILE EXPECTED_TITLE EXPECTED_ARTIST [EXPECTED_TRACK [EXPECTED_DISC]] */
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
    printf("%s title=\"%s\" artist=\"%s\" track=%d disc=%d\n", ok ? "PASS" : "FAIL", t.title,
           t.artist, t.track, t.disc);
    return ok ? 0 : 1;
}
