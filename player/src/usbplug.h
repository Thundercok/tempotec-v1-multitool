/* What the V1 can read about its USB cable, for the plug screen and the
 * USB storage screen: the device controller's link state, ADB, and how much
 * the card has been written.
 *
 * Every path is under a root: "" on the V1, a fake tree in tests.
 *   <root>/sys/class/udc/<udc>/state                 link state (udc-core)
 *   <root>/sys/kernel/config/usb_gadget/adb_demo/UDC  ADB gadget bound
 *   <root>/proc/<pid>/stat                            adbd and its children
 *   <root>/sys/block/mmcblk0/stat                     card sectors read/written
 * None of these change anything; they are only read. */
#ifndef PLAYER_USBPLUG_H
#define PLAYER_USBPLUG_H

#include <stddef.h>

typedef enum {
    UP_HOST_UNKNOWN,     /* no udc state file, or a value not listed below */
    UP_HOST_NONE,        /* "not attached", "attached", "powered": no data link */
    UP_HOST_ENUM,        /* "default", "addressed", "reconnecting", "unauthenticated" */
    UP_HOST_CONFIGURED,  /* "configured": a host set a configuration */
    UP_HOST_SUSPENDED    /* "suspended": the host is asleep or suspended the port */
} up_host_t;

#define UP_MAX_PROCS 1024    /* /proc entries looked at, at most */

typedef struct {
    int udc_ok;                      /* 1: a udc state file was read */
    char udc_state[24];              /* its first line, "" if none */
    up_host_t host;
    int gadget_bound;                /* adb_demo/UDC: 1 names a UDC, 0 empty, -1 unreadable */
    int adbd_pid;                    /* 0: adbd not running */
    int adb_shells;                  /* processes whose parent is adbd */
    int blk_ok;                      /* 1: block stat read */
    unsigned long long sect_read;    /* 512-byte sectors, since boot */
    unsigned long long sect_written;
} usbplug_sample_t;

/* Pure helpers (tested on the host). */
up_host_t usbplug_host_from_state(const char *state);
/* /sys/block/<dev>/stat: fields 3 and 7 are sectors read and written.
 * 0 on success, -1 when the line has fewer than 7 numbers. */
int usbplug_parse_blkstat(const char *line, unsigned long long *rd, unsigned long long *wr);
/* /proc/<pid>/stat: "pid (comm) state ppid ...". comm may hold spaces and
 * ')', so it runs to the last ')'. 0 on success. */
int usbplug_parse_procstat(const char *line, int *pid, char *comm, size_t ccap, int *ppid);
/* KB/s from two sector counts dt_ms apart; 0 when dt_ms <= 0 or the count
 * went backwards. */
unsigned usbplug_rate_kbs(unsigned long long prev, unsigned long long cur, long dt_ms);
/* "512 KB", "12.4 MB", "1.2 GB" for a sector count. */
void usbplug_fmt_size(unsigned long long sectors, char *out, size_t cap);
/* "0 KB/s", "740 KB/s", "3.2 MB/s" (1024 KB = 1 MB). */
void usbplug_fmt_rate(unsigned kbs, char *out, size_t cap);
/* One line for the screen: what is on the other end of the cable. */
const char *usbplug_host_text(const usbplug_sample_t *s);

/* The link alone: one small file, cheap enough to read every second. */
up_host_t usbplug_host(const char *root);
/* Reads everything above under root. Never fails: what cannot be read is
 * left at its "unknown" value. */
void usbplug_sample(const char *root, usbplug_sample_t *s);

#endif
