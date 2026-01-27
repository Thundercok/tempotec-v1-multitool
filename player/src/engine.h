/* Playback engine: one thread decodes and writes audio; the UI talks to it
 * through these calls. Only one track plays at a time. */
#ifndef PLAYER_ENGINE_H
#define PLAYER_ENGINE_H

#define VOL_MAX 20

typedef enum {
    ENG_STOPPED = 0,
    ENG_PLAYING,
    ENG_PAUSED
} eng_state_t;

int engine_start(int volume);                 /* starts the thread, returns 0 */
void engine_shutdown(void);                   /* stops playback, joins the thread */

int engine_play(const char *path);            /* opens and plays; 0 if queued */
void engine_toggle_pause(void);               /* playing <-> paused; no-op when stopped */
void engine_halt(void);                       /* stop and close the file */

eng_state_t engine_state(void);
unsigned long long engine_elapsed_ms(void);
unsigned long long engine_length_ms(void);    /* 0 when unknown (MP3) */

void engine_set_volume(int v);                /* clamped to 0..VOL_MAX */
int engine_volume(void);

/* Returns 1 once after a track ends or cannot be opened, then 0. */
int engine_finished(void);

#endif
