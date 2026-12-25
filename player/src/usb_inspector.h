/* Automatic USB Device Inspector engine (UI-independent).
 *
 * Separates:
 *   1. USB event monitor (non-blocking sysfs diffing + optional Linux netlink uevent)
 *   2. Descriptor collection layer (sysfs attributes + raw USB descriptor parser)
 *   3. Device classification engine (class, subclass, transfer types, capabilities)
 *   4. Anomaly analysis module (neutral observations worth investigating)
 *
 * Every path is read-only under `root` ("" on the V1, synthetic tree in tests).
 * Never executes commands or payloads on inspected USB devices. */
#ifndef PLAYER_USB_INSPECTOR_H
#define PLAYER_USB_INSPECTOR_H

#include <stddef.h>
#include <stdint.h>

#define USBI_MAX_IFACES    12
#define USBI_MAX_EPS       8
#define USBI_MAX_NOTES     12
#define USBI_MAX_DEVICES   8
#define USBI_MAX_DIAG_ROWS 64

/* Capability flags derived from interface classes. */
#define USBI_CAP_HID      (1u << 0)
#define USBI_CAP_STORAGE  (1u << 1)
#define USBI_CAP_AUDIO    (1u << 2)
#define USBI_CAP_COMM     (1u << 3)
#define USBI_CAP_NETWORK  (1u << 4)
#define USBI_CAP_HUB      (1u << 5)
#define USBI_CAP_VIDEO    (1u << 6)
#define USBI_CAP_PRINTER  (1u << 7)
#define USBI_CAP_VENDOR   (1u << 8)
#define USBI_CAP_SMARTCRD (1u << 9)

typedef enum {
    USBI_EVT_NONE = 0,
    USBI_EVT_CONNECTED,
    USBI_EVT_DISCONNECTED
} usbi_event_t;

typedef enum {
    USBI_NOTE_INFO = 0,
    USBI_NOTE_WARN
} usbi_severity_t;

typedef struct {
    uint8_t  address;         /* bEndpointAddress (0x81 = EP1 IN) */
    uint8_t  attributes;      /* bmAttributes */
    uint16_t max_packet_size; /* wMaxPacketSize (masked 11-bit size) */
    uint8_t  interval;        /* bInterval */
    uint8_t  transfer_type;   /* attributes & 0x03 */
    uint8_t  is_in;           /* (address & 0x80) != 0 */
} usbi_endpoint_t;

typedef struct {
    uint8_t         number;        /* bInterfaceNumber */
    uint8_t         alt_setting;   /* bAlternateSetting */
    uint8_t         iface_class;   /* bInterfaceClass */
    uint8_t         subclass;      /* bInterfaceSubClass */
    uint8_t         protocol;      /* bInterfaceProtocol */
    uint8_t         declared_eps;  /* bNumEndpoints */
    char            name[32];      /* interface string if present */
    usbi_endpoint_t eps[USBI_MAX_EPS];
    int             n_eps;
} usbi_iface_t;

typedef struct {
    usbi_severity_t severity;
    char            code[20];      /* short tag, e.g. "MIXED_CLASSES" */
    char            text[72];      /* concise neutral explanation */
} usbi_note_t;

typedef struct {
    char            cat[8];        /* e.g. "SYS", "PWR", "NET", "USB", "PROC", "SEC" */
    char            label[20];     /* short field label */
    char            value[72];     /* formatted value */
} usbi_diag_row_t;

typedef struct {
    int          valid;            /* 1 while a device profile is populated */
    int          is_host_diag;     /* 1 when populated from ADB laptop diag */
    int          is_gadget;        /* 1 when populated from passive UDC gadget telemetry */
    int          removed_mid_scan; /* 1 if sysfs disappeared during inspection */
    char         sys_id[32];       /* e.g. "1-1" */
    int          busnum;
    int          devnum;
    uint16_t     vid;
    uint16_t     pid;
    uint16_t     bcd_device;
    char         usb_version[12];  /* e.g. "2.00" */
    char         speed[16];        /* e.g. "480", "12", "1.5" */
    char         manufacturer[48];
    char         product[48];
    char         serial[48];
    uint8_t      dev_class;
    uint8_t      dev_subclass;
    uint8_t      dev_protocol;
    uint8_t      num_configs;
    uint8_t      config_value;
    uint8_t      declared_ifaces;
    char         max_power[16];    /* e.g. "100mA" */
    usbi_iface_t ifaces[USBI_MAX_IFACES];
    int          n_ifaces;
    uint32_t     caps;             /* USBI_CAP_* bitmask */
    char         caps_text[64];    /* e.g. "HID, Mass Storage" */
    usbi_note_t  notes[USBI_MAX_NOTES];
    int          n_notes;
    char            diag_level[12];
    int             diag_redacted;
    char            diag_cats[40];
    usbi_diag_row_t diag_rows[USBI_MAX_DIAG_ROWS];
    int             n_diag_rows;
} usbi_profile_t;

typedef struct {
    char     root[256];
    int      uevent_fd;            /* -1 when not available / on host */
    char     known[USBI_MAX_DEVICES][32];
    int      n_known;
    char     active_id[32];        /* currently displayed device sys_id */
    unsigned gen;                  /* increments on every connect/disconnect */
    long     diag_mtime;           /* last seen mtime of /tmp/v1_laptop_diag.txt */
    size_t   diag_size;            /* last seen size of /tmp/v1_laptop_diag.txt */
    int      has_profile;
    usbi_profile_t profile;
} usbi_monitor_t;

/* Pure classification helpers. */
const char *usbi_class_name(uint8_t cls);
const char *usbi_class_short(uint8_t cls);
const char *usbi_transfer_name(uint8_t attr);
uint32_t    usbi_class_cap(uint8_t cls, uint8_t subclass);
void        usbi_classify_profile(usbi_profile_t *p);

/* Pure anomaly analysis: populates p->notes / p->n_notes.
 * Neutral wording only; never labels a device malicious. */
void usbi_analyze_profile(usbi_profile_t *p);

/* Pure parser for standard binary USB descriptors (device/config/interface/ep).
 * Returns 0 on success, -1 on empty/invalid buffer. */
int usbi_parse_raw_descriptors(const uint8_t *buf, size_t len, usbi_profile_t *p);

/* Read-only sysfs descriptor collector for a single device under root.
 * Returns 0 on success, -1 if device directory is absent or unreadable. */
int usbi_collect_sysfs(const char *root, const char *sys_id, usbi_profile_t *out);

/* Parse a laptop diagnostics key=value report pushed over ADB.
 * Returns 0 on success, -1 if missing, empty, or unreadable. */
int usbi_load_host_diag(const char *path, usbi_profile_t *out);

/* Collect passive USB gadget-mode telemetry from UDC and power_supply sysfs.
 * Returns 0 when attached to a USB host, -1 when detached or unavailable. */
int usbi_collect_gadget(const char *root, usbi_profile_t *out);

/* Event monitor lifecycle. */
void usbi_init(usbi_monitor_t *m, const char *root);
int  usbi_open_uevent(usbi_monitor_t *m);   /* optional Linux netlink; safe on host */
void usbi_close(usbi_monitor_t *m);
int  usbi_fd(const usbi_monitor_t *m);      /* returns uevent fd or -1 */

/* Non-blocking poll of USB devices under m->root.
 * Deduplicates repeated events and handles connect/disconnect cleanly.
 * Returns USBI_EVT_CONNECTED, USBI_EVT_DISCONNECTED, or USBI_EVT_NONE. */
usbi_event_t usbi_poll(usbi_monitor_t *m);

/* Clears the current profile (e.g., on disconnect). */
void usbi_clear_profile(usbi_monitor_t *m);

/* Convenience helper returning 1 when a valid active profile exists. */
int usbi_has_active(const usbi_monitor_t *m);

#endif
