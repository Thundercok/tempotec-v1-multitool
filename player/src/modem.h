/* A small audio FSK modem: short text in, sound out the 3.5 mm jack, and
 * back, device to device. Harmless by design: it only moves the bytes it is
 * given between two machines over sound.
 *
 * Modulation: binary FSK. Each bit is one symbol of VIS_N (2048) samples, a
 * pure tone on an exact FFT bin (an integer number of cycles per symbol, so
 * the bins stay orthogonal with no window). bit 1 = the "mark" bin, bit 0 =
 * the "space" bin. At 48 kHz a symbol is ~42.7 ms, so the link is slow
 * (~23 bit/s before coding) but easy to hear and robust.
 *
 * Framing (on the wire, MSB first within each byte):
 *   preamble  PREAMBLE_BITS alternating bits (1010...), for onset/timing
 *   sync      16-bit SYNC word, marks the frame start
 *   body      Hamming(7,4) over [len | payload | crc16], 14 coded bits a byte
 * where len is one byte (payload length 0..MODEM_MAX_PAYLOAD) and crc16 is
 * CRC-16/CCITT over [len | payload]. Hamming corrects one flipped bit per
 * 7-bit block; the CRC catches whatever is left.
 *
 * Demod reuses the player's integer 2048-point FFT (vis_fft): per symbol it
 * takes the FFT and compares the energy in the mark and space bins. It finds
 * the frame by the signal onset, then the sync word, then checks the CRC.
 *
 * Not thread-safe (static work buffers), like vis_spectrum. */
#ifndef PLAYER_MODEM_H
#define PLAYER_MODEM_H

#include <stdint.h>

#include "vis.h"   /* VIS_N */

#define MODEM_SYM         VIS_N         /* samples per bit */
#define MODEM_MAX_PAYLOAD 240           /* bytes of text per frame */
#define MODEM_PREAMBLE_BITS 24
#define MODEM_SYNC        0xB16Cu        /* 16-bit frame-start word */

typedef struct {
    unsigned rate;   /* sample rate, Hz (tones sit on rate/VIS_N bins) */
    int bin_mark;    /* FFT bin for bit 1 */
    int bin_space;   /* FFT bin for bit 0 */
    int amp;         /* tone peak amplitude, 1..32767 */
} modem_cfg_t;

typedef struct {
    int crc_ok;         /* the CRC matched */
    int sync_found;     /* the sync word was located */
    unsigned start;     /* sample offset the frame was decoded from */
    unsigned corrected; /* single-bit errors Hamming fixed */
    unsigned bad_blocks;/* 7-bit blocks with an uncorrectable (2-bit) error */
} modem_rx_t;

/* 48 kHz, mark bin 64 (1500 Hz), space bin 43 (~1008 Hz), amp ~ -11 dBFS. */
void modem_default_cfg(modem_cfg_t *c);

/* Frames (stereo samples) modem_modulate needs for `len` payload bytes. */
unsigned modem_frame_frames(unsigned len);

/* Modulates `len` payload bytes (0..MODEM_MAX_PAYLOAD) into interleaved
 * stereo S16 (both channels equal) at out (out_cap_frames capacity). Returns
 * the number of frames written, or 0 on bad input / too small a buffer. */
unsigned modem_modulate(const modem_cfg_t *c, const uint8_t *data, unsigned len,
                        int16_t *out, unsigned out_cap_frames);

/* Demodulates mono S16 `in` (nsamp samples). On a good frame writes up to
 * `cap` payload bytes to out and returns the payload length; *rx (if given)
 * carries the detail. Returns -1 if no valid frame (sync or CRC) was found. */
int modem_demodulate(const modem_cfg_t *c, const int16_t *in, unsigned nsamp,
                     uint8_t *out, unsigned cap, modem_rx_t *rx);

/* Takes the left channel of interleaved stereo S16 into a mono buffer.
 * Returns the sample count (= frames). */
unsigned modem_stereo_to_mono(const int16_t *stereo, unsigned frames,
                              int16_t *mono, unsigned cap);

/* Exposed for tests. */
uint16_t modem_crc16(const uint8_t *data, unsigned len);
uint8_t modem_hamming_encode(uint8_t nibble);          /* 4 bits -> 7-bit code */
int modem_hamming_decode(uint8_t code7, uint8_t *nibble_out); /* ->0 ok, 1 corrected, -1 double */

#endif
