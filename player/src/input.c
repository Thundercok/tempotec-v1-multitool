#include "input.h"

action_t power_release(long held_ms)
{
    return held_ms >= POWER_HOLD_MS ? ACT_HOME : ACT_POWER;
}

#ifdef PLAYER_DEVICE
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static long power_down = -1;         /* when POWER went down, -1 if not held */
static int power_fired;              /* ACT_HOME already sent for this hold */
static long play_down = -1;          /* when PLAY went down, -1 if not held */
static int play_fired;               /* ACT_PLAY_HOLD already sent for this hold */

/* Software repeat of the held key. */
#define REPEAT_FIRST_MS 380
#define REPEAT_LIST_MS 70
#define REPEAT_VOL_MS 150
static unsigned held_code;           /* 0: none */
static action_t held_act;
static long next_repeat;
static int repeats;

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
static int bt_fd = -1;               /* the headphones' buttons */
static long bt_next;                 /* when to look for them again */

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
    if (bt_fd >= 0 && n < max)
        out[n++] = bt_fd;
    return n;
}

void input_bt(int on)
{
    if (!on || bt_fd >= 0) {
        if (!on && bt_fd >= 0) {
            close(bt_fd);
            bt_fd = -1;
        }
        return;
    }
    if (now_ms() < bt_next)
        return;
    bt_next = now_ms() + 3000;
    for (int i = 0; i < 16 && bt_fd < 0; i++) {
        char path[32], name[128] = "";
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        if (ioctl(fd, EVIOCGNAME(sizeof name - 1), name) > 0 && strstr(name, "(AVRCP)"))
            bt_fd = fd;
        else
            close(fd);
    }
}

static action_t bt_read(void)
{
    struct input_event ev;
    ssize_t n;
    while (bt_fd >= 0 && (n = read(bt_fd, &ev, sizeof ev)) != 0) {
        if (n < 0) {
            if (errno != EAGAIN) {   /* the headphones went */
                close(bt_fd);
                bt_fd = -1;
            }
            return ACT_NONE;
        }
        if (n != (ssize_t)sizeof ev || ev.type != EV_KEY || ev.value != 1)
            continue;
        switch (ev.code) {
        case KEY_PLAYCD:
        case KEY_PAUSECD:
        case KEY_PLAYPAUSE:    return ACT_BT_PLAY;
        case KEY_STOPCD:       return ACT_BT_STOP;
        case KEY_NEXTSONG:     return ACT_BT_NEXT;
        case KEY_PREVIOUSSONG: return ACT_BT_PREV;
        }
    }
    return ACT_NONE;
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

int input_repeats(void)
{
    return repeats;
}

int input_wait_ms(void)
{
    long w = 200;
    if (held_code) {
        long d = next_repeat - now_ms();
        if (d < w)
            w = d;
    }
    if (play_down >= 0 && !play_fired) {
        long d = play_down + PLAY_HOLD_MS - now_ms();
        if (d < w)
            w = d;
    }
    if (power_down >= 0 && !power_fired) {
        long d = power_down + POWER_HOLD_MS - now_ms();
        if (d < w)
            w = d;
    }
    return w < 5 ? 5 : (int)w;
}

int input_read(action_t *act)
{
    struct input_event ev;
    if ((*act = bt_read()) != ACT_NONE) {
        repeats = 0;
        return 1;
    }
    for (int i = 0; i < nfd; i++) {
        while (read(fds[i], &ev, sizeof ev) == (ssize_t)sizeof ev) {
            if (ev.type != EV_KEY)
                continue;
            if (ev.code == KEY_POWER) {
                if (ev.value == 1) {
                    power_down = now_ms();
                    power_fired = 0;
                } else if (ev.value == 0 && power_down >= 0) {
                    long held = now_ms() - power_down;
                    power_down = -1;
                    if (!power_fired) {
                        repeats = 0;
                        *act = power_release(held);
                        return 1;
                    }
                }
                continue;
            }
            if (ev.code == KEY_PLAYPAUSE) {
                /* Acts on release, so a hold can mean something else. */
                if (ev.value == 1) {
                    play_down = now_ms();
                    play_fired = 0;
                } else if (ev.value == 0 && play_down >= 0) {
                    play_down = -1;
                    if (!play_fired) {
                        repeats = 0;
                        *act = ACT_PLAYPAUSE;
                        return 1;
                    }
                }
                continue;
            }
            int repeatable;
            action_t a = map_key(ev.code, &repeatable);
            if (a == ACT_NONE)
                continue;
            /* value: 0 release, 1 press, 2 kernel autorepeat (ignored:
             * the repeat below is the same on every key) */
            if (ev.value == 1) {
                if (repeatable) {
                    held_code = ev.code;
                    held_act = a;
                    next_repeat = now_ms() + REPEAT_FIRST_MS;
                }
                repeats = 0;
                *act = a;
                return 1;
            }
            if (ev.value == 0 && ev.code == held_code)
                held_code = 0;
        }
    }
    if (power_down >= 0 && !power_fired && now_ms() - power_down >= POWER_HOLD_MS) {
        power_fired = 1;
        repeats = 0;
        *act = ACT_HOME;
        return 1;
    }
    if (play_down >= 0 && !play_fired && now_ms() - play_down >= PLAY_HOLD_MS) {
        play_fired = 1;
        repeats = 0;
        *act = ACT_PLAY_HOLD;
        return 1;
    }
    if (held_code && now_ms() >= next_repeat) {
        int vol = held_act == ACT_VOL_UP || held_act == ACT_VOL_DOWN;
        next_repeat = now_ms() + (vol ? REPEAT_VOL_MS : REPEAT_LIST_MS);
        repeats++;
        *act = held_act;
        return 1;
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
int input_repeats(void) { return 0; }
int input_wait_ms(void) { return 200; }
void input_close(void) {}
void input_bt(int on) { (void)on; }

#endif
