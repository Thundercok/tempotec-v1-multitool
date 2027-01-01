/* Ratings: save, load, clear, reject bad values. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ratings.h"
#include "settings.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

int main(void)
{
    char dir[] = "/tmp/v1-ratings-XXXXXX";
    if (!mkdtemp(dir)) {
        perror("mkdtemp");
        return 1;
    }
    settings_set_dir(dir);
    ratings_load();
    check(rating_get("/card/a.flac") == 0, "unrated is 0");
    check(rating_set("/card/a.flac", 4) == 0 && rating_get("/card/a.flac") == 4, "set 4");
    check(rating_set("/card/b.flac", 5) == 0 && rating_get("/card/b.flac") == 5, "set 5");
    check(rating_set("/card/a.flac", 2) == 0 && rating_get("/card/a.flac") == 2, "change to 2");
    ratings_load();
    check(rating_get("/card/a.flac") == 2 && rating_get("/card/b.flac") == 5, "survive a reload");
    ratings_forget("/card/a.flac");
    check(rating_get("/card/a.flac") == 0 && rating_get("/card/b.flac") == 5, "forget one");
    check(rating_set("/card/b.flac", 0) == 0 && rating_get("/card/b.flac") == 0, "clear with 0");
    check(rating_set("/card/c.flac", 6) != 0, "reject 6");
    check(rating_set("bad\tpath", 3) != 0, "reject a tab in the path");
    return fails ? 1 : 0;
}
