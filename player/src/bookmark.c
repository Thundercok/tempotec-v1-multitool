/*
 * bookmark.c — Per-folder podcast & DJ mix resume bookmarks (pure C99).
 */
#include "bookmark.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "settings.h"

/* The whole file: every bookmark with two full paths and its numbers. */
#define BM_FILE_MAX (V1_BM_MAX * (2 * V1_BM_PATH_MAX + 48))

void v1_bm_init(v1_bookmark_store_t *s)
{
    if (!s) return;
    memset(s, 0, sizeof *s);
}

static int path_has_unsafe(const char *p)
{
    if (!p || !p[0]) return 1;
    /* ".." as a path part only: "Live..." or "Vol.. 2" are ordinary names. */
    for (const char *q = p; (q = strstr(q, "..")) != NULL; q += 2)
        if ((q == p || q[-1] == '/') && (q[2] == '/' || q[2] == '\0'))
            return 1;
    for (const unsigned char *c = (const unsigned char *)p; *c; c++) {
        if (*c < 0x20 || *c == '\t' || *c == '\r' || *c == '\n')
            return 1;
    }
    return 0;
}

static int path_inside_root(const char *path, const char *root)
{
    if (!root || !root[0]) return 1;
    size_t rlen = strlen(root);
    while (rlen > 1 && root[rlen - 1] == '/') rlen--;
    if (strncmp(path, root, rlen) != 0) return 0;
    return path[rlen] == '/' || path[rlen] == '\0';
}

static void basename_clean(const char *path, char *out, size_t cap)
{
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!path || !path[0]) return;
    const char *end = path + strlen(path);
    while (end > path && end[-1] == '/') end--;
    const char *slash = end;
    while (slash > path && slash[-1] != '/') slash--;
    size_t len = (size_t)(end - slash);
    if (len >= cap) len = cap - 1;
    memcpy(out, slash, len);
    out[len] = '\0';
    /* Strip audio extension for cleaner track display */
    char *dot = strrchr(out, '.');
    if (dot && dot > out && strlen(dot) <= 5)
        *dot = '\0';
}

void v1_bm_folder_of(const char *track_path, char *out, size_t cap)
{
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!track_path || !track_path[0]) return;
    const char *slash = strrchr(track_path, '/');
    if (!slash || slash == track_path) {
        snprintf(out, cap, "/");
        return;
    }
    size_t len = (size_t)(slash - track_path);
    if (len >= cap) len = cap - 1;
    memcpy(out, track_path, len);
    out[len] = '\0';
}

int v1_bm_find_folder(const v1_bookmark_store_t *s, const char *folder)
{
    if (!s || !folder || !folder[0]) return -1;
    for (int i = 0; i < s->count; i++) {
        if (strcmp(s->items[i].folder, folder) == 0)
            return i;
    }
    return -1;
}

int v1_bm_set(v1_bookmark_store_t *s, const char *track_path,
              uint64_t pos_ms, int64_t updated_ts)
{
    if (!s || path_has_unsafe(track_path) || strlen(track_path) >= V1_BM_PATH_MAX)
        return -1;   /* refused, not cut: a cut path never resumes */

    char folder[V1_BM_PATH_MAX];
    v1_bm_folder_of(track_path, folder, sizeof folder);
    if (!folder[0])
        return -1;

    v1_bookmark_t entry;
    memset(&entry, 0, sizeof entry);
    snprintf(entry.folder, sizeof entry.folder, "%s", folder);
    snprintf(entry.track_path, sizeof entry.track_path, "%s", track_path);
    basename_clean(folder, entry.folder_label, sizeof entry.folder_label);
    if (!entry.folder_label[0])
        snprintf(entry.folder_label, sizeof entry.folder_label, "Root");
    basename_clean(track_path, entry.track_label, sizeof entry.track_label);
    entry.pos_ms = pos_ms;
    entry.updated_ts = updated_ts;

    int existing = v1_bm_find_folder(s, folder);
    if (existing >= 0) {
        /* Move existing slot to index 0 (MRU order) */
        if (existing > 0) {
            memmove(&s->items[1], &s->items[0], (size_t)existing * sizeof s->items[0]);
        }
        s->items[0] = entry;
        return 0;
    }

    int keep = s->count < V1_BM_MAX ? s->count : (V1_BM_MAX - 1);
    if (keep > 0) {
        memmove(&s->items[1], &s->items[0], (size_t)keep * sizeof s->items[0]);
    }
    s->items[0] = entry;
    if (s->count < V1_BM_MAX)
        s->count++;
    return 0;
}

int v1_bm_remove(v1_bookmark_store_t *s, int idx)
{
    if (!s || idx < 0 || idx >= s->count)
        return -1;
    int rem = s->count - idx - 1;
    if (rem > 0) {
        memmove(&s->items[idx], &s->items[idx + 1], (size_t)rem * sizeof s->items[0]);
    }
    s->count--;
    return 0;
}

size_t v1_bm_format(const v1_bookmark_store_t *s, char *out, size_t cap)
{
    if (!s || !out || cap == 0) return 0;
    size_t pos = 0;
    out[0] = '\0';
    for (int i = 0; i < s->count; i++) {
        const v1_bookmark_t *b = &s->items[i];
        int n = snprintf(out + pos, cap - pos, "%s\t%s\t%llu\t%lld\n",
                         b->folder, b->track_path,
                         (unsigned long long)b->pos_ms,
                         (long long)b->updated_ts);
        if (n < 0 || pos + (size_t)n >= cap)
            break;
        pos += (size_t)n;
    }
    return pos;
}

int v1_bm_parse(v1_bookmark_store_t *s, const char *text, const char *card_root)
{
    if (!s) return 0;
    v1_bm_init(s);
    if (!text || !text[0]) return 0;

    const char *p = text;
    while (*p && s->count < V1_BM_MAX) {
        char line[2 * V1_BM_PATH_MAX + 64];
        size_t len = 0;
        int cut = 0;
        while (*p && *p != '\n' && len + 1 < sizeof line)
            line[len++] = *p++;
        while (*p && *p != '\n') { p++; cut = 1; }
        if (*p == '\n') p++;
        if (cut) continue;            /* a cut line would hold a cut path */
        while (len > 0 && line[len - 1] == '\r') len--;
        line[len] = '\0';
        if (!line[0] || line[0] == '#') continue;

        char *t1 = strchr(line, '\t');
        if (!t1) continue;
        *t1 = '\0';
        char *t2 = strchr(t1 + 1, '\t');
        if (!t2) continue;
        *t2 = '\0';
        char *t3 = strchr(t2 + 1, '\t');
        if (t3) *t3 = '\0';

        const char *folder = line;
        const char *track = t1 + 1;
        uint64_t pos_ms = strtoull(t2 + 1, NULL, 10);
        int64_t updated = t3 ? strtoll(t3 + 1, NULL, 10) : 0;

        if (path_has_unsafe(folder) || path_has_unsafe(track) ||
            strlen(folder) >= V1_BM_PATH_MAX || strlen(track) >= V1_BM_PATH_MAX)
            continue;
        if (!path_inside_root(track, card_root))
            continue;

        v1_bookmark_t *e = &s->items[s->count];
        memset(e, 0, sizeof *e);
        snprintf(e->folder, sizeof e->folder, "%s", folder);
        snprintf(e->track_path, sizeof e->track_path, "%s", track);
        basename_clean(folder, e->folder_label, sizeof e->folder_label);
        if (!e->folder_label[0])
            snprintf(e->folder_label, sizeof e->folder_label, "Root");
        basename_clean(track, e->track_label, sizeof e->track_label);
        e->pos_ms = pos_ms;
        e->updated_ts = updated;
        s->count++;
    }
    return s->count;
}

int v1_bm_load_settings(v1_bookmark_store_t *s, const char *card_root)
{
    if (!s) return -1;
    v1_bm_init(s);
    char path[256];
    settings_path(path, sizeof path, "bookmarks.tsv");
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t cap = BM_FILE_MAX;
    char *buf = malloc(cap);
    if (!buf) {
        fclose(f);
        return 0;
    }
    size_t n = fread(buf, 1, cap - 1, f);
    fclose(f);
    buf[n] = '\0';
    int got = v1_bm_parse(s, buf, card_root);
    free(buf);
    return got;
}

int v1_bm_save_settings(const v1_bookmark_store_t *s)
{
    if (!s) return -1;
    char *buf = malloc(BM_FILE_MAX);
    if (!buf) return -1;
    v1_bm_format(s, buf, BM_FILE_MAX);
    int rc = settings_write("bookmarks.tsv", buf);
    free(buf);
    return rc;
}
