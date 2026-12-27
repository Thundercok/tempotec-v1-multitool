/* CUE sheet parser for single-file FLAC/WAV album images.
 *
 * Pure, deterministic C99 with zero external dependencies so it runs
 * identically on the Ingenic X1600 MIPS32r2 target and host unit tests.
 * Converts CD-DA MM:SS:FF timestamps (75 frames/second) into exact millisecond
 * track start/end bounds for gapless single-file album browsing and seeking. */
#ifndef PLAYER_CUE_H
#define PLAYER_CUE_H

#include <stdint.h>

#define CUE_MAX_TRACKS 99
#define CUE_STR_MAX    128

typedef struct {
    int number;                     /* 1..99 */
    char file[CUE_STR_MAX];         /* the FILE this track's INDEX 01 is in */
    char title[CUE_STR_MAX];        /* track TITLE */
    char performer[CUE_STR_MAX];    /* track PERFORMER (inherits album if unset) */
    uint64_t start_ms;              /* INDEX 01 start in ms */
    uint64_t end_ms;                /* next track start_ms, or total_ms for last track */
} cue_track_t;

typedef struct {
    char file[CUE_STR_MAX];         /* the first FILE (e.g. "Album.flac"); each track has its own */
    char title[CUE_STR_MAX];        /* album TITLE */
    char performer[CUE_STR_MAX];    /* album PERFORMER */
    int ntracks;
    cue_track_t tracks[CUE_MAX_TRACKS];
} cue_sheet_t;

/* Parses a CUE sheet text buffer into `out`. `total_ms` (if > 0) sets the end
 * timestamp of the final track. Returns 0 on success (at least 1 track), or -1
 * on invalid/empty input. */
int cue_parse(const char *text, uint64_t total_ms, cue_sheet_t *out);

/* Parses a CUE MM:SS:FF timestamp (75 frames/sec) into milliseconds.
 * Returns 0 on success, -1 on syntax error. */
int cue_parse_time(const char *ts, uint64_t *out_ms);

/* Finds the 0-based track index active at `pos_ms`, or -1 if sheet is empty.
 * Only right for a sheet with one FILE; see cue_track_in_file. */
int cue_track_at_ms(const cue_sheet_t *sheet, uint64_t pos_ms);

/* The track playing at `pos_ms` of `file` (a track's file name), or -1 when
 * no track of the sheet is in that file. */
int cue_track_in_file(const cue_sheet_t *sheet, const char *file, uint64_t pos_ms);

#endif
