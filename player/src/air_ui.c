#include "air_ui.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "air.h"
#include "chime.h"
#include "font_data.h"
#include "gfx.h"
#include "ui_parts.h"
#include "ui_theme.h"

#define CARD_H 102
#define ROWS_Y 170
#define ROW_H 28
#define VIS 4

static air_t air;
static int on, radio, sound;
static uint64_t marked;                /* the cursor stays on the sender, not on the row */
static unsigned per_s, count_was;
static long count_at;

void airui_open(long now)
{
    uint64_t salt = 0;
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0 || read(fd, &salt, sizeof salt) != (ssize_t)sizeof salt)
        salt = (uint64_t)now * 2654435761u;
    if (fd >= 0)
        close(fd);
    air_start(&air, salt, now);
    radio = air_open() == 0;
    sound = radio && chime_start() == 0;
    marked = 0;
    per_s = count_was = 0;
    count_at = now;
    on = 1;
}

void airui_close(void)
{
    if (!on)
        return;
    on = 0;
    air_close();
    chime_stop();
    memset(&air, 0, sizeof air);
}

int airui_on(void) { return on; }

void airui_sim(const unsigned char *b, int n, int len, long now)
{
    radio = sound = 1;
    (void)air_packet(&air, b, n, len, now);
}

static int row_of(const int *l, int n)
{
    for (int i = 0; i < n; i++)
        if (air.s[l[i]].id == marked)
            return i;
    return 0;
}

int airui_action(action_t a)
{
    int l[AIR_MAX], n = air_list(&air, l), k = row_of(l, n);
    if (a == ACT_BACK)
        return 1;
    if (!n)
        return 0;
    if (a == ACT_NEXT || a == ACT_PREV)
        marked = air.s[l[(k + (a == ACT_NEXT ? 1 : n - 1)) % n]].id;
    else if (a == ACT_PLAYPAUSE)
        marked = air.s[l[k]].id, air_only(&air, l[k]);
    return 0;
}

int airui_tick(long now)
{
    uint8_t b[128];
    int n, whole;
    if (!on)
        return 0;
    for (int i = 0; i < 300 && (n = air_read(b, sizeof b, &whole)) > 0; i++)
        (void)air_packet(&air, b, n, whole, now);
    if (now - count_at >= 1000) {
        per_s = (air.packets - count_was) * 1000 / (unsigned)(now - count_at);
        count_was = air.packets;
        count_at = now;
    }
    return air_tick(&air, now, chime_play);
}

/* What is heard names it: the notes of chime.h, C D E G A from C4 up. */
static void label(const air_sender_t *s, char *o, size_t cap)
{
    if (s->name[0])
        snprintf(o, cap, "%s", s->name);
    else
        snprintf(o, cap, "%s %c%d", s->router ? "Router" : "Device", "CDEGA"[s->note % 5], 4 + s->note / 5);
}

const char *airui_cursor_name(void)
{
    static char v[48];
    int l[AIR_MAX], n = air_list(&air, l);
    v[0] = '\0';
    if (n)
        label(&air.s[l[row_of(l, n)]], v, sizeof v);
    return v;
}

void airui_draw(void)
{
    char v[48], o[48];
    int l[AIR_MAX], n = air_list(&air, l), k = row_of(l, n);
    gfx_clear(C_BG);
    draw_header("WI-FI SOUND");
    if (!radio) {
        draw_info("EVERY PACKET IS A NOTE", C_DIM, "", 0);
        draw_state(PART_TOP, PART_END, "ear", C_BORDER, "The radio is off", "Turn Wi-Fi on first, in Connect");
        draw_help("");
        return;
    }
    if (air.only) {
        o[0] = '\0';
        for (int i = 0; i < AIR_MAX; i++)
            if (air.s[i].id == air.only)
                label(&air.s[i], o, sizeof o);
        snprintf(v, sizeof v, "%d dBm", n ? air.s[l[k]].rssi : 0);
        draw_info("ONLY THIS ONE: LOUDER IS NEARER", C_ACCENT, "", 0);
    } else {
        snprintf(v, sizeof v, "%u A SECOND", per_s);
        draw_info(sound ? "EVERY PACKET IS A NOTE" : "NO SOUND, ONLY THE PICTURE", C_DIM, v, C_MUTED);
    }
    /* The last seconds as notes on lines: high ones are phones and computers, low ones routers */
    draw_card(62, CARD_H);
    for (int i = 0; i < 5; i++)
        gfx_rect(18, 70 + i * 21, 204, 1, C_HAIR);
    for (int t = 1; t < 68; t++)
        for (int m = 0; m < CHIME_NOTES; m++) {
            float q = air.trail[(air.head - t + AIR_TRAIL) % AIR_TRAIL][m];
            if (q <= 0)
                continue;
            int h = q > 0.6f ? 7 : q > 0.3f ? 5 : q > 0.12f ? 3 : 2, y = 154 - m * 6;
            gfx_rect(222 - t * 3, y - h / 2, 3, h, q <= 0.12f ? C_DIM : m >= 6 ? C_ACCENT : C_FG);
        }
    if (!n) {
        draw_none(ROWS_Y, "Nothing in the air yet", "It takes a second or two");
        draw_help("");
        return;
    }
    int top = k >= VIS ? k - VIS + 1 : 0;
    for (int i = top; i < n && i < top + VIS; i++) {
        const air_sender_t *s = &air.s[l[i]];
        label(s, o, sizeof o);
        snprintf(v, sizeof v, "%d dBm", s->rssi);
        draw_row1(ROWS_Y + (i - top) * ROW_H, i == k, o, v, 1);
    }
    draw_scroll(ROWS_Y, VIS * ROW_H, top, VIS, n);
    draw_help(air.only ? "PLAY: ALL OF THEM" : "PLAY: ONLY THIS ONE");
}
