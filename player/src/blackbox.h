/* System Black Box & Pocket Observatory engine (UI-independent).
 *
 * Records the V1's own behaviour in fixed-size rings:
 *   - CPU load %, RAM used %, battery %, PMIC voltage (mV), and temperature
 *     (0.1 C) sampled from v1_sysinfo_t.
 *   - Timestamped event history: boot duration, Wi-Fi joins/drops, Bluetooth
 *     state changes, USB connect/disconnect, audio dropouts, and crash lines
 *     ingested incrementally from faults.log.
 *   - Pocket Observatory snapshot: combines live telemetry, event counters,
 *     uptime, and deterministic diagnostic facts for an "alive" status view.
 *
 * Static storage, zero heap allocation, atomic file persistence & JSON export. */
#ifndef PLAYER_BLACKBOX_H
#define PLAYER_BLACKBOX_H

#include <stdint.h>
#include <stdio.h>
#include "sysinfo.h"

#define BB_HIST_LEN   120
#define BB_MAX_EVENTS  64
#define BB_NA_TEMP    INT16_MIN

typedef enum {
    BB_EV_BOOT = 1,
    BB_EV_WIFI,
    BB_EV_BT,
    BB_EV_USB,
    BB_EV_AUDIO,
    BB_EV_POWER,
    BB_EV_CRASH
} bb_ev_kind_t;

typedef struct {
    long     at_ms;     /* the player's clock: starts again at every boot */
    long     unix_ts;   /* use this one to place samples of several boots */
    uint8_t  cpu_pct;   /* 0..100 */
    uint8_t  mem_pct;   /* 0..100 */
    int8_t   batt_pct;  /* 0..100, or -1 if unknown */
    uint16_t batt_mv;   /* millivolts, or 0 if unknown */
    int16_t  temp_dc;   /* tenths of deg C, or BB_NA_TEMP */
} bb_sample_t;

typedef struct {
    long         at_ms;
    long         unix_ts;
    bb_ev_kind_t kind;
    char         text[64];
} bb_event_t;

typedef struct {
    unsigned long long uptime_s;
    unsigned           boot_ms;
    int                cpu_pct;
    int                mem_pct;
    int                batt_pct;
    int                batt_mv;
    int                temp_dc;
    int                charging;
    int                wifi_on;
    int                bt_on;
    int                usb_on;
    unsigned           wifi_events;
    unsigned           bt_events;
    unsigned           usb_events;
    unsigned           crash_count;
    char               fact[80];
} bb_observatory_t;

typedef struct {
    unsigned    boot_ms;
    unsigned    wifi_count;
    unsigned    bt_count;
    unsigned    usb_count;
    unsigned    audio_count;
    unsigned    crash_count;
    long        fault_offset;
    bb_sample_t hist[BB_HIST_LEN];
    int         hist_head;
    int         hist_count;
    bb_event_t  events[BB_MAX_EVENTS];
    int         ev_head;
    int         ev_count;
    uint8_t     peak_cpu;
    uint8_t     peak_mem;
    uint16_t    min_mv;
    uint16_t    max_mv;
    int16_t     max_temp_dc;
} blackbox_t;

void bb_init(blackbox_t *bb);

void bb_record_boot(blackbox_t *bb, unsigned boot_ms, long unix_ts);

void bb_log_event(blackbox_t *bb, bb_ev_kind_t kind, long now_ms,
                  long unix_ts, const char *text);

/* Sample CPU, RAM, and PMIC battery voltage/temperature from v1_sysinfo_t.
 * If cpu_pct_override >= 0, uses it instead of loadavg estimate. */
void bb_sample_sysinfo(blackbox_t *bb, long now_ms, long unix_ts,
                       const v1_sysinfo_t *sys, int cpu_pct_override);

/* Tail faults.log for new crash or audio-fault lines since last check.
 * A line keeps the time it was written with; a crash line has none and gets
 * unix_ts when it is the last one, else the time of the line before it.
 * Returns number of new lines ingested. */
int bb_ingest_faults(blackbox_t *bb, const char *faults_path,
                     long now_ms, long unix_ts);

/* Copy samples oldest-first into out (up to max_out). Returns count. */
int bb_get_samples(const blackbox_t *bb, bb_sample_t *out, int max_out);

/* Copy events newest-first into out (up to max_out). Returns count. */
int bb_get_events(const blackbox_t *bb, bb_event_t *out, int max_out);

/* Build a Pocket Observatory live summary + rotating diagnostic fact. */
void bb_observatory(const blackbox_t *bb, const v1_sysinfo_t *sys,
                    int wifi_on, int bt_on, int usb_on, unsigned fact_idx,
                    bb_observatory_t *out);

const char *bb_event_kind_label(bb_ev_kind_t k);

/* Persist/load blackbox state and export JSON diagnostic report. */
int bb_save(const blackbox_t *bb, const char *path);
int bb_load(blackbox_t *bb, const char *path);
int bb_export_json(const blackbox_t *bb, const char *path);
void bb_json_str(FILE *fp, const char *s);       /* quoted and escaped */

#endif
