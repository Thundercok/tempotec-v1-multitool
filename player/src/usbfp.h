/* USB Detective — Fingerprint Database, Structural Diff & Terminal Formatter.
 *
 * Complements usb_inspector.h without modifying it:
 *   1. Computes a 64-bit FNV-1a structural fingerprint of a usbi_profile_t
 *      (VID:PID, bcdDevice, device class, capability bitmask, and ordered
 *      interface class/subclass/protocol + endpoint tree). Packet sizes are left
 *      out: they follow the speed, so a poor cable would look like another device.
 *   2. Persists known USB devices in a compact line database and flags
 *      brand-new devices vs. exact matches vs. devices whose descriptor tree
 *      changed under the same VID:PID (e.g., an added HID interface).
 *   3. Formats a step-by-step diagnostic terminal readout for calm line-by-line
 *      reveal when a device is connected. */
#ifndef PLAYER_USBFP_H
#define PLAYER_USBFP_H

#include <stdint.h>
#include "usb_inspector.h"

#define USBFP_MAX_KNOWN  64
#define USBFP_TERM_LINES 16
#define USBFP_LINE_LEN   64

typedef enum {
    USBFP_NEW_DEVICE = 0,     /* VID:PID has not been recorded before */
    USBFP_KNOWN_EXACT = 1,    /* matches recorded VID:PID and descriptor tree */
    USBFP_KNOWN_CHANGED = 2   /* known VID:PID, but interface/endpoint tree changed */
} usbfp_status_t;

typedef struct {
    uint16_t vid;
    uint16_t pid;
    uint16_t bcd_device;
    uint8_t  dev_class;
    uint8_t  n_ifaces;
    uint32_t caps;
    uint64_t tree_hash;
    unsigned seen_count;
    long     first_ts;
    long     last_ts;
    char     label[48];
} usbfp_entry_t;

typedef struct {
    usbfp_entry_t entries[USBFP_MAX_KNOWN];
    int           n;
} usbfp_db_t;

typedef struct {
    usbfp_status_t status;
    uint64_t       tree_hash;
    uint64_t       prev_hash;
    uint32_t       added_caps;
    uint32_t       removed_caps;
    int            prev_ifaces;
    unsigned       seen_count;
    char           summary[80];
} usbfp_verdict_t;

typedef struct {
    char lines[USBFP_TERM_LINES][USBFP_LINE_LEN];
    int  n_lines;
    int  revealed; /* 0..n_lines: calm step-by-step terminal reveal counter */
} usbfp_terminal_t;

void usbfp_init(usbfp_db_t *db);

/* Deterministic 64-bit structural hash of a parsed USB profile. */
uint64_t usbfp_hash_profile(const usbi_profile_t *p);

/* Compare profile against db. When learn != 0, inserts or updates the entry. */
void usbfp_inspect(usbfp_db_t *db, const usbi_profile_t *p, long unix_ts,
                   int learn, usbfp_verdict_t *out);

const char *usbfp_status_label(usbfp_status_t s);

/* Atomic save / load of known device fingerprints. Returns 0 on success. */
int usbfp_save(const usbfp_db_t *db, const char *path);
int usbfp_load(usbfp_db_t *db, const char *path);

/* Build diagnostic terminal lines for a connected device and step reveal. */
void usbfp_build_terminal(const usbi_profile_t *p, const usbfp_verdict_t *v,
                          usbfp_terminal_t *term);
int usbfp_terminal_step(usbfp_terminal_t *term);

#endif
