/* Audio decoding for the V1 player: FLAC and MP3, streamed from a file.
 * Output is interleaved signed 32-bit PCM at full scale. Nothing is written to disk. */
#ifndef PLAYER_DECODE_H
#define PLAYER_DECODE_H

#include <stdint.h>

typedef struct dec dec_t;

/* Opens a file, detecting FLAC ("fLaC") or MP3 (ID3 tag or MPEG sync) by content.
 * Returns 0 on success, -1 on failure (unknown format, unreadable file). */
int dec_open(dec_t **out, const char *path);

unsigned dec_rate(const dec_t *d);     /* sample rate in Hz, valid after open */
unsigned dec_channels(const dec_t *d); /* 1 or 2 */

/* Total length in frames: exact for FLAC, estimated from the bitrate for
 * MP3 (exact when CBR), 0 when unknown. */
unsigned long long dec_length_frames(const dec_t *d);
/* Moves to `frame` (clamped to the length). Returns the frame now at, or
 * (unsigned long long)-1 when the file cannot seek. MP3 seeks by byte
 * offset, so the position is an estimate for VBR files. */
unsigned long long dec_seek(dec_t *d, unsigned long long frame);

/* Reads up to `frames` frames into `buf` (frames * channels values).
 * Returns the number of frames read; 0 at end of file; -1 on error. */
long dec_read(dec_t *d, int32_t *buf, unsigned frames);

void dec_close(dec_t *d);
int dec_read_error(const dec_t *d);   /* 1: a read failed (card), not the end of the file */

#endif
