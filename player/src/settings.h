/* Settings kept on internal flash (never on the SD card). */
#ifndef PLAYER_SETTINGS_H
#define PLAYER_SETTINGS_H

/* Folder for the settings file. Default: /usr/data/player. */
void settings_set_dir(const char *dir);
/* Reads the saved volume. Returns 0 and sets *v, or -1 when none is saved. */
int settings_load_volume(int *v);
/* Writes the volume. Returns 0 on success. */
int settings_save_volume(int v);

#endif
