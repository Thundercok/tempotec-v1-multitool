#include "deck_ui.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "deck.h"
#include "font_data.h"
#include "gfx.h"
#include "ui_parts.h"
#include "ui_theme.h"

#define VIS ((PART_END - PART_TOP) / PART_ROW2)
#define LINE_H 12
#define ROWS ((PART_END - PART_TOP - 6) / LINE_H)

static char card[256], folder[300];
static deck_script_t s[DECK_MAX];
static const char (*typed)[48];
static int n, n_typed, cur, out, back, ran = -1; /* n: the V1's own, then n_typed that type on a computer;
                                                  * back: lines scrolled up; ran: the one that runs or ran */
static char say[96];

void deckui_set_card(const char *root)
{
    snprintf(card, sizeof card, "%s", root);
    snprintf(folder, sizeof folder, "%s/deck", root);
}

const char *deckui_say(void)
{
    static char o[96];
    if (!say[0])
        return NULL;
    memcpy(o, say, sizeof o);
    say[0] = '\0';
    return o;
}

/* ---- Scripts ---- */

void scriptui_open(const char (*names)[48], int count)
{
    deck_state_t st = deck_state(NULL, NULL);
    typed = names;
    n_typed = count;
    if (st == DK_RUNNING)
        return;                        /* back to what it says */
    n = deck_list(folder, s, DECK_MAX);
    if (cur >= n + n_typed)
        cur = 0;
    out = 0;
    ran = -1;
}

int scriptui_action(action_t a)
{
    int run = deck_state(NULL, NULL) == DK_RUNNING;
    if (out) {
        int max = deck_lines() - ROWS;
        if (a == ACT_PREV)
            back = back + 6 > max ? (max > 0 ? max : 0) : back + 6;
        else if (a == ACT_NEXT)
            back = back > 6 ? back - 6 : 0;
        else if (a == ACT_PLAYPAUSE && run)
            deck_stop();
        else if (a == ACT_PLAYPAUSE && ran >= 0)
            back = 0, (void)deck_run(folder, s[ran].file);
        else if (a == ACT_BACK && run)
            return 1;
        else if (a == ACT_BACK)
            out = 0;
        return 0;
    }
    if (a == ACT_BACK)
        return 1;
    int all = n + n_typed;
    if (!all)
        return 0;
    if (a == ACT_NEXT || a == ACT_PREV) {
        cur = (cur + (a == ACT_NEXT ? 1 : all - 1)) % all;
    } else if (a == ACT_PLAYPAUSE && cur >= n) {
        return 2 + cur - n;
    } else if (a == ACT_PLAYPAUSE) {
        if (deck_run(folder, s[cur].file) == 0) {
            ran = cur;
            out = 1;
            back = 0;
        } else {
            snprintf(say, sizeof say, "It did not start");
        }
    }
    return 0;
}

static void utf8(uint32_t c, char *o)
{
    int k = 0;
    if (c < 0x80) {
        o[k++] = (char)c;
    } else if (c < 0x800) {
        o[k++] = (char)(0xc0 | c >> 6);
    } else if (c < 0x10000) {
        o[k++] = (char)(0xe0 | c >> 12);
        o[k++] = (char)(0x80 | (c >> 6 & 63));
    } else {
        o[k++] = (char)(0xf0 | c >> 18);
        o[k++] = (char)(0x80 | (c >> 12 & 63));
        o[k++] = (char)(0x80 | (c >> 6 & 63));
    }
    if (c >= 0x80)
        o[k++] = (char)(0x80 | (c & 63));
    o[k] = '\0';
}

static void draw_out(void)
{
    char v[48];
    int code = 0;
    unsigned sec = 0;
    deck_state_t st = deck_state(&code, &sec);
    draw_header("SCRIPTS");
    if (st == DK_RUNNING)
        snprintf(v, sizeof v, "%u:%02u", sec / 60, sec % 60);
    else if (st == DK_FAILED)
        snprintf(v, sizeof v, "FAILED, %d", code);
    else
        snprintf(v, sizeof v, st == DK_STOPPED ? "STOPPED" : "DONE");
    draw_info_name(ran >= 0 ? s[ran].name : "", v, st == DK_RUNNING || st == DK_FAILED ? C_GOLD : C_MUTED);
    int total = deck_lines(), top = total - ROWS - back;
    if (top < 0)
        top = 0;
    for (int r = 0; r < ROWS && top + r < total; r++) {
        uint32_t l[DECK_COLS + 1];
        deck_line(top + r, l);
        for (int c = 0; l[c]; c++) {   /* in columns, as a program counts on */
            char g[5];
            if (l[c] == ' ')
                continue;
            utf8(l[c], g);
            text_mid(&font_g7, 12 + c * 6, PART_TOP + 4 + r * LINE_H, LINE_H, g, C_FG, 0);
        }
    }
    draw_scroll(PART_TOP, PART_END - PART_TOP, top, ROWS, total);
    if (st != DK_RUNNING && total == 1) {
        uint32_t l[DECK_COLS + 1];
        deck_line(0, l);
        if (!l[0])
            draw_none(PART_TOP, st == DK_FAILED ? "It failed" : "It said nothing", NULL);
    }
    draw_help(st == DK_RUNNING ? "PLAY: STOP" : "PLAY: AGAIN");
}

void scriptui_draw(void)
{
    char v[16] = "";
    gfx_clear(C_BG);
    if (out) {
        draw_out();
        return;
    }
    draw_header("SCRIPTS");
    int all = n + n_typed;
    if (all)
        snprintf(v, sizeof v, "%d / %d", cur + 1, all);
    draw_info("YOUR OWN, FROM THE CARD", C_DIM, v, C_MUTED);
    if (!all) {
        draw_none(PART_TOP, "No scripts yet", "Put .sh files in /deck on the card");
        draw_help("");
        return;
    }
    int top = cur >= VIS ? cur - VIS + 1 : 0;
    for (int i = top; i < all && i < top + VIS; i++)
        draw_row2(PART_TOP + (i - top) * PART_ROW2, i == cur, i < n ? s[i].name : typed[i - n],
                  i >= n ? "Types on a computer" : s[i].about[0] ? s[i].about : s[i].file, C_MUTED, "", 0);
    draw_scroll(PART_TOP, VIS * PART_ROW2, top, VIS, all);
    draw_help(cur < n ? "PLAY: RUN IT" : "PLAY: OPEN");
}

const char *scriptui_state(void)
{
    return deck_state(NULL, NULL) == DK_RUNNING ? "Running" : "";
}

/* ---- Recover files ---- */

static rv_source_t src[4];
static int n_src, at, shown;
static rv_info_t made_up;

static void look(void)
{
    if (!shown)
        n_src = rv_sources("/sys", "/dev", src, 4);
    if (at >= n_src)
        at = 0;
}

static void info_now(rv_info_t *i)
{
    if (shown)
        *i = made_up;
    else
        rv_get(i);
}

void recui_open(void) { look(); }

int recui_action(action_t a)
{
    rv_info_t i;
    info_now(&i);
    if (a == ACT_BACK)
        return 1;
    if (i.state == RV_RUNNING) {
        if (a == ACT_PLAYPAUSE)
            rv_stop();
        return 0;
    }
    if (!n_src)
        return 0;
    if (a == ACT_NEXT || a == ACT_PREV) {
        at = (at + 1) % n_src;
    } else if (a == ACT_PLAYPAUSE) {
        char dir[360], t[32];
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(t, sizeof t, "Recovered %Y-%m-%d %H.%M", &tm);
        snprintf(dir, sizeof dir, "%s/%s", card, t);
        if (rv_start(src[at].dev, dir) != 0)
            snprintf(say, sizeof say, "It did not start");
    }
    return 0;
}

static void gb(uint64_t b, char *o, size_t cap)
{
    snprintf(o, cap, b >= 1000000000ull ? "%.1f GB" : "%.0f MB", b >= 1000000000ull ? (double)b / 1e9 : (double)b / 1e6);
}

void recui_draw(void)
{
    static const char *const what[] = {"Photos", NULL, "PDFs", "Documents, zips", "Videos, sound"};
    rv_info_t i;
    char v[64], a[24], b[24];
    int all = 0;
    info_now(&i);
    for (int k = 0; k < RV_KINDS; k++)
        all += i.found[k];
    int pct = i.total ? (int)(i.done * 100 / i.total) : 0;
    gfx_clear(C_BG);
    draw_header("RECOVER FILES");
    snprintf(v, sizeof v, "%d%%", pct);
    draw_info(i.state == RV_RUNNING && i.all ? "UNKNOWN FORMAT: LOOKS AT ALL OF IT" : "THE STICK IS ONLY READ", C_DIM,
              i.state == RV_RUNNING ? v : "", C_GOLD);
    if (i.state == RV_IDLE) {
        if (!n_src) {
            draw_none(PART_TOP, "Plug a USB stick in", "With a small USB-C adapter (OTG)");
            draw_help("");
            return;
        }
        for (int k = 0; k < n_src; k++) {
            gb(src[k].bytes, v, sizeof v);
            draw_row2(PART_TOP + k * PART_ROW2, k == at, src[k].name, v, C_MUTED, "", 0);
        }
        draw_state(PART_TOP + n_src * PART_ROW2, PART_END, "undo", C_BORDER, "Finds deleted files", "Copies them to the V1's card");
        draw_help("PLAY: LOOK FOR DELETED FILES");
        return;
    }
    int y = PART_END - 6 - 5 * FACT_H, bar = y - 16;
    if (i.state == RV_FAILED)
        draw_state(PART_TOP, bar, "undo", C_ACCENT, "It stopped", i.why);
    else if (i.state == RV_RUNNING)
        draw_state(PART_TOP, bar, "undo", C_ACCENT, all ? i.last : "Looking…", "You can leave this page");
    else
        snprintf(v, sizeof v, all == 1 ? "1 file is back" : "%d files are back", all),
        draw_state(PART_TOP, bar, "undo", all ? C_ACCENT : C_BORDER, all ? v : "Nothing found", all ? "In \"Recovered\" on the card" : "It may be written over already");
    gfx_rect(12, bar, 216, 6, C_TRACK);
    gfx_rect(12, bar, 216 * pct / 100, 6, C_ACCENT);
    for (int k = 0; k < RV_KINDS; k++) {
        if (!what[k])
            continue;                  /* PNGs are photos too */
        int c = i.found[k] + (k == RV_JPG ? i.found[RV_PNG] : 0);
        snprintf(v, sizeof v, "%d", c);
        draw_fact(y, what[k], c ? v : "None", c ? C_FG : C_DIM);
        y += FACT_H;
    }
    if (i.state == RV_RUNNING) {
        gb(i.done, a, sizeof a), gb(i.total, b, sizeof b);
        snprintf(v, sizeof v, "%s of %s", a, b);
        draw_fact(y, "Looked at", v, C_FG);
    } else {
        snprintf(v, sizeof v, "%d", i.broken);
        draw_fact(y, "In pieces, left out", i.broken ? v : "None", i.broken ? C_FG : C_DIM);
    }
    draw_help(i.state == RV_RUNNING ? "PLAY: STOP" : n_src ? "PLAY: LOOK AGAIN" : "");
}

const char *recui_state(void)
{
    static char v[16];
    rv_info_t i;
    info_now(&i);
    if (i.state != RV_RUNNING)
        return "";
    snprintf(v, sizeof v, "%d%%", i.total ? (int)(i.done * 100 / i.total) : 0);
    return v;
}

/* ---- Both ---- */

const char *deckui_busy(void)
{
    static char v[80];
    rv_info_t i;
    info_now(&i);
    if (i.state == RV_RUNNING)
        snprintf(v, sizeof v, "Recovering files, %d%%", i.total ? (int)(i.done * 100 / i.total) : 0);
    else if (deck_state(NULL, NULL) == DK_RUNNING)
        snprintf(v, sizeof v, "Runs: %.40s", ran >= 0 ? s[ran].name : "a script");
    else
        v[0] = '\0';
    return v;
}

int deckui_tick(long now, int open)
{
    static long looked, drawn;
    static unsigned ver;
    static deck_state_t was;
    static rv_state_t rwas;
    static uint64_t done;
    rv_info_t i;
    int d = 0;
    deck_state_t st = deck_state(NULL, NULL);
    info_now(&i);
    if (st != was && was == DK_RUNNING && !open)
        snprintf(say, sizeof say, "%.40s: %s", ran >= 0 ? s[ran].name : "Script", st == DK_DONE ? "done" : st == DK_FAILED ? "failed" : "stopped");
    if (i.state != rwas && rwas == RV_RUNNING && !open) {
        int all = 0;
        for (int k = 0; k < RV_KINDS; k++)
            all += i.found[k];
        snprintf(say, sizeof say, "Deleted files: %d came back", all);
    }
    d |= st != was || i.state != rwas;
    was = st;
    rwas = i.state;
    if (!open)
        return d;
    if (deck_version() != ver && now - drawn >= 60) {    /* a chatty script does not take the screen's time */
        ver = deck_version();
        drawn = now;
        d = 1;
    }
    if (now - looked >= 1000) {
        int had = n_src;
        looked = now;
        look();
        d |= had != n_src || st == DK_RUNNING || i.done != done;
        done = i.done;
    }
    return d;
}

const char *deckui_cursor_name(int recover)
{
    if (recover)
        return n_src ? src[at].name : "";
    return cur < n ? s[cur].name : cur < n + n_typed ? typed[cur - n] : "";
}

void recui_show(const rv_source_t *f, int k, const rv_info_t *i)
{
    shown = f != NULL || i != NULL;
    n_src = 0;
    memset(&made_up, 0, sizeof made_up);
    if (f && k)
        memcpy(src, f, (size_t)k * sizeof *f), n_src = k;
    if (i)
        made_up = *i;
}
