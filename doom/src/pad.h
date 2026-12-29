/* The V1's keys and one thumb, as Doom's keys. */
#ifndef PAD_H
#define PAD_H

#include <stdint.h>

typedef enum { PK_PLAY, PK_NEXT, PK_PREV, PK_VOLUP, PK_VOLDOWN, PK_POWER, PK_N } pad_key_t;
typedef enum { PAD_NONE, PAD_SLEEP, PAD_QUIT } pad_cmd_t;
typedef struct {
    int menu;                          /* a menu is open */
    int question;                      /* it wants y or n */
    int naming_empty;                  /* a save wants a name, and has none */
    char level[8];                     /* "E1M3" */
} pad_ctx_t;

#define PAD_KEY_NEXTWEAPON 0xe0
#define PAD_KEY_PREVWEAPON 0xe1
#define PAD_MIN_HOLD_MS 60             /* Doom looks 35 times a second: a shorter press is missed */
#define PAD_QUIT_MS 1000
#define PAD_DEAD_PX 12
#define PAD_RUN_PX 45
#define PAD_Q 64

typedef struct {
    int rot;
    unsigned char sent[PK_N];          /* what each key was when it went down, 0: up */
    uint32_t at[PK_N], up_at[PK_N];
    int late[PK_N];                    /* let go of already, told at up_at */
    int touch, ox, oy;                 /* the thumb, and where it landed (picture points) */
    unsigned char stick[4];            /* what the thumb holds: up/down, left/right, run */
    int power_done;
    pad_cmd_t cmd;
    unsigned short q[PAD_Q];
    unsigned head, n;
} pad_t;

void pad_init(pad_t *p, int rot);
void pad_button(pad_t *p, pad_key_t k, int down, uint32_t ms, const pad_ctx_t *c);
void pad_touch(pad_t *p, int down, int px, int py, uint32_t ms);     /* panel pixels */
void pad_tick(pad_t *p, uint32_t ms);
int pad_get(pad_t *p, int *pressed, unsigned char *key);             /* 1: one for Doom */
pad_cmd_t pad_command(pad_t *p);       /* told once */
void pad_release_all(pad_t *p);

#endif
