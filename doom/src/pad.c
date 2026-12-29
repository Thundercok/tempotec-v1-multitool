#include "pad.h"

#include <string.h>

#include "blit.h"
#include "doomkeys.h"

void pad_init(pad_t *p, int rot)
{
    memset(p, 0, sizeof *p);
    p->rot = rot;
}

/* Full: presses are lost, never releases (room is kept for them). */
static int put(pad_t *p, unsigned char key, int down)
{
    if (p->n >= (down ? PAD_Q - 16 : PAD_Q))
        return -1;
    p->q[(p->head + p->n++) % PAD_Q] = (unsigned short)(key | (down ? 0x100 : 0));
    return 0;
}

int pad_get(pad_t *p, int *pressed, unsigned char *key)
{
    if (!p->n)
        return 0;
    unsigned v = p->q[p->head];
    p->head = (p->head + 1) % PAD_Q;
    p->n--;
    *pressed = v >> 8;
    *key = (unsigned char)v;
    return 1;
}

pad_cmd_t pad_command(pad_t *p)
{
    pad_cmd_t c = p->cmd;
    p->cmd = PAD_NONE;
    return c;
}

static unsigned char code(pad_key_t k, const pad_ctx_t *c)
{
    static const unsigned char game[PK_N] = {KEY_USE, KEY_ESCAPE, KEY_FIRE, PAD_KEY_NEXTWEAPON, PAD_KEY_PREVWEAPON, 0};
    static const unsigned char menu[PK_N] = {KEY_ENTER, KEY_ESCAPE, KEY_BACKSPACE, KEY_UPARROW, KEY_DOWNARROW, 0};
    if (c->question)
        return k == PK_PLAY ? 'y' : k == PK_NEXT || k == PK_PREV ? 'n' : 0;
    return c->menu ? menu[k] : game[k];
}

void pad_button(pad_t *p, pad_key_t k, int down, uint32_t ms, const pad_ctx_t *c)
{
    if (k == PK_POWER) {
        if (down) {
            p->at[k] = ms;
            p->sent[k] = 1;
            p->power_done = 0;
        } else if (p->sent[k]) {
            p->sent[k] = 0;
            if (!p->power_done)
                p->cmd = PAD_SLEEP;
        }
        return;
    }
    if (down) {
        if (p->sent[k]) {                      /* down again before the last release went out */
            put(p, p->sent[k], 0);
            p->sent[k] = 0;
            p->late[k] = 0;
        }
        if (c->naming_empty && k == PK_PLAY)
            for (const char *s = c->level; *s; s++) {
                unsigned char l = (unsigned char)(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
                put(p, l, 1);
                put(p, l, 0);
            }
        unsigned char v = c->naming_empty && k == PK_PLAY ? KEY_ENTER : code(k, c);
        if (v && put(p, v, 1) == 0) {
            p->sent[k] = v;
            p->at[k] = ms;
        }
    } else if (p->sent[k]) {
        p->late[k] = 1;
        p->up_at[k] = ms - p->at[k] < PAD_MIN_HOLD_MS ? p->at[k] + PAD_MIN_HOLD_MS : ms;
        pad_tick(p, ms);
    }
}

static void hold(pad_t *p, int i, unsigned char key)
{
    if (p->stick[i] == key)
        return;
    if (p->stick[i])
        put(p, p->stick[i], 0);
    p->stick[i] = key && put(p, key, 1) == 0 ? key : 0;
}

void pad_touch(pad_t *p, int down, int px, int py, uint32_t ms)
{
    int x, y;
    (void)ms;
    blit_unrotate(px, py, p->rot, &x, &y);
    if (down && !p->touch)
        p->ox = x, p->oy = y;
    p->touch = down;
    int dx = down ? x - p->ox : 0, dy = down ? y - p->oy : 0;
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    hold(p, 0, ay > PAD_DEAD_PX ? (dy < 0 ? KEY_UPARROW : KEY_DOWNARROW) : 0);
    hold(p, 1, ax > PAD_DEAD_PX ? (dx < 0 ? KEY_LEFTARROW : KEY_RIGHTARROW) : 0);
    hold(p, 2, ax > PAD_RUN_PX || ay > PAD_RUN_PX ? KEY_RSHIFT : 0);
}

void pad_tick(pad_t *p, uint32_t ms)
{
    for (int k = 0; k < PK_POWER; k++)
        if (p->late[k] && (int32_t)(ms - p->up_at[k]) >= 0) {
            put(p, p->sent[k], 0);
            p->sent[k] = 0;
            p->late[k] = 0;
        }
    if (p->sent[PK_POWER] && !p->power_done && ms - p->at[PK_POWER] >= PAD_QUIT_MS) {
        p->power_done = 1;
        p->cmd = PAD_QUIT;
    }
}

void pad_release_all(pad_t *p)
{
    for (int k = 0; k < PK_POWER; k++) {
        if (p->sent[k])
            put(p, p->sent[k], 0);
        p->sent[k] = 0;
        p->late[k] = 0;
    }
    for (int i = 0; i < 3; i++)
        hold(p, i, 0);
    p->touch = 0;
}
