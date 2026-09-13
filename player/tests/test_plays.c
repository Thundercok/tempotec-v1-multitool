/* Host check of the play counts (plays.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "plays.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    fails += !ok;
}

static int keep(const char *path) { return strncmp(path, "/card/", 6) == 0; }

static long size_of(const char *f)
{
    struct stat s;
    return stat(f, &s) == 0 ? (long)s.st_size : -1;
}

static void put(const char *f, const char *mode, const char *text)
{
    FILE *o = fopen(f, mode);
    fputs(text, o);
    fclose(o);
}

int main(void)
{
    char dir[] = "/tmp/playsXXXXXX", f[64], path[64];
    if (!mkdtemp(dir))
        return 1;
    snprintf(f, sizeof f, "%s/plays", dir);
    plays_load(f, keep);
    check(plays_n() == 0 && plays_of("/card/a") == 0 && !plays_forget("/card/a"), "no file: nothing was played");
    check(plays_add("/card/a") == 1 && plays_add("/card/a") == 2 && plays_of("/card/a") == 2, "twice is two");
    put(f, "w", "3\t/card/a\n1\t/card/b b.flac\n7\t/else/c\nrubbish\n0\t/card/d\n4\t/card/a\n");
    plays_load(f, keep);
    check(plays_n() == 2 && plays_of("/card/a") == 4 && plays_of("/card/b b.flac") == 1,
          "a file as it was kept before; the last line of a song counts, others' lines do not");

    /* More songs than the 500 there was room for. */
    for (int i = 0; i < 3000; i++) {
        snprintf(path, sizeof path, "/card/%04d.flac", i);
        plays_add(path);
    }
    int ok = plays_n() == 3002;
    for (int i = 0; i < 3000; i++) {
        snprintf(path, sizeof path, "/card/%04d.flac", i);
        ok &= plays_of(path) == 1;
    }
    check(ok, "3000 songs, each with its count");
    long before = size_of(f);
    plays_add("/card/a");
    check(size_of(f) - before == (long)strlen("5\t/card/a\n"), "one more play is one more line, not the whole file");
    plays_load(f, keep);
    check(plays_n() == 3002 && plays_of("/card/a") == 5 && plays_of("/card/2999.flac") == 1, "and it is there after a restart");

    check(plays_forget("/card/0007.flac") && plays_of("/card/0007.flac") == 0 && plays_n() == 3001 &&
          plays_of("/card/2999.flac") == 1 && plays_of("/card/0008.flac") == 1, "a deleted song goes, the others stay");
    plays_load(f, keep);
    check(plays_n() == 3001 && plays_of("/card/0007.flac") == 0, "and stays away");

    /* The power goes in the middle of a line. */
    put(f, "a", "9\t/card/half");
    plays_load(f, keep);
    check(plays_n() == 3001 && plays_of("/card/half") == 0, "half a line is no song");
    plays_add("/card/new");
    plays_load(f, keep);
    check(plays_of("/card/new") == 1, "and the next one does not end up on it");

    /* Old lines do not pile up. */
    for (int i = 0; i < 400; i++)
        plays_add("/card/a");
    before = size_of(f);
    plays_load(f, keep);
    check(plays_of("/card/a") == 405 && size_of(f) < before, "a file full of old lines is written anew");
    unlink(f);
    rmdir(dir);
    printf(fails ? "FAILED\n" : "ALL PASS\n");
    return fails != 0;
}
