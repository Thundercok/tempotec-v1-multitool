/* Buttons: the ADC keys and the GPIO keys on the V1, read from evdev. */
#ifndef PLAYER_INPUT_H
#define PLAYER_INPUT_H

typedef enum {
    ACT_NONE = 0,
    ACT_PLAYPAUSE,  /* browser: play or open; player: pause or resume */
    ACT_NEXT,       /* browser: cursor down; player: next track */
    ACT_PREV,       /* browser: cursor up; player: previous track */
    ACT_BACK,       /* browser: parent folder; player: back to browser */
    ACT_POWER,      /* browser: as ACT_BACK; player: screen off, or on again */
    ACT_VOL_UP,
    ACT_VOL_DOWN,
    ACT_PLAY_HOLD,  /* Play held PLAY_HOLD_MS: add or remove a favourite */
    ACT_HOME,       /* Power held: Home; player: as ACT_BACK */
    /* Buttons on Bluetooth headphones: the music, on any screen. */
    ACT_BT_PLAY,
    ACT_BT_NEXT,
    ACT_BT_PREV,
    ACT_BT_STOP
} action_t;

/* Play acts on release; held this long it is ACT_PLAY_HOLD instead, sent
 * while still held. */
#define PLAY_HOLD_MS 700

/* Power held for POWER_HOLD_MS or more is ACT_HOME, sent while still held; a
 * shorter press is ACT_POWER, on release. */
#define POWER_HOLD_MS 1000
action_t power_release(long held_ms);

/* A key that means something else when held. Times are the key's own (the kernel
 * stamps each event), in ms: the player may read them late. */
typedef struct { long down; int fired; } hold_t;       /* down -1: not held */
#define HOLD_NONE {-1, 0}
enum { HOLD_NOTHING, HOLD_SHORT, HOLD_LONG };
void hold_down(hold_t *h, long at);
int hold_up(hold_t *h, long at, long limit);     /* HOLD_NOTHING: hold_due() said it already */
int hold_due(hold_t *h, long now, long limit);   /* 1, once: held for `limit`, still down */
long hold_stamp(long stamp, long now);           /* the event's time, or now if it cannot be */

/* Opens the V1's key devices. Returns the number opened (0 is not fatal on the host). */
int input_open(void);
/* Copies the open fds to `out` for select(). Returns how many. */
int input_fds(int *out, int max);
/* Reads pending key events. Returns 1 and sets *act if one is an action. */
int input_read(action_t *act);
void input_close(void);
/* Call every tick. on: Bluetooth headphones are connected; their buttons
 * (a device bluetoothd makes, "<name> (AVRCP)") are looked for and read. */
void input_bt(int on);
/* Holding Next, Prev or a volume key repeats it (software repeat, so it does
 * not depend on the drivers). input_repeats() is 0 for the action that came
 * from a press, and counts up for each repeat of a held key. */
int input_repeats(void);
/* How long main may sleep in select() before input_read() is due again. */
int input_wait_ms(void);

#endif
