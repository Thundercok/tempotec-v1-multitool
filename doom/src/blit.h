#ifndef BLIT_H
#define BLIT_H

#include <stdint.h>

/* src: Doom's 320x200 palette picture. dst: the 240x320 panel, stride in pixels. The panel
 * is held sideways. rot 90: the picture's top is at the panel's right edge; 270: at its left. */
void blit_panel(uint16_t *dst, int stride, const uint8_t *src, const uint16_t pal[256], int rot);
/* A panel point as a point of the picture, 320x240. */
void blit_unrotate(int px, int py, int rot, int *x, int *y);

#endif
