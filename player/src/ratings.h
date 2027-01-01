#ifndef PLAYER_RATINGS_H
#define PLAYER_RATINGS_H

/* Ratings are stored on internal flash by path. Zero means unrated. */
void ratings_load(void);
int rating_get(const char *path);
int rating_set(const char *path, int value);
void ratings_forget(const char *path);

#endif
