/* uacpump: the V1 as a USB DAC, stage 1. Runs ON THE V1, started by
 * firmware/tools/device/v1-usbdac once the uac_sa function is bound.
 *
 * Reads what the computer plays from /dev/uac_sa and writes it to the DAC
 * through audio.c (headphone port, 24-bit where the DAC takes it). The
 * protocol, read from the 1.3 kernel and seen on the V1 (docs/hardware.md,
 * "USB DAC beside ADB"):
 *   read(fd, buf, n)       n bytes of stereo 32-bit frames; 0 = fewer than n
 *                          wait (never blocks); -1 = no stream yet, or the
 *                          rate just changed
 *   ioctl(fd, 1, u32[3])   {kind, rate in Hz, 32}
 *   ioctl(fd, 0, int *)    1 when the kernel's ring is at least half full
 * The blocking DAC write paces the loop, so the ring holds the difference
 * between the computer's clock and the DAC's. The driver's feedback should
 * keep that difference bounded; the log line every 10 s is there to check.
 *
 *   uacpump [-v STEP] [-t SECONDS]
 *     -v  DAC volume 0..20, 3 dB a step, 20 = 0 dB (default 8 = -36 dB).
 *         Change it while running: echo 12 > /tmp/uacpump.vol
 *     -t  stop after SECONDS (default 0: until SIGTERM)
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "audio.h"

#define UAC_DEV "/dev/uac_sa"
#define VOL_FILE "/tmp/uacpump.vol"
#define VOL_MAX 20
#define CHUNK_FRAMES 512            /* 4 KiB a read; seen to work up to 192 kHz */
#define IDLE_MS 1000                /* no data this long: the computer stopped */

static volatile sig_atomic_t stop;
static void on_sig(int s) { (void)s; stop = 1; }

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static unsigned query_rate(int fd)
{
    unsigned info[3] = {0};
    return ioctl(fd, 1, info) == 0 ? info[1] : 0;
}

static int read_vol(int cur)
{
    FILE *f = fopen(VOL_FILE, "r");
    int v = cur;
    if (f) {
        if (fscanf(f, "%d", &v) != 1)
            v = cur;
        fclose(f);
    }
    return v < 0 ? 0 : v > VOL_MAX ? VOL_MAX : v;
}

int main(int argc, char **argv)
{
    int vol = 8, secs = 0, c;
    while ((c = getopt(argc, argv, "v:t:")) != -1) {
        if (c == 'v')
            vol = atoi(optarg);
        else if (c == 't')
            secs = atoi(optarg);
        else {
            fprintf(stderr, "usage: uacpump [-v 0..20] [-t seconds]\n");
            return 2;
        }
    }
    vol = vol < 0 ? 0 : vol > VOL_MAX ? VOL_MAX : vol;
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGTERM, on_sig);
    signal(SIGINT, on_sig);

    FILE *vf = fopen(VOL_FILE, "w");
    if (vf) {
        fprintf(vf, "%d\n", vol);
        fclose(vf);
    }

    int fd = -1;
    for (int i = 0; i < 50 && fd < 0 && !stop; i++) {
        fd = open(UAC_DEV, O_RDWR);
        if (fd < 0)
            usleep(100000);
    }
    if (fd < 0) {
        printf("open %s: %s\n", UAC_DEV, strerror(errno));
        return 1;
    }

    audio_init();
    audio_set_volume(vol, VOL_MAX, 0, 0);

    static int32_t buf[CHUNK_FRAMES * 2];
    unsigned rate = query_rate(fd), open_rate = 0;
    double t0 = now(), last_data = 0, next_log = t0 + 10, next_poll = t0 + 1;
    long frames = 0, zeros = 0, errs = 0, half = 0, polls = 0, open_fail = 0;
    printf("start: rate %u, volume %d/%d\n", rate, vol, VOL_MAX);

    while (!stop && (!secs || now() - t0 < secs)) {
        ssize_t n = read(fd, buf, sizeof buf);
        double t = now();
        if (n > 0) {
            last_data = t;
            if (open_rate != rate) {
                if (audio_open(rate, 2) != 0) {
                    if (open_fail++ % 50 == 0)
                        printf("[%7.1f] DAC busy or refused %u Hz\n", t - t0, rate);
                    usleep(20000);
                    continue;
                }
                audio_stats_t s;
                audio_get_stats(&s);
                printf("[%7.1f] playing %u Hz, %u-bit to the DAC\n", t - t0, rate, s.bits);
                open_rate = rate;
                /* What waited while the DAC opened is old (usbdac.c, drop_old). */
                for (int i = 0; i < 400 && read(fd, buf, sizeof buf) > 0; i++)
                    ;
                continue;
            }
            audio_write32(buf, (unsigned)n / 8);
            frames += n / 8;
        } else {
            if (n == 0) {
                zeros++;
                usleep(2000);
            } else {
                /* No stream, or the rate changed: ask again. */
                errs++;
                unsigned r = query_rate(fd);
                if (r && r != rate) {
                    printf("[%7.1f] rate %u -> %u\n", t - t0, rate, r);
                    rate = r;
                }
                usleep(10000);
            }
            if (open_rate && t - last_data > IDLE_MS / 1000.0) {
                audio_close();          /* give the DAC back while quiet */
                open_rate = 0;
                printf("[%7.1f] idle, DAC closed\n", t - t0);
            }
        }
        if (t >= next_poll) {
            int ready = 0;
            if (ioctl(fd, 0, &ready) == 0 && ready)
                half++;
            polls++;
            int v = read_vol(vol);
            if (v != vol) {
                vol = v;
                audio_set_volume(vol, VOL_MAX, 0, 0);
                printf("[%7.1f] volume %d/%d\n", t - t0, vol, VOL_MAX);
            }
            next_poll += 1;
        }
        if (t >= next_log) {
            audio_stats_t s;
            audio_get_stats(&s);
            printf("[%7.1f] %ld frames/10s (%.0f Hz) ring>=half %ld/%ld s, empty reads %ld, "
                   "errors %ld, underruns %u\n",
                   t - t0, frames, frames / 10.0, half, polls, zeros, errs, s.underruns);
            frames = zeros = errs = half = polls = 0;
            next_log += 10;
        }
    }
    audio_close();
    close(fd);
    printf("stopped\n");
    return 0;
}
