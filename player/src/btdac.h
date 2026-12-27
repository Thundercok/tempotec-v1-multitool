/* Bluetooth DAC mode (A2DP sink), the player side of tools/bt-dac.sh.
 * See docs/bt-dac.md.
 *
 * start: runs `bt-dac.sh start` in a child. When it exits 0 the sink is up
 * and a pairing agent runs: a `bluetoothctl` child told `agent
 * NoInputNoOutput`, which answers "yes" to every confirm or authorize prompt
 * and trusts each phone that pairs. The screen is the pairing window: the
 * agent lives only while the sink does.
 * tick: reads the agent's output, and every 2 s lists the connected phone
 * with `bluealsa-aplay -L` to show its name, codec and rate.
 * stop: kills the agent, runs `bt-dac.sh stop`.
 *
 * The caller must close the player's PCM before btdac_start (the script
 * needs the DAC's one playback substream).
 *
 * Paths come from the environment so tests can stub them: BTDAC_SCRIPT,
 * BTDAC_BTCTL, BTDAC_APLAY, BTDAC_TMP. */
#ifndef PLAYER_BTDAC_H
#define PLAYER_BTDAC_H

#include <stddef.h>
#include <sys/types.h>

typedef enum {
    BTD_OFF,
    BTD_STARTING,   /* bt-dac.sh start is running */
    BTD_READY,      /* sink up, agent running; phone may or may not be connected */
    BTD_STOPPING,   /* bt-dac.sh stop is running */
    BTD_FAILED      /* start failed; msg says why. retry with btdac_start or leave with btdac_stop */
} btd_state_t;

typedef struct {
    btd_state_t state;
    int connected;          /* 1: a phone has an A2DP link */
    char name[40];          /* its name, "" if unknown */
    char mac[18];
    char codec[16];         /* "AAC", "SBC", ... */
    unsigned rate;          /* Hz, 0 if unknown */
    int paired;             /* phones paired and trusted this session */
    char msg[64];           /* last failure or note */

    /* private */
    pid_t job, agent, poller;
    int agent_in, agent_out;
    char buf[256];
    size_t buflen;
    long next_poll_ms;
    int stop_after;         /* stop asked while start ran: stop once it ends */
    int fail_after_stop;    /* a failed start is being undone: FAILED, not OFF, after */
} btdac_t;

typedef enum {
    BTD_L_NONE,
    BTD_L_YES,      /* a confirm or authorize prompt: answer "yes" */
    BTD_L_TRUST,    /* a phone paired: "trust <mac>" */
    BTD_L_CONN,     /* a phone connected */
    BTD_L_DISC      /* a phone disconnected */
} btd_line_t;

/* Classifies one line of bluetoothctl output (colour codes and the
 * "[bluetooth]# " prompt are ignored). mac gets the phone's address for
 * TRUST, CONN and DISC, else "". */
btd_line_t btdac_parse_agent_line(const char *raw, char mac[18]);

/* Shared with bthp.c. raw -> out without colours, CR and the prompt. */
void bt_clean_line(const char *raw, char *out, size_t cap);
/* The first address in s, after "Device " if present. 1 when found. */
int bt_find_mac(const char *s, char mac[18]);

/* Reads `bluealsa-aplay -L` output: finds the first A2DP device. Returns 1
 * and fills the outputs, or 0 when none is listed. Any output may be NULL. */
int btdac_parse_list(const char *text, char *name, size_t ncap, char *mac,
                     char *codec, size_t ccap, unsigned *rate);

void btdac_init(btdac_t *b);
/* 0 if started. -1 when not OFF or FAILED (FAILED retries). */
int btdac_start(btdac_t *b);
/* Begins the stop (any state but OFF). */
void btdac_stop(btdac_t *b);
/* Call every UI tick. Returns 1 when something on screen changed. */
int btdac_tick(btdac_t *b, long now_ms);
const char *btdac_state_text(const btdac_t *b);

#endif
