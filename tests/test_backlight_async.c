/* Host test for the V1's asynchronous screen blanking (BACKLIGHT_ASYNC_BLANK
 * in work/rockbox/firmware/target/hosted/backlight-unix.c, patch 0005).
 *
 * The real file is included, with sysfs_set_int() replaced by a stub that
 * can hold the helper thread inside a write. That makes the helper's
 * timing deterministic.
 *
 * Owner's report, 2026-12-08: the picture freezes while the music plays
 * on. lcd-linuxfb.c's redraw() skips every pan while lcd_unblanking is set,
 * so a flag that is never cleared freezes the picture with the backlight on.
 */
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "backlight-unix.c"

static pthread_mutex_t gate_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gate_cond = PTHREAD_COND_INITIALIZER;
static int gate_closed;   /* a write waits here while set */
static int in_write;      /* writes now waiting or running */
static int pans;          /* lcd_pan_after_unblank() calls */
static int fb_blank = -1, pwm = -1; /* last values written */

bool sysfs_set_int(const char *path, int value)
{
    pthread_mutex_lock(&gate_mtx);
    in_write++;
    pthread_cond_broadcast(&gate_cond);
    while (gate_closed)
        pthread_cond_wait(&gate_cond, &gate_mtx);
    if (path == sysfs_bl_power)
        fb_blank = value;
    else
        pwm = value;
    in_write--;
    pthread_cond_broadcast(&gate_cond);
    pthread_mutex_unlock(&gate_mtx);
    return true;
}

void lcd_pan_after_unblank(void)
{
    __atomic_add_fetch(&pans, 1, __ATOMIC_SEQ_CST);
}

void lcd_enable(bool on) { (void)on; }

void panicf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    abort();
}

static int failures;
#define CHECK(cond, what) do { if (!(cond)) { \
    printf("FAIL %s:%d: %s\n", __func__, __LINE__, what); failures++; } } while (0)

static void nap(void)
{
    struct timespec ts = { 0, 1000000 }; /* 1 ms */
    nanosleep(&ts, NULL);
}

/* The helper has nothing left to do and is not inside a write. */
static int helper_idle(void)
{
    pthread_mutex_lock(&bl_mtx);
    int idle = want_blank == done_blank && want_pwm == done_pwm;
    pthread_mutex_unlock(&bl_mtx);
    pthread_mutex_lock(&gate_mtx);
    idle = idle && in_write == 0;
    pthread_mutex_unlock(&gate_mtx);
    return idle;
}

static int wait_idle(void)
{
    for (int i = 0; i < 2000; i++) {
        if (helper_idle())
            return 1;
        nap();
    }
    return 0;
}

static void close_gate(void)
{
    pthread_mutex_lock(&gate_mtx);
    gate_closed = 1;
    pthread_mutex_unlock(&gate_mtx);
}

static void open_gate(void)
{
    pthread_mutex_lock(&gate_mtx);
    gate_closed = 0;
    pthread_cond_broadcast(&gate_cond);
    pthread_mutex_unlock(&gate_mtx);
}

/* Returns once the helper is blocked inside a write. */
static int wait_in_write(void)
{
    int ok = 1;
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += 2;
    pthread_mutex_lock(&gate_mtx);
    while (in_write == 0 && ok)
        ok = pthread_cond_timedwait(&gate_cond, &gate_mtx, &until) == 0;
    pthread_mutex_unlock(&gate_mtx);
    return ok;
}

static int unblanking(void)
{
    return __atomic_load_n(&lcd_unblanking, __ATOMIC_SEQ_CST);
}

/* Screen on and settled, as after boot. */
static void settle_on(void)
{
    backlight_hw_on();
    CHECK(wait_idle(), "helper did not settle after on");
}

/* A normal wake: the flag covers the unblank, then clears with one pan. */
static void test_wake_pans_once(void)
{
    backlight_hw_off();
    CHECK(wait_idle(), "helper did not settle after off");
    int before = pans;

    close_gate();
    backlight_hw_on();
    CHECK(wait_in_write(), "helper never wrote");
    CHECK(unblanking() == 1, "flag clear while the panel is still unblanking");
    open_gate();

    CHECK(wait_idle(), "helper did not settle after on");
    CHECK(unblanking() == 0, "flag still set after the unblank");
    CHECK(pans == before + 1, "no pan after the unblank");
    CHECK(fb_blank == BACKLIGHT_POWER_ON, "panel not unblanked");
    CHECK(pwm == bl_brightness, "brightness not restored");
}

/* Off and on again before the helper sees the off (a touch or key right as
 * the backlight times out). The helper never blanked, so nothing will
 * clear the flag unless the request leaves it clear. */
static void test_off_on_before_helper_runs(void)
{
    /* Hold the helper in a brightness write so it cannot see the off. */
    close_gate();
    backlight_hw_brightness(bl_brightness == 50 ? 40 : 50);
    CHECK(wait_in_write(), "helper never wrote");
    backlight_hw_off();
    backlight_hw_on();
    open_gate();

    CHECK(wait_idle(), "helper did not settle");
    CHECK(unblanking() == 0, "flag stuck: every redraw is skipped, picture frozen");
    CHECK(fb_blank == BACKLIGHT_POWER_ON, "panel left blanked");
}

/* The same race through lcd_sleep() (blank = POWER_OFF, 2 s after off). */
static void test_sleep_on_before_helper_runs(void)
{
    close_gate();
    backlight_hw_brightness(bl_brightness == 50 ? 40 : 50);
    CHECK(wait_in_write(), "helper never wrote");
    backlight_hw_off();
    lcd_sleep();
    backlight_hw_on();
    open_gate();

    CHECK(wait_idle(), "helper did not settle");
    CHECK(unblanking() == 0, "flag stuck after sleep and wake");
}

/* On then off before the helper runs: the panel stays dark, and the flag
 * must not stay set for the next wake to trip over. */
static void test_on_off_before_helper_runs(void)
{
    backlight_hw_off();
    CHECK(wait_idle(), "helper did not settle after off");
    close_gate();
    backlight_hw_brightness(bl_brightness == 50 ? 40 : 50); /* dark: no write */
    lcd_sleep();               /* blank 1 -> 4: the helper blocks in it */
    CHECK(wait_in_write(), "helper never wrote");
    backlight_hw_on();
    backlight_hw_off();
    open_gate();

    CHECK(wait_idle(), "helper did not settle");
    CHECK(unblanking() == 0, "flag left set while the panel is dark");
    CHECK(fb_blank != BACKLIGHT_POWER_ON, "panel lit after off");

    settle_on();
    CHECK(unblanking() == 0, "flag stuck after the next wake");
}

int main(void)
{
    settle_on();
    test_wake_pans_once();
    test_off_on_before_helper_runs();
    settle_on();
    test_sleep_on_before_helper_runs();
    settle_on();
    test_on_off_before_helper_runs();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("backlight async: all tests passed\n");
    return 0;
}
