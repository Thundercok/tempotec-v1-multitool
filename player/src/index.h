/* Card index for Artists and Albums: every FLAC and MP3 under the root with
 * its artist, album and title. A background thread builds it. It is cached
 * in the settings folder (file "index"), so a start only reads the tags of
 * new files, and the cached list shows at once. Delete "index" to re-read
 * every file. */
#ifndef PLAYER_INDEX_H
#define PLAYER_INDEX_H

#define IDX_MAX 20000

typedef struct {
    char *path, *artist, *album, *title;   /* never empty: "Unknown ..." fallbacks */
    long long size;
    long mtime;
} idx_track_t;

typedef struct {
    idx_track_t *t;
    int n;
} idx_t;

/* Starts the scan of `root` once; later calls do nothing. */
void index_start(const char *root);
/* Main thread: takes a newer index if the thread has one. Returns 1 then. */
int index_poll(void);
/* The index the main thread holds (n = 0 before the first one). */
const idx_t *index_get(void);
int index_busy(void);       /* 1 while the thread scans */
int index_seen(void);       /* files looked at so far in this scan */
void index_wait(void);      /* waits for the thread (tests, exit) */

#endif
