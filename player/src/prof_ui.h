/* Profiler (Tools): the Bluetooth devices around the V1 as a map, and for each
 * a file of what it tells everybody: in use or idle, Wi-Fi, batteries.
 *
 * Everything on the screen was heard, nothing is made up, except the direction
 * on the map: the radio only knows how strong a device is. It only listens
 * (blescan.h), and forgets everything when it closes. */
#ifndef PLAYER_PROF_UI_H
#define PLAYER_PROF_UI_H

#include "blescan.h"
#include "input.h"

/* The music must be stopped and the radio free. 0, or -1 (blehw_error()). */
int profui_open(long now_ms);
void profui_close(void);
int profui_on(void);
/* 1: leave the screen (it has closed itself). */
int profui_action(action_t a, long now_ms);
/* Call often, screen on or off. 1 when the picture changed. */
int profui_tick(long now_ms);
int profui_wait_ms(void);
void profui_draw(void);

#define PROF_ROWS 9
typedef struct {
    char what[16], val[40];
} prof_row_t;
/* What is known about one device; returns the rows, at most PROF_ROWS. */
int prof_rows(const ble_dev_t *d, long now_ms, prof_row_t *r);

/* status and tests */
const char *profui_screen_name(void);            /* "profiler", "profiler:target" */
const char *profui_cursor_name(void);
blescan_t *profui_scan(void);
int profui_changes(void);                        /* states of the target so far */

#endif
