/* Another program gets the screen, the keys and the headphone jack for a while (Doom, a
 * program from the live lab), and the player waits. Whatever it does, the player goes on. */
#ifndef PLAYER_GUEST_H
#define PLAYER_GUEST_H

#include <stddef.h>

#define GUEST_FAILED (-1)              /* it did not start */
#define GUEST_NEWER (-2)               /* `watch` was replaced: run it again */
#define GUEST_STOPPED (-3)             /* tick() said so */
#define GUEST_CRASH(rc) ((rc) <= -100) /* killed by signal -100 - rc */

/* log: its words go there (emptied first). watch: a file, NULL for none. tick: called 20
 * times a second meanwhile, not 0 ends it. Returns its exit code or one of the above. */
int guest_run(char *const argv[], const char *log, const char *watch, int (*tick)(void));
/* "It used memory that is not its own" */
const char *guest_why(int rc);

/* 0 when Doom can start; else -1 and why. */
int doom_check(const char *bin, const char *wad, char *why, size_t cap);

#endif
