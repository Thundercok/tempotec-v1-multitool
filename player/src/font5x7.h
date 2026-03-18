/* 5x7 bitmap font, ASCII 32..126. */
#ifndef PLAYER_FONT5X7_H
#define PLAYER_FONT5X7_H

#include <stdint.h>

/* Returns the 5 column bytes for `c`; bit 0 of each byte is the top row.
 * Characters outside 32..126 are drawn as a space. */
const uint8_t *font_glyph(char c);

#endif
