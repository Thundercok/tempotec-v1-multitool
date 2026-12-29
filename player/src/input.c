#include "input.h"

action_t power_release(long held_ms)
{
    return held_ms >= POWER_HOLD_MS ? ACT_HOME : ACT_POWER;
}

void hold_down(hold_t *h, long at)
{
    h->down = at;
    h->fired = 0;
}

int hold_up(hold_t *h, long at, long limit)
{
    long held = at - h->down;
    int was = h->down >= 0 && !h->fired;
    h->down = -1;
    return !was ? HOLD_NOTHING : held >= limit ? HOLD_LONG : HOLD_SHORT;
}

int hold_due(hold_t *h, long now, long limit)
{
    if (h->down < 0 || h->fired || now - h->down < limit)
        return 0;
    return h->fired = 1;
}

long hold_stamp(long stamp, long now)
{
    return stamp > now || now - stamp > 10000 ? now : stamp;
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

static hold_t power = HOLD_NONE, play = HOLD_NONE;

#ifndef EVIOCSCLOCKID
#define EVIOCSCLOCKID _IOW('E', 0xa0, int)
#endif

/* When the key moved. Stamped by our clock (input_open asked for it); if the
 * kernel would not, the stamp is far off and the time of reading has to do. */
static long ev_ms(const struct input_event *ev)
{
    return hold_stamp((long)ev->time.tv_sec * 1000 + ev->time.tv_usec / 1000, now_ms());
}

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
        int clk = CLOCK_MONOTONIC;
        if (fd >= 0) {
            (void)ioctl(fd, EVIOCSCLOCKID, &clk);
            fds[nfd++] = fd;
        }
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
    if (play.down >= 0 && !play.fired) {
        long d = play.down + PLAY_HOLD_MS - now_ms();
        if (d < w)
            w = d;
    }
    if (power.down >= 0 && !power.fired) {
        long d = power.down + POWER_HOLD_MS - now_ms();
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
                    hold_down(&power, ev_ms(&ev));
                } else if (ev.value == 0) {
                    int k = hold_up(&power, ev_ms(&ev), POWER_HOLD_MS);
                    if (k != HOLD_NOTHING) {
                        repeats = 0;
                        *act = k == HOLD_LONG ? ACT_HOME : ACT_POWER;
                        return 1;
                    }
                }
                continue;
            }
            if (ev.code == KEY_PLAYPAUSE) {
                /* Acts on release, so a hold can mean something else. */
                if (ev.value == 1) {
                    hold_down(&play, ev_ms(&ev));
                } else if (ev.value == 0) {
                    int k = hold_up(&play, ev_ms(&ev), PLAY_HOLD_MS);
                    if (k != HOLD_NOTHING) {
                        repeats = 0;
                        *act = k == HOLD_LONG ? ACT_PLAY_HOLD : ACT_PLAYPAUSE;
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
    if (hold_due(&power, now_ms(), POWER_HOLD_MS)) {
        repeats = 0;
        *act = ACT_HOME;
        return 1;
    }
    if (hold_due(&play, now_ms(), PLAY_HOLD_MS)) {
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
