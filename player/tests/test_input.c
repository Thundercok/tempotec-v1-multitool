/* Held keys (src/input.c): a hold is as long as the finger was on the key, by the
 * key's own time stamps, however late the player reads them. */
#include "../src/input.h"

#include <stdio.h>

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

int main(void)
{
    hold_t h = HOLD_NONE;
    OK(hold_up(&h, 100, 1000) == HOLD_NOTHING, "a release without a press is nothing");
    OK(!hold_due(&h, 99999, 1000), "nor does it ever come due");

    hold_down(&h, 5000);
    OK(hold_up(&h, 5200, 1000) == HOLD_SHORT, "200 ms: short");
    OK(hold_up(&h, 5300, 1000) == HOLD_NOTHING, "released once");

    hold_down(&h, 5000);
    OK(!hold_due(&h, 5999, 1000) && hold_due(&h, 6000, 1000), "due at 1 s, while still held");
    OK(!hold_due(&h, 6100, 1000), "once only");
    OK(hold_up(&h, 6200, 1000) == HOLD_NOTHING, "and its release does nothing more");

    /* The player was busy: both are read together, 1.2 s apart by the key. */
    hold_down(&h, 5000);
    OK(hold_up(&h, 6200, 1000) == HOLD_LONG, "read late, still a hold");

    /* The press is read 300 ms late, the hold is due 1 s after the finger. */
    hold_down(&h, 5000);
    OK(hold_due(&h, 6000, 1000), "due counts from the finger, not from the reading");

    /* A stamp from another clock, or none: the time of reading. */
    OK(hold_stamp(5000, 5300) == 5000, "a stamp a little old is right");
    OK(hold_stamp(5301, 5300) == 5300, "none from the future");
    OK(hold_stamp(0, 900000) == 900000, "none from long ago");

    printf("input: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
