#include "plays.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SLACK 256                    /* old lines the file may hold */

static char name[1024];
static play_t *p;
static int n, cap;
static int *slot, nslot;             /* a hash table of numbers in p, -1: free */

uint64_t path_hash(const char *s)
{
    uint64_t h = 14695981039346656037u;
    while (*s)
        h = (h ^ (unsigned char)*s++) * 1099511628211u;
    return h;
}

/* The place of `path` in slot[]: its number there, or -1 where it would go. */
static int place(const char *path, uint64_t h)
{
    int i = (int)(h & (uint64_t)(nslot - 1));
    while (slot[i] >= 0 && (p[slot[i]].h != h || strcmp(p[slot[i]].path, path) != 0))
        i = (i + 1) & (nslot - 1);
    return i;
}

static int rehash(int want)
{
    int *s = malloc((size_t)want * sizeof *s);
    if (!s)
        return -1;
    free(slot);
    slot = s;
    nslot = want;
    for (int i = 0; i < want; i++)
        slot[i] = -1;
    for (int i = 0; i < n; i++)
        slot[place(p[i].path, p[i].h)] = i;
    return 0;
}

/* The song's entry, made with a count of 0 when it is new. */
static play_t *entry(const char *path)
{
    if (n * 2 >= nslot && rehash(nslot ? nslot * 2 : 1024) != 0)
        return NULL;
    uint64_t h = path_hash(path);
    int at = place(path, h);
    if (slot[at] >= 0)
        return &p[slot[at]];
    if (n == cap) {
        int c = cap ? cap * 2 : 512;
        play_t *q = realloc(p, (size_t)c * sizeof *q);
        if (!q)
            return NULL;
        p = q;
        cap = c;
    }
    char *own = malloc(strlen(path) + 1);
    if (!own)
        return NULL;
    strcpy(own, path);
    p[n] = (play_t){own, h, 0};
    slot[at] = n;
    return &p[n++];
}

/* All of it, through a temporary file, so a power cut leaves the old one. */
static void write_all(void)
{
    char tmp[1040];
    snprintf(tmp, sizeof tmp, "%s.tmp", name);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return;
    int ok = 1;
    for (int i = 0; i < n; i++)
        ok &= fprintf(f, "%d\t%s\n", p[i].n, p[i].path) > 0;
    ok = ok && fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = fclose(f) == 0 && ok;
    if (ok)
        (void)rename(tmp, name);
    else
        unlink(tmp);
}

void plays_load(const char *file, int (*keep)(const char *path))
{
    char line[1200];
    for (int i = 0; i < n; i++)
        free(p[i].path);
    n = 0;
    for (int i = 0; i < nslot; i++)
        slot[i] = -1;
    snprintf(name, sizeof name, "%s", file);
    FILE *f = fopen(name, "r");
    if (!f)
        return;
    int lines = 0, whole = 1;
    while (fgets(line, sizeof line, f)) {
        size_t l = strcspn(line, "\r\n");
        whole = line[l] != '\0';             /* no line end: the power went in the middle */
        line[l] = '\0';
        char *tab = strchr(line, '\t');
        int c = atoi(line);
        lines++;
        if (!whole || !tab || c <= 0 || !keep(tab + 1))
            continue;
        play_t *e = entry(tab + 1);
        if (e)
            e->n = c;
    }
    fclose(f);
    if (!whole || lines > n + SLACK)
        write_all();
}

int plays_n(void) { return n; }

const play_t *plays_at(int i) { return &p[i]; }

int plays_of(const char *path)
{
    if (!n)
        return 0;
    int i = slot[place(path, path_hash(path))];
    return i < 0 ? 0 : p[i].n;
}

int plays_add(const char *path)
{
    play_t *e = entry(path);
    if (!e)
        return 0;
    e->n++;
    FILE *f = fopen(name, "a");
    if (f) {
        fprintf(f, "%d\t%s\n", e->n, path);
        fflush(f);
        fsync(fileno(f));
        fclose(f);
    }
    return e->n;
}

int plays_forget(const char *path)
{
    if (!n)
        return 0;
    int i = slot[place(path, path_hash(path))];
    if (i < 0)
        return 0;
    free(p[i].path);
    p[i] = p[--n];
    (void)rehash(nslot);
    write_all();
    return 1;
}
