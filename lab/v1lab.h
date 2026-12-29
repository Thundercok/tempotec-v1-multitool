/* The V1 for small programs of your own. Drawing is player/src/gfx.h: gfx_clear, gfx_rect,
 * gfx_circle, gfx_text(&font_g11, x, y, "text", 0xRRGGBB, 0) and more, 240 x 320.
 *
 *   #include "v1lab.h"
 *   int main(void) {
 *       lab_begin();
 *       while (lab_frame()) { gfx_clear(0); ...; }
 *   }
 *
 * Hold Back on the V1 to end a program. printf goes to the Mac and to the V1's page. */
#ifndef V1LAB_H
#define V1LAB_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "font_data.h"
#include "gfx.h"

#define W 240
#define H 320

void lab_begin(void);
int lab_frame(void);                   /* shows what was drawn, reads keys and finger; always 1 */
double lab_time(void);                 /* seconds since lab_begin */
double lab_dt(void);                   /* seconds the last frame took */
int lab_pressed(char key);             /* went down since the last frame: 'P' '<' '>' '+' '-' */
int lab_down(char key);                /* is down */
int lab_touch(int *x, int *y);         /* 1: a finger is there */
void lab_tone(double hz, double seconds, double loud);       /* loud 0..1; up to 8 at once, dies away */
double lab_random(void);               /* 0..1 */

#endif
