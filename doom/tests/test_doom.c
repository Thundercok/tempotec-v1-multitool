/* The port's own parts: picture, finger, keys, sound. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "blit.h"
#include "doomkeys.h"
#include "mix.h"
#include "pad.h"
#include "touch.h"

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static void picture(void)
{
    static uint8_t src[320 * 200];
    static uint16_t pal[256], d[256 * 320];
    for (int i = 0; i < 256; i++)
        pal[i] = (uint16_t)(1000 + i);
    src[0] = 1, src[319] = 2, src[199 * 320] = 3, src[200 * 320 - 1] = 4;
    for (int stride = 240; stride <= 256; stride += 16) {
        memset(d, 0, sizeof d);
        blit_panel(d, stride, src, pal, 90);
        OK(d[239] == 1001 && d[319 * stride + 239] == 1002 && d[0] == 1003 && d[319 * stride] == 1004, "90: the four corners");
        int holes = 0, over = 0;
        for (int y = 0; y < 320; y++)
            for (int x = 0; x < stride; x++)
                holes += x < 240 && !d[y * stride + x], over += x >= 240 && d[y * stride + x];
        OK(!holes && !over, "every pixel, and none beyond");
    }
    blit_panel(d, 240, src, pal, 270);
    OK(d[319 * 240] == 1001 && d[0] == 1002 && d[319 * 240 + 239] == 1003 && d[239] == 1004, "270: the four corners");
    for (int y = 0; y < 200; y++)
        memset(src + y * 320, y, 320);
    blit_panel(d, 240, src, pal, 270);
    int bad = 0;
    for (int x = 1; x < 240; x++)
        bad += d[x] < d[x - 1] || d[x] > d[x - 1] + 1;
    OK(!bad && d[239] == 1199, "200 rows on 240: each once or twice, in order");
    int x, y;
    blit_unrotate(239, 0, 90, &x, &y);
    int a = x == 0 && y == 0;
    blit_unrotate(0, 319, 270, &x, &y);
    OK(a && x == 0 && y == 0, "a panel point back to the picture");
}

static int feed(touch_t *t, int x, int y)
{
    if (x >= 0)
        touch_event(t, 3, 0x35, x), touch_event(t, 3, 0x36, y);
    touch_event(t, 0, 2, 0);
    return touch_event(t, 0, 0, 0);
}

static void finger(void)
{
    touch_t t;
    touch_init(&t);
    OK(feed(&t, 100, 200) == 1 && t.down && t.x == 100 && t.y == 200, "a finger");
    OK(feed(&t, -1, 0) == 1 && !t.down, "lifted");
    OK(feed(&t, 0, 0) == 1 && !t.down, "0,0 is none");
    feed(&t, 5, 5), feed(&t, 0, 0);
    OK(!t.down, "nor does it hold one");
    OK(feed(&t, 0, 50) == 1 && t.down && t.y == 50, "the edge is one");
    OK(touch_event(&t, 0, 0, 0) == 0 && t.down, "a key's frame changes nothing");
}

static pad_t p;
static pad_ctx_t c;
/* All that came out, as text: +a3 -a3 */
static const char *out(void)
{
    static char s[400];
    int down;
    unsigned char k;
    s[0] = '\0';
    while (pad_get(&p, &down, &k))
        snprintf(s + strlen(s), sizeof s - strlen(s), "%s%c%02x", s[0] ? " " : "", down ? '+' : '-', k);
    return s;
}
static int is(const char *w) { const char *g = out(); if (strcmp(g, w) == 0) return 1; printf("  got \"%s\", not \"%s\"\n", g, w); return 0; }
static void fresh(int rot) { pad_init(&p, rot); memset(&c, 0, sizeof c); strcpy(c.level, "E1M3"); }

static void keys(void)
{
    static const pad_key_t k[] = {PK_PREV, PK_PLAY, PK_VOLUP, PK_VOLDOWN, PK_NEXT};
    fresh(90);
    for (int i = 0; i < 5; i++) pad_button(&p, k[i], 1, 0, &c);
    OK(is("+a3 +a2 +e0 +e1 +1b"), "in the game");
    fresh(90), c.menu = 1;
    for (int i = 0; i < 5; i++) pad_button(&p, k[i], 1, 0, &c);
    OK(is("+7f +0d +ad +af +1b"), "in a menu");
    fresh(90), c.menu = c.question = 1;
    pad_button(&p, PK_PLAY, 1, 0, &c), pad_button(&p, PK_PREV, 1, 0, &c);
    OK(is("+79 +6e"), "a question: y, n");
    fresh(90), c.menu = c.naming_empty = 1;
    pad_button(&p, PK_PLAY, 1, 0, &c);
    OK(is("+65 -65 +31 -31 +6d -6d +33 -33 +0d"), "a save gets the level's name");
    fresh(90);
    pad_button(&p, PK_PREV, 1, 0, &c), pad_button(&p, PK_PREV, 0, 5, &c), pad_tick(&p, 59);
    int early = is("+a3");
    pad_tick(&p, 60);
    OK(early && is("-a3"), "a quick press lasts 60 ms");
    pad_button(&p, PK_PREV, 1, 100, &c), pad_button(&p, PK_PREV, 0, 105, &c), pad_button(&p, PK_PREV, 1, 120, &c);
    OK(is("+a3 -a3 +a3"), "two quick ones are two");
    c.menu = 1;
    pad_button(&p, PK_PREV, 0, 500, &c);
    OK(is("-a3"), "a menu opened meanwhile: what went down comes up");
    fresh(90);
    pad_button(&p, PK_PREV, 1, 0, &c), pad_button(&p, PK_PLAY, 1, 10, &c), pad_button(&p, PK_PLAY, 0, 100, &c);
    OK(is("+a3 +a2 -a2"), "fire stays down while a door opens");

    for (int rot = 90; rot <= 270; rot += 180) {
        const int s = rot == 90 ? 1 : -1;          /* the picture's top on the panel */
        fresh(rot);
        pad_touch(&p, 1, 120, 160, 0), pad_touch(&p, 1, 120 + 11 * s, 160, 1);
        int still = is("");
        pad_touch(&p, 1, 120 + 13 * s, 160, 2);
        OK(still && is("+ad"), "the thumb: 12 px are nothing, 13 forward");
        pad_touch(&p, 1, 120 + 30 * s, 160 - 30 * s, 3);
        OK(is("+ac"), "and to the left");
        pad_touch(&p, 1, 120 + 46 * s, 160, 4);
        int run = is("-ac +b6");
        pad_touch(&p, 1, 120 + 20 * s, 160, 5);
        OK(run && is("-b6"), "far: runs, nearer: walks on");
        pad_touch(&p, 0, 0, 0, 6);
        OK(is("-ad"), "lifted: stands");
    }
    fresh(90);
    pad_button(&p, PK_PREV, 1, 0, &c), pad_button(&p, PK_PLAY, 1, 0, &c), pad_touch(&p, 1, 100, 100, 0), pad_touch(&p, 1, 160, 100, 0);
    out();
    pad_release_all(&p);
    int all = is("-a2 -a3 -ad -b6");
    pad_button(&p, PK_PREV, 0, 10, &c), pad_touch(&p, 0, 0, 0, 10), pad_tick(&p, 500);
    OK(all && is(""), "let go of all: nothing is stuck, nothing twice");
    pad_button(&p, PK_POWER, 1, 1000, &c), pad_tick(&p, 1200), pad_button(&p, PK_POWER, 0, 1200, &c);
    OK(pad_command(&p) == PAD_SLEEP && pad_command(&p) == PAD_NONE, "Power: sleep");
    pad_button(&p, PK_POWER, 1, 2000, &c), pad_tick(&p, 2999);
    int no = pad_command(&p) == PAD_NONE;
    pad_tick(&p, 3000);
    int quit = pad_command(&p) == PAD_QUIT;
    pad_button(&p, PK_POWER, 0, 3100, &c);
    OK(no && quit && pad_command(&p) == PAD_NONE, "held for a second: out, once");
    fresh(90);
    pad_button(&p, PK_PREV, 1, 0, &c);
    for (int i = 0; i < 200; i++) pad_touch(&p, 1, 100, 100, 0), pad_touch(&p, 1, 160, 100, 0), pad_touch(&p, 0, 0, 0, 0);
    pad_release_all(&p);
    int bal[256] = {0}, down;
    unsigned char v;
    while (pad_get(&p, &down, &v)) bal[v] += down ? 1 : -1;
    int stuck = 0;
    for (int i = 0; i < 256; i++) stuck += bal[i] > 0;
    OK(!stuck, "a flood of moves: no key stays down");
}

static void sound(void)
{
    static uint8_t l[2048] = {3, 0, 0x11, 0x2b};      /* 11025 Hz */
    static int16_t o[8192 * 2];
    const uint8_t *pcm;
    unsigned n, r;
    l[4] = 1032 & 255, l[5] = 1032 >> 8;
    OK(mix_lump(l, 1040, &pcm, &n, &r) == 0 && pcm == l + 24 && n == 1000 && r == 11025, "a sound lump");
    OK(mix_lump(l, 1039, &pcm, &n, &r) != 0 && mix_lump(l, 7, &pcm, &n, &r) != 0, "cut: refused");
    l[4] = 48, l[5] = 0;
    OK(mix_lump(l, 1040, &pcm, &n, &r) != 0, "empty: refused");
    memset(l, 255, sizeof l);
    mix_start(0, l, 1000, 11025, 127, 127);
    mix_render(o, 3990);
    int on = mix_playing(0);
    mix_render(o, 20);
    OK(on && !mix_playing(0), "1000 samples last 4000 frames");
    mix_start(1, l, 1000, 11025, 127, 0), mix_render(o, 100);
    OK(o[100] > 1000 && o[101] == 0, "left");
    mix_params(1, 127, 254), mix_render(o, 100);
    OK(o[100] == 0 && o[101] > 1000, "right");
    mix_params(1, 127, 127), mix_render(o, 100);
    OK(abs(o[100] - o[101]) <= o[100] / 50, "the middle");
    mix_stop(1), mix_render(o, 10);
    OK(!o[0] && !o[19], "stopped: silent at once");
    for (int i = 0; i < MIX_CH; i++) mix_start(i, l, 1000, 11025, 127, 127);
    mix_render(o, 100);
    OK(o[100] == 32767 && o[101] == 32767 && mix_loudest() == 32767, "sixteen at once: as loud as it gets, never turned over");
}

int main(void)
{
    picture(), finger(), keys(), sound();
    printf("doom port: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
