/* Tag Watch (Tools): the switch, the tags that are around you without their
 * owner, and the short listening every two minutes behind the music. The rule
 * is in tagwatch.h. Off until it is turned on; nothing it hears is saved. */
#ifndef PLAYER_TAG_UI_H
#define PLAYER_TAG_UI_H

#include "input.h"
#include "tagwatch.h"

#define TAG_EVERY_MS 120000L       /* from one check to the next */
#define TAG_LISTEN_MS 10000L       /* tags speak every 2 s */

#define TAG_BOOT_MS 30000L

void tagui_set(int on, long now_ms);
void tagui_restore(void);          /* on, as saved; the first check waits a little */
int tagui_on(void);
void tagui_open(long now_ms);
/* 1: leave the screen. *save is set when the switch was turned. */
int tagui_action(action_t a, long now_ms, int *save);

#define TAGUI_CHANGED 1
#define TAGUI_ALERT 2              /* a tag began to travel with you */
/* Call often, screen on or off. radio_free 0: something else uses Bluetooth. */
int tagui_tick(long now_ms, int radio_free);
int tagui_wait_ms(void);           /* until the next tick is needed */
void tagui_pause(void);            /* lets go of the radio at once */
void tagui_draw(void);

const char *tagui_cursor_name(void);
const char *tagui_state(void);     /* for the list of tools: "Off", "Watching" */
/* tests */
int tagui_listening(void);
blescan_t *tagui_scan(void);
tagwatch_t *tagui_watch(void);

#endif
