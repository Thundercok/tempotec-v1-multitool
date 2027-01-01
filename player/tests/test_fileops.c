/* Card file operations: copy, refuse overwrite, move, mkdir, stay on the card. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "fileops.h"
#include "settings.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

static void put(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

static int same(const char *path, const char *text)
{
    char buf[64] = "";
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    if (!fgets(buf, sizeof buf, f))
        buf[0] = '\0';
    fclose(f);
    return strcmp(buf, text) == 0;
}

static void run_copy(void)
{
    for (int i = 0; i < 10000; i++) {
        fo_progress_t p = fo_progress();
        if (p.state != FO_COPYING && p.state != FO_ROLLING_BACK)
            return;
        fo_copy_tick();
    }
}

int main(void)
{
    char settings[] = "/tmp/v1-fileops-set-XXXXXX";
    char root[] = "/tmp/v1-fileops-card-XXXXXX";
    char src[256], dst[256], other[256], folder[256];
    if (!mkdtemp(settings) || !mkdtemp(root)) {
        perror("mkdtemp");
        return 1;
    }
    settings_set_dir(settings);
    snprintf(src, sizeof src, "%s/song.flac", root);
    snprintf(dst, sizeof dst, "%s/copy.flac", root);
    snprintf(other, sizeof other, "%s/moved.flac", root);
    snprintf(folder, sizeof folder, "%s/Album", root);
    put(src, "flac-bytes\n");

    check(fo_init(root) == 0, "no pending copy");
    check(fo_copy_begin(root, src, dst) == 0, "copy starts");
    run_copy();
    check(fo_progress().state == FO_DONE && same(dst, "flac-bytes\n") && same(src, "flac-bytes\n"),
          "copy writes the destination and keeps the source");
    check(fo_copy_begin(root, src, dst) != 0, "does not replace an existing name");
    check(fo_move(root, dst, other) == 0 && same(other, "flac-bytes\n") && access(dst, F_OK) != 0,
          "move renames");
    check(fo_mkdir(root, folder) == 0, "mkdir");
    check(fo_copy_begin(root, src, "/tmp/outside.flac") != 0, "rejects a destination off the card");
    check(fo_move(root, src, other) != 0, "move refuses an existing name");
    return fails ? 1 : 0;
}
