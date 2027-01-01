/* .m3u and .m3u8 playlists on the card, read only. */
#ifndef PLAYER_PLAYLIST_H
#define PLAYER_PLAYLIST_H

#include <stddef.h>

#include "library.h"

#define PL_FILES 256     /* playlists listed; more are dropped */
#define PL_MAX 1024      /* tracks kept from one playlist */
#define PL_DEPTH 3       /* folders below the root searched */

typedef struct {
    char *buf;           /* the paths, NUL separated */
    size_t used, cap;
    int off[PL_MAX];
    int n;
    int missing;         /* entries skipped: file not found or not FLAC/MP3 */
} m3u_t;

/* Finds playlists under `root`, sorted by path (any case). Returns the count. */
int m3u_find(const char *root, char out[][LIB_PATH], int max);
/* Reads the playlist `path` into `m`: comment lines and URLs are skipped,
 * "\" becomes "/", a path relative to the playlist's folder is joined to it,
 * "C:\..." and an absolute path not found are tried under `root`. A path that
 * still leaves `root` after that is skipped, as a CUE FILE is. Text that
 * is not UTF-8 is read as Latin-1. Returns the count, -1 if it cannot be read. */
int m3u_load(const char *path, const char *root, m3u_t *m);
const char *m3u_path(const m3u_t *m, int i);
void m3u_free(m3u_t *m);

/* Pure: one playlist line to a card path. `dir` is the playlist's folder.
 * Returns 0 with the path in `out`, -1 for a line that names no file or
 * that would leave `root`. */
int m3u_resolve(const char *line, const char *dir, const char *root, char *out, unsigned size);

#endif
