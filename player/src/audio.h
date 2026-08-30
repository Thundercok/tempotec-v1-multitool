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

#endif
