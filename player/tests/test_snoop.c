/* Snoop log (snoop.c): made-up days of a sleeping computer, one look a second. */
#include "../src/snoop.h"

#include <stdio.h>

static int fails;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    fails += !ok;
}

static long now;
static void run(snoop_t *s, snoop_link_t l, long secs)
{
    for (long i = 0; i < secs; i++)
        (void)snoop_step(s, l, now++);
}

int main(void)
{
    snoop_t s;
    now = 1000;
    snoop_start(&s, now);
    run(&s, SN_AWAKE, 600);
    check(!s.slept && s.wakes == 0 && s.n == 0, "awake from the start is no wake");
    check(snoop_awake_now(&s, now) == -1, "and nothing goes on");
    run(&s, SN_ASLEEP, 3600);
    check(s.slept && snoop_asleep(&s, now) >= 3599 && snoop_asleep(&s, now) <= 3600, "an hour asleep, while it sleeps");
    long at = now;
    run(&s, SN_AWAKE, 360);
    check(s.wakes == 1 && s.n == 1 && s.ev[0].kind == SE_WAKE && s.ev[0].at == at && s.ev[0].len == -1,
          "a wake begins at its first second, not when it is sure");
    check(snoop_awake_now(&s, now) == 360, "it goes on");
    run(&s, SN_ASLEEP, 100);
    check(s.ev[0].len == 360 && s.wakes == 1 && s.selfs == 0, "6 minutes awake");
    check(snoop_awake_now(&s, now) == -1, "it is over");

    run(&s, SN_AWAKE, 9);
    run(&s, SN_ASLEEP, 100);
    run(&s, SN_AWAKE, 2);
    run(&s, SN_ASLEEP, 100);
    check(s.selfs == 2 && s.wakes == 1 && s.n == 1, "wakes of 9 and 2 s are counted apart, not listed");

    /* The link goes away for a second as the computer sets it up again. */
    at = now;
    run(&s, SN_GONE, 1);
    run(&s, SN_AWAKE, 40);
    run(&s, SN_ASLEEP, 50);
    check(s.n == 2 && s.ev[1].kind == SE_WAKE && s.ev[1].at == at + 1 && s.ev[1].len == 40, "a gap of a second is no cable pulled");

    at = now;
    run(&s, SN_GONE, 20);
    check(s.n == 3 && s.ev[2].kind == SE_OUT && s.ev[2].at == at && s.ev[2].len == -1, "the cable out, from its first second");
    run(&s, SN_UNKNOWN, 5);
    check(s.link == SN_GONE, "what cannot be read changes nothing");
    run(&s, SN_ASLEEP, 10);
    check(s.ev[2].len == 25 && s.selfs == 2, "the cable in again");
    /* 3600, three times 100, the second without a link, 50, and 10 now */
    check(snoop_asleep(&s, now) == 3600 + 300 + 1 + 50 + 10, "asleep in all, without the wakes and the gap");

    run(&s, SN_AWAKE, 30);
    snoop_stop(&s, now);
    check(!snoop_step(&s, SN_ASLEEP, now + 5) && snoop_awake_now(&s, now + 500) == 30, "stopped: nothing changes any more");

    snoop_start(&s, now);
    check(s.on && !s.n && !s.slept && !s.wakes, "started again: empty");
    for (int i = 0; i < SNOOP_KEEP + 5; i++) {
        run(&s, SN_ASLEEP, 30);
        run(&s, SN_AWAKE, 20 + i);
    }
    check(s.n == SNOOP_KEEP && s.wakes == SNOOP_KEEP + 5 && s.ev[0].len == 25 && s.ev[s.n - 1].len == -1,
          "too many: the oldest go, the count stays");
    /* The cable out and in, seen from a computer that was awake before and after. */
    snoop_start(&s, now);
    run(&s, SN_ASLEEP, 100);
    run(&s, SN_AWAKE, 100);
    run(&s, SN_GONE, 20);
    run(&s, SN_AWAKE, 60);
    check(s.wakes == 1 && s.n == 2 && snoop_awake_now(&s, now) == -1, "the cable out and in while it is awake is no wake");
    run(&s, SN_GONE, 20);
    run(&s, SN_AWAKE, 5);
    run(&s, SN_ASLEEP, 50);
    check(s.selfs == 0, "nor a short one");
    run(&s, SN_GONE, 20);
    run(&s, SN_AWAKE, 60);
    check(s.wakes == 2 && snoop_awake_now(&s, now) == 60, "asleep, no link, then awake is one");

    snoop_start(&s, 0);
    now = 0;
    run(&s, SN_GONE, 10);
    check(s.n == 1 && s.link == SN_GONE, "started without a cable");
    printf(fails ? "%d FAILED\n" : "all ok\n", fails);
    return fails != 0;
}
