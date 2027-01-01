/* Card index for Artists and Albums: every FLAC and MP3 under the root with
 * its artist, album and title. A background thread builds it. It is cached
 * in the settings folder (file "index"), so a start only reads the tags of
 * new files, and the cached list shows at once. `index_reread` or deleting
 * "index" reads every file again. */
#ifndef PLAYER_INDEX_H
#define PLAYER_INDEX_H

#define IDX_MAX 20000

typedef struct {
    char *path, *artist, *album, *title;   /* never empty: "Unknown ..." fallbacks */
    char *albumartist, *genre;             /* "" when not tagged */
    long long size;
    long mtime;
    int track, disc;   /* from the tags; 0 when not tagged */
} idx_track_t;

typedef struct {
    idx_track_t *t;
    int n;
    struct idx_strings *strings;  /* shared tags, owned by the index */
} idx_t;

/* Starts the scan of `root` once; later calls do nothing. */
void index_start(const char *root);
/* Drops the cache file and reads every tag again. A scan already running
 * finishes first, then this one starts. FAT stats stay skipped on a normal
 * rescan; this is the way to pick up tags changed in place. */
void index_reread(const char *root);
/* Main thread: takes a newer index if the thread has one. Returns 1 then. */
int index_poll(void);
/* The index the main thread holds (n = 0 before the first one). */
const idx_t *index_get(void);
/* Changes whenever the main thread takes or removes index entries. */
unsigned index_generation(void);
/* Main thread: the track at `path` in the held index, or NULL. */
const idx_track_t *index_find(const char *path);
/* Main thread: drops a track from the held index (it was deleted).
 * Returns 1 if it was there. Indexes into the list after it shift down. */
int index_forget(const char *path);
int index_busy(void);       /* 1 while the thread scans */
int index_seen(void);       /* files looked at so far in this scan */
void index_set_playing(int playing); /* give playback time between scan batches */
void index_wait(void);      /* waits for the thread (tests, exit) */

/* Splits an artist tag into the artists it names: "A & B", "A, B",
 * "A feat. B", "A (feat. B)", "A / B", "A/B" (not "K/DA": both sides need
 * 3 or more characters), "A x B", "A vs. B", "A; B", "A (with B)". Not inside brackets
 * ("CAROLE & TUESDAY (Vo. A & B)" splits only at the first "&"), not before
 * "Jr." / "Sr.", and not in a few band names ("Earth, Wind & Fire").
 * Writes up to `max` names, without repeats. Returns the count (at least 1
 * for a non-empty tag). */
#define ARTIST_SPLIT_MAX 12
#define ARTIST_NAME 128
int artist_split(const char *s, char out[][ARTIST_NAME], int max);

#endif
