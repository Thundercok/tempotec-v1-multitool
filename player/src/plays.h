/* How often each song was played, for as many songs as there are. One file,
 * "count<TAB>path" a line; a song that is played again gets a new line at the
 * end, and the last line of a song is the one that counts, so a play costs one
 * short write. Loading writes the file anew once it is mostly old lines. */
#ifndef PLAYER_PLAYS_H
#define PLAYER_PLAYS_H

#include <stdint.h>

typedef struct {
    char *path;
    uint64_t h;
    int n;
} play_t;

uint64_t path_hash(const char *path);

/* Reads `file` (kept for later writes). keep(path) says which lines to take. */
void plays_load(const char *file, int (*keep)(const char *path));
int plays_n(void);
const play_t *plays_at(int i);       /* in no order; until the next change */
int plays_of(const char *path);      /* 0: never */
int plays_add(const char *path);     /* one more; returns the count, 0 without memory */
int plays_forget(const char *path);  /* returns 1 if it was there */

#endif
