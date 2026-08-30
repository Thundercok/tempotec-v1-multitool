#include "settings.h"

#include <stdio.h>
#include <sys/stat.h>

static const char *dir = "/usr/data/player";

void settings_set_dir(const char *d)
{
    dir = d;
}

static void path_of(char *out, unsigned size)
{
    snprintf(out, size, "%s/volume", dir);
}

int settings_load_volume(int *v)
{
    char p[256];
    path_of(p, sizeof p);
    FILE *f = fopen(p, "r");
    if (!f)
        return -1;
    int n = fscanf(f, "%d", v);
    fclose(f);
    return n == 1 ? 0 : -1;
}

int settings_save_volume(int v)
{
    char p[256], tmp[260];
    path_of(p, sizeof p);
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    mkdir(dir, 0755);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return -1;
    int ok = fprintf(f, "%d\n", v) > 0;
    ok = (fclose(f) == 0) && ok;
    /* Rename, so a power cut leaves the old value rather than a half-written file. */
    return ok && rename(tmp, p) == 0 ? 0 : -1;
}
