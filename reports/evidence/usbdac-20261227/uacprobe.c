/* Runs ON THE V1. Watch /dev/uac_sa: what ioctl 0/1 report, what read() returns,
 * and how many bytes per second arrive. Protocol as read from the 1.3 kernel:
 *   ioctl(fd, 0, int*)      1 when the ring buffer is at least half full
 *   ioctl(fd, 1, u32[3])    {kind (1, or 2 when a byte of the device is 4), rate Hz, 32}
 *   read(fd, buf, n)        n bytes, 0 = not enough yet (does not block),
 *                           -1 = no stream / n too big / rate just changed
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static double now(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

int main(int argc, char **argv) {
    int secs = argc > 1 ? atoi(argv[1]) : 30;
    int fd = open("/dev/uac_sa", O_RDWR);
    if (fd < 0) { printf("open: %s\n", strerror(errno)); return 1; }
    static int buf[1024];
    unsigned info[3] = {0}, last[3] = {9, 9, 9};
    double t0 = now(), tick = t0 + 1;
    long bytes = 0, n0 = 0, nerr = 0, nok = 0; int lasterr = 0, peak = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    while (now() - t0 < secs) {
        int r = ioctl(fd, 1, info);
        if (r == 0 && memcmp(info, last, sizeof info)) {
            printf("[%6.2f] ioctl1 kind=%u rate=%u bits=%u\n", now() - t0, info[0], info[1], info[2]);
            memcpy(last, info, sizeof info);
        } else if (r) printf("[%6.2f] ioctl1 failed: %s\n", now() - t0, strerror(errno));
        ssize_t n = read(fd, buf, sizeof buf);
        if (n > 0) {
            bytes += n; nok++;
            for (int i = 0; i < n / 4; i++) { int v = buf[i] >> 16; if (v < 0) v = -v; if (v > peak) peak = v; }
        } else if (n == 0) { n0++; usleep(2000); }
        else { nerr++; lasterr = errno; usleep(20000); }
        if (now() >= tick) {
            int ready = -1; ioctl(fd, 0, &ready);
            printf("[%6.2f] %ld B/s (= %ld Hz at 8 B/frame) ok=%ld zero=%ld err=%ld(%s) half_full=%d peak16=%d\n",
                   now() - t0, bytes, bytes / 8, nok, n0, nerr, nerr ? strerror(lasterr) : "-", ready, peak);
            bytes = n0 = nerr = nok = 0; peak = 0; tick += 1;
        }
    }
    close(fd);
    return 0;
}
