/* Scripts of one's own: *.sh in the folder "deck" on the card, run by the V1's shell,
 * what they say on the screen as it comes. One at a time, in a session of its own, so
 * a stop takes all it started with it; the first to go when memory runs out, and never
 * ahead of the music. They run as root: only put there what you have read. */
#ifndef PLAYER_DECK_H
#define PLAYER_DECK_H

#include <stdint.h>

#define DECK_COLS 36
#define DECK_KEEP 300                  /* lines kept to scroll back through */
#define DECK_MAX 40                    /* scripts listed */

typedef struct { char file[64], name[48], about[64]; } deck_script_t;
/* name and about from the first lines "# name: ..." and "# about: ...", else the file's
 * name. Sorted. Returns how many. */
int deck_list(const char *folder, deck_script_t *out, int max);

typedef enum { DK_IDLE, DK_RUNNING, DK_DONE, DK_FAILED, DK_STOPPED } deck_state_t;
int deck_run(const char *folder, const char *file);   /* 0, -1: one runs, or it did not start */
void deck_stop(void);
deck_state_t deck_state(int *code, unsigned *seconds);
unsigned deck_version(void);           /* another number: something new to draw */
int deck_lines(void);
/* Line i (0 the oldest) as code points, 0 at its end. */
void deck_line(int i, uint32_t out[DECK_COLS + 1]);

/* What a program sends to a terminal, made into lines. For the tests. */
void deck_feed(const char *b, int n);
void deck_clear(void);

#endif
