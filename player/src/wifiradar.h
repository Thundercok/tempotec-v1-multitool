/* Passive Wi-Fi Radar & Activity Timeline engine (UI-independent).
 *
 * Turns discrete wlan0 scan snapshots (wifi_ap_info_t) into:
 *   1. Tracked radar blips with stable polar coordinates (angle from channel
 *      sector + BSSID hash, radius from smoothed RSSI) and ghost persistence.
 *   2. Anomaly flags per AP (duplicate SSID across BSSIDs, security downgrade
 *      or mismatch, channel hop, sudden RSSI jump, open network).
 *   3. Overlap-weighted 2.4 GHz + 5 GHz congestion stats.
 *   4. Timestamped wireless activity timeline (appear, disappear, reappear,
 *      channel change, security change, duplicate SSID).
 *
 * Pure state machine: performs no I/O and allocates no heap memory. */
#ifndef PLAYER_WIFIRADAR_H
#define PLAYER_WIFIRADAR_H

#include <stdint.h>
#include "wifi_ui.h"

#define WR_MAX_BLIPS   64
#define WR_MAX_EVENTS  48
#define WR_GONE_SCANS   2   /* absent this many scans -> marked disappeared */
#define WR_PRUNE_SCANS  8   /* ghost evicted after this many missed scans */

#define WR_FLAG_NEW          (1u << 0)
#define WR_FLAG_GONE         (1u << 1)
#define WR_FLAG_DUP_SSID     (1u << 2)
#define WR_FLAG_SEC_MISMATCH (1u << 3)
#define WR_FLAG_CH_HOP       (1u << 4)
#define WR_FLAG_OPEN         (1u << 5)
#define WR_FLAG_5GHZ         (1u << 6)
#define WR_FLAG_RSSI_JUMP    (1u << 7)
#define WR_FLAG_SEC_CHANGE   (1u << 8)   /* other security than at the last scan */

typedef enum {
    WR_EV_APPEARED = 1,
    WR_EV_GONE,
    WR_EV_REAPPEARED,
    WR_EV_CH_CHANGE,
    WR_EV_SEC_CHANGE,
    WR_EV_DUP_SSID,
    WR_EV_RSSI_JUMP
} wr_ev_kind_t;

typedef struct {
    char     ssid[33];
    char     bssid[18];
    char     sec[8];
    char     prev_sec[8];
    int      freq;
    int      channel;
    int      prev_channel;
    int      rssi;          /* latest raw dBm */
    int      smooth_rssi;   /* EWMA smoothed dBm */
    int      prev_rssi;
    int      peak_rssi;
    int      present;       /* 1 = active, 0 = ghost (recently disappeared) */
    int      missed_scans;
    unsigned seen_scans;
    long     first_ms;
    long     last_ms;
    int      angle_deg;     /* 0..359 deterministic polar angle */
    int      radius_pct;    /* 8..96 (strongest near center, weakest near rim) */
    unsigned flags;         /* WR_FLAG_* bitmask */
} wr_blip_t;

typedef struct {
    long         at_ms;
    wr_ev_kind_t kind;
    char         ssid[33];
    char         bssid[18];
    int          channel;
    int          rssi;
    char         detail[56];
} wr_event_t;

typedef struct {
    int ch24_score[14];     /* 1..13 overlap-weighted congestion score */
    int ch24_count[14];     /* 1..13 active APs centered on channel */
    int cleanest_24;        /* cleanest of {1, 6, 11} */
    int peak_score_24;
    int n_active;
    int n_ghosts;
    int n_24g;
    int n_5g;
    int n_open;
    int n_dup_ssids;
} wr_congestion_t;

typedef struct {
    wr_blip_t       blips[WR_MAX_BLIPS];
    int             n_blips;
    wr_event_t      events[WR_MAX_EVENTS]; /* ring buffer: use wr_get_events() */
    int             ev_head;
    int             ev_count;
    unsigned        scan_seq;
    wr_congestion_t stats;
} wifiradar_t;

void wr_init(wifiradar_t *wr);

/* Ingest a completed Wi-Fi scan snapshot. Updates blips, flags, congestion,
 * and appends any notable changes to the activity timeline.
 * Returns number of timeline events emitted by this scan. */
int wr_ingest_scan(wifiradar_t *wr, const wifi_ap_info_t *aps, int n_aps, long now_ms);

/* Convert a blip's polar (angle_deg, radius_pct) to screen (x, y) around
 * center (cx, cy) with outer radius max_r pixels. Integer math only. */
void wr_blip_xy(const wr_blip_t *b, int cx, int cy, int max_r, int *out_x, int *out_y);

/* Copy timeline events newest-first into out (up to max_out). Returns count. */
int wr_get_events(const wifiradar_t *wr, wr_event_t *out, int max_out);

const char *wr_event_kind_label(wr_ev_kind_t k);

#endif
