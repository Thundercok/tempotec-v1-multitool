/* Title, artist, album, track and disc number from the file's own tags:
 * FLAC Vorbis comments, MP3 ID3v2 (TIT2, TPE1, TALB, TRCK, TPOS; v2.3 and
 * v2.4) with an ID3v1 fallback. Text is
 * returned as UTF-8; broken bytes become '?'. */
#ifndef PLAYER_TAGS_H
#define PLAYER_TAGS_H

#define TAG_MAX 256

typedef struct {
    char title[TAG_MAX];
    char artist[TAG_MAX];
    char album[TAG_MAX];
    int track, disc;   /* 0 when not tagged */
} tags_t;

/* Fills `t` (empty strings when a tag is missing). Returns 1 if any tag was
 * found, 0 if none, -1 if the file cannot be read. Reads only the header and
 * tag blocks, never the audio. */
int tags_read(const char *path, tags_t *t);

#endif
