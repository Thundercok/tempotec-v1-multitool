#include "touch.h"

#include <string.h>

void touch_init(touch_t *t)
{
    memset(t, 0, sizeof *t);
    t->cx = t->cy = -1;
}

int touch_event(touch_t *t, int type, int code, int value)
{
    if (type == 3 && code == 0x35) {           /* EV_ABS, ABS_MT_POSITION_X */
        t->cx = value;
    } else if (type == 3 && code == 0x36) {
        t->cy = value;
    } else if (type == 0 && code == 2) {       /* EV_SYN, SYN_MT_REPORT */
        t->frame = 1;
        if (t->cx >= 0 && t->cy >= 0 && (t->cx || t->cy) && !t->got)
            t->got = 1, t->fx = t->cx, t->fy = t->cy;
        t->cx = t->cy = -1;
    } else if (type == 0 && code == 0 && t->frame) {
        t->down = t->got;
        if (t->down)
            t->x = t->fx, t->y = t->fy;
        t->frame = t->got = 0;
        return 1;
    }
    return 0;
}
