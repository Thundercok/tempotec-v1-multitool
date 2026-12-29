/* Live lab: the Mac builds a small program each time it is saved (lab/live.sh) and puts it
 * at LAB_RUN; while this page is open it runs at once, in place of the one before. */
#ifndef PLAYER_LAB_UI_H
#define PLAYER_LAB_UI_H

#include "input.h"

#ifndef LAB_DIR
#define LAB_DIR "/tmp/lab"
#endif
#define LAB_RUN LAB_DIR "/run"
#define LAB_LOG LAB_DIR "/log"
#define LAB_NAME LAB_DIR "/name"

void labui_open(void);
int labui_action(action_t a);          /* 1: leave the page, 2: run it */
int labui_tick(long now_ms);           /* 1: draw again, 2: a new one is there, run it */
void labui_ran(int rc);                /* what guest_run() returned */
void labui_draw(void);

#endif
