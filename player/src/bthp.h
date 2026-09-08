/* Bluetooth headphones (A2DP source): radio on and off, search, pair,
 * connect, reconnect. The sound itself goes through audio.c.
 *
 * All of it is a `bluetoothctl` child fed over pipes, plus `bluealsa-cli
 * info` for the codec, rate and size of the link; the V1's own bluetoothd
 * and bluealsa do the work. Nothing here blocks except bthp_quit.
 *
 * Paths come from the environment so tests can stub them: BTHP_BTCTL,
 * BTHP_CLI, BTHP_TMP, BTHP_READY. */
#ifndef PLAYER_BTHP_H
#define PLAYER_BTHP_H

#include <stddef.h>
#include <sys/types.h>

#define BTHP_MAX 24                /* devices kept */

typedef enum {
    HP_OFF,
    HP_STARTING,                   /* the radio is coming up */
    HP_READY,                      /* on, nothing linked */
    HP_PAIRING,
    HP_CONNECTING,
    HP_LINKED,                     /* connected; the sound link is coming up */
    HP_ON,                         /* sound can go out */
    HP_STOPPING
} bthp_state_t;

typedef struct {
    char mac[18];
    char name[48];
    int audio;                     /* takes sound; others are not shown */
    int paired;
    int connected;
    int near;                      /* seen in this search */
} bthp_dev_t;

typedef struct {
    bthp_state_t state;
    int searching;
    bthp_dev_t dev[BTHP_MAX];
    int ndev;
    char mac[18];                  /* being connected, or connected */
    char codec[16];                /* HP_ON: "SBC", "LDAC", ... */
    unsigned rate, bits;           /* HP_ON: what the link takes */
    char msg[64];                  /* why the last thing failed, "" if it did not */
    char want[18];                 /* the headphones to come back to */
    int retry;                     /* tries to get them back so far, 0: not trying */

    /* private */
    pid_t ctl, info;
    int in, outfd;
    char buf[512];
    size_t buflen;
    int cur;                       /* device the "info" lines are about, -1 */
    long now, until, next, search_until, idle_from;
    int autoconn, nudged;
} bthp_t;

void bthp_init(bthp_t *b);
/* Radio on. mac: headphones to connect to at once, or NULL/"". 0 if started. */
int bthp_start(bthp_t *b, const char *mac, long now_ms);
/* Disconnects and turns the radio off; bthp_tick finishes it. */
void bthp_stop(bthp_t *b);
/* The same, waiting for it (3 s at most): the radio is needed elsewhere. */
void bthp_quit(bthp_t *b);
/* Looks for headphones for 30 s. */
void bthp_search(bthp_t *b);
/* Pairs first when needed. Another device is let go of. */
int bthp_connect(bthp_t *b, const char *mac);
void bthp_disconnect(bthp_t *b);
/* Unpairs. */
void bthp_forget(bthp_t *b, const char *mac);
/* Call every UI tick. Returns 1 when something on screen changed. */
int bthp_tick(bthp_t *b, long now_ms);
/* The device with this address, or NULL. */
const bthp_dev_t *bthp_find(const bthp_t *b, const char *mac);
const char *bthp_state_text(const bthp_t *b);

/* Tests: one line of bluetoothctl output; `bluealsa-cli info` output (1 when
 * it names a rate). */
void bthp_line(bthp_t *b, const char *raw);
int bthp_parse_info(const char *text, char *codec, size_t cap, unsigned *rate, unsigned *bits);

#endif
