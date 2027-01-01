/* Decode-ahead: a thread reads and decodes into a buffer of a few seconds, so
 * a slow card or a busy screen does not reach the ear. The engine reads from
 * it. All frames are stereo, 32-bit full scale (pcm.h). */
#ifndef PLAYER_FEED_H
#define PLAYER_FEED_H

#include <stdint.h>

/* 1.5 MB: 4.4 s at 44.1 kHz, 1 s at 192 kHz. */
#define FEED_FRAMES (3u << 16)

typedef struct {
    unsigned rate;
    unsigned long long length;     /* frames, 0 unknown */
    unsigned long long start;      /* first frame that will come out */
    int gain_track, gain_album;    /* ReplayGain, hundredths of a dB */
    int has_track, has_album;
} feed_track_t;

enum {
    FEED_WAIT = 0,     /* nothing yet, ask again; anything above 0: frames */
    FEED_NEXT = -1,    /* the next track starts here, *t describes it */
    FEED_END = -2      /* no more */
};

int feed_start(void);              /* 0, or -1 when there is no memory */
void feed_stop(void);

/* These wait until the reader has done it. */
int feed_open(const char *path, unsigned long long ms, feed_track_t *t);
long long feed_seek(unsigned long long frame);   /* the frame now at, -1 */
void feed_close(void);

/* The track to go on with, NULL for none; never waits. Used up when the
 * engine reaches it. A change drops what was already decoded of the old one. */
void feed_set_next(const char *path);
/* Blend between different folders at the same sample rate, 0..3000 ms.
 * Zero preserves gapless playback. */
void feed_set_crossfade(int ms);

/* Up to `frames` frames. Waits a short time for data. With go_on 0 the start
 * of the next track counts as the end. */
int feed_read(int32_t *buf, unsigned frames, int go_on, feed_track_t *t);

int feed_read_error(void);         /* 1: the track ended on a card read error */
unsigned feed_level(void);         /* frames waiting (tests, fault log) */

#endif
