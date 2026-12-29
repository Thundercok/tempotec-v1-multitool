/* Deleted files back from a USB stick: photos, videos, PDFs, documents. Deleting only
 * marks the room as free, so it looks through the free room (FAT and exFAT say which
 * that is; of another format, all of it) for the beginnings of files and copies each
 * that is whole to the card. The stick is only read, never written.
 *
 * What it cannot do: names are gone, and a file that lay in several pieces, or was
 * partly written over, does not come back. */
#ifndef PLAYER_RECOVER_H
#define PLAYER_RECOVER_H

#include <stdint.h>

enum { RV_JPG, RV_PNG, RV_PDF, RV_ZIP, RV_VID, RV_KINDS };     /* RV_ZIP: documents too */

typedef enum { RV_IDLE, RV_RUNNING, RV_DONE, RV_STOPPED, RV_FAILED } rv_state_t;

typedef struct {
    rv_state_t state;
    uint64_t done, total;          /* bytes looked at */
    int found[RV_KINDS], broken;   /* broken: began well, but not whole */
    int all;                       /* 1: free room unknown, looks at everything */
    char last[40];                 /* the last one saved: "0012.jpg, 3.1 MB" */
    char why[64];                  /* RV_FAILED */
} rv_info_t;

/* Looks through src (a device or an image) and saves into dir, made if missing. On
 * this thread, till the end or till *stop. 0 when it got to the end. */
int rv_scan(const char *src, const char *dir, rv_info_t *info, void (*tell)(const rv_info_t *), const volatile int *stop);

/* The same on a thread of its own. */
int rv_start(const char *src, const char *dir);
void rv_stop(void);                /* asks; the state says when */
void rv_get(rv_info_t *out);

/* USB sticks there now. sys: "/sys", dev: "/dev". Returns how many. */
typedef struct { char dev[64], name[48]; uint64_t bytes; } rv_source_t;
int rv_sources(const char *sys, const char *dev, rv_source_t *out, int max);

#endif
