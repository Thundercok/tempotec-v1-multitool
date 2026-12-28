/* The drawing parts of ui.c, for a test that links a screen without ui.c. */
#include "ui_parts.h"

int text_mid(const font_t *f, int x, int y, int h, const char *s, uint32_t c, int max_w)
{
    (void)f; (void)x; (void)y; (void)h; (void)s; (void)c; (void)max_w;
    return x;
}
int text_mid_right(const font_t *f, int x1, int y, int h, const char *s, uint32_t c)
{
    (void)f; (void)y; (void)h; (void)s; (void)c;
    return x1;
}
void draw_header(const char *title) { (void)title; }
void draw_info(const char *l, uint32_t lc, const char *r, uint32_t rc)
{
    (void)l; (void)lc; (void)r; (void)rc;
}
void draw_scroll(int y, int h, int top, int vis, int n)
{
    (void)y; (void)h; (void)top; (void)vis; (void)n;
}
void draw_help(const char *hint) { (void)hint; }
void draw_info_name(const char *n, const char *r, uint32_t c) { (void)n; (void)r; (void)c; }
void draw_typed(const char *s, const char *h) { (void)s; (void)h; }
void draw_reel(int y) { (void)y; }
void draw_reel_key(int y, int a, const char *l) { (void)y; (void)a; (void)l; }
void draw_card(int y, int h) { (void)y; (void)h; }
void draw_fact(int y, const char *l, const char *v, uint32_t c) { (void)y; (void)l; (void)v; (void)c; }
void draw_head(int y, const char *s) { (void)y; (void)s; }
void draw_state(int y, int end, const char *i, uint32_t ic, const char *w, const char *h)
{ (void)y; (void)end; (void)i; (void)ic; (void)w; (void)h; }
void draw_none(int y, const char *w, const char *h) { (void)y; (void)w; (void)h; }
