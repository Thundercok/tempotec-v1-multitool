/* Two pages for the devices in the room, over Wi-Fi:
 *   Throw to TV      sends what plays to a TV or speaker (UPnP/DLNA); it plays the
 *                    listen link (cast.h) by itself
 *   Wake a computer  sends the wake-up packet, and says when it answers
 * The network waits are on a thread of their own, never on the screen's. */
#ifndef PLAYER_ROOM_UI_H
#define PLAYER_ROOM_UI_H

#include "input.h"
#include "roomctl.h"

void roomui_set_card(const char *root);      /* where wake.txt is */

void throwui_open(long now_ms);
int throwui_action(action_t a, long now_ms); /* 1: leave the screen, the TV plays on */
void throwui_draw(void);
/* 1: the TV took this volume key (its page is open and it has a volume). */
int throwui_volume(int dir);
const char *throwui_state(void);             /* for the list: "Off" or the TV's name */
int throwui_on(void);
void throwui_stop(void);                     /* the V1 goes off, or something else needs the sound */

void wakeui_open(long now_ms);
int wakeui_action(action_t a, long now_ms);
void wakeui_draw(void);

/* Call often. playing: music goes out now. 1: draw again. */
int roomui_tick(long now_ms, int playing);
int roomui_busy(void);                       /* needs the Wi-Fi */
const char *roomui_say(void);                /* news for another screen, once; or NULL */
const char *roomui_cursor_name(int wake);

/* tests: look for this one device instead of asking the network; NULL: off */
void roomui_test(const char *host, unsigned short port, const char *path, const char *iface);
void roomui_show(const room_renderer_t *r, int n, int on);       /* a made-up list */
void roomui_show_wake(const room_wol_target_t *t, int saved, int n);

#endif
