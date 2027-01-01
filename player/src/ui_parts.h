/* The parts of ui.c that screens in files of their own draw with. */
#ifndef PLAYER_UI_PARTS_H
#define PLAYER_UI_PARTS_H

#include <stdint.h>

#include "font_data.h"

/* Text centred by its capitals between y and y + h, cut at max_w. */
int text_mid(const font_t *f, int x, int y, int h, const char *s, uint32_t c, int max_w);
int text_mid_right(const font_t *f, int x1, int y, int h, const char *s, uint32_t c);

void draw_header(const char *title);
/* Under the header: what the screen holds, and where the cursor is. */
void draw_info(const char *left, uint32_t lc, const char *right, uint32_t rc);
void draw_info_name(const char *name, const char *right, uint32_t rc);
/* One line, 28 high: the label left, its value right. live: Play does something. */
void draw_row1(int y, int sel, const char *label, const char *val, int live);
void draw_row2(int y, int sel, const char *l1, const char *l2, uint32_t c2,
               const char *right, uint32_t rc);
/* On or off, its right edge at x1, in the middle of h. Slides over when it has just changed. */
#define SWITCH_W 24
void draw_switch(int x1, int y, int h, int on, int sel);
/* draw_row1 with a switch for its value. */
void draw_row_switch(int y, int sel, const char *label, int on);
void draw_scroll(int y, int h, int top_row, int vis, int n);
void draw_help(const char *hint);
void draw_help_back(const char *hint, const char *back);     /* Back does something else here */

#define FACT_H 22                  /* a fact, with the line under it */
#define HEAD_H 16                  /* a small heading */
void draw_card(int y, int h);
#define REEL_Y 104                 /* letters to pick from, under what is typed */
#define REEL_H 38
void draw_typed(const char *s, const char *hint);
void draw_reel(int y);
void draw_reel_key(int y, int at, const char *label);
void draw_fact(int y, const char *label, const char *val, uint32_t c);
void draw_head(int y, const char *s);
/* A picture, what goes on, and what to do: in the middle between y and end. */
void draw_state(int y, int end, const char *icon, uint32_t ic, const char *what, const char *hint);
/* The same for a page with nothing on it, from y down. */
void draw_none(int y, const char *what, const char *hint);

#define PART_TOP 56                /* first row, under the info bar */
#define PART_ROW1 28               /* a one-line row */
#define PART_ROW2 39               /* a two-line row */
#define PART_LINE1 3               /* its name, 17 high */
#define PART_LINE2 21              /* its second line, 14 high */
#define PART_END 294               /* the help bar begins */

#endif
