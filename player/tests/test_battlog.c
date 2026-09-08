#include <stdio.h>
#include <string.h>

#include "battlog.h"

static int pass, fail;
#define OK(c, m) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", m, __LINE__); } } while (0)

static long now;
/* s seconds in one state, a tick every 10 s */
static int run(battlog_t *b, long s, battnow_t st)
{
    int save = 0;
    for (long i = 0; i < s; i += 10)
        save |= battlog_tick(b, now += 10000, &st);
    return save;
}

int main(void)
{
    battlog_t b, c;
    battlog_init(&b);
    battnow_t cable = {100, 1, 1, 0, 1}, bat = {100, 0, 1, 1, 0};
    OK(!run(&b, 100, cable) && !b.seen && battlog_left_min(&b) == -1, "on the cable: nothing recorded");
    OK(run(&b, 10, bat) && b.seen && b.live && b.n == 1, "cable out: a run begins");
    run(&b, 60, bat);                              /* a short first step */
    int unknown = 1;
    for (int p = 99; p >= 90; p--) {
        bat.pct = p;
        bat.screen = p > 97;
        run(&b, 360, bat);                         /* 6 min each: 10 h for 100 % */
        if (p > 96)
            unknown &= battlog_left_min(&b) == -1;
    }
    OK(unknown, "no guess from one or two steps");
    OK(b.n == 11 && b.pct[10] == 90, "a point for each percent");
    int left = battlog_left_min(&b);
    OK(left >= 535 && left <= 545, "90 % at 6 min each: 9 h left");
    OK(b.use_s >= 3650 && b.use_s <= 3670 && b.play_s == b.use_s && b.wifi_s == 0, "time in use");
    OK(b.screen_s > 700 && b.screen_s < 800, "time with the screen on");
    run(&b, 3600, bat);
    OK(battlog_left_min(&b) > left, "a step that lasts longer raises the guess");

    bat.pct = 91;
    run(&b, 60, bat);
    OK(b.n == 11 && b.live, "one percent up is noise");

    char t[4096];
    battlog_save(&b, t, sizeof t);
    OK(battlog_load(&c, t) == 0 && c.n == b.n && c.use_s == b.use_s && c.avg_s == b.avg_s &&
       c.pct[10] == 90 && c.t[10] == b.t[10], "saved and read back");
    bat.pct = 80;                                  /* it was off, and drained */
    now += 5;
    long use = c.use_s, avg = c.avg_s;
    (void)battlog_tick(&c, now, &bat);
    OK(c.pct[c.n - 1] == 80 && c.use_s == use && c.avg_s == avg, "a fall while off is not a fast step");
    battlog_load(&c, t);
    bat.pct = 100;
    (void)battlog_tick(&c, now, &bat);
    OK(c.n == 1 && c.pct[0] == 100 && c.use_s == 0, "charged while off: a new run");
    OK(battlog_left_min(&c) >= 590 && battlog_left_min(&c) <= 1300, "which starts from what earlier runs taught");

    bat.pct = 90;
    use = b.use_s;
    now += 8L * 3600 * 1000;
    (void)battlog_tick(&b, now, &bat);
    OK(b.use_s == use, "a long silence is not use");
    OK(run(&b, 10, cable) && !b.live && b.seen && battlog_left_min(&b) == -1, "cable in: the run is kept, no guess");

    OK(battlog_load(&c, "") == -1 && battlog_load(&c, "1 1 1 5 5 5 5 5 5 200\n") == -1 &&
       battlog_load(&c, "1 1 1 5 5 5 5 5 5 2\n90 5\n") == -1 && !c.seen && c.n == 0, "a broken file is refused");
    battlog_init(&c);                              /* 100 to 0: the table holds it */
    for (int p = 100; p >= 0; p--) {
        bat.pct = p;
        run(&c, 20, bat);
    }
    battlog_save(&c, t, sizeof t);
    OK(c.n == 101 && battlog_load(&b, t) == 0 && b.n == 101 && battlog_left_min(&c) <= 0, "a whole charge fits");

    battlog_time(560, t, sizeof t); OK(!strcmp(t, "9 h 20 min"), "hours and minutes");
    battlog_time(45, t, sizeof t); OK(!strcmp(t, "45 min"), "minutes");
    battlog_time(120, t, sizeof t); OK(!strcmp(t, "2 h"), "whole hours");
    printf("test_battlog: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
