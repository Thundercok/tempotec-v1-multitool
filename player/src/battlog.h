/* Battery use since the cable came out: how the percentage fell, and what was
 * on meanwhile. Times count only while the player runs (now_ms is its clock),
 * so a V1 that was off does not look economical. No I/O. */
#ifndef PLAYER_BATTLOG_H
#define PLAYER_BATTLOG_H

#include <stddef.h>

#define BL_POINTS 102

typedef struct {
    int seen;                    /* a run on battery is recorded */
    int live;                    /* on battery now */
    int n;                       /* points: the percentage fell to pct[i] after t[i] s */
    int pct[BL_POINTS];
    long t[BL_POINTS];           /* [0]: the cable came out */
    long use_s, screen_s, play_s, wifi_s;
    long avg_s;                  /* seconds per percent, over many runs */
    int avg_n;                   /* steps behind avg_s, 30 at most */
    long last_ms;
    long frac_ms;                /* less than a second, left over */
} battlog_t;

typedef struct { int pct, charging, screen, playing, wifi; } battnow_t;

void battlog_init(battlog_t *b);
/* Every few seconds. Returns 1 when there is something worth saving. */
int battlog_tick(battlog_t *b, long now_ms, const battnow_t *s);
/* Minutes left at this rate, or -1 while too little is known. */
int battlog_left_min(const battlog_t *b);

/* As text for a settings file, and back. load returns 0, or -1 (then empty). */
void battlog_save(const battlog_t *b, char *out, size_t cap);
int battlog_load(battlog_t *b, const char *text);

/* "9 h 20 min", "45 min". */
void battlog_time(long minutes, char *out, size_t cap);

#endif
