/* PCM output. Device build: ALSA. Host build: paces to real time and discards. */
#ifndef PLAYER_AUDIO_H
#define PLAYER_AUDIO_H

#include <stdint.h>

/* Opens output for `rate` Hz and `channels` (always 2 from the engine).
 * Reopens only when the format changes. Returns 0 on success. */
int audio_open(unsigned rate, unsigned channels);
/* Writes interleaved S16 frames, blocking until they are queued. */
int audio_write(const int16_t *buf, unsigned frames);
void audio_close(void);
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

#ifndef PLAYER_ALSA
/* Host build only (tests): the largest |sample| written since the last call,
 * then 0. */
int audio_host_peak(void);
/* The same for one channel (0 left, 1 right), kept apart from the above. */
int audio_host_peak_ch(int ch);
#endif

#endif
