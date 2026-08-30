#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "backlight.h"
#include "engine.h"
#include "gfx.h"
#include "library.h"
#include "settings.h"
#include "tags.h"

#define SCREEN_W 240
#define SCREEN_H 320
#define HEADER_H 28
#define ROW_H 24
#define ROWS ((SCREEN_H - HEADER_H) / ROW_H)   /* 12 */
#define TITLE_CHARS 19                         /* 19 chars at scale 2 fit 240 px */

typedef enum { MODE_BROWSE, MODE_NOW } mode_t_;

static const uint32_t C_BG = 0;
static uint32_t c_text, c_dim, c_accent;

static char root[LIB_PATH];
static char dir[LIB_PATH];           /* folder being browsed */
static lib_entry_t ents[LIB_MAX];
static int nents;
static int cursor, top;

static lib_entry_t plist[LIB_MAX];   /* files of the folder being played */
static int nplist;
static int pidx = -1;
static char pdir[LIB_PATH];

static mode_t_ mode = MODE_BROWSE;
static int dirty = 1;
static int screen_on = 1;           /* 0: backlight off, nothing is drawn */

static void colours(void)
{
    c_text = gfx_pack(220, 220, 220);
    c_dim = gfx_pack(110, 110, 110);
    c_accent = gfx_pack(232, 163, 61);
}

static const char *base_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

static void reload(const char *select_name)
{
    nents = lib_scan(dir, ents, LIB_MAX);
    if (nents < 0)
        nents = 0;
    cursor = 0;
    top = 0;
    if (select_name) {
        for (int i = 0; i < nents; i++) {
            if (strcmp(ents[i].name, select_name) == 0) {
                cursor = i;
                break;
            }
        }
        if (cursor >= ROWS)
            top = cursor - ROWS + 1;
    }
    dirty = 1;
}

static void load_playlist(void)
{
    lib_entry_t all[LIB_MAX];
    int n = lib_scan(dir, all, LIB_MAX);
    nplist = 0;
    for (int i = 0; i < n; i++) {
        if (!all[i].is_dir)
            plist[nplist++] = all[i];
    }
    memcpy(pdir, dir, sizeof pdir);
}

static tags_t cur_tags;              /* of the track now selected */

static void play_index(int i)
{
    char path[LIB_PATH];
    if (i < 0 || i >= nplist)
        return;
    if (lib_join(path, sizeof path, pdir, plist[i].name) != 0)
        return;
    pidx = i;
    tags_read(path, &cur_tags);       /* empty strings if no tags */
    if (engine_play(path) == 0)
        mode = MODE_NOW;
    dirty = 1;
}

static void set_volume(int delta)
{
    int v = engine_volume() + delta;
    if (v < 0)
        v = 0;
    if (v > VOL_MAX)
        v = VOL_MAX;
    engine_set_volume(v);
    settings_save_volume(v);
    dirty = 1;
}

static void browse_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
        if (cursor + 1 < nents)
            cursor++;
        if (cursor >= top + ROWS)
            top = cursor - ROWS + 1;
        dirty = 1;
        break;
    case ACT_PREV:
        if (cursor > 0)
            cursor--;
        if (cursor < top)
            top = cursor;
        dirty = 1;
        break;
    case ACT_PLAYPAUSE: {
        if (nents == 0)
            break;
        lib_entry_t e = ents[cursor];
        char path[LIB_PATH];
        if (lib_join(path, sizeof path, dir, e.name) != 0)
            break;
        if (e.is_dir) {
            memcpy(dir, path, sizeof dir);
            reload(NULL);
        } else {
            load_playlist();
            for (int i = 0; i < nplist; i++) {
                if (strcmp(plist[i].name, e.name) == 0) {
                    play_index(i);
                    break;
                }
            }
        }
        break;
    }
    case ACT_BACK: {
        if (strcmp(dir, root) == 0)
            break;
        char child[LIB_PATH];
        snprintf(child, sizeof child, "%s", base_name(dir));
        char *slash = strrchr(dir, '/');
        if (slash && slash != dir)
            *slash = '\0';
        else
            strcpy(dir, root);
        reload(child);
        break;
    }
    case ACT_VOL_UP:
        set_volume(1);
        break;
    case ACT_VOL_DOWN:
        set_volume(-1);
        break;
    default:
        break;
    }
}

static void now_action(action_t a)
{
    eng_state_t s = engine_state();
    switch (a) {
    case ACT_PLAYPAUSE:
        if (s == ENG_STOPPED)
            play_index(pidx);
        else
            engine_toggle_pause();
        break;
    case ACT_NEXT:
        play_index(pidx + 1);
        break;
    case ACT_PREV:
        /* Within the first 3 s, go to the previous track; after, restart this one. */
        if (engine_elapsed_ms() > 3000)
            play_index(pidx);
        else
            play_index(pidx - 1 >= 0 ? pidx - 1 : 0);
        break;
    case ACT_BACK:
        mode = MODE_BROWSE;
        dirty = 1;
        break;
    case ACT_VOL_UP:
        set_volume(1);
        break;
    case ACT_VOL_DOWN:
        set_volume(-1);
        break;
    default:
        break;
    }
}

void ui_init(const char *r)
{
    snprintf(root, sizeof root, "%s", r);
    snprintf(dir, sizeof dir, "%s", r);
    colours();
    reload(NULL);
}

void ui_action(action_t a)
{
    if (!screen_on) {
        /* Any key wakes the screen. Power only wakes; the other keys also act. */
        screen_on = 1;
        backlight_set(1);
        dirty = 1;
        if (a == ACT_POWER)
            return;
    } else if (a == ACT_POWER && mode == MODE_NOW) {
        screen_on = 0;
        backlight_set(0);
        return;
    }
    if (a == ACT_POWER)
        a = ACT_BACK;
    if (mode == MODE_BROWSE)
        browse_action(a);
    else
        now_action(a);
}

void ui_track_finished(void)
{
    if (pidx + 1 < nplist)
        play_index(pidx + 1);
    else
        dirty = 1;   /* end of the folder: stay on the screen, stopped */
}

int ui_wants_draw(void)
{
    return screen_on && (dirty || mode == MODE_NOW);
}

/* Fits `s` into `chars` characters, ending in ".." if cut. */
static void fit(char *out, unsigned size, const char *s, unsigned chars)
{
    size_t n = strlen(s);
    if (n <= chars) {
        snprintf(out, size, "%s", s);
        return;
    }
    if (chars < 3) chars = 3;
    snprintf(out, size, "%.*s..", (int)(chars - 2), s);
}

static void draw_browse(void)
{
    gfx_clear(C_BG);

    char head[LIB_NAME];
    fit(head, sizeof head, strcmp(dir, root) == 0 ? "CARD" : base_name(dir), 19);
    gfx_text(4, 6, head, c_accent, 2);

    if (nents == 0) {
        gfx_text(4, HEADER_H + 8, "NO MUSIC HERE", c_dim, 2);
    }
    for (int row = 0; row < ROWS; row++) {
        int i = top + row;
        if (i >= nents)
            break;
        int y = HEADER_H + row * ROW_H;
        char line[LIB_NAME + 2];
        char name[LIB_NAME];
        fit(name, sizeof name, ents[i].name, ents[i].is_dir ? TITLE_CHARS - 1 : TITLE_CHARS);
        snprintf(line, sizeof line, "%s%s", name, ents[i].is_dir ? "/" : "");
        if (i == cursor) {
            gfx_rect(0, y, SCREEN_W, ROW_H - 2, c_accent);
            gfx_text(4, y + 4, line, C_BG, 2);
        } else {
            gfx_text(4, y + 4, line, c_text, 2);
        }
    }
}

static void mmss(char *out, unsigned size, unsigned long long ms)
{
    unsigned long long s = ms / 1000;
    snprintf(out, size, "%02llu:%02llu", s / 60, s % 60);
}

static void draw_now(void)
{
    gfx_clear(C_BG);
    eng_state_t s = engine_state();
    const char *state = s == ENG_PLAYING ? "PLAYING" : (s == ENG_PAUSED ? "PAUSED" : "STOPPED");
    gfx_text(4, 4, state, c_accent, 1);

    char vol_text[16];
    snprintf(vol_text, sizeof vol_text, "VOL %d/%d", engine_volume(), VOL_MAX);
    gfx_text(SCREEN_W - (int)strlen(vol_text) * 6 - 4, 4, vol_text, c_dim, 1);

    /* Title: the file's tag if it has one, else the file name without its
     * extension. Up to two lines. */
    char title[LIB_NAME];
    if (cur_tags.title[0]) {
        snprintf(title, sizeof title, "%s", cur_tags.title);
    } else {
        const char *name = pidx >= 0 && pidx < nplist ? plist[pidx].name : "";
        snprintf(title, sizeof title, "%s", name);
        char *dot = strrchr(title, '.');
        if (dot)
            *dot = '\0';
    }
    size_t len = strlen(title);
    char line1[TITLE_CHARS + 1] = "", line2[TITLE_CHARS + 1] = "";
    size_t cut = len < TITLE_CHARS ? len : TITLE_CHARS;
    memcpy(line1, title, cut);
    line1[cut] = '\0';
    if (len > cut) {
        size_t rest = len - cut;
        size_t c2 = rest < TITLE_CHARS ? rest : TITLE_CHARS;
        memcpy(line2, title + cut, c2);
        line2[c2] = '\0';
        if (rest > TITLE_CHARS) {
            line2[TITLE_CHARS - 2] = '.';
            line2[TITLE_CHARS - 1] = '.';
        }
    }
    gfx_text(4, 30, line1, c_text, 2);
    gfx_text(4, 48, line2, c_text, 2);
    if (cur_tags.artist[0]) {
        char artist[48];
        fit(artist, sizeof artist, cur_tags.artist, 40);
        gfx_text(4, 70, artist, c_dim, 1);
    }

    char elapsed[24], total[40];
    mmss(elapsed, sizeof elapsed, engine_elapsed_ms());
    unsigned long long length = engine_length_ms();
    gfx_text(16, 96, elapsed, c_text, 4);
    if (length) {
        char t[24];
        mmss(t, sizeof t, length);
        snprintf(total, sizeof total, "of %s", t);
        gfx_text(16, 148, total, c_dim, 2);
        int filled = (int)(engine_elapsed_ms() * 220 / (length ? length : 1));
        if (filled > 220) filled = 220;
        /* Outline, then the filled part inside it. */
        gfx_rect(10, 196, 220, 8, c_dim);
        gfx_rect(11, 197, 218, 6, C_BG);
        gfx_rect(11, 197, filled - 2 > 0 ? filled - 2 : 0, 6, c_accent);
    } else {
        gfx_text(16, 148, "MP3 (length unknown)", c_dim, 1);
    }

    char folder[LIB_NAME];
    fit(folder, sizeof folder, base_name(pdir), 40);
    gfx_text(4, 226, folder, c_dim, 1);

    int vol = engine_volume();
    for (int i = 0; i < VOL_MAX; i++) {
        uint32_t c = i < vol ? c_accent : c_dim;
        gfx_rect(4 + i * 11, 262, 9, 8, c);
    }

    gfx_text(4, 296, "PLAY NEXT PREV POWER=BACK", c_dim, 1);
}

void ui_draw(void)
{
    if (!screen_on)
        return;
    if (mode == MODE_BROWSE)
        draw_browse();
    else
        draw_now();
    dirty = 0;
}
