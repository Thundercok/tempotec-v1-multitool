/* Playback engine: feed.c decodes ahead, one thread here plays it; the UI
 * talks to it through these calls. Only one track plays at a time. */
#ifndef PLAYER_ENGINE_H
#define PLAYER_ENGINE_H

#include <stdint.h>

#include "eq.h"

#define VOL_MAX 20
#define FADE_ONE 65536     /* full level of a fade, Q16 */
#define BAL_MAX_HD 20      /* balance limit: 10 dB, in half-dB steps */

typedef enum {
    ENG_STOPPED = 0,
    ENG_PLAYING,
    ENG_PAUSED
} eng_state_t;

int engine_start(int volume);                 /* starts the thread, returns 0 */
void engine_shutdown(void);                   /* stops playback, joins the thread */

int engine_play(const char *path);            /* opens and plays; 0 if queued */
int engine_play_at(const char *path, unsigned long long ms);  /* same, from ms in */
void engine_seek(unsigned long long ms);      /* while playing or paused */
void engine_toggle_pause(void);               /* playing <-> paused; no-op when stopped */
void engine_halt(void);                       /* stop and close the file */

eng_state_t engine_state(void);
unsigned long long engine_elapsed_ms(void);
unsigned long long engine_length_ms(void);    /* 0 when unknown; MP3 is estimated */

void engine_set_volume(int v);                /* clamped to 0..VOL_MAX */
int engine_volume(void);
unsigned engine_rate(void);

/* ReplayGain: 0 off, 1 track, 2 album (track when a file has no album gain). */
void engine_set_replaygain(int mode);
int engine_gain_cb(void);                     /* gain in use, hundredths of a dB (tests) */                   /* sample rate of the track, 0 if none */

/* The track to start when this one ends, decoded ahead of time. NULL: none.
 * The engine switches to it by itself, once: name the one after it then. */
void engine_set_next(const char *path);

/* Where the music goes: Bluetooth headphones at `mac`, whose link runs at
 * `rate` Hz with `bits` 16 or 24, or the jack (NULL or ""). To headphones it
 * keeps playing; away from them it pauses, so nothing sounds by surprise. */
void engine_set_output(const char *mac, unsigned rate, unsigned bits);
/* Returns 1 once after the headphones stopped taking sound, then 0. The
 * engine has paused; the output is still theirs. */
int engine_output_lost(void);

/* Times since the start that the card could not keep up (fault log). */
unsigned engine_starved(void);

/* Returns 1 once after the engine switched to the next track, then 0. */
int engine_advanced(void);

/* Returns 1 once after a track ends or cannot be opened, then 0. */
int engine_finished(void);
int engine_read_error(void);                 /* 1: the last track stopped on a card read error */

/* Fade on play, pause, resume, a new track and stop; gapless track changes
 * are not faded. 0 turns it off (the old hard start and stop). */
/* Seconds of quiet before the jack's sound device is closed (tests; 30). */
void engine_set_idle(int seconds);
void engine_set_fade(int ms);
/* Balance in half-dB steps, -BAL_MAX_HD..BAL_MAX_HD: above 0 turns the left
 * down (sound moves right), below 0 the right. */
void engine_set_balance(int hd);
int engine_balance(void);
/* Parametric EQ, copied; the engine thread picks it up at the next chunk and
 * designs it for the track's rate (again when the rate changes). */
void engine_set_eq(const eq_params_t *p);
/* Tests: 1 while the EQ changes the samples (0: bypassed, bit-exact). */
int engine_eq_active(void);
/* Crossfeed level 0..XF_LEVELS-1 (0 off, the default); applied after the EQ
 * from the next chunk, with a short fade. */
void engine_set_crossfeed(int level);
/* Dynamic EQ: 0 off, 1 gentle, 2 medium. Changes fade in the playback thread. */
void engine_set_dyneq(int mode);
/* Adaptive loudness: 0 off, 1 gentle, 2 standard. */
void engine_set_loudness(int mode);
/* Tests: 1 while crossfeed changes the samples. */
int engine_xf_active(void);
/* Pitch-preserving practice speed in percent: 75 (0.75x), 100 (1.00x bypass),
 * or 125 (1.25x). Non-preset values snap to the nearest preset. */
void engine_set_speed(int pct);
int engine_speed(void);
int engine_tempo_active(void);
/* Tests: the fade level now (0..FADE_ONE), and 1 while a pause still fades out. */
int engine_fade_level(void);
int engine_fading_out(void);
/* Ramps interleaved stereo `buf` from *gain toward `target` by `step`
 * per frame (Q16, squared curve) and leaves the new level in *gain. */
void fade_ramp(int32_t *buf, unsigned frames, int *gain, int target, int step);

#endif
