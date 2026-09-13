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

/* Radio off, chip and all. wifi_init() or wifi_open() bring it back. */
void wifi_off(void);

/* Non-zero while the radio is on. */
int wifi_radio_on(void);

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

/* Asks wpa_supplicant which network is joined, for wifi_link_label(). */
void wifi_refresh_link(void);

/* Settings row value: the joined network name, or "Off". */
void wifi_link_label(char *out, unsigned size);

/* Current screen label for status/tests: "wifi", "wifi:pass", "wifi:connect", "wifi:detail", "wifi:radar". */
const char *wifi_screen_name(void);

/* Highlighted row for status/tests. */
const char *wifi_cursor_name(void);

/* Override the SD-card credentials file path (default: /usr/data/mnt/sd_0/wifi.txt). */
void wifi_set_creds_path(const char *path);

/* Override the internal credentials file path (default: /usr/data/player/wifi.txt). */
void wifi_set_user_creds_path(const char *path);

/* Override the microSD BSSID CSV log path (default: /usr/data/mnt/sd_0/wifi_bssids.csv). */
void wifi_set_csv_path(const char *path);

/* Read-only snapshot of a single scanned AP. */
typedef struct {
    char ssid[33];
    char bssid[18];
    int freq;
    int channel;
    int rssi;
    char sec[8];
    char flags[64];
} wifi_ap_info_t;

/* Overlap-aware 2.4 GHz channel congestion and security breakdown. */
typedef struct {
    int ch_score[14]; /* 1..13: overlap-weighted congestion score */
    int ch_count[14]; /* 1..13: APs centered on each channel */
    int best_ch;      /* cleanest primary channel in {1, 6, 11} */
    int max_score;    /* highest ch_score[1..13] */
    int n_total;
    int n_24g;
    int n_5g;
    int n_open;
    int n_wep;
    int n_wpa;
    int n_wpa2;
    int n_wpa3;
} wifi_radar_stats_t;

/* Open directly into the 2.4 GHz channel congestion radar & BSSID CSV logger. */
void wifi_open_radar(void);

/* Radio on for scans only: no screen, no joining by the player. */
void wifi_listen(void);

/* Trigger a fresh scan while preserving the active Wi-Fi screen. */
void wifi_trigger_scan(void);

/* Select inspected 2.4 GHz channel (0 = all/overview, 1..13 = specific channel). */
void wifi_select_channel(int ch);
int wifi_selected_channel(void);

/* Compute overlap-weighted congestion scores, cleanest channel, and security counts. */
void wifi_compute_radar(wifi_radar_stats_t *out);

/* Append current scanned APs to a sanitized RFC 4180 CSV file on microSD.
 * If path is NULL, uses the configured CSV path. If unix_ts <= 0, uses time(NULL).
 * Returns number of AP rows written, or -1 on error. */
int wifi_export_bssid_csv(const char *path, long unix_ts);

/* Count of successful BSSID CSV exports in this session. */
int wifi_csv_exports(void);

/* Inspect currently cached AP list. */
int wifi_ap_count(void);
/* Goes up when a scan has finished and its list is there. */
unsigned wifi_scans_done(void);
int wifi_get_ap(int idx, wifi_ap_info_t *out);

/* Passive Rogue-AP Watchlist (purely read-only analysis of scanned beacons). */
#define WIFI_MAX_ALERTS 16

typedef enum {
    WIFI_ALERT_EVIL_TWIN = 1,
    WIFI_ALERT_RSSI_SPIKE = 2,
    WIFI_ALERT_OPEN = 3
} wifi_alert_type_t;

typedef struct {
    wifi_alert_type_t type;
    char ssid[33];
    char bssid[18];
    int channel;
    int rssi;
    int delta_db;
    char detail[48];
} wifi_alert_t;

const char *wifi_alert_type_label(wifi_alert_type_t t);

/* Snapshot current AP RSSI values as the baseline for next scan's spike check. */
void wifi_record_scan_baseline(void);
void wifi_clear_baseline(void);

/* Compute passive rogue-AP alerts (Evil Twin, RSSI spike, unexpected OPEN AP).
 * Returns number of alerts written (up to max_out). */
int wifi_compute_watchlist(wifi_alert_t *out, int max_out);

/* Host tests only: add a network to the list without a scan. */
void wifi_test_add_ap(const char *ssid, const char *sec, int rssi);

/* Host tests/simulator: add a network with explicit BSSID, frequency (MHz), and flags. */
void wifi_test_add_ap_ex(const char *ssid, const char *bssid, int freq,
                         const char *sec, int rssi, const char *flags);

/* Host tests/simulator: clear the cached AP list (preserves RSSI baseline). */
void wifi_test_clear_aps(void);

/* Host tests only: control whether simulated join succeeds. */
void wifi_test_set_join_ok(int ok);

#endif /* PLAYER_WIFI_UI_H */
