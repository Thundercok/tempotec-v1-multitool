/* PCM output. Device build: ALSA. Host build: paces to real time and discards. */
#ifndef PLAYER_AUDIO_H
#define PLAYER_AUDIO_H

#include <stdint.h>

/* Opens output for `rate` Hz and `channels` (always 2 from the engine).
 * Reopens only when the format changes. Returns 0 on success. */
int audio_open(unsigned rate, unsigned channels);
/* The same for the music, which goes where audio_set_bt last said. The tools
 * that make their own signals (modem, IR, generator) always use the jack. */
int audio_open_music(unsigned rate, unsigned channels);
/* Music to Bluetooth headphones at `mac`, whose link runs at `rate` Hz with
 * `bits` 16 or 24; NULL or "": back to the jack. Takes effect at the next
 * audio_open_music. Audio never falls back to the jack by itself. */
void audio_set_bt(const char *mac, unsigned rate, unsigned bits);
int audio_is_bt(void);
/* Writes interleaved S16 frames, blocking until they are queued. */
int audio_write(const int16_t *buf, unsigned frames);
/* The same for 32-bit full-scale frames (pcm.h). Goes out as 24-bit where the
 * DAC takes it, else as 16-bit, dithered. */
int audio_write32(const int32_t *buf, unsigned frames);
/* The output is about to run dry on purpose (pause, seek): not an underrun. */
void audio_expect_gap(void);
typedef struct {
    unsigned underruns;            /* the sound broke off */
    unsigned errors;               /* the output would not open or write */
    unsigned bits;                 /* sent to the DAC: 24 or 16; 0 not opened yet */
    unsigned rate;                 /* 0: closed */
} audio_stats_t;
void audio_get_stats(audio_stats_t *s);        /* counts since the start */
void audio_close(void);
/* Closes it unless a tool opened it since: the music lets go after a while of quiet. */
void audio_close_music(void);
/* Device: sets the DAC output port to headphones, unmutes, DSD off. Call once
 * before the first audio_open. Host: does nothing. */
void audio_init(void);
/* Sets the DAC volume to `step` of `max` (0 mutes). Returns 1 if the hardware
 * took it (the caller then leaves the samples alone), 0 if the caller must
 * scale the samples itself. */
/* gain_hd: ReplayGain in half-dB steps (negative: quieter), added to the
 * DAC attenuation; a boost only works below full volume. bal_hd: balance in
 * half-dB steps; above 0 the left is turned down by that much, below 0 the
 * right (separate Left/Right Playback Volume controls). */
int audio_set_volume(int step, int max, int gain_hd, int bal_hd);
/* Another program had the DAC: the next audio_set_volume writes it again. */
void audio_volume_unknown(void);

#ifndef PLAYER_ALSA
/* Host build only (tests): the largest |sample| written since the last call,
 * then 0. */
int audio_host_peak(void);
/* The same for one channel (0 left, 1 right), kept apart from the above. */
int audio_host_peak_ch(int ch);
#endif

#endif
