/*
 * wifi_ui.h — Wi-Fi screens under Settings (240x320 Reload UI).
 *
 *   - Network list: live scan of wlan0 via wpa_cli.
 *   - Password entry: pick characters with NEXT/PREV, add with PLAY.
 *   - Connect: adds the network to wpa_supplicant and waits for COMPLETED.
 */
#ifndef PLAYER_WIFI_UI_H
#define PLAYER_WIFI_UI_H

#include "input.h"

/* Start background auto-join on boot if a saved wifi.txt file exists. */
void wifi_init(void);

/* Non-zero while background startup scan/join is running. */
int wifi_bg_active(void);

/* Open the Wi-Fi screen from Settings. Brings wlan0 up and starts a scan. */
void wifi_open(void);

/* Handle V1 buttons in the Wi-Fi screens. Returns 1 to go back to Settings. */
int wifi_action(action_t a);

/* Advance scan and connect work. Returns 1 if repaint needed. */
int wifi_tick(long now_ms);

/* How long main may sleep before the next tick (ms). */
int wifi_wait_ms(void);

/* Draw the current Wi-Fi screen into the active 240x320 gfx framebuffer. */
void wifi_draw(void);

/* Settings row value: the joined network name, or "Off". */
void wifi_link_label(char *out, unsigned size);

/* Current screen label for status/tests: "wifi", "wifi:pass", "wifi:connect", "wifi:detail". */
const char *wifi_screen_name(void);

/* Highlighted row for status/tests. */
const char *wifi_cursor_name(void);

/* Override the SD-card credentials file path (default: /usr/data/mnt/sd_0/wifi.txt). */
void wifi_set_creds_path(const char *path);

/* Override the internal credentials file path (default: /usr/data/player/wifi.txt). */
void wifi_set_user_creds_path(const char *path);

/* Host tests only: add a network to the list without a scan. */
void wifi_test_add_ap(const char *ssid, const char *sec, int rssi);

/* Host tests only: control whether simulated join succeeds. */
void wifi_test_set_join_ok(int ok);

#endif /* PLAYER_WIFI_UI_H */
