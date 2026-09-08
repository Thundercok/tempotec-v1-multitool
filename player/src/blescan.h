/* Bluetooth detector: hears the short messages that nearby devices (tags,
 * earbuds, watches, phones) send out all the time, and how strong they are.
 *
 * It only listens. The scan is passive, so nothing is sent to anybody, it
 * never connects, and no address is written to a file.
 *
 * Three parts: the list of what was heard (blescan_*, no I/O, testable), the
 * radio on a raw HCI socket (blehw_*), and the clicks (blegeiger_*). */
#ifndef PLAYER_BLESCAN_H
#define PLAYER_BLESCAN_H

#include <stddef.h>
#include <stdint.h>

#define BLE_MAX 48                 /* devices kept */
#define BLE_GONE_MS 20000          /* silent this long: off the list */

typedef enum {
    BLE_UNKNOWN,
    BLE_TAG,                       /* Find My, away from its owner's phone: an AirTag or the like */
    BLE_FINDMY,                    /* Find My, its owner near */
    BLE_AIRPODS,
    BLE_APPLE,                     /* iPhone, iPad, Mac, Watch: they look the same */
    BLE_APPLETV,
    BLE_BEACON,
    BLE_SMARTTAG,                  /* Samsung */
    BLE_TILE,
    BLE_FASTPAIR,                  /* Google Fast Pair: earbuds mostly */
    BLE_WINDOWS,
    BLE_AUDIO, BLE_WATCH, BLE_PHONE, BLE_COMPUTER, BLE_INPUT, BLE_HEALTH, BLE_TV,
    BLE_GOOGLE,                    /* a tag in Google's Find Hub network */
    BLE_CHIPOLO,
    BLE_TRACKER,                   /* any maker, in the common "unwanted tracker" format */
    BLE_N_KINDS
} ble_kind_t;

typedef struct {
    uint8_t addr[6];               /* as in the packet: last byte first */
    uint8_t random;
    uint8_t kind;
    uint8_t away;                  /* a tag that says its owner is not near (a Tile never says) */
    int8_t rssi;                   /* the last one, dBm */
    int16_t level;                 /* smoothed, 1/16 dBm */
    unsigned seen;                 /* messages */
    long first_ms, last_ms;
    char name[32];                 /* what it calls itself, "" if it does not say */
    /* what an Apple device says about itself, 0 where it does not: */
    uint8_t act;                   /* its state, 1 more than the code sent */
    uint8_t wifi;                  /* it says its Wi-Fi is on */
    uint8_t bat[3];                /* earbud, the other one, case: 1 more than the percent */
    uint8_t says;                  /* BLE_SAYS_ */
} ble_dev_t;

#define BLE_SAYS_AIRPLAY 1
#define BLE_SAYS_HANDOFF 2
#define BLE_SAYS_HOTSPOT 4

typedef struct {
    ble_dev_t d[BLE_MAX];
    int n;
    unsigned reports;
} blescan_t;

void blescan_init(blescan_t *b);
/* One HCI packet as read from the socket (first byte 4: event). Returns how
 * many reports were in it, 0 for other or broken packets. */
int blescan_packet(blescan_t *b, const uint8_t *p, size_t len, long now_ms);
/* Drops what has gone silent, except `keep` (may be NULL). Returns 1 if
 * something went. */
int blescan_expire(blescan_t *b, long now_ms, const uint8_t keep[6]);
/* Strongest first, but a device only passes another when it is clearly
 * stronger, so the list does not dance. */
void blescan_sort(blescan_t *b);
int blescan_find(const blescan_t *b, const uint8_t addr[6]);     /* index, -1 */

int ble_dbm(const ble_dev_t *d);                 /* smoothed */
int ble_percent(int dbm);                        /* -100..-35 dBm: 0..100 */
/* "Very close", "Close", "Nearby", "Far". No metres: walls and bodies change
 * the strength more than distance does. */
const char *ble_near_text(int dbm);
const char *ble_kind_text(int kind);
int ble_is_tag(int kind);                        /* something made to be found */
/* The state in ble_dev_t.act. The codes are from the furiousMAC "continuity"
 * notes, found by watching devices; the others are shown as a number. */
const char *ble_act_text(int act);
int ble_act_known(int act);
int ble_in_use(int act);                         /* somebody is at it now */
/* Its name, or what kind it is, with the end of its address: "AirPods 4F2A". */
void ble_label(const ble_dev_t *d, char *out, size_t cap);

/* ---- radio ---- */

/* Brings the radio up if it is off and starts to listen. 0, or -1 with the
 * reason in blehw_error(). Never waits long: on our own OS Bluetooth itself may
 * have to start first, then blehw_starting() is 1 and blehw_poll() carries on. */
int blehw_start(void);
int blehw_starting(void);
/* Reads what has come in; never waits. New reports, or -1 when the radio is
 * gone. */
int blehw_poll(blescan_t *b, long now_ms);
/* Stops, and leaves the radio on or off as it was found. */
void blehw_stop(void);
int blehw_on(void);
const char *blehw_error(void);

/* ---- clicks ---- */

/* Milliseconds from one click to the next: 1200 far, 45 very close. */
int ble_click_ms(int dbm);
/* Writes `frames` stereo frames with clicks in them. *left: frames until the
 * next click, *pos: place inside the current click, -1 none. */
void ble_click_fill(int16_t *st, unsigned frames, unsigned rate, int gap_ms, int amp,
                    int *left, int *pos);
int blegeiger_start(void);                       /* takes the jack; 0 or -1 */
void blegeiger_set(int dbm, int heard);          /* heard 0: silence */
void blegeiger_stop(void);
int blegeiger_on(void);

#endif
