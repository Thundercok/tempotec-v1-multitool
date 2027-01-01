#include "fold.h"
#include "playlist.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static int is_m3u(const char *name)
{
    size_t n = strlen(name);
    return (n > 4 && strcasecmp(name + n - 4, ".m3u") == 0) ||
           (n > 5 && strcasecmp(name + n - 5, ".m3u8") == 0);
}

static void walk(const char *dir, int depth, char out[][LIB_PATH], int max, int *n)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && *n < max) {
        const char *name = de->d_name;
        if (name[0] == '.')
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
            if (depth < PL_DEPTH)
                walk(path, depth + 1, out, max, n);
        } else if (is_m3u(name)) {
            memcpy(out[(*n)++], path, strlen(path) + 1);
        }
    }
    closedir(d);
}

static int cmp_path(const void *a, const void *b)
{
    return fold_cmp(a, b);
}

int m3u_find(const char *root, char out[][LIB_PATH], int max)
{
    int n = 0;
    walk(root, 0, out, max, &n);
    qsort(out, (size_t)n, LIB_PATH, cmp_path);
    return n;
}

/* Collapses "a/./b" and "a/x/../b"; a ".." above the start is dropped. */
static void normalize(char *p)
{
    char *seg[64];
    int ns = 0, abs = p[0] == '/';
    char *s = p;
    while (*s) {
        while (*s == '/')
            *s++ = '\0';
        if (!*s)
            break;
        char *start = s;
        while (*s && *s != '/')
            s++;
        if (*s)
            *s++ = '\0';
        if (strcmp(start, ".") == 0)
            continue;
        if (strcmp(start, "..") == 0) {
            if (ns)
                ns--;
            continue;
        }
        if (ns < 64)
            seg[ns++] = start;
    }
    char tmp[LIB_PATH];
    size_t k = 0;
    for (int i = 0; i < ns; i++) {
        size_t l = strlen(seg[i]);
        if (k + l + 2 >= sizeof tmp)
            break;
        if (abs || i)
            tmp[k++] = '/';
        memcpy(tmp + k, seg[i], l);
        k += l;
    }
    tmp[k] = '\0';
    memcpy(p, tmp, k + 1);
}

static int exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

/* 1 when `path` is `root` or a file under it. A prefix of another folder
 * ("/card" vs "/card2") does not count. */
static int under_root(const char *path, const char *root)
{
    size_t n;

    if (!path || !root || !root[0])
        return 0;
    n = strlen(root);
    if (strncmp(path, root, n) != 0)
        return 0;
    return path[n] == '\0' || path[n] == '/' || root[n - 1] == '/';
}

int m3u_resolve(const char *line, const char *dir, const char *root, char *out, unsigned size)
{
    char l[LIB_PATH];
    while (*line == ' ' || *line == '\t')
        line++;
    if (!*line || *line == '#' || strstr(line, "://"))
        return -1;
    snprintf(l, sizeof l, "%s", line);
    size_t n = strlen(l);
    while (n && (l[n - 1] == '\r' || l[n - 1] == ' ' || l[n - 1] == '\t'))
        l[--n] = '\0';
    if (!n)
        return -1;
    for (char *c = l; *c; c++)
        if (*c == '\\')
            *c = '/';
    char cand[LIB_PATH];
    const char *rest = l;
    int drive = ((l[0] | 0x20) >= 'a' && (l[0] | 0x20) <= 'z') && l[1] == ':';
    if (drive)
        rest = l + 2;   /* "C:/Music/x.flac": the card is not the C: drive */
    if (rest[0] == '/') {
        if (!drive && under_root(rest, root) && exists(rest)) {
            snprintf(out, size, "%s", rest);
            normalize(out);
            return under_root(out, root) ? 0 : -1;
        }
        /* An absolute path from a PC or another player: try it under the root,
         * then with leading folders dropped one at a time ("/mnt/sd/Music/..."). */
        const char *p = rest;
        while (p && *p) {
            if (snprintf(cand, sizeof cand, "%s%s", root, p) < (int)sizeof cand) {
                normalize(cand);
                if (under_root(cand, root) && exists(cand)) {
                    snprintf(out, size, "%s", cand);
                    return 0;
                }
            }
            p = strchr(p + 1, '/');
        }
        return -1;
    }
    if (snprintf(cand, sizeof cand, "%s/%s", dir, rest) >= (int)sizeof cand)
        return -1;
    normalize(cand);
    if (!under_root(cand, root))
        return -1;
    snprintf(out, size, "%s", cand);
    return 0;
}

static int valid_utf8(const unsigned char *s)
{
    while (*s) {
        int k = *s < 0x80 ? 0 : (*s & 0xE0) == 0xC0 ? 1 : (*s & 0xF0) == 0xE0 ? 2
                : (*s & 0xF8) == 0xF0 ? 3 : -1;
        if (k < 0)
            return 0;
        s++;
        for (int i = 0; i < k; i++, s++)
            if ((*s & 0xC0) != 0x80)
                return 0;
    }
    return 1;
}

static void latin1_to_utf8(const char *in, char *out, size_t size)
{
    size_t k = 0;
    for (const unsigned char *s = (const unsigned char *)in; *s && k + 3 < size; s++) {
        if (*s < 0x80) {
            out[k++] = (char)*s;
        } else {
            out[k++] = (char)(0xC0 | (*s >> 6));
            out[k++] = (char)(0x80 | (*s & 0x3F));
        }
    }
    out[k] = '\0';
}

static int add(m3u_t *m, const char *p)
{
    size_t l = strlen(p) + 1;
    if (m->used + l > m->cap) {
        size_t nc = m->cap ? m->cap * 2 : 16384;
        while (nc < m->used + l)
            nc *= 2;
        char *b = realloc(m->buf, nc);
        if (!b)
            return -1;
        m->buf = b;
        m->cap = nc;
    }
    memcpy(m->buf + m->used, p, l);
    m->off[m->n++] = (int)m->used;
    m->used += l;
    return 0;
}

int m3u_load(const char *path, const char *root, m3u_t *m)
{
    m->n = m->missing = 0;
    m->used = 0;
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    char dir[LIB_PATH];
    snprintf(dir, sizeof dir, "%s", path);
    char *sl = strrchr(dir, '/');
    if (sl)
        *sl = '\0';
    else
        snprintf(dir, sizeof dir, ".");
    char line[LIB_PATH], u8[LIB_PATH * 2], out[LIB_PATH];
    int first = 1;
    while (fgets(line, sizeof line, f) && m->n < PL_MAX) {
        char *s = line;
        if (first && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB &&
            (unsigned char)s[2] == 0xBF)
            s += 3;
        first = 0;
        s[strcspn(s, "\n")] = '\0';
        if (!valid_utf8((const unsigned char *)s)) {
            latin1_to_utf8(s, u8, sizeof u8);
            s = u8;
        }
        if (m3u_resolve(s, dir, root, out, sizeof out) != 0)
            continue;
        const char *base = strrchr(out, '/');
        if (!lib_is_audio(base ? base + 1 : out) || !exists(out)) {
            m->missing++;
            continue;
        }
        if (add(m, out) != 0)
            break;
    }
    fclose(f);
    return m->n;
}

const char *m3u_path(const m3u_t *m, int i)
{
    return i >= 0 && i < m->n ? m->buf + m->off[i] : "";
}

void m3u_free(m3u_t *m)
{
    free(m->buf);
    m->buf = NULL;
    m->used = m->cap = 0;
    m->n = 0;
}
