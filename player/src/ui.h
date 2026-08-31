/* Screens: Home, the folder browser, Artists, Albums, Now Playing,
 * Favourites, the queue, settings. */
#ifndef PLAYER_UI_H
#define PLAYER_UI_H

#include "input.h"

void ui_splash(const char *status);  /* start screen; draws, does not present */
void ui_init(const char *root);      /* reads settings and the last folder; opens Home */
void ui_action(action_t a);
/* How many times the key of the next ui_action has repeated (0: a press).
 * Held Next/Prev in the browser speed up, and wrap only on a press. */
void ui_set_repeat(int n);
void ui_set_lock(int on);            /* key lock with the screen off (tests) */
const char *ui_dir(void);            /* folder on screen (for tests) */
const char *ui_cursor_name(void);    /* entry under the cursor: file, artist, album or title (tests) */
int ui_powering_off(void);           /* 1 once auto power off has started */
const char *ui_screen(void);         /* "home", "browse", "now"... (tests) */
const char *ui_now_path(void);       /* the track loaded, "" if none (tests) */
int ui_playlist_len(void);           /* tracks in the play list (tests) */
void ui_browse(const char *folder);  /* opens a folder in the library (tests) */
void ui_search(const char *q);         /* opens Search with this text (tests) */
int ui_results(void);                   /* tracks the search matches */
int ui_recent_len(void);                /* tracks in Recent */
int ui_plays_of(const char *path);      /* times played, from the history */
void ui_home(int tile);                 /* opens Home on a tile, 0 = the card (tests) */
int ui_menu_open(void);              /* 1 while the Play-hold menu shows (tests) */
int ui_favorites(void);              /* number of favourites (for tests) */
int ui_queue_len(void);              /* tracks in the play queue (for tests) */
void ui_index_wait(void);            /* waits for the card index and takes it (tests) */
void ui_shutdown(void);              /* saves the resume position; call before exit */
/* How long main may sleep before ui_tick is due (a pending skip). */
int ui_wait_ms(long now_ms);
void ui_track_advanced(void);        /* the engine switched to the queued track */
void ui_track_finished(void);        /* the engine ended a track: play the next */
int ui_wants_draw(void);             /* 1 when the screen needs repainting */
void ui_draw(void);
/* Screen timeout: call ui_mark(now) on every key and ui_tick(now) each loop.
 * After the timeout (default SCREEN_TIMEOUT_MS, set in Display) with no
 * key, the screen goes dark; playback goes on. */
#define SCREEN_TIMEOUT_MS 30000
void ui_mark(long now_ms);
void ui_tick(long now_ms);

#endif
