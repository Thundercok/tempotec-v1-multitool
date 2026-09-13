/* Two pages of the Profiler (prof_ui.h): the Bluetooth devices around, strongest
 * first, and a hunt for one of them with a meter and clicks that come faster as
 * it gets nearer. The Profiler owns the radio and what it hears; this only shows
 * it. */
#ifndef PLAYER_BLE_UI_H
#define PLAYER_BLE_UI_H

#include "blescan.h"
#include "input.h"

/* The list. addr: the row to start on, or NULL for the first. */
void bleui_list(const blescan_t *heard, const uint8_t *addr, long now_ms);
/* 1: leave, 2: open the device of bleui_sel(). */
int bleui_list_action(action_t a, long now_ms);
void bleui_list_sorted(void);                    /* the order has changed */
const uint8_t *bleui_sel(void);

/* The hunt, clicks on. *prey is kept up to date by the caller. */
void bleui_hunt(const ble_dev_t *prey, long now_ms);
void bleui_hunt_end(void);
/* 1: leave (it has ended). */
int bleui_hunt_action(action_t a, long now_ms);
/* Call often, screen on or off. lost: the radio went away. 1 when the picture changed. */
int bleui_hunt_tick(long now_ms, int lost);

/* lost: "", or why the radio went away */
void bleui_draw_list(const char *lost, long now_ms);
void bleui_draw_hunt(const char *lost);

const char *bleui_list_name(void);               /* the row the cursor is on */
int bleui_trend(void);                           /* 1 warmer, -1 colder, 0 */

#endif
