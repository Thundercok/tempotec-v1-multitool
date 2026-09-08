/* A stand-in until the puzzle is here: Play wins, volume down loses. */
#include "breach_ui.h"

#include "gfx.h"
#include "ui_parts.h"
#include "ui_theme.h"

static breach_state_t state;

int breach_start(uint32_t seed, const breach_node_t *nodes, int n, int level, long now_ms)
{
    (void)seed, (void)now_ms;
    if (!nodes || n < 4 || n > BREACH_NODES || level < 0 || level > 2)
        return -1;
    state = BREACH_PLAYING;
    return 0;
}

void breach_stop(void) { state = BREACH_OFF; }
breach_state_t breach_state(void) { return state; }

int breach_action(action_t a, long now_ms)
{
    (void)now_ms;
    if (state != BREACH_PLAYING || a == ACT_BACK)
        return 1;
    if (a == ACT_PLAYPAUSE)
        state = BREACH_WON;
    else if (a == ACT_VOL_DOWN)
        state = BREACH_LOST;
    return 0;
}

int breach_tick(long now_ms) { (void)now_ms; return 0; }
int breach_wait_ms(void) { return 250; }

void breach_draw(void)
{
    gfx_clear(C_BG);
    draw_header("BREACH");
    draw_info(state == BREACH_WON ? "IN" : state == BREACH_LOST ? "FOUND OUT" : "STAND-IN", C_MUTED, "", C_DIM);
    draw_help("PLAY: WIN");
}

int breach_say(char *out, size_t cap) { (void)out, (void)cap; return 0; }
const char *breach_screen_name(void) { return "breach"; }
