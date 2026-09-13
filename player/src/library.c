#include "library.h"
#include "fold.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static int by_name(const void *a, const void *b)
{
    const lib_entry_t *x = a, *y = b;
    if (x->is_dir != y->is_dir)
        return y->is_dir - x->is_dir;      /* folders first */
    return fold_cmp(x->name, y->name);
}

static int has_ext(const char *name, const char *ext)
{
    size_t n = strlen(name), e = strlen(ext);
    return n > e && strcasecmp(name + n - e, ext) == 0;
}

int lib_is_audio(const char *name)
{
    return has_ext(name, ".flac") || has_ext(name, ".mp3") || has_ext(name, ".wav") ||
           has_ext(name, ".aif") || has_ext(name, ".aiff");
}

const char *lib_codec(const char *name)
{
    return has_ext(name, ".mp3") ? "MP3" : has_ext(name, ".wav") ? "WAV" :
           has_ext(name, ".aif") || has_ext(name, ".aiff") ? "AIFF" : "FLAC";
}

int lib_is_cue(const char *name)
{
    size_t n = strlen(name);
    if (n < 5)
        return 0;
    return strcasecmp(name + n - 4, ".cue") == 0;
}

int lib_join(char *out, unsigned size, const char *dir, const char *name)
{
    int n = snprintf(out, size, "%s/%s", dir, name);
    return (n < 0 || (unsigned)n >= size) ? -1 : 0;
}

/* Folders a computer or a phone leaves on a card. */
static int is_system_dir(const char *name)
{
    static const char *const sys[] = {"System Volume Information", "$RECYCLE.BIN", "RECYCLER", "LOST.DIR"};
    for (unsigned i = 0; i < sizeof sys / sizeof sys[0]; i++)
        if (strcasecmp(name, sys[i]) == 0)
            return 1;
    return strncasecmp(name, "FOUND.", 6) == 0 && strlen(name) == 9;
}

int lib_scan(const char *dir, lib_entry_t *out, int max)
{
    DIR *d = opendir(dir);
    if (!d)
        return -1;
    int count = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        const char *name = de->d_name;
        if (name[0] == '.')
            continue;                       /* hidden, "." and ".." */
        /* The type from the folder listing saves a stat per file (FAT gives
         * it); stat only when it is unknown or a link. */
        int is_dir = de->d_type == DT_DIR;
        if (de->d_type == DT_UNKNOWN || de->d_type == DT_LNK) {
            char path[LIB_PATH];
            if (lib_join(path, sizeof path, dir, name) != 0)
                continue;
            struct stat st;
            if (stat(path, &st) != 0)
                continue;
            is_dir = S_ISDIR(st.st_mode);
        }
        if (is_dir ? is_system_dir(name) : !lib_is_audio(name) && !lib_is_cue(name))
            continue;
        if (count >= max)
            break;
        strncpy(out[count].name, name, LIB_NAME - 1);
        out[count].name[LIB_NAME - 1] = '\0';
        out[count].is_dir = is_dir;
        count++;
    }
    closedir(d);
    qsort(out, (size_t)count, sizeof out[0], by_name);
    return count;
}
