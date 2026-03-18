/*
 * tools_ui.h — Multitool UI for TempoTec V1 (240x320 Reload UI).
 *
 * Modules:
 *   - Wi-Fi Recon (wlan0 live scan via wpa_cli)
 *   - Hardware / Bus Probe (dual CS43131 read-only I2C + ST7789 double-buffer + RAM)
 */
#ifndef PLAYER_TOOLS_UI_H
#define PLAYER_TOOLS_UI_H

#include "input.h"

/* Enter the Multitool menu from Home. */
void tools_open(void);

/* Handle V1 button input while in MODE_TOOLS. Returns 1 to exit back to Home. */
int tools_action(action_t a);

/* Advance live work (Wi-Fi scan result pickup). Returns 1 if repaint needed. */
int tools_tick(long now_ms);

/* How long main may sleep before next tick (ms). */
int tools_wait_ms(void);

/* Draw the current Multitool screen into the active 240x320 gfx framebuffer. */
void tools_draw(void);

/* Current sub-screen label for status/tests ("tools", "tools:wifi", "tools:hw"). */
const char *tools_screen_name(void);

/* Current highlighted row/item name for status/tests. */
const char *tools_cursor_name(void);

#endif /* PLAYER_TOOLS_UI_H */
