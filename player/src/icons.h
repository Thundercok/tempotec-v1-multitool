/* Small pictures for the cards behind Home. */
#ifndef PLAYER_ICONS_H
#define PLAYER_ICONS_H

#include <stdint.h>

#define ICON_PX 11

void icon_draw(const char *name, int x, int y, int k, uint32_t c);
int icon_has(const char *name);

#endif
