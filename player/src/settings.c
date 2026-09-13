#include "settings.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *dir = "/usr/data/player";

void settings_set_dir(const char *d)
{
    dir = d;
}

static void path_of(char *out, unsigned size)
{
    snprintf(out, size, "%s/volume", dir);
}

/* Writes `text` to dir/name through a temporary file and a rename, so a power
 * cut leaves the old file rather than a half-written one. */
static int write_atomic(const char *name, const char *text)
{
    char p[1024], tmp[1040];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    mkdir(dir, 0755);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return -1;
    /* On flash before the rename: else a power cut can leave an empty file. */
    int ok = fputs(text, f) >= 0 && fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = (fclose(f) == 0) && ok;
    return ok && rename(tmp, p) == 0 ? 0 : -1;
}

int settings_write(const char *name, const char *text)
{
    return write_atomic(name, text);
}

void settings_path(char *out, unsigned size, const char *name)
{
    snprintf(out, size, "%s/%s", dir, name);
}

int settings_load_int(const char *name, int def)
{
    char p[1024];
    settings_path(p, sizeof p, name);
    FILE *f = fopen(p, "r");
    if (!f)
        return def;
    int v;
    int n = fscanf(f, "%d", &v);
    fclose(f);
    return n == 1 ? v : def;
}

int settings_save_int(const char *name, int v)
{
    char line[32];
    snprintf(line, sizeof line, "%d\n", v);
    return write_atomic(name, line);
}

int settings_save_last(const char *path)
{
    char line[1100];
    snprintf(line, sizeof line, "%s\n", path);
    return write_atomic("last", line);
}

int settings_load_last(char *out, unsigned size)
{
    char p[1024];
    snprintf(p, sizeof p, "%s/last", dir);
    FILE *f = fopen(p, "r");
    if (!f)
        return -1;
    int ok = fgets(out, (int)size, f) != NULL;
    fclose(f);
    if (!ok)
        return -1;
    out[strcspn(out, "\r\n")] = '\0';
    return out[0] ? 0 : -1;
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
    int ok = fprintf(f, "%d\n", v) > 0 && fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = (fclose(f) == 0) && ok;
    /* Rename, so a power cut leaves the old value rather than a half-written file. */
    return ok && rename(tmp, p) == 0 ? 0 : -1;
}
