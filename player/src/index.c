#include "index.h"

#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif

#include "library.h"
#include "settings.h"
#include "tags.h"

#define MAX_DEPTH 12
#define CACHE_VERSION "#player-index 4"   /* 3: track and disc numbers; 4: album artist, genre */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t thread;
static int started, busy, seen;
static idx_t *pending;           /* made by the thread, not yet taken */
static unsigned generation;
static idx_t held;               /* the main thread's */
/* 1 while held is the cached list that the scan thread still looks up in:
 * the main thread must not free or move its entries until the next publish. */
static int pending_shared, held_shared;
static char scan_root[LIB_PATH];
static pthread_cond_t scan_wake = PTHREAD_COND_INITIALIZER;
static int playing;

/* Share repeated tags across tracks. Paths and titles remain in one allocation
 * per track so removing a track does not invalidate another track's path. */
#define WORD_BUCKETS 1024
struct idx_word { struct idx_word *next; unsigned hash; char text[]; };
struct idx_strings { struct idx_word *bucket[WORD_BUCKETS]; };

static char *intern(idx_t *x, const char *s)
{
    if (!x->strings && !(x->strings = calloc(1, sizeof *x->strings)))
        return NULL;
    unsigned h = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
        h = (h ^ *p) * 16777619u;
    unsigned b = h % WORD_BUCKETS;
    for (struct idx_word *w = x->strings->bucket[b]; w; w = w->next)
        if (w->hash == h && strcmp(w->text, s) == 0)
            return w->text;
    struct idx_word *w = malloc(sizeof *w + strlen(s) + 1);
    if (!w)
        return NULL;
    w->hash = h;
    strcpy(w->text, s);
    w->next = x->strings->bucket[b];
    x->strings->bucket[b] = w;
    return w->text;
}

static int add_track(idx_t *x, int *cap, const char *path, const char *artist,
                     const char *album, const char *title, const char *albumartist,
                     const char *genre, long long size, long mtime, int track, int disc)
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
    size_t lp = strlen(path) + 1, lt = strlen(title) + 1;
    char *a = intern(x, artist), *b = intern(x, album);
    char *aa = intern(x, albumartist), *g = intern(x, genre);
    if (!a || !b || !aa || !g)
        return -1;
    char *m = malloc(lp + lt);
    if (!m)
        return -1;
    idx_track_t *t = &x->t[x->n++];
    t->path = memcpy(m, path, lp);
    t->artist = a;
    t->album = b;
    t->title = memcpy(m + lp, title, lt);
    t->albumartist = aa;
    t->genre = g;
    t->size = size;
    t->mtime = mtime;
    t->track = track;
    t->disc = disc;
    return 0;
}

static void free_index(idx_t *x)
{
    for (int i = 0; i < x->n; i++)
        free(x->t[i].path);
    free(x->t);
    if (x->strings) {
        for (int i = 0; i < WORD_BUCKETS; i++) {
            struct idx_word *w = x->strings->bucket[i];
            while (w) {
                struct idx_word *next = w->next;
                free(w);
                w = next;
            }
        }
        free(x->strings);
    }
    x->strings = NULL;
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

/* ---- the cache file: size, mtime, track, disc, path, artist, album, title,
 * album artist, genre; tab separated ---- */

static void load_cache(idx_t *x)
{
    char p[LIB_PATH + 32];
    settings_path(p, sizeof p, "index");
    FILE *f = fopen(p, "r");
    if (!f)
        return;
    int cap = 0;
    static char line[LIB_PATH + 6 * TAG_MAX + 64];
    /* An older cache (no version line, tags cut at 96 bytes) is read again. */
    if (!fgets(line, sizeof line, f) || strcmp(line, CACHE_VERSION "\n") != 0) {
        fclose(f);
        return;
    }
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = '\0';
        char *fld[10];
        int k = 0;
        char *s = line;
        while (k < 10) {
            fld[k++] = s;
            char *tab = strchr(s, '\t');
            if (!tab)
                break;
            *tab = '\0';
            s = tab + 1;
        }
        if (k != 10 || !fld[4][0])
            continue;
        add_track(x, &cap, fld[4], fld[5], fld[6], fld[7], fld[8], fld[9], atoll(fld[0]),
                  atol(fld[1]), atoi(fld[2]), atoi(fld[3]));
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
    fprintf(f, "%s\n", CACHE_VERSION);
    for (int i = 0; i < x->n; i++) {
        const idx_track_t *t = &x->t[i];
        fprintf(f, "%lld\t%ld\t%d\t%d\t%s\t%s\t%s\t%s\t%s\t%s\n", t->size, t->mtime, t->track,
                t->disc, t->path, t->artist, t->album, t->title, t->albumartist, t->genre);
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
    clean(t->albumartist);
    clean(t->genre);
}

typedef struct {
    idx_t out;
    int cap, changed, batch;
    const idx_t *cache;
} scan_t;

/* Short, interruptible pauses keep card reads and tag parsing behind audio. */
static void scan_yield(scan_t *s, int fresh)
{
    if (++s->batch < (fresh ? 2 : 24))
        return;
    s->batch = 0;
    pthread_mutex_lock(&mu);
    if (playing) {
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_nsec += 12000000L;
        if (until.tv_nsec >= 1000000000L) {
            until.tv_sec++;
            until.tv_nsec -= 1000000000L;
        }
        pthread_cond_timedwait(&scan_wake, &mu, &until);
    }
    pthread_mutex_unlock(&mu);
}

void index_set_playing(int value)
{
    pthread_mutex_lock(&mu);
    if (playing != !!value) {
        playing = !!value;
        pthread_cond_broadcast(&scan_wake);
    }
    pthread_mutex_unlock(&mu);
}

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
            add_track(&s->out, &s->cap, path, c->artist, c->album, c->title, c->albumartist,
                      c->genre, c->size, c->mtime, c->track, c->disc);
            scan_yield(s, 0);
            continue;
        }
        scan_yield(s, 1);
        struct stat st;
        if (stat(path, &st) != 0)
            continue;
        tags_t t;
        memset(&t, 0, sizeof t);
        tags_read(path, &t);
        resolve(path, &t);
        add_track(&s->out, &s->cap, path, t.artist, t.album, t.title, t.albumartist, t.genre,
                  (long long)st.st_size, (long)st.st_mtime, t.track, t.disc);
        s->changed = 1;
    }
    closedir(d);
}

static int publish(idx_t *x, int shared)
{
    idx_t *p = malloc(sizeof *p);
    if (!p) {
        if (!shared)
            free_index(x);
        return -1;
    }
    *p = *x;
    pthread_mutex_lock(&mu);
    if (pending) {          /* never taken: drop it */
        free_index(pending);
        free(pending);
    }
    pending = p;
    pending_shared = shared;
    pthread_mutex_unlock(&mu);
    return 0;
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
        if (publish(&copy, 1) != 0)
            from_cache = 0;  /* the scan still owns the cache */
    }

    /* 2. Walk the card; reuse cached tags of unchanged files. */
    scan_t s;
    memset(&s, 0, sizeof s);
    idx_t empty = {0};
    s.cache = cache ? cache : &empty;
    walk(&s, scan_root, 0);
    qsort(s.out.t, (size_t)s.out.n, sizeof s.out.t[0], by_path);
    if (s.changed || !cache || s.out.n != cache->n)
        save_cache(&s.out);
    if (!from_cache && cache)
        free_index(cache);   /* never published: still ours */
    free(cache);             /* the struct only; the published copy owns the data */
    publish(&s.out, 0);

    pthread_mutex_lock(&mu);
    busy = 0;
    pthread_mutex_unlock(&mu);
    return NULL;
}

/* A start while a scan runs is kept and done when that scan ends, so
 * changes made during it (USB storage) are still read. */
static int again;
static char again_root[LIB_PATH];

static int scanning(void)
{
    pthread_mutex_lock(&mu);
    int b = busy;
    pthread_mutex_unlock(&mu);
    return b;
}

void index_reread(const char *root)
{
    char p[LIB_PATH + 32];
    settings_path(p, sizeof p, "index");
    unlink(p);
    index_start(root);
}

void index_start(const char *root)
{
    if (started && scanning()) {
        snprintf(again_root, sizeof again_root, "%s", root);
        again = 1;
        return;
    }
    if (started) {             /* the last scan has ended: take its thread */
        pthread_join(thread, NULL);
        started = 0;
    }
    again = 0;
    started = 1;
    snprintf(scan_root, sizeof scan_root, "%s", root);
    pthread_mutex_lock(&mu);
    busy = 1;
    seen = 0;
    pthread_mutex_unlock(&mu);
    if (pthread_create(&thread, NULL, run, NULL) != 0) {
        pthread_mutex_lock(&mu);
        busy = 0;
        pthread_mutex_unlock(&mu);
        started = 0;
    }
}

int index_poll(void)
{
    pthread_mutex_lock(&mu);
    idx_t *p = pending;
    int sh = pending_shared;
    pending = NULL;
    pthread_mutex_unlock(&mu);
    if (again && !scanning())
        index_start(again_root);
    if (!p)
        return 0;
    free_index(&held);
    held = *p;
    generation++;
    held_shared = sh;
    free(p);
    return 1;
}

unsigned index_generation(void) { return generation; }

const idx_t *index_get(void)
{
    return &held;
}

const idx_track_t *index_find(const char *path)
{
    return find(&held, path);
}

int index_forget(const char *path)
{
    if (held_shared)
        return 0;   /* the scan thread reads this array; the final list leaves deleted files out */
    for (int i = 0; i < held.n; i++) {
        if (strcmp(held.t[i].path, path) == 0) {
            free(held.t[i].path);
            memmove(&held.t[i], &held.t[i + 1], (size_t)(held.n - i - 1) * sizeof held.t[0]);
            held.n--;
            generation++;
            return 1;
        }
    }
    return 0;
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
    while (started) {
        pthread_join(thread, NULL);
        started = 0;   /* a later index_start scans again */
        if (again)
            index_start(again_root);
    }
}

/* ---- artist names ---- */

static const char *const whole_names[] = {
    "Earth, Wind & Fire", "Crosby, Stills, Nash & Young", "Crosby, Stills & Nash",
    "Tyler, The Creator", "Black Country, New Road", "Simon & Garfunkel",
    "Hall & Oates", "Florence & The Machine", "Mumford & Sons", "Of Monsters and Men",
    "Belle & Sebastian", "Chase & Status", "Above & Beyond", "Years & Years",
    "Peter, Paul and Mary", "Emerson, Lake & Palmer", "Angus & Julia Stone",
    "CAROLE & TUESDAY", "MYTH & ROID", "Mats & My",
};

static int starts_ci(const char *s, const char *w)
{
    return strncasecmp(s, w, strlen(w)) == 0;
}

/* Code points in s[a..b). */
static int cp_count(const char *s, int a, int b)
{
    int n = 0;
    for (int i = a; i < b; i++)
        if (((unsigned char)s[i] & 0xC0) != 0x80 && s[i] != ' ')
            n++;
    return n;
}

static void emit(char out[][ARTIST_NAME], int *n, int max, const char *s, int a, int b)
{
    while (a < b && (s[a] == ' ' || s[a] == '\t'))
        a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t'))
        b--;
    if (b <= a || *n >= max)
        return;
    char t[ARTIST_NAME];
    int len = b - a < ARTIST_NAME - 1 ? b - a : ARTIST_NAME - 1;
    while (len > 0 && len < b - a && ((unsigned char)s[a + len] & 0xC0) == 0x80)
        len--;   /* do not cut a character */
    memcpy(t, s + a, (size_t)len);
    t[len] = '\0';
    for (int i = 0; i < *n; i++)
        if (strcasecmp(out[i], t) == 0)
            return;
    memcpy(out[(*n)++], t, (size_t)len + 1);
}

int artist_split(const char *src, char out[][ARTIST_NAME], int max)
{
    /* "A (feat. B)" -> "A  feat. B": the bracket only wraps the guests. */
    char s[TAG_MAX];
    snprintf(s, sizeof s, "%s", src);
    for (char *p = s; *p; p++) {
        if ((*p == '(' || *p == '[') && (starts_ci(p + 1, "feat") || starts_ci(p + 1, "ft.") ||
                                         starts_ci(p + 1, "with "))) {
            char close = *p == '(' ? ')' : ']';
            *p = ' ';
            char *c = strchr(p, close);
            if (c)
                *c = ' ';
        }
    }
    int n = 0, start = 0, depth = 0, len = (int)strlen(s);
    for (int i = 0; i <= len;) {
        if (i == start) {   /* a band name with a separator in it */
            while (s[i] == ' ')
                i++;
            start = i;
            int hit = 0;
            for (size_t k = 0; k < sizeof whole_names / sizeof whole_names[0]; k++) {
                size_t wl = strlen(whole_names[k]);
                if (starts_ci(s + i, whole_names[k])) {
                    i += (int)wl;
                    hit = 1;
                    break;
                }
            }
            if (hit)
                continue;
        }
        char c = s[i];
        if (c == '\0') {
            emit(out, &n, max, s, start, i);
            break;
        }
        if (c == '(' || c == '[') {
            depth++;
            i++;
            continue;
        }
        if ((c == ')' || c == ']') && depth > 0) {
            depth--;
            i++;
            continue;
        }
        int skip = 0;   /* length of a separator at i, 0 if none */
        if (depth == 0) {
            if (c == '&' || c == ';')
                skip = 1;
            else if (c == ',') {
                const char *q = s + i + 1;
                while (*q == ' ')
                    q++;
                if (!(starts_ci(q, "jr") || starts_ci(q, "sr")) ||
                    (q[2] && q[2] != '.' && q[2] != ' ' && q[2] != ',' && q[2] != '&'))
                    skip = 1;
            } else if (starts_ci(s + i, "\xE3\x80\x81") || starts_ci(s + i, "\xEF\xBC\x8C"))
                skip = 3;   /* the CJK commas */
            else if (c == '/') {
                /* "A / B" always; "A/B" when both sides are 3+ characters. */
                int e = i + 1;
                while (s[e] && s[e] != '/' && s[e] != '&' && s[e] != ',')
                    e++;
                if ((i > 0 && s[i - 1] == ' ') || (cp_count(s, start, i) >= 3 && cp_count(s, i + 1, e) >= 3))
                    skip = 1;
            } else if (c == ' ') {
                static const char *const words[] = {" feat. ", " feat ", " ft. ", " ft ",
                                                    " featuring ", " vs. ", " vs "};
                for (size_t k = 0; k < sizeof words / sizeof words[0] && !skip; k++)
                    if (starts_ci(s + i, words[k]))
                        skip = (int)strlen(words[k]);
                if (!skip && strncmp(s + i, " x ", 3) == 0)
                    skip = 3;   /* lower-case only: "Lil Nas X" stays */
            }
        }
        if (skip) {
            emit(out, &n, max, s, start, i);
            i += skip;
            start = i;
            continue;
        }
        i++;
    }
    return n;
}
