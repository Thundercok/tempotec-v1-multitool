/* The line to the owner's Mac over the USB cable (docs/breach.md): two FIFOs that
 * `v1breach` on the Mac reads and writes through ADB. Holds what the Mac said
 * about itself. Draws nothing. Everything is forgotten in maclink_close(). */
#ifndef PLAYER_MACLINK_H
#define PLAYER_MACLINK_H

#include <stdint.h>

#include "breach_ui.h"

#define ML_LINE 200                /* one message, with its newline */
#define ML_ACTS 48
#define ML_OPTS 24

typedef enum { ML_OS, ML_CHIP, ML_UP, ML_APP, ML_BATTERY, ML_POWER, ML_CPU, ML_MEM, ML_DISK,
               ML_VOL, ML_MUTE, ML_OUT, ML_NET, ML_PROCS,
               ML_FIREWALL, ML_ENCRYPT, ML_INTEGRITY, ML_SSH, ML_SCREEN,
               ML_MIC, ML_CAM, ML_EXPOSED, ML_LOCAL, ML_FACTS } ml_fact_t;
typedef enum { ML_TAP, ML_LEVEL, ML_FLIP, ML_PICK } ml_kind_t;
typedef enum { ML_SHUT, ML_WAIT, ML_OPEN } ml_gate_t;

typedef struct {
    char id[13], title[40];
    ml_kind_t kind;
    int val;                       /* -1: not known */
    int nopt;
    char opt[ML_OPTS][32];
} ml_act_t;

typedef struct {
    int up;                        /* it said hello, and is still there */
    uint32_t seed;
    char model[32];
    char fact[ML_FACTS][48];       /* "" : not said */
    int nnode;
    breach_node_t node[BREACH_NODES];
    int nact;
    ml_act_t act[ML_ACTS];
    ml_gate_t gate;
    long gate_until;               /* ML_WAIT: then the next try may start */
    int show;                      /* the takeover is on its screen */
    char did[13], why[64];         /* the last answer; why: "" when it worked */
    long did_at;
    unsigned dids;                 /* counts the answers */
} maclink_t;

int maclink_open(long now_ms);     /* 0, or -1: no FIFOs */
void maclink_close(void);
int maclink_tick(long now_ms);     /* 1: something changed */
const maclink_t *maclink(void);
int maclink_int(ml_fact_t f, int none);
/* One message without "\n". 0, or -1: nobody listens. */
int maclink_send(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void maclink_set(int act, int val);     /* shown at once, until the Mac says otherwise */

/* tests */
void maclink_dir(const char *dir);      /* instead of /tmp */
void maclink_line(const char *line, long now_ms);

#endif
