/*
 * bookmark.h — Per-folder podcast & DJ mix resume bookmarks.
 *
 * Keeps one bookmark per folder (folder path -> track path + millisecond offset)
 * stored as sanitized TSV in the player's internal flash settings directory.
 */
#ifndef PLAYER_BOOKMARK_H
#define PLAYER_BOOKMARK_H

#include <stddef.h>
#include <stdint.h>

#define V1_BM_MAX       32
#define V1_BM_PATH_MAX  512   /* as LIB_PATH: a library path always fits */
#define V1_BM_LABEL_MAX 48

typedef struct {
    char folder[V1_BM_PATH_MAX];
    char folder_label[V1_BM_LABEL_MAX];
    char track_path[V1_BM_PATH_MAX];
    char track_label[V1_BM_LABEL_MAX];
    uint64_t pos_ms;
    int64_t updated_ts;
} v1_bookmark_t;

typedef struct {
    v1_bookmark_t items[V1_BM_MAX];
    int count;
} v1_bookmark_store_t;

void v1_bm_init(v1_bookmark_store_t *s);

/* Extract parent folder from a track path (strips trailing filename). */
void v1_bm_folder_of(const char *track_path, char *out, size_t cap);

/* Upsert bookmark for the folder containing `track_path`. Moves entry to slot 0
 * (most recently updated). Returns 0 on success, -1 on invalid path. */
int v1_bm_set(v1_bookmark_store_t *s, const char *track_path,
              uint64_t pos_ms, int64_t updated_ts);

/* Find bookmark index by folder path (exact match). Returns 0..count-1 or -1. */
int v1_bm_find_folder(const v1_bookmark_store_t *s, const char *folder);

/* Remove bookmark at index `idx`. Returns 0 on success, -1 if out of range. */
int v1_bm_remove(v1_bookmark_store_t *s, int idx);

/* Serialize store to TSV text buffer. Returns bytes written (excluding NUL). */
size_t v1_bm_format(const v1_bookmark_store_t *s, char *out, size_t cap);

/* Parse TSV text into store (clears existing items first). Returns count loaded. */
int v1_bm_parse(v1_bookmark_store_t *s, const char *text, const char *card_root);

/* Load / save using settings_path("bookmarks.tsv") and settings_write(). */
int v1_bm_load_settings(v1_bookmark_store_t *s, const char *card_root);
int v1_bm_save_settings(const v1_bookmark_store_t *s);

#endif /* PLAYER_BOOKMARK_H */
