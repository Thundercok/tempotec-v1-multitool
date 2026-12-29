/* Doom's sound effects, mixed to 44.1 kHz stereo. Whole numbers only. */
#ifndef MIX_H
#define MIX_H

#include <stddef.h>
#include <stdint.h>

#define MIX_RATE 44100
#define MIX_CH 16

/* Looks at a sound lump. 0: 8-bit unsigned samples, how many, how fast. */
int mix_lump(const uint8_t *d, size_t len, const uint8_t **pcm, unsigned *n, unsigned *rate);
void mix_start(int ch, const uint8_t *pcm, unsigned n, unsigned rate, int vol, int sep);
void mix_params(int ch, int vol, int sep);     /* vol 0..127, sep 0 (left) .. 254 */
void mix_stop(int ch);
int mix_playing(int ch);
void mix_render(int16_t *out, unsigned frames);
int mix_loudest(void);                         /* of all that was rendered since the last call */

#endif
