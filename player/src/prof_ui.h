/* Profiler (Tools): the Bluetooth devices and Wi-Fi networks around the V1 as a
 * map, and for each a file of what it tells everybody: in use or idle, Wi-Fi,
 * batteries. The V1 in the middle has one too: how busy this place has been, what
 * changed (a state, a new device, one that left), and behind it the devices as a
 * list and the Wi-Fi channels. From a file you can hunt the device (ble_ui.h).
 *
 * Everything on the screen was heard, nothing is made up, except the direction
 * on the map: the radio only knows how strong a device is. It only listens
 * (blescan.h), and forgets everything when it closes. The one exception is the
 * owner's own Mac on the cable, which can be broken into and controlled (mac_ui.h). */
#ifndef PLAYER_PROF_UI_H
#define PLAYER_PROF_UI_H

#include "blescan.h"
#include "input.h"

/* The radio must be free; music may play on. 0, or -1 (blehw_error()).
 * jack(1) is called before the Profiler makes a sound of its own (the clicks of a
 * hunt, the notes of the devices), jack(0) when it is quiet again. */
void profui_set_jack(void (*jack)(int mine));
int profui_open(long now_ms);
void profui_close(void);
int profui_on(void);
/* 1: leave the screen (it has closed itself). */
int profui_action(action_t a, long now_ms);
/* Call often, screen on or off. 1 when the picture changed. */
int profui_tick(long now_ms);
int profui_wait_ms(void);
int profui_takes_volume(void);                 /* the volume keys are the screen's now */
int profui_keeps_light(void);                  /* no screen timeout: you are thinking, or watching the Mac */
int profui_noisy(void);                         /* it has the jack */
int profui_singing(void);                       /* each message is a note */
void profui_draw(void);

#define PROF_ROWS 9
typedef struct {
    char what[16], val[40];
} prof_row_t;
/* The creature of an address, 9 x 8: bit 8 is the left column. tag: one eye. */
#define CRIT_W 9
#define CRIT_H 8
enum { CRIT_ASLEEP, CRIT_AWAKE, CRIT_TALKS };
void prof_creature(const uint8_t *addr, int tag, int mood, int step, uint16_t *row);
/* What is known about one device; returns the rows, at most PROF_ROWS. */
int prof_rows(const ble_dev_t *d, long now_ms, prof_row_t *r);

/* status and tests */
const char *profui_screen_name(void);            /* "profiler", "profiler:target", ":network", ":place", ":list", ":hunt", ":channels" */
const char *profui_cursor_name(void);
blescan_t *profui_scan(void);
typedef struct {
    long at;
    char text[64];                 /* "In use: Apple device 4A31" */
} prof_event_t;
int profui_events(const prof_event_t **e);       /* newest first */
int profui_changes(void);                        /* states of the target so far */

#endif
