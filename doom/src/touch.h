/* The V1's touch screen (hyn_ts, multi-touch protocol A): each contact ends with
 * SYN_MT_REPORT, a frame with SYN_REPORT; an empty frame is the finger lifted. A touch at
 * exactly 0,0 comes each time the screen lights up and is none. */
#ifndef TOUCH_H
#define TOUCH_H

typedef struct { int down, x, y; int cx, cy, frame, got, fx, fy; } touch_t;
void touch_init(touch_t *t);
/* One evdev event. 1 when a frame ended: down, x and y are current. */
int touch_event(touch_t *t, int type, int code, int value);

#endif
