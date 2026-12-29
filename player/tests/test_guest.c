/* Programs that get the screen for a while (src/guest.c), played by shell scripts. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>

#include "../src/guest.h"

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static void put(const char *p, const char *b)
{
    char t[64];
    snprintf(t, sizeof t, "%s.new", p);
    FILE *f = fopen(t, "w");
    if (f)
        fputs(b, f), fclose(f);
    chmod(t, 0755);
    rename(t, p);
}
static int has(const char *p, const char *w)
{
    char b[512];
    FILE *f = fopen(p, "r");
    size_t n = f ? fread(b, 1, sizeof b - 1, f) : 0;
    if (f)
        fclose(f);
    b[n] = 0;
    return strstr(b, w) != NULL;
}
static int ticks, stop_at, replace_at;
static int tick(void)
{
    if (++ticks == replace_at)
        put("p", "#!/bin/sh\necho second\n");
    return stop_at && ticks >= stop_at;
}
static int run(const char *script, const char *watch)
{
    char *a[] = {"./p", "it's one arg", NULL};
    put("p", script);
    ticks = 0;
    return guest_run(a, "log", watch, tick);
}

int main(void)
{
    char dir[] = "/tmp/guestXXXXXX", why[64], *no[] = {"./none", NULL};
    if (!mkdtemp(dir) || chdir(dir) != 0)
        return 1;
    int keep = open("/dev/null", O_RDONLY);
    dup2(keep, 9);
    OK(run("#!/bin/sh\necho \"<$1>\"\nexit 0\n", NULL) == 0 && has("log", "<it's one arg>"), "runs, its words are kept, arguments whole");
    OK(run("#!/bin/sh\nexit 3\n", NULL) == 3 && !has("log", "<"), "its exit code; the log starts anew");
    OK(GUEST_CRASH(run("#!/bin/sh\nkill -SEGV $$\n", NULL)) && strstr(guest_why(-111), "memory"), "a crash is told from an end");
    OK(guest_run(no, "log", NULL, NULL) == GUEST_FAILED, "not there");
    OK(run("#!/bin/sh\n[ -e /dev/fd/9 ] && echo open || echo shut\n", NULL) == 0 && has("log", "shut"), "it gets none of the player's files");
    stop_at = 4;
    time_t t = time(NULL);
    OK(run("#!/bin/sh\nsleep 30\n", NULL) == GUEST_STOPPED && time(NULL) - t < 3, "stopped");
    t = time(NULL);
    OK(run("#!/bin/sh\ntrap '' TERM\nwhile :; do sleep 1; done\n", NULL) == GUEST_STOPPED && time(NULL) - t < 5, "also when it will not listen");
    stop_at = 0, replace_at = 3;
    OK(run("#!/bin/sh\necho first\nsleep 30\n", "p") == GUEST_NEWER, "a newer one is there");
    replace_at = 0;
    char *a[] = {"./p", NULL};
    OK(guest_run(a, "log", "p", tick) == 0 && has("log", "second"), "and runs");
    OK(doom_check("./none", "w", why, sizeof why) == -1 && strstr(why, "not installed"), "no Doom");
    OK(doom_check("./p", "w", why, sizeof why) == -1 && strstr(why, "doom1.wad in"), "no game file");
    put("w", "PWAD....");
    OK(doom_check("./p", "w", why, sizeof why) == -1 && strstr(why, "damaged"), "another file");
    put("w", "IWAD....");
    OK(doom_check("./p", "w", why, sizeof why) == 0, "all there");
    unlink("w"), unlink("p"), unlink("log");
    if (chdir("/") == 0)
        rmdir(dir);
    printf("guest: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
