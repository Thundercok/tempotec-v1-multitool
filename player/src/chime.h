/* Notes for things that happen: a short bell each, many at once (Profiler).
 * chime_hit() and chime_fill() are plain sums; chime_start() takes the jack and
 * plays them until chime_stop(). */
#ifndef PLAYER_CHIME_H
#define PLAYER_CHIME_H

#include <stdint.h>

#define CHIME_NOTES 15             /* three octaves without wrong neighbours */
#define CHIME_VOICES 16

typedef struct {
    struct {
        float a, b, c, r2, l, r;
        int wait, left;            /* samples */
    } v[CHIME_VOICES];
} chime_t;

/* note 0.. (from C4 up), loud 0..1, pan -1 left..1 right. */
void chime_hit(chime_t *c, unsigned rate, int note, float loud, float pan, int delay_ms);
/* n stereo samples; the hits so far, silence between them. */
void chime_fill(chime_t *c, int16_t *st, unsigned n);

int chime_start(void);             /* 0 or -1 */
void chime_play(int note, float loud, float pan, int delay_ms);
void chime_stop(void);
int chime_on(void);

#endif
