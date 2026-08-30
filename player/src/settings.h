/* Settings kept on internal flash (never on the SD card). */
#ifndef PLAYER_SETTINGS_H
#define PLAYER_SETTINGS_H

/* Folder for the settings file. Default: /usr/data/player. */
void settings_set_dir(const char *dir);
/* Reads the saved volume. Returns 0 and sets *v, or -1 when none is saved. */
int settings_load_volume(int *v);
/* Writes the volume. Returns 0 on success. */
int settings_save_volume(int v);

/* The last track played (full path), so the next start can show it. */
int settings_save_last(const char *path);
/* Reads it into `out`. Returns 0, or -1 when none is saved. */
int settings_load_last(char *out, unsigned size);

/* A whole settings file, written through a temporary file and a rename. */
int settings_write(const char *name, const char *text);
/* Full path of a settings file, for reading it. */
void settings_path(char *out, unsigned size, const char *name);
/* One number per file (shuffle, repeat, timeout...). Returns def when unset. */
int settings_load_int(const char *name, int def);
int settings_save_int(const char *name, int v);

#endif
