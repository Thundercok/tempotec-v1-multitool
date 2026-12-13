#include "hidkbd.h"

#include <stdlib.h>
#include <string.h>

void hidkbd_pack(const hid_report_t *rep, uint8_t out[HIDKBD_REPORT_LEN])
{
    memset(out, 0, HIDKBD_REPORT_LEN);
    if (!rep)
        return;
    out[0] = rep->mod;
    out[1] = 0;
    for (int i = 0; i < DUCKY_MAX_KEYS; i++)
        out[2 + i] = rep->keys[i];
}

#ifdef PLAYER_DEVICE
/* ---- device: write to the HID gadget char node ---- */
#include <fcntl.h>
#include <unistd.h>

struct hidkbd {
    int fd;
};

hidkbd_t *hidkbd_open(const char *dev_path)
{
    const char *path = (dev_path && dev_path[0]) ? dev_path : HIDKBD_DEFAULT_DEV;
    int fd = open(path, O_WRONLY);
    if (fd < 0)
        return NULL;   /* gadget not set up (run v1-hid) or usb_f_hid missing */
    hidkbd_t *k = calloc(1, sizeof *k);
    if (!k) {
        close(fd);
        return NULL;
    }
    k->fd = fd;
    return k;
}

int hidkbd_write_raw(hidkbd_t *k, const uint8_t report[HIDKBD_REPORT_LEN])
{
    if (!k || k->fd < 0)
        return -1;
    ssize_t n = write(k->fd, report, HIDKBD_REPORT_LEN);
    if (n != (ssize_t)HIDKBD_REPORT_LEN)
        return -1;
    return 0;
}

int hidkbd_press(hidkbd_t *k, const hid_report_t *rep)
{
    uint8_t buf[HIDKBD_REPORT_LEN];
    hidkbd_pack(rep, buf);
    if (hidkbd_write_raw(k, buf) != 0)
        return -1;
    usleep(2000);   /* let the host see the press before the release */
    uint8_t release[HIDKBD_REPORT_LEN] = {0};
    return hidkbd_write_raw(k, release);
}

void hidkbd_close(hidkbd_t *k)
{
    if (!k)
        return;
    if (k->fd >= 0) {
        uint8_t release[HIDKBD_REPORT_LEN] = {0};
        (void)write(k->fd, release, HIDKBD_REPORT_LEN);   /* don't leave keys held */
        close(k->fd);
    }
    free(k);
}

unsigned hidkbd_log_count(const hidkbd_t *k) { (void)k; return 0; }
int hidkbd_log_at(const hidkbd_t *k, unsigned i, uint8_t out[HIDKBD_REPORT_LEN])
{
    (void)k; (void)i; (void)out;
    return -1;   /* device build keeps no log */
}

#else
/* ---- host: record every report so the pipeline is testable ---- */
struct hidkbd {
    uint8_t (*log)[HIDKBD_REPORT_LEN];
    unsigned count;
    unsigned cap;
};

hidkbd_t *hidkbd_open(const char *dev_path)
{
    (void)dev_path;
    hidkbd_t *k = calloc(1, sizeof *k);
    if (!k)
        return NULL;
    k->cap = 64;
    k->log = malloc((size_t)k->cap * HIDKBD_REPORT_LEN);
    if (!k->log) {
        free(k);
        return NULL;
    }
    return k;
}

int hidkbd_write_raw(hidkbd_t *k, const uint8_t report[HIDKBD_REPORT_LEN])
{
    if (!k)
        return -1;
    if (k->count == k->cap) {
        unsigned nc = k->cap * 2;
        void *p = realloc(k->log, (size_t)nc * HIDKBD_REPORT_LEN);
        if (!p)
            return -1;
        k->log = p;
        k->cap = nc;
    }
    memcpy(k->log[k->count++], report, HIDKBD_REPORT_LEN);
    return 0;
}

int hidkbd_press(hidkbd_t *k, const hid_report_t *rep)
{
    uint8_t buf[HIDKBD_REPORT_LEN];
    hidkbd_pack(rep, buf);
    if (hidkbd_write_raw(k, buf) != 0)
        return -1;
    uint8_t release[HIDKBD_REPORT_LEN] = {0};
    return hidkbd_write_raw(k, release);
}

void hidkbd_close(hidkbd_t *k)
{
    if (!k)
        return;
    free(k->log);
    free(k);
}

unsigned hidkbd_log_count(const hidkbd_t *k) { return k ? k->count : 0; }

int hidkbd_log_at(const hidkbd_t *k, unsigned i, uint8_t out[HIDKBD_REPORT_LEN])
{
    if (!k || i >= k->count)
        return -1;
    memcpy(out, k->log[i], HIDKBD_REPORT_LEN);
    return 0;
}
#endif
