/* Digital Field Notebook & Radio Garden session engine (UI-independent).
 *
 * Manages named research sessions and local wireless "places" (zones):
 *   - Timestamped text notes and discrete signal measurements (dBm, MHz).
 *   - Attached Wi-Fi scan snapshots (wifi_ap_info_t) and BLE scan snapshots
 *     (ble_dev_t, storing only human labels/kinds/RSSI — never raw BLE MACs,
 *     preserving blescan.h's privacy guarantee).
 *   - Native session persistence (.fls) for browsing & replaying saved
 *     Radio Garden environments, plus RFC 4180 CSV and JSON exports. */
#ifndef PLAYER_FIELDLOG_H
#define PLAYER_FIELDLOG_H

#include <stdint.h>
#include "blescan.h"
#include "wifi_ui.h"

#define FL_MAX_ENTRIES   64
#define FL_MAX_SNAP_APS  24
#define FL_MAX_SNAP_BLE  24
#define FL_MAX_SESSIONS  32

typedef enum {
    FL_ENT_NOTE = 0,
    FL_ENT_SIGNAL = 1,
    FL_ENT_WIFI_SNAP = 2,
    FL_ENT_BLE_SNAP = 3
} fl_entry_kind_t;

typedef struct {
    char ssid[33];
    char bssid[18];
    char sec[8];
    int  channel;
    int  rssi;
} fl_ap_rec_t;

typedef struct {
    char    label[32];  /* e.g. "AirPods 4F2A" via ble_label(); no raw MAC */
    uint8_t kind;
    int8_t  rssi;
    uint8_t in_use;
} fl_ble_rec_t;

typedef struct {
    fl_entry_kind_t kind;
    long            unix_ts;
    char            text[96];
    int             rssi_dbm;
    int             freq_mhz;
    int             count;
    int             open_count;
    int             best_ch;
} fl_entry_t;

typedef struct {
    char         id[24];
    char         title[48];
    char         zone[32];     /* Radio Garden location/environment tag */
    long         started_ts;
    long         updated_ts;
    fl_entry_t   entries[FL_MAX_ENTRIES];
    int          n_entries;
    fl_ap_rec_t  last_wifi[FL_MAX_SNAP_APS];
    int          n_last_wifi;
    fl_ble_rec_t last_ble[FL_MAX_SNAP_BLE];
    int          n_last_ble;
    int          peak_wifi_rssi;
    int          peak_ble_rssi;
    int          total_wifi_seen;
    int          total_ble_seen;
} fl_session_t;

typedef struct {
    char id[24];
    char title[48];
    char zone[32];
    char filename[64];
    long started_ts;
    long updated_ts;
    int  n_entries;
    int  n_wifi;
    int  n_ble;
    int  peak_wifi_rssi;
} fl_session_meta_t;

void fl_session_start(fl_session_t *s, const char *id, const char *title,
                      const char *zone, long unix_ts);

int fl_add_note(fl_session_t *s, long unix_ts, const char *note);
int fl_add_signal(fl_session_t *s, long unix_ts, const char *label,
                  int rssi_dbm, int freq_mhz);
int fl_add_wifi_snapshot(fl_session_t *s, long unix_ts,
                         const wifi_ap_info_t *aps, int n_aps);
int fl_add_ble_snapshot(fl_session_t *s, long unix_ts,
                        const ble_dev_t *devs, int n_devs);

const char *fl_entry_kind_label(fl_entry_kind_t k);

/* Save/load native session files (<dir>/<id>.fls) and browse saved sessions
 * (newest started_ts first) for Field Notebook & Radio Garden exploration. */
int fl_save_session(const fl_session_t *s, const char *dir);
int fl_load_session(const char *path, fl_session_t *out);
int fl_list_sessions(const char *dir, fl_session_meta_t *out, int max_out);

/* Structured JSON and RFC 4180 CSV exports. */
int fl_export_json(const fl_session_t *s, const char *path);
int fl_export_csv(const fl_session_t *s, const char *path);

#endif
