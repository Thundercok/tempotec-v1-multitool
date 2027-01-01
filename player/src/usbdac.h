/* Real USB DAC mode (/dev/uac_sa -> audio.c) for the V1.
 * See docs/hardware.md, "USB DAC beside ADB".
 *
 * The kernel's uac_sa function is bound to ADB's gadget by
 * firmware/tools/device/v1-usbdac (gadget-on / gadget-off), so ADB stays up
 * alongside USB audio. The host chooses the sample rate (32..384 kHz) and bit
 * depth; the kernel delivers stereo 32-bit little-endian frames from
 * /dev/uac_sa, and ioctl(fd, 1, u32[3]) reports the current rate.
 *
 * Caller must stop local playback (engine_halt) and close the DAC before
 * usbdac_start(), and ensure USB mass storage is off (single UDC).
 * The pump writes the player's own volume and balance to the DAC, as the engine
 * does only while it plays a song.
 */
#ifndef PLAYER_USBDAC_H
#define PLAYER_USBDAC_H

#include <stdint.h>

typedef enum {
    USBDAC_OFF = 0,
    USBDAC_STARTING,    /* binding gadget / waiting for /dev/uac_sa */
    USBDAC_NO_CABLE,    /* /dev/uac_sa open, but USB link is not configured */
    USBDAC_WAITING,     /* USB configured, waiting for host stream */
    USBDAC_PLAYING,     /* receiving audio and writing to DAC */
    USBDAC_STOPPING,    /* closing DAC and restoring ADB in background */
    USBDAC_FAILED       /* error; msg explains why */
} usbdac_state_t;

typedef struct {
    usbdac_state_t state;
    int simulated;          /* 1 on host build (no /dev/uac_sa) */
    int cable_ok;           /* 1 if UDC state is "configured" */
    unsigned rate;          /* Hz reported by ioctl(fd, 1, ...) */
    unsigned bits;          /* 16 or 24 actually opened on the DAC */
    int ring_half;          /* last ioctl(fd, 0, ...) result (0 or 1) */
    int level[2];           /* left, right: the peak of what comes in, 0..32768, falling */
    int silent;             /* 1 while playing: the computer has sent only zeros for HUSH_SEC */
    uint64_t frames;        /* total stereo frames written to DAC */
    unsigned underruns;     /* DAC underruns seen in this session */
    char msg[64];           /* human-readable status / error */
} usbdac_info_t;

/* Starts USB DAC mode asynchronously. Returns 0 on launch, -1 if unavailable. */
int usbdac_start(void);
/* Requests stop asynchronously (never blocks UI thread). */
void usbdac_stop(void);
/* Waits for background worker to exit and restore USB (call on shutdown). */
void usbdac_shutdown(void);
/* Copies the current state snapshot safely. */
void usbdac_get_info(usbdac_info_t *out);
/* Returns 1 if USB DAC is active (starting, no_cable, waiting, playing, stopping). */
int usbdac_active(void);
int usbdac_cable(void);                 /* 1: a computer is on the cable (asleep too) */
#ifndef PLAYER_DEVICE
void usbdac_sim(const usbdac_info_t *i);     /* tests: shows this state; NULL: off */
#endif

#endif
