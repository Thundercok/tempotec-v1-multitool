/* Bluetooth Radar (Tools): the devices around, strongest first, and a hunt
 * for one of them with a meter and clicks that come faster as it gets nearer.
 * What it hears is in blescan.h. */
#ifndef PLAYER_BLE_UI_H
#define PLAYER_BLE_UI_H

#include "blescan.h"
#include "input.h"

/* The music must be stopped and the radio free. 0, or -1 (blehw_error()). */
int bleui_open(long now_ms);
void bleui_close(void);
int bleui_on(void);
/* 1: leave the screen (it has closed itself). */
int bleui_action(action_t a, long now_ms);
/* Call often, screen on or off. 1 when the picture changed. */
int bleui_tick(long now_ms);
int bleui_wait_ms(void);
void bleui_draw(void);

/* status and tests */
const char *bleui_screen_name(void);             /* "radar", "radar:hunt" */
const char *bleui_cursor_name(void);
blescan_t *bleui_scan(void);
int bleui_trend(void);                           /* 1 warmer, -1 colder, 0 */

#endif
