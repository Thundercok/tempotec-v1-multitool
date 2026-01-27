/* Two screens: the folder browser, and Now Playing. */
#ifndef PLAYER_UI_H
#define PLAYER_UI_H

#include "input.h"

void ui_init(const char *root);      /* browse from the card root */
void ui_action(action_t a);
void ui_track_finished(void);        /* the engine ended a track: play the next */
int ui_wants_draw(void);             /* 1 when the screen needs repainting */
void ui_draw(void);

#endif
