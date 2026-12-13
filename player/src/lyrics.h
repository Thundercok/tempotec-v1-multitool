/* Lyrics for Now Playing: an .lrc file beside the track (same name), else
 * lyrics kept in the file's tags. LRC times ([mm:ss.xx], several on one
 * line, [offset:ms]) make them synced; text with no times is shown as it
 * is, unsynced. Text is taken as UTF-8. */
#ifndef PLAYER_LYRICS_H
#define PLAYER_LYRICS_H

#include <stddef.h>

#define LRC_LINES 600              /* more lines are dropped */
#define LRC_TEXT (24 * 1024)       /* bytes of text kept */
#define LRC_LINE_MAX 200           /* a longer line is cut */
#define LRC_FILE_MAX (64 * 1024)   /* a bigger .lrc is read up to this */

typedef struct {
    long ms;      /* when the line starts; -1 when unsynced */
    int off;      /* into text */
} lrc_line_t;

typedef struct {
    lrc_line_t line[LRC_LINES];
    int n;
    int synced;
    char text[LRC_TEXT];
    size_t used;
} lyrics_t;

/* Parses LRC or plain text into `l`. Returns the number of lines. */
int lrc_parse(const char *src, lyrics_t *l);
/* The synced line showing at `ms`: the last one that has started, -1 before
 * the first (or when unsynced). */
int lrc_at(const lyrics_t *l, long ms);
const char *lrc_text(const lyrics_t *l, int i);
/* "x/Song.lrc" (or .LRC) for "x/Song.flac". Returns 0, -1 if it does not fit. */
int lrc_path_for(const char *audio, char *out, size_t size);
/* Loads the lyrics of `audio`: the .lrc beside it first, then the tags.
 * Returns the number of lines (0: none). */
int lyrics_load(const char *audio, lyrics_t *l);

#endif
