#include "lab_ui.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "font_data.h"
#include "gfx.h"
#include "guest.h"
#include "ui_parts.h"
#include "ui_theme.h"

#define LINES 15
#define LINE_H 14

static ino_t had;                      /* the program that ran last */
static time_t had_at;
static int ran, last;
static char name[48], line[LINES][64];
static int n_line;

static int there(struct stat *st) { return stat(LAB_RUN, st) == 0; }

void labui_open(void)
{
    ran = 0;
    had = 0;
    n_line = 0;
}

/* Its last words, cut to the page. */
static void words(void)
{
    static char b[2048];
    FILE *f = fopen(LAB_LOG, "r");
    n_line = 0;
    if (!f)
        return;
    fseek(f, 0, SEEK_END);
    long size = ftell(f), from = size > (long)sizeof b - 1 ? size - (long)sizeof b + 1 : 0;
    fseek(f, from, SEEK_SET);
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = '\0';
    char *p = b;
    if (from && (p = strchr(b, '\n')) != NULL)
        p++;
    while (p && *p) {
        size_t k = strcspn(p, "\n");
        char *odd = strstr(p, "no version information available");
        if (odd && odd < p + k) {      /* the V1's own ALSA library, on every start */
            p += k + (p[k] == '\n');
            continue;
        }
        if (n_line == LINES) {
            memmove(line[0], line[1], sizeof line[0] * (LINES - 1));
            n_line--;
        }
        char *to = line[n_line++];
        size_t m = 0;
        for (size_t i = 0; i < k && m < sizeof line[0] - 1; i++)
            if ((unsigned char)p[i] >= ' ')
                to[m++] = p[i];
        to[m] = '\0';
        gfx_utf8_trim_tail(to);
        p += k + (p[k] == '\n');
    }
}

void labui_ran(int rc)
{
    struct stat st;
    ran = 1;
    last = rc;
    if (rc != GUEST_NEWER && there(&st)) {
        had = st.st_ino;
        had_at = st.st_mtime;
    }
    words();
}

int labui_action(action_t a)
{
    struct stat st;
    if (a == ACT_BACK)
        return 1;
    return a == ACT_PLAYPAUSE && there(&st) ? 2 : 0;
}

int labui_tick(long now)
{
    static long looked;
    struct stat st;
    if (now - looked < 150 && now >= looked)
        return 0;
    looked = now;
    if (!there(&st) || (st.st_ino == had && st.st_mtime == had_at))
        return 0;
    FILE *f = fopen(LAB_NAME, "r");
    snprintf(name, sizeof name, "Your program");
    if (f) {
        if (fgets(name, sizeof name, f))
            name[strcspn(name, "\r\n")] = '\0';
        fclose(f);
    }
    return 2;
}

void labui_draw(void)
{
    gfx_clear(C_BG);
    draw_header("LIVE LAB");
    if (!ran) {
        draw_info("CODE FROM THE MAC", C_DIM, "WAITING", C_MUTED);
        draw_state(PART_TOP, PART_END, "flask", C_BORDER, "Save a program on the Mac", "There: sh lab/live.sh FILE.c");
        draw_help("");
        return;
    }
    const int bad = last == GUEST_FAILED || GUEST_CRASH(last) || last > 0;
    draw_info(name, C_DIM, bad ? "BROKEN" : "DONE", bad ? C_GOLD : C_MUTED);
    text_mid(&font_g11, 12, PART_TOP + 4, 20, guest_why(last), bad ? C_GOLD : C_FG, 216);
    if (!n_line)
        text_mid(&font_g9, 12, PART_TOP + 26, LINE_H, "It said nothing", C_MUTED, 216);
    for (int i = 0; i < n_line; i++)
        text_mid(&font_g9, 12, PART_TOP + 26 + i * LINE_H, LINE_H, line[i], C_FG, 216);
    draw_help("PLAY: AGAIN · SAVE: THE NEW ONE");
}
