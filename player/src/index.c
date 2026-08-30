#include "index.h"

#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif

#include "library.h"
#include "settings.h"
#include "tags.h"

#define MAX_DEPTH 12

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t thread;
static int started, busy, seen;
static idx_t *pending;           /* made by the thread, not yet taken */
static idx_t held;               /* the main thread's */
static char scan_root[LIB_PATH];

/* ---- one track: the four strings in one block ---- */

static int add_track(idx_t *x, int *cap, const char *path, const char *artist,
                     const char *album, const char *title, long long size, long mtime)
{
    if (x->n >= IDX_MAX)
        return -1;
    if (x->n == *cap) {
        int nc = *cap ? *cap * 2 : 512;
        idx_track_t *t = realloc(x->t, (size_t)nc * sizeof *t);
        if (!t)
            return -1;
        x->t = t;
        *cap = nc;
    }
    size_t lp = strlen(path) + 1, la = strlen(artist) + 1, lb = strlen(album) + 1, lt = strlen(title) + 1;
    char *m = malloc(lp + la + lb + lt);
    if (!m)
        return -1;
    idx_track_t *t = &x->t[x->n++];
    t->path = memcpy(m, path, lp);
    t->artist = memcpy(m + lp, artist, la);
    t->album = memcpy(m + lp + la, album, lb);
    t->title = memcpy(m + lp + la + lb, title, lt);
    t->size = size;
    t->mtime = mtime;
    return 0;
}

static void free_index(idx_t *x)
{
    for (int i = 0; i < x->n; i++)
        free(x->t[i].path);
    free(x->t);
    x->t = NULL;
    x->n = 0;
}

static int by_path(const void *a, const void *b)
{
    return strcmp(((const idx_track_t *)a)->path, ((const idx_track_t *)b)->path);
}

static const idx_track_t *find(const idx_t *x, const char *path)
{
    idx_track_t key;
    key.path = (char *)path;
    return x->n ? bsearch(&key, x->t, (size_t)x->n, sizeof key, by_path) : NULL;
}

/* ---- the cache file: size, mtime, path, artist, album, title; tab separated ---- */

static void load_cache(idx_t *x)
{
    char p[LIB_PATH + 32];
    settings_path(p, sizeof p, "index");
    FILE *f = fopen(p, "r");
    if (!f)
        return;
    int cap = 0;
    static char line[LIB_PATH + 4 * TAG_MAX + 64];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = '\0';
        char *fld[6];
        int k = 0;
        char *s = line;
        while (k < 6) {
            fld[k++] = s;
            char *tab = strchr(s, '\t');
            if (!tab)
                break;
            *tab = '\0';
            s = tab + 1;
        }
        if (k != 6 || !fld[2][0])
            continue;
        add_track(x, &cap, fld[2], fld[3], fld[4], fld[5], atoll(fld[0]), atol(fld[1]));
    }
    fclose(f);
    qsort(x->t, (size_t)x->n, sizeof x->t[0], by_path);
}

static void save_cache(const idx_t *x)
{
    char p[LIB_PATH + 32], tmp[LIB_PATH + 40];
    settings_path(p, sizeof p, "index");
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return;
    for (int i = 0; i < x->n; i++) {
        const idx_track_t *t = &x->t[i];
        fprintf(f, "%lld\t%ld\t%s\t%s\t%s\t%s\n", t->size, t->mtime, t->path, t->artist,
                t->album, t->title);
    }
    if (fclose(f) == 0)
        rename(tmp, p);
    else
        remove(tmp);
}

/* ---- the scan ---- */

/* Tabs and line ends would break the cache file. */
static void clean(char *s)
{
    for (; *s; s++)
        if (*s == '\t' || *s == '\n' || *s == '\r')
            *s = ' ';
}

/* Copies at most size-1 bytes without cutting a UTF-8 character. */
static void copy_utf8(char *out, size_t size, const char *s)
{
    size_t n = strlen(s);
    if (n >= size) {
        n = size - 1;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80)
            n--;
    }
    memcpy(out, s, n);
    out[n] = '\0';
}

/* Artist and title for a file: its tags, else "Artist - Title" from the
 * name, else the name. */
static void resolve(const char *path, tags_t *t)
{
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    char name[LIB_PATH];
    snprintf(name, sizeof name, "%s", base);
    char *dot = strrchr(name, '.');
    if (dot && dot != name)
        *dot = '\0';
    char *sep = strstr(name, " - ");
    const char *ttl = name;
    if (sep) {
        *sep = '\0';
        int digits = 1;
        for (const char *q = name; *q; q++)
            if (*q < '0' || *q > '9')
                digits = 0;
        if (!digits && !t->artist[0])
            copy_utf8(t->artist, sizeof t->artist, name);
        ttl = sep + 3;
    }
    if (!t->title[0])
        copy_utf8(t->title, sizeof t->title, ttl);
    if (!t->artist[0])
        snprintf(t->artist, sizeof t->artist, "Unknown artist");
    if (!t->album[0])
        snprintf(t->album, sizeof t->album, "Unknown album");
    clean(t->artist);
    clean(t->album);
    clean(t->title);
}

typedef struct {
    idx_t out;
    int cap, changed;
    const idx_t *cache;
} scan_t;

static void walk(scan_t *s, const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        const char *name = de->d_name;
        if (name[0] == '.' || strchr(name, '\t') || strchr(name, '\n'))
            continue;
        char path[LIB_PATH];
        if (lib_join(path, sizeof path, dir, name) != 0)
            continue;
        int is_dir = de->d_type == DT_DIR;
        if (de->d_type == DT_UNKNOWN || de->d_type == DT_LNK) {
            struct stat st;
            if (stat(path, &st) != 0)
                continue;
            is_dir = S_ISDIR(st.st_mode);
        }
        if (is_dir) {
            if (depth < MAX_DEPTH)
                walk(s, path, depth + 1);
            continue;
        }
        if (!lib_is_audio(name))
            continue;
        pthread_mutex_lock(&mu);
        seen++;
        pthread_mutex_unlock(&mu);
        /* A file already in the cache keeps its tags without a stat: on FAT
         * each stat searches the whole folder, which took ~15 s for 2171
         * files on the V1. So a file whose tags change in place keeps the
         * old ones until it is renamed or the "index" file is deleted. */
        const idx_track_t *c = find(s->cache, path);
        if (c) {
            add_track(&s->out, &s->cap, path, c->artist, c->album, c->title, c->size, c->mtime);
            continue;
        }
        struct stat st;
        if (stat(path, &st) != 0)
            continue;
        tags_t t;
        memset(&t, 0, sizeof t);
        tags_read(path, &t);
        resolve(path, &t);
        add_track(&s->out, &s->cap, path, t.artist, t.album, t.title, (long long)st.st_size,
                  (long)st.st_mtime);
        s->changed = 1;
    }
    closedir(d);
}

static void publish(idx_t *x)
{
    idx_t *p = malloc(sizeof *p);
    if (!p) {
        free_index(x);
        return;
    }
    *p = *x;
    pthread_mutex_lock(&mu);
    if (pending) {          /* never taken: drop it */
        free_index(pending);
        free(pending);
    }
    pending = p;
    pthread_mutex_unlock(&mu);
}

static void *run(void *arg)
{
    (void)arg;
#ifdef __linux__
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);   /* behind playback */
#endif
    /* 1. The cached list, shown while the card is checked. */
    idx_t *cache = calloc(1, sizeof *cache);
    if (cache)
        load_cache(cache);
    int from_cache = cache && cache->n > 0;
    if (from_cache) {
        /* The main thread may take it; it frees it only when it takes the
         * next one, which is published after the last lookup below. */
        idx_t copy = *cache;
        publish(&copy);
    }

    /* 2. Walk the card; reuse cached tags of unchanged files. */
    scan_t s;
    memset(&s, 0, sizeof s);
    idx_t empty = {NULL, 0};
    s.cache = cache ? cache : &empty;
    walk(&s, scan_root, 0);
    qsort(s.out.t, (size_t)s.out.n, sizeof s.out.t[0], by_path);
    if (s.changed || !cache || s.out.n != cache->n)
        save_cache(&s.out);
    if (!from_cache && cache)
        free_index(cache);   /* never published: still ours */
    free(cache);             /* the struct only; the published copy owns the data */
    publish(&s.out);

    pthread_mutex_lock(&mu);
    busy = 0;
    pthread_mutex_unlock(&mu);
    return NULL;
}

void index_start(const char *root)
{
    if (started)
        return;
    started = 1;
    snprintf(scan_root, sizeof scan_root, "%s", root);
    busy = 1;
    seen = 0;
    if (pthread_create(&thread, NULL, run, NULL) != 0) {
        busy = 0;
        started = 0;
    }
}

int index_poll(void)
{
    pthread_mutex_lock(&mu);
    idx_t *p = pending;
    pending = NULL;
    pthread_mutex_unlock(&mu);
    if (!p)
        return 0;
    free_index(&held);
    held = *p;
    free(p);
    return 1;
}

const idx_t *index_get(void)
{
    return &held;
}

int index_busy(void)
{
    pthread_mutex_lock(&mu);
    int b = busy;
    pthread_mutex_unlock(&mu);
    return b;
}

int index_seen(void)
{
    pthread_mutex_lock(&mu);
    int n = seen;
    pthread_mutex_unlock(&mu);
    return n;
}

void index_wait(void)
{
    if (started) {
        pthread_join(thread, NULL);
        started = 0;   /* a later index_start scans again */
    }
}
