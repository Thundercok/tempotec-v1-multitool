/* Lists one folder of the card: subfolders, then audio files, sorted. */
#ifndef PLAYER_LIBRARY_H
#define PLAYER_LIBRARY_H

#define LIB_MAX 4096       /* entries per folder; more are dropped (counted in lib_dropped) */
#define LIB_NAME 256       /* the longest name Linux gives: a cut one would lose its .flac */
#define LIB_PATH 512

typedef struct {
    char name[LIB_NAME];
    int is_dir;
} lib_entry_t;

/* Fills `out` for `dir`. Returns the count, or -1 if the folder cannot be read. */
int lib_scan(const char *dir, lib_entry_t *out, int max);
/* Joins a folder and a name into `out`. Returns 0, or -1 if it does not fit. */
int lib_join(char *out, unsigned size, const char *dir, const char *name);
/* 1 if the name ends in .flac, .mp3, .wav, .aif or .aiff (any case). */
int lib_is_audio(const char *name);
/* "FLAC", "MP3", "WAV" or "AIFF" from the extension. */
const char *lib_codec(const char *name);
/* 1 if the name ends in .cue (any case). */
int lib_is_cue(const char *name);

#endif
