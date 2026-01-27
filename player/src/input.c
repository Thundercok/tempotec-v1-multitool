#include "input.h"

action_t power_release(long held_ms)
{
    return held_ms >= POWER_HOLD_MS ? ACT_BACK : ACT_POWER;
}

#ifdef PLAYER_DEVICE
#include <fcntl.h>
#include <linux/input.h>
#include <time.h>
#include <unistd.h>

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static long power_down = -1;         /* when POWER went down, -1 if not held */

/* Key codes as the V1 reports them (docs/hardware.md, 2026-12-02):
 * event0 "md-gpio-keys" (power, previous), event2 "jz adc keyboard"
 * (play/pause, next, volume), event3 "earpods_adc" (headset buttons, same
 * codes). */
static const char *const devices[] = {
    "/dev/input/event0",
    "/dev/input/event2",
    "/dev/input/event3",
};
#define NDEV ((int)(sizeof devices / sizeof devices[0]))

static int fds[NDEV];
static int nfd;

int input_open(void)
{
    nfd = 0;
    for (int i = 0; i < NDEV; i++) {
        int fd = open(devices[i], O_RDONLY | O_NONBLOCK);
        if (fd >= 0)
            fds[nfd++] = fd;
    }
    return nfd;
}

int input_fds(int *out, int max)
{
    int n = nfd < max ? nfd : max;
    for (int i = 0; i < n; i++)
        out[i] = fds[i];
    return n;
}

static action_t map_key(unsigned code, int *repeatable)
{
    *repeatable = 0;
    switch (code) {
    case KEY_PLAYPAUSE:    return ACT_PLAYPAUSE;
    case KEY_NEXTSONG:     *repeatable = 1; return ACT_NEXT;
    case KEY_PREVIOUSSONG: *repeatable = 1; return ACT_PREV;
    case KEY_VOLUMEUP:     *repeatable = 1; return ACT_VOL_UP;
    case KEY_VOLUMEDOWN:   *repeatable = 1; return ACT_VOL_DOWN;
    default:               return ACT_NONE;
    }
}

int input_read(action_t *act)
{
    struct input_event ev;
    for (int i = 0; i < nfd; i++) {
        while (read(fds[i], &ev, sizeof ev) == (ssize_t)sizeof ev) {
            if (ev.type != EV_KEY)
                continue;
            if (ev.code == KEY_POWER) {
                if (ev.value == 1) {
                    power_down = now_ms();
                } else if (ev.value == 0 && power_down >= 0) {
                    long held = now_ms() - power_down;
                    power_down = -1;
                    *act = power_release(held);
                    return 1;
                }
                continue;
            }
            int repeatable;
            action_t a = map_key(ev.code, &repeatable);
            if (a == ACT_NONE)
                continue;
            /* value: 0 release, 1 press, 2 autorepeat */
            if (ev.value == 1 || (ev.value == 2 && repeatable)) {
                *act = a;
                return 1;
            }
        }
    }
    return 0;
}

void input_close(void)
{
    for (int i = 0; i < nfd; i++)
        close(fds[i]);
    nfd = 0;
}

#else /* host build: no keys */

int input_open(void) { return 0; }
int input_fds(int *out, int max) { (void)out; (void)max; return 0; }
int input_read(action_t *act) { (void)act; return 0; }
void input_close(void) {}

#endif
