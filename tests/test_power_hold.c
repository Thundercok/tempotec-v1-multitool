/* Host test for the V1's power-hold filter (Rockbox patch,
 * firmware/target/hosted/hiby/tempotecv1/power-hold.c).
 * Build and run: tests/test_power_hold.sh */
#include <stdio.h>
#include <string.h>
#include "power-hold.h"

#define PWR  POWER_HOLD_BUTTON
#define VOLU 0x10
#define PLAY 0x08

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

/* Feed `buttons` for ticks [from, to), one read per tick. Counts events and
 * ORs together everything reported. */
struct run { int reported; int screen_off; int power_off; int last; };

static void feed(struct power_hold *ph, struct run *r, int buttons,
                 long from, long to)
{
    for (long t = from; t < to; t++) {
        int out = power_hold_filter(ph, buttons, t);
        r->reported |= out;
        r->last = out;
        if (ph->event == POWER_HOLD_SCREEN_OFF) r->screen_off++;
        if (ph->event == POWER_HOLD_POWER_OFF)  r->power_off++;
    }
}

static void short_press_reported_on_release(void)
{
    struct power_hold ph; power_hold_init(&ph);
    struct run r; memset(&r, 0, sizeof r);
    feed(&ph, &r, PWR, 0, 20);              /* 0.2 s */
    CHECK(r.reported == 0);                 /* hidden while held */
    int out = power_hold_filter(&ph, 0, 20); /* released */
    CHECK(out == PWR);                      /* press reported now */
    out = power_hold_filter(&ph, 0, 21);
    CHECK(out == 0);                        /* then the release */
    CHECK(r.screen_off == 0 && r.power_off == 0);
}

static void one_second_turns_screen_off_once(void)
{
    struct power_hold ph; power_hold_init(&ph);
    struct run r; memset(&r, 0, sizeof r);
    feed(&ph, &r, PWR, 0, POWER_HOLD_OFF_TICKS + 50);
    feed(&ph, &r, 0, POWER_HOLD_OFF_TICKS + 50, POWER_HOLD_OFF_TICKS + 60);
    CHECK(r.screen_off == 1);
    CHECK(r.power_off == 0);
    CHECK(r.reported == 0);                 /* power never reported */
}

static void screen_off_fires_at_one_second_not_before(void)
{
    struct power_hold ph; power_hold_init(&ph);
    struct run r; memset(&r, 0, sizeof r);
    feed(&ph, &r, PWR, 0, POWER_HOLD_OFF_TICKS);
    CHECK(r.screen_off == 0);
    feed(&ph, &r, PWR, POWER_HOLD_OFF_TICKS, POWER_HOLD_OFF_TICKS + 1);
    CHECK(r.screen_off == 1);
}

static void three_seconds_powers_off_once(void)
{
    struct power_hold ph; power_hold_init(&ph);
    struct run r; memset(&r, 0, sizeof r);
    feed(&ph, &r, PWR, 0, POWER_HOLD_POWEROFF_TICKS + 200);
    feed(&ph, &r, 0, POWER_HOLD_POWEROFF_TICKS + 200,
         POWER_HOLD_POWEROFF_TICKS + 210);
    CHECK(r.screen_off == 1);
    CHECK(r.power_off == 1);
    CHECK(r.reported == 0);
}

static void power_plus_key_is_a_combo(void)
{
    struct power_hold ph; power_hold_init(&ph);
    struct run r; memset(&r, 0, sizeof r);
    feed(&ph, &r, PWR, 0, 10);
    CHECK(r.reported == 0);
    int out = power_hold_filter(&ph, PWR | VOLU, 10);
    CHECK(out == (PWR | VOLU));             /* keylock combo reaches keymap */
    feed(&ph, &r, PWR | VOLU, 11, 11 + POWER_HOLD_POWEROFF_TICKS);
    CHECK(r.last == (PWR | VOLU));          /* still held, no hold actions */
    CHECK(r.screen_off == 0 && r.power_off == 0);
    out = power_hold_filter(&ph, 0, 400);
    CHECK(out == 0);
}

static void other_keys_pass_untouched(void)
{
    struct power_hold ph; power_hold_init(&ph);
    struct run r; memset(&r, 0, sizeof r);
    feed(&ph, &r, PLAY, 0, 300);
    CHECK(r.last == PLAY);
    CHECK(r.screen_off == 0 && r.power_off == 0);
    /* touch bits (outside POWER_HOLD_KEYS) pass even while power is held */
    feed(&ph, &r, 0, 300, 301);
    int out = power_hold_filter(&ph, PWR | 0x40000, 301);
    CHECK(out == 0x40000);
}

static void keys_while_dark_hold_pass(void)
{
    /* after the screen went off, other keys still work while power is held */
    struct power_hold ph; power_hold_init(&ph);
    struct run r; memset(&r, 0, sizeof r);
    feed(&ph, &r, PWR, 0, POWER_HOLD_OFF_TICKS + 5);
    int out = power_hold_filter(&ph, PWR | VOLU, POWER_HOLD_OFF_TICKS + 5);
    CHECK(out == VOLU);
}

static void second_press_works_after_hold(void)
{
    struct power_hold ph; power_hold_init(&ph);
    struct run r; memset(&r, 0, sizeof r);
    feed(&ph, &r, PWR, 0, POWER_HOLD_OFF_TICKS + 5);
    feed(&ph, &r, 0, POWER_HOLD_OFF_TICKS + 5, POWER_HOLD_OFF_TICKS + 10);
    memset(&r, 0, sizeof r);
    feed(&ph, &r, PWR, 500, 510);
    int out = power_hold_filter(&ph, 0, 510);
    CHECK(out == PWR);                      /* short press to wake */
    CHECK(r.screen_off == 0);
}

static void tick_wrap_does_not_misfire(void)
{
    struct power_hold ph; power_hold_init(&ph);
    struct run r; memset(&r, 0, sizeof r);
    long start = 0x7fffffffL - 10;          /* LONG_MAX on 32-bit MIPS */
    feed(&ph, &r, PWR, start, start + 20);  /* crosses the wrap */
    CHECK(r.screen_off == 0 && r.power_off == 0);
    int out = power_hold_filter(&ph, 0, start + 20);
    CHECK(out == PWR);
}

int main(void)
{
    struct { const char *name; void (*fn)(void); } tests[] = {
        { "short_press_reported_on_release", short_press_reported_on_release },
        { "one_second_turns_screen_off_once", one_second_turns_screen_off_once },
        { "screen_off_fires_at_one_second_not_before", screen_off_fires_at_one_second_not_before },
        { "three_seconds_powers_off_once", three_seconds_powers_off_once },
        { "power_plus_key_is_a_combo", power_plus_key_is_a_combo },
        { "other_keys_pass_untouched", other_keys_pass_untouched },
        { "keys_while_dark_hold_pass", keys_while_dark_hold_pass },
        { "second_press_works_after_hold", second_press_works_after_hold },
        { "tick_wrap_does_not_misfire", tick_wrap_does_not_misfire },
    };
    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        int before = failures;
        tests[i].fn();
        printf("%s %s\n", failures == before ? "ok  " : "FAIL", tests[i].name);
    }
    printf("%d failure(s)\n", failures);
    return failures != 0;
}
