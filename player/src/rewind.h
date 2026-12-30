/* Rewind: the last minutes of what the computer played (usbdac.c feeds it), kept in
 * memory and written to the card only when asked, as a 16-bit WAV. The sound is the
 * computer's own, before the V1's equalizer. */
#ifndef PLAYER_REWIND_H
#define PLAYER_REWIND_H

#include <stddef.h>
#include <stdint.h>

#define RW_MAX_BYTES (24u << 20)       /* 2 min 22 s at 44.1 kHz */
#define RW_LEAVE_BYTES (14u << 20)     /* for the rest of the V1 */
#define RW_MIN_BYTES (2u << 20)        /* less is not worth it */

typedef enum { RW_NOTHING, RW_SAVING, RW_SAVED, RW_FAILED } rw_state_t;

/* How much to take when `avail` bytes are free: 0 when that is too little. */
size_t rw_budget(unsigned long long avail);
/* 0, or -1 without memory. bytes 0: what rw_budget() says of /proc/meminfo. */
int rw_open(size_t bytes);
void rw_close(void);                   /* waits for a save that runs */
/* The pump's: stereo, 32-bit. A new rate starts it afresh. Never waits long.
 * peak, if given: the largest sample of each side, 0 (only zeros) to 32768;
 * told without memory for the Rewind too. */
void rw_feed(const int32_t *b, unsigned frames, unsigned rate, int peak[2]);
unsigned rw_seconds(void);             /* how much there is to save */
/* Writes it all to a new file in `folder` (made if missing), on a thread of its
 * own; the sound goes on. 0 when it began, -1 when there is nothing or one runs. */
int rw_save(const char *folder);
/* RW_SAVED and RW_FAILED are told once. msg: the file's name, or why not. */
rw_state_t rw_poll(char *msg, size_t cap, unsigned *seconds);

#endif
