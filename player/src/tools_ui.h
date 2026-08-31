/*
 * tools_ui.h — Flipper-Zero-style Multitool UI for TempoTec Variations V1.
 *
 * Modules:
 *   - Sub-GHz RF Analyzer (315/433.92/868.35/915 MHz via link/ protocol)
 *   - NFC (13.56 MHz) & RFID (125 kHz) Reader (via link/ protocol)
 *   - Infrared TX Deck (NEC / Samsung / Sony / TV-B-Gone via link/ protocol)
 *   - BadUSB HID Macro Keyer (/dev/hidg0 8-byte boot keyboard reports)
 *   - Wi-Fi Recon (BCM43438 / /proc/net/wireless passive scan view)
 *   - Hardware / Bus Probe (dual CS43131 read-only I2C + ST7789 double-buffer DMA + RAM)
 */
#ifndef PLAYER_TOOLS_UI_H
#define PLAYER_TOOLS_UI_H

#include "input.h"
#include <stddef.h>
#include <stdint.h>

/* Enter the Multitool menu from Home. */
void tools_open(void);

/* Handle V1 button input while in MODE_TOOLS. Returns 1 to exit back to Home. */
int tools_action(action_t a);

/* Advance live animations (Sub-GHz waterfall, IR pulse, BadUSB typing). Returns 1 if repaint needed. */
int tools_tick(long now_ms);

/* How long main/sim may sleep before next animation tick (ms). */
int tools_wait_ms(void);

/* Draw the current Multitool screen into the active 240x320 gfx framebuffer. */
void tools_draw(void);

/* Current sub-screen label for status/tests ("tools", "subghz", "rfid", "ir", "badusb", "wifi", "hw"). */
const char *tools_screen_name(void);

/* Current highlighted row/item name for status/tests. */
const char *tools_cursor_name(void);

/* Encode one ASCII character into a standard 8-byte USB HID boot keyboard report. */
size_t tools_hid_encode_char(char ch, uint8_t report[8]);

#endif /* PLAYER_TOOLS_UI_H */
