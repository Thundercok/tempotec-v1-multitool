/* Host check of .m3u reading: paths, encodings, missing files, the search. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "playlist.h"

static int fails;

#define CHECK(cond, ...)                \
    do {                                \
        printf((cond) ? "PASS " : "FAIL "); \
        if (!(cond))                    \
            fails++;                    \
        printf(__VA_ARGS__);            \
        printf("\n");                   \
    } while (0)

static char root[64];

static void touch(const char *rel)
{
    char p[LIB_PATH];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    for (char *s = p + strlen(root) + 1; *s; s++)
        if (*s == '/') {
            *s = '\0';
            mkdir(p, 0755);
            *s = '/';
        }
    FILE *f = fopen(p, "w");
    if (f)
        fclose(f);
}

static void write_file(const char *rel, const char *text)
{
    touch(rel);
    char p[LIB_PATH];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "wb");
    fputs(text, f);
    fclose(f);
}

static int ends(const char *s, const char *tail)
{
    size_t a = strlen(s), b = strlen(tail);
    return a >= b && strcmp(s + a - b, tail) == 0;
}

static char found[PL_FILES][LIB_PATH];
static m3u_t m;

int main(void)
{
    snprintf(root, sizeof root, "/tmp/m3uXXXXXX");
    if (!mkdtemp(root))
        return 1;
    char out[LIB_PATH], exp[LIB_PATH];

    CHECK(m3u_resolve("#EXTM3U", "/c/L", "/c", out, sizeof out) == -1, "comment skipped");
    CHECK(m3u_resolve("http://radio/x.mp3", "/c/L", "/c", out, sizeof out) == -1, "URL skipped");
    CHECK(m3u_resolve("   \r", "/c/L", "/c", out, sizeof out) == -1, "blank skipped");
    CHECK(m3u_resolve("a.flac\r", "/c/L", "/c", out, sizeof out) == 0 && strcmp(out, "/c/L/a.flac") == 0,
          "relative: %s", out);
    CHECK(m3u_resolve("..\\Music\\B\\b.mp3", "/c/L", "/c", out, sizeof out) == 0 &&
              strcmp(out, "/c/Music/B/b.mp3") == 0, "backslashes and ..: %s", out);
    CHECK(m3u_resolve("./x/./y.flac", "/c/L", "/c", out, sizeof out) == 0 && strcmp(out, "/c/L/x/y.flac") == 0,
          "dot segments: %s", out);

    touch("Music/Artist/01 Song.flac");
    touch("Music/Artist/02 Song.mp3");
    touch("Music/Artist/cover.jpg");
    touch("Music/Phố Cũ/03 Đêm.flac");
    snprintf(exp, sizeof exp, "%s/Music/Artist/01 Song.flac", root);
    CHECK(m3u_resolve("C:\\Music\\Artist\\01 Song.flac", root, root, out, sizeof out) == 0 &&
              strcmp(out, exp) == 0, "drive letter under the root");
    CHECK(m3u_resolve("/mnt/sdcard/Music/Artist/01 Song.flac", root, root, out, sizeof out) == 0 &&
              strcmp(out, exp) == 0, "another player's absolute path, leading folders dropped");
    char abs[LIB_PATH];
    snprintf(abs, sizeof abs, "%s/Music/Artist/01 Song.flac", root);
    CHECK(m3u_resolve(abs, "/elsewhere", root, out, sizeof out) == 0 && strcmp(out, exp) == 0,
          "absolute card path kept");
    CHECK(m3u_resolve("/etc/passwd.flac", root, root, out, sizeof out) == -1,
          "absolute path outside the card refused");
    CHECK(m3u_resolve("../../outside.flac", root, root, out, sizeof out) == -1,
          "relative path that leaves the card refused");
    {
        char outside[LIB_PATH];
        snprintf(outside, sizeof outside, "%s/../outside-m3u.flac", root);
        FILE *of = fopen(outside, "w");
        if (of)
            fclose(of);
        CHECK(m3u_resolve(outside, root, root, out, sizeof out) == -1,
              "existing file beside the card refused");
        remove(outside);
    }

    write_file("Lists/Mix.m3u8",
               "\xEF\xBB\xBF#EXTM3U\r\n"
               "#EXTINF:123,Artist - Song\r\n"
               "../Music/Artist/01 Song.flac\r\n"
               "..\\Music\\Artist\\02 Song.mp3\r\n"
               "../Music/Artist/cover.jpg\r\n"
               "../Music/Artist/gone.flac\r\n"
               "https://example.com/stream.mp3\r\n"
               "../Music/Phố Cũ/03 Đêm.flac\r\n");
    char pl[LIB_PATH];
    snprintf(pl, sizeof pl, "%s/Lists/Mix.m3u8", root);
    int n = m3u_load(pl, root, &m);
    CHECK(n == 3 && m.missing == 2, "m3u8: %d tracks, %d missing", n, m.missing);
    CHECK(n == 3 && ends(m3u_path(&m, 0), "/Music/Artist/01 Song.flac") &&
              ends(m3u_path(&m, 1), "/Music/Artist/02 Song.mp3") &&
              ends(m3u_path(&m, 2), "/Music/Phố Cũ/03 Đêm.flac"), "order and UTF-8 kept");

    /* Latin-1 .m3u: "Café.mp3" with 0xE9. */
    touch("Music/Café.mp3");
    write_file("Old.m3u", "Music\\Caf\xE9.mp3\n");
    snprintf(pl, sizeof pl, "%s/Old.m3u", root);
    n = m3u_load(pl, root, &m);
    CHECK(n == 1 && ends(m3u_path(&m, 0), "/Music/Café.mp3"), "Latin-1 line read: %d %s", n, m3u_path(&m, 0));

    /* More than PL_MAX lines: capped. */
    FILE *f;
    snprintf(pl, sizeof pl, "%s/Big.M3U", root);
    f = fopen(pl, "w");
    for (int i = 0; i < PL_MAX + 50; i++)
        fputs("Music/Artist/01 Song.flac\n", f);
    fclose(f);
    n = m3u_load(pl, root, &m);
    CHECK(n == PL_MAX, "capped at %d", n);
    CHECK(m3u_load("/nonexistent/x.m3u", root, &m) == -1, "unreadable: -1");

    touch("a/b/c/Deep.m3u");
    touch("a/b/c/d/TooDeep.m3u");
    touch(".hidden/Hidden.m3u");
    int k = m3u_find(root, found, PL_FILES);
    int deep = 0, toodeep = 0, hidden = 0;
    for (int i = 0; i < k; i++) {
        deep |= ends(found[i], "/a/b/c/Deep.m3u");
        toodeep |= ends(found[i], "TooDeep.m3u");
        hidden |= ends(found[i], "Hidden.m3u");
    }
    CHECK(k == 4 && deep && !toodeep && !hidden, "found %d playlists (depth 3, no hidden)", k);
    CHECK(k >= 2 && strcasecmp(found[0], found[1]) < 0, "sorted: %s first", found[0]);

    m3u_free(&m);
    char cmd[128];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    if (system(cmd) != 0)
        return 1;
    printf("%s: %d failed\n", fails ? "FAIL" : "OK", fails);
    return fails ? 1 : 0;
}
