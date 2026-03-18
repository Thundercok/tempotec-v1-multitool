/* Buttons: the ADC keys and the GPIO keys on the V1, read from evdev. */
#ifndef PLAYER_INPUT_H
#define PLAYER_INPUT_H

typedef enum {
    ACT_NONE = 0,
    ACT_PLAYPAUSE,  /* browser: play or open; player: pause or resume */
    ACT_NEXT,       /* browser: cursor down; player: next track */
    ACT_PREV,       /* browser: cursor up; player: previous track */
    ACT_BACK,       /* browser: parent folder; player: back to browser */
    ACT_VOL_UP,
    ACT_VOL_DOWN
} action_t;

/* Opens the V1's key devices. Returns the number opened (0 is not fatal on the host). */
int input_open(void);
/* Copies the open fds to `out` for select(). Returns how many. */
int input_fds(int *out, int max);
/* Reads pending key events. Returns 1 and sets *act if one is an action. */
int input_read(action_t *act);
void input_close(void);

#endif
