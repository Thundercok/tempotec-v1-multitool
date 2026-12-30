#include "mac_ui.h"

#include <stdio.h>
#include <string.h>

#include "breach_ui.h"
#include "gfx.h"
#include "maclink.h"
#include "settings.h"
#include "ui_parts.h"
#include "ui_theme.h"

#define PAGES 4
#define N_CPU 108
#define CPU_MS 2000
#define N_APPS 8
#define ROWS ((PART_END - PART_TOP) / PART_ROW2)
#define PICKS ((PART_END - PART_TOP) / PART_ROW1)     /* its choices, a line each */
#define SEND_MS 150                /* a level goes out no oftener */
#define ANSWER_MS 3000
#define SHOW_S 90
#define THINK_MS 300000L

enum { AT_FILE, AT_LEVEL, AT_PUZZLE, AT_CONTROL, AT_PICK, AT_SHOW };

static int at, page, level, row, top, pick, pick_top, adjusting;
static long now, key_at;
static const char *note;           /* in the info bar until the next key */

static uint8_t cpu[N_CPU], mem[N_CPU];     /* newest last */
static int n_cpu;
static long cpu_at;
static struct { char name[48]; long since, spent; } app[N_APPS];   /* newest first */
static int n_app;

static char asked[13];             /* the action without an answer yet, or the last answered */
static long asked_at, answered_at;
static unsigned dids;
static int level_due;
static long level_at;

static uint32_t tries;
static long play_at;
static int acts_shown, best_now;
static long show_at;

static const char *const level_name[3] = { "Easy", "Normal", "Hard" };
static const char *const level_what[3] = { "A few doors, time to look around", "Deeper in, it listens closer",
                                           "The long way, no mistakes" };
static const char *const best_key[3] = { "breach_easy", "breach_normal", "breach_hard" };

void macui_open(long now_ms)
{
    now = cpu_at = now_ms;
    at = AT_FILE;
    page = row = top = adjusting = level_due = n_cpu = n_app = 0;
    level = 0;
    tries = 0;
    note = NULL;
    asked[0] = '\0';
    dids = 0;
    maclink_open(now_ms);
}

static void end_show(void)
{
    if (maclink()->show || at == AT_SHOW)
        maclink_send("show end");
}

void macui_close(void)
{
    if (at == AT_PUZZLE) {
        maclink_send("breach quit");
        breach_stop();
    }
    end_show();
    maclink_close();
    memset(app, 0, sizeof app);
    n_app = n_cpu = 0;
    at = AT_FILE;
}

int macui_here(void) { return maclink()->up; }
int macui_mine(void) { return maclink()->up && maclink()->gate == ML_OPEN; }
const char *macui_name(void) { return maclink()->model[0] ? maclink()->model : "Your Mac"; }

const char *macui_brief(void)
{
    static char s[64];
    const maclink_t *m = maclink();
    if (m->gate == ML_OPEN)
        return "It is yours";
    if (!m->fact[ML_APP][0])
        return "On the cable";
    snprintf(s, sizeof s, "Now in %s", m->fact[ML_APP]);
    return s;
}

void macui_enter(long now_ms)
{
    now = now_ms;
    at = macui_mine() ? AT_CONTROL : AT_FILE;
    page = row = top = adjusting = 0;
    note = NULL;
}

/* ---- keys ---- */

static const char *(*card)(void);

void macui_card(const char *(*root)(void)) { card = root; }

/* Onto the card. NULL when it is there, else why not. */
static const char *export_posture(void)
{
    const maclink_t *m = maclink();
    const char *root = card ? card() : NULL;
    char path[300];
    if (!root)
        return "NO CARD";
    snprintf(path, sizeof path, "%s/host_posture.txt", root);
    FILE *fp = fopen(path, "w");
    if (!fp)
        return "SAVE FAILED";
    fprintf(fp, "Host: %s\n", macui_name());
    fprintf(fp, "OS: %s\n", m->fact[ML_OS][0] ? m->fact[ML_OS] : "unknown");
    fprintf(fp, "Chip: %s\n", m->fact[ML_CHIP][0] ? m->fact[ML_CHIP] : "unknown");
    fprintf(fp, "CPU: %s%%  MEM: %s%%  DISK: %s%%\n",
            m->fact[ML_CPU][0] ? m->fact[ML_CPU] : "?",
            m->fact[ML_MEM][0] ? m->fact[ML_MEM] : "?",
            m->fact[ML_DISK][0] ? m->fact[ML_DISK] : "?");
    fprintf(fp, "\n[Posture]\n");
    fprintf(fp, "Firewall:     %s\n", m->fact[ML_FIREWALL][0] ? m->fact[ML_FIREWALL] : "unknown");
    fprintf(fp, "Encryption:   %s\n", m->fact[ML_ENCRYPT][0] ? m->fact[ML_ENCRYPT] : "unknown");
    fprintf(fp, "Integrity:    %s\n", m->fact[ML_INTEGRITY][0] ? m->fact[ML_INTEGRITY] : "unknown");
    fprintf(fp, "Remote SSH:   %s\n", m->fact[ML_SSH][0] ? m->fact[ML_SSH] : "unknown");
    fprintf(fp, "Screen share: %s\n", m->fact[ML_SCREEN][0] ? m->fact[ML_SCREEN] : "unknown");
    fprintf(fp, "Microphone:   %s\n", m->fact[ML_MIC][0] ? m->fact[ML_MIC] : "unknown");
    fprintf(fp, "Camera:       %s\n", m->fact[ML_CAM][0] ? m->fact[ML_CAM] : "unknown");
    fprintf(fp, "Exposed TCP:  %s\n", m->fact[ML_EXPOSED][0] ? m->fact[ML_EXPOSED] : "?");
    fprintf(fp, "Local TCP:    %s\n", m->fact[ML_LOCAL][0] ? m->fact[ML_LOCAL] : "?");
    if (m->nnode > 0) {
        fprintf(fp, "\n[Endpoints]\n");
        for (int i = 0; i < m->nnode; i++) {
            if (m->node[i].port)
                fprintf(fp, "port %d  %s\n", m->node[i].port, m->node[i].name);
            else
                fprintf(fp, "app  %s\n", m->node[i].name);
        }
    }
    int bad = ferror(fp);
    return fclose(fp) != 0 || bad ? "SAVE FAILED" : NULL;        /* a full card shows only here */
}

static int n_rows(void) { return 1 + maclink()->nact; }        /* export posture first */

static void show_row(int r, int n, int vis, int *first)
{
    if (r < *first)
        *first = r;
    if (r >= *first + vis)
        *first = r - vis + 1;
    if (*first > n - vis)
        *first = n > vis ? n - vis : 0;
}

static void ask(const ml_act_t *a, int with, int val)
{
    int bad = with ? maclink_send("do %s %d", a->id, val) : maclink_send("do %s", a->id);
    snprintf(asked, sizeof asked, "%s", a->id);
    asked_at = now;
    answered_at = 0;
    if (bad)
        asked_at = now - ANSWER_MS;
}

static void send_level(void)
{
    int i = row - 1;
    if (!level_due || i < 0 || i >= maclink()->nact)
        return;
    level_due = 0;
    level_at = now;
    ask(&maclink()->act[i], 1, maclink()->act[i].val);
}

static void control_key(action_t a)
{
    const maclink_t *m = maclink();
    int n = n_rows();
    const ml_act_t *act = row > 0 && row <= m->nact ? &m->act[row - 1] : NULL;
    if (adjusting && act && act->kind == ML_LEVEL) {
        int up = a == ACT_NEXT || a == ACT_VOL_UP, down = a == ACT_PREV || a == ACT_VOL_DOWN;
        if (up || down) {
            int v = (act->val < 0 ? 0 : act->val) + (up ? 5 : -5);
            maclink_set(row - 1, v < 0 ? 0 : v > 100 ? 100 : v);
            level_due = 1;
        } else {
            send_level();
            adjusting = 0;
        }
        return;
    }
    adjusting = 0;
    if (a == ACT_NEXT || a == ACT_PREV) {
        row = (row + (a == ACT_NEXT ? 1 : n - 1)) % n;
        show_row(row, n, ROWS, &top);
    } else if (a == ACT_BACK) {
        at = AT_FILE;
    } else if (a == ACT_PLAYPAUSE && !act) {
        note = export_posture();
        if (!note)
            note = "SAVED host_posture.txt";
    } else if (a == ACT_PLAYPAUSE) {
        if (act->kind == ML_LEVEL) {
            adjusting = 1;
        } else if (act->kind == ML_FLIP) {
            int v = act->val != 1;
            maclink_set(row - 1, v);
            ask(act, 1, v);
        } else if (act->kind == ML_PICK && act->nopt) {
            at = AT_PICK;
            pick = act->val >= 0 && act->val < act->nopt ? act->val : 0;
            pick_top = 0;
            show_row(pick, act->nopt, PICKS, &pick_top);
        } else if (act->kind == ML_TAP) {
            ask(act, 0, 0);
        }
    }
}

static void pick_key(action_t a)
{
    const ml_act_t *act = row > 0 && row <= maclink()->nact ? &maclink()->act[row - 1] : NULL;
    if (!act || act->kind != ML_PICK || !act->nopt || a == ACT_BACK) {
        at = AT_CONTROL;                         /* the list is another one now */
    } else if (a == ACT_NEXT || a == ACT_PREV) {
        pick = (pick + (a == ACT_NEXT ? 1 : act->nopt - 1)) % act->nopt;
        show_row(pick, act->nopt, PICKS, &pick_top);
    } else if (a == ACT_PLAYPAUSE) {
        ask(act, 1, pick);
        at = AT_CONTROL;
    }
}

static void begin(void)
{
    const maclink_t *m = maclink();
    if (!m->up || m->nnode < 4 || m->gate != ML_SHUT) {
        note = "NOT NOW";
        return;
    }
    if (breach_start(m->seed + tries * 0x9e3779b9u, m->node, m->nnode, level, now) != 0) {
        note = "NOT NOW";
        return;
    }
    tries++;
    play_at = now;
    best_now = 0;
    maclink_send("breach start");
    at = AT_PUZZLE;
}

/* What the puzzle has to tell the Mac; the end goes out once. */
static void report(breach_state_t before)
{
    char s[ML_LINE];
    while (breach_say(s, sizeof s))
        maclink_send("%s", s);
    breach_state_t st = breach_state();
    if (before != BREACH_PLAYING || st == BREACH_PLAYING)
        return;
    maclink_send(st == BREACH_WON ? "breach won" : "breach lost");
    if (st == BREACH_WON) {
        int s_ = (int)((now - play_at) / 1000), old = settings_load_int(best_key[level], 0);
        if (!old || s_ < old) {
            settings_save_int(best_key[level], s_ > 0 ? s_ : 1);
            best_now = 1;
        }
    }
}

int macui_action(action_t a, long now_ms)
{
    now = key_at = now_ms;
    note = NULL;
    switch (at) {
    case AT_FILE:
        if (a == ACT_BACK)
            return 1;
        if (a == ACT_NEXT || a == ACT_PREV)
            page = (page + (a == ACT_NEXT ? 1 : PAGES - 1)) % PAGES;
        else if (a == ACT_PLAYPAUSE && maclink()->up) {
            at = AT_CONTROL;
            row = top = 0;
        }
        break;
    case AT_LEVEL:
        if (a == ACT_BACK)
            at = AT_FILE;
        else if (a == ACT_NEXT || a == ACT_PREV)
            level = (level + (a == ACT_NEXT ? 1 : 2)) % 3;
        else if (a == ACT_PLAYPAUSE)
            begin();
        break;
    case AT_PUZZLE: {
        breach_state_t was = breach_state();
        int leave = breach_action(a, now);
        report(was);
        if (leave) {
            breach_state_t st = breach_state();
            if (st == BREACH_PLAYING)
                maclink_send("breach quit");
            breach_stop();
            at = st == BREACH_WON ? AT_CONTROL : AT_FILE;
            row = top = page = 0;
            note = st == BREACH_WON && best_now ? "YOUR BEST TIME" : NULL;
        }
        break;
    }
    case AT_CONTROL: control_key(a); break;
    case AT_PICK: pick_key(a); break;
    case AT_SHOW:
        if (a == ACT_BACK) {
            maclink_send("show end");
            at = AT_CONTROL;
        } else if (a == ACT_PLAYPAUSE || a == ACT_NEXT) {
            if (maclink()->show && maclink_send("show next") == 0)
                acts_shown++;
        }
        break;
    }
    return 0;
}

int macui_takes_volume(void)
{
    return at == AT_PUZZLE || (at == AT_CONTROL && adjusting);
}

int macui_keeps_light(void)
{
    return at == AT_SHOW || (at == AT_PUZZLE && now - key_at < THINK_MS);
}

/* ---- time ---- */

static void remember(void)
{
    const maclink_t *m = maclink();
    if (!m->up)
        return;
    if (m->fact[ML_APP][0] && (!n_app || strcmp(app[0].name, m->fact[ML_APP]) != 0)) {
        int i = 0;
        long spent = 0;
        if (n_app)
            app[0].spent += now - app[0].since;
        while (i < n_app && strcmp(app[i].name, m->fact[ML_APP]) != 0)
            i++;
        if (i < n_app)
            spent = app[i].spent;                /* it was in front before */
        else if (n_app < N_APPS)
            n_app++;
        else
            i = N_APPS - 1;
        memmove(app + 1, app, (size_t)i * sizeof app[0]);
        snprintf(app[0].name, sizeof app[0].name, "%s", m->fact[ML_APP]);
        app[0].since = now;
        app[0].spent = spent;
    }
    if (now - cpu_at >= CPU_MS) {
        cpu_at = now;
        memmove(cpu, cpu + 1, N_CPU - 1);
        memmove(mem, mem + 1, N_CPU - 1);
        cpu[N_CPU - 1] = (uint8_t)maclink_int(ML_CPU, 0);
        mem[N_CPU - 1] = (uint8_t)maclink_int(ML_MEM, 0);
        if (n_cpu < N_CPU)
            n_cpu++;
    }
}

int macui_tick(long now_ms)
{
    const maclink_t *m = maclink();
    int was_up = m->up;
    now = now_ms;
    int changed = maclink_tick(now);
    long was = cpu_at;
    remember();
    if (at == AT_FILE && page == 1)
        changed |= was != cpu_at;
    if (m->dids != dids) {
        dids = m->dids;
        if (strcmp(asked, m->did) == 0)
            answered_at = now;
    }
    if (at == AT_CONTROL) {
        static int shown;                        /* the answer comes and goes */
        int s = asked[0] ? (answered_at ? 2 : now - asked_at >= ANSWER_MS ? 3 : 1) : 0;
        changed |= s != shown;
        shown = s;
        if (level_due && now - level_at >= SEND_MS)
            send_level();
    }
    if (at == AT_PUZZLE) {
        breach_state_t st = breach_state();
        changed |= breach_tick(now);
        report(st);
        if (was_up && !m->up) {                  /* the cable came out */
            breach_stop();
            at = AT_FILE;
            page = 0;
        }
    } else if (at == AT_SHOW) {
        static long sec;
        if ((!m->show && now - show_at > ANSWER_MS) || !m->up)
            at = m->up ? AT_CONTROL : AT_FILE, changed = 1;
        changed |= sec != (now - show_at) / 1000;
        sec = (now - show_at) / 1000;
    } else if ((at == AT_CONTROL || at == AT_PICK || at == AT_LEVEL) && !m->up) {
        at = AT_FILE;
        page = 0;
        adjusting = 0;
        changed = 1;
    }
    if (row >= n_rows()) {
        row = n_rows() - 1;
        adjusting = 0;
        if (at == AT_PICK)
            at = AT_CONTROL;
    }
    show_row(row, n_rows(), ROWS, &top);
    if (m->gate == ML_WAIT) {                    /* counts down */
        static long sec;
        changed |= sec != (m->gate_until - now) / 1000;
        sec = (m->gate_until - now) / 1000;
    }
    return changed;
}

int macui_wait_ms(void)
{
    return at == AT_PUZZLE && breach_wait_ms() < 100 ? breach_wait_ms() : 100;
}

/* ---- drawing ---- */

void macui_icon(int x, int y, int k, uint32_t c, uint32_t inside)
{
    x -= 15 * k / 2;
    y -= 10 * k / 2;
    gfx_rect(x + 2 * k, y, 11 * k, 8 * k, c);
    gfx_rect(x + 3 * k, y + k, 9 * k, 6 * k, inside);
    gfx_rect(x, y + 8 * k, 15 * k, 2 * k, c);
    gfx_rect(x + 6 * k, y + 8 * k, 3 * k, k, inside);
}

static void lasted(char *out, size_t cap, long s)
{
    if (s < 60)
        snprintf(out, cap, "%ld s", s);
    else if (s < 3600)
        snprintf(out, cap, "%ld min", s / 60);
    else if (s < 86400)
        snprintf(out, cap, "%ld h %ld min", s / 3600, s / 60 % 60);
    else
        snprintf(out, cap, "%ld days %ld h", s / 86400, s / 3600 % 24);
}

static void fact(int *y, const char *what, const char *val)
{
    if (!val[0] || *y + FACT_H > PART_END)
        return;
    draw_fact(*y, what, val, C_FG);
    *y += FACT_H;
}

static void file_facts(void)
{
    const maclink_t *m = maclink();
    char s[96], t[32];
    const char *big = !m->up ? "Off the line" : m->gate == ML_OPEN ? "It is yours" : m->fact[ML_APP][0] ? m->fact[ML_APP] : "Hello";
    uint32_t c = !m->up ? C_DIM : m->gate == ML_OPEN ? C_GOLD : C_FG;
    int y = 124, load = maclink_int(ML_CPU, 0);
    macui_icon(206, 76, 2, m->up ? C_FG : C_DIM, C_BG);
    text_mid(&font_g11, 12, 60, 20, macui_name(), C_FG, 170);
    int fits = gfx_text_width(&font_g11, big) * 2 <= 176;
    gfx_text_scaled(&font_g11, 12, fits ? 105 : 100, big, c, fits ? 2 : 1);
    for (int i = 0; i < 36; i++)
        gfx_rect(12 + i * 6, 113, 4, 7, m->up && i * 100 < load * 36 ? c : C_TRACK);
    fact(&y, "System", m->fact[ML_OS]);
    fact(&y, "Chip", m->fact[ML_CHIP]);
    if (maclink_int(ML_UP, -1) >= 0) {
        lasted(t, sizeof t, maclink_int(ML_UP, 0));
        fact(&y, "Awake for", t);
    }
    if (m->fact[ML_BATTERY][0]) {
        snprintf(s, sizeof s, "%s%%, %s", m->fact[ML_BATTERY], strcmp(m->fact[ML_POWER], "cable") == 0 ? "on the cable" : "on battery");
        fact(&y, "Battery", s);
    }
    if (m->fact[ML_MEM][0]) {
        snprintf(s, sizeof s, "%s%%, disk %s%%", m->fact[ML_MEM], m->fact[ML_DISK][0] ? m->fact[ML_DISK] : "?");
        fact(&y, "Memory", s);
    }
    if (m->fact[ML_VOL][0] || m->fact[ML_OUT][0]) {
        if (strcmp(m->fact[ML_MUTE], "1") == 0 || !m->fact[ML_VOL][0])
            snprintf(s, sizeof s, "%s%s", m->fact[ML_VOL][0] ? "Muted, " : "", m->fact[ML_OUT]);
        else
            snprintf(s, sizeof s, "%s%%, %s", m->fact[ML_VOL], m->fact[ML_OUT]);
        fact(&y, "Sound", s);
    }
    if (m->fact[ML_NET][0])
        fact(&y, "Network", strcmp(m->fact[ML_NET], "wifi") == 0 ? "Wi-Fi" : strcmp(m->fact[ML_NET], "cable") == 0 ? "Cable" : "None");
}

/* What it has been doing since the Profiler opened. */
static void file_watch(void)
{
    char s[32];
    int y = 62, h = 52;
    gfx_rect(12, y, 216, h, C_WELL);
    for (int i = 1; i < 4; i++)
        gfx_rect(12, y + h * i / 4, 216, 1, C_GRID);
    for (int i = N_CPU - n_cpu; i < N_CPU; i++) {
        int c = cpu[i] * (h - 2) / 100, k = mem[i] * (h - 2) / 100;
        gfx_rect(12 + i * 2, y + h - c, 2, c, C_FG);
        if (k)
            gfx_rect(12 + i * 2, y + h - k, 2, 2, C_GOLD);
    }
    snprintf(s, sizeof s, "PROCESSOR %d%%", maclink_int(ML_CPU, 0));
    text_mid(&font_g7, 12, 118, 14, s, C_MUTED, 0);
    snprintf(s, sizeof s, "MEMORY %d%%", maclink_int(ML_MEM, 0));
    text_mid_right(&font_g7, 228, 118, 14, s, C_GOLD);
    y = 136;
    draw_head(y, "IN FRONT, AND FOR HOW LONG");
    y += HEAD_H;
    if (!n_app)
        text_mid(&font_g9, 12, y, FACT_H, "Nothing yet", C_MUTED, 216);
    for (int i = 0; i < n_app && y + FACT_H <= PART_END; i++) {
        lasted(s, sizeof s, (app[i].spent + (i || !maclink()->up ? 0 : now - app[i].since)) / 1000);
        text_mid_right(&font_g9, 228, y, FACT_H - 1, s, C_MUTED);
        text_mid(&font_g9, 12, y, FACT_H - 1, app[i].name, i ? C_FG : C_GOLD, 204 - gfx_text_width(&font_g9, s));
        gfx_rect(12, y + FACT_H - 1, 216, 1, C_HAIR);
        y += FACT_H;
    }
}

/* The ways in: what the puzzle is made of. */
static void file_doors(void)
{
    const maclink_t *m = maclink();
    char s[24];
    int y = PART_TOP;
    if (!m->nnode)
        draw_none(PART_TOP, "No doors found yet", "It is still looking around");
    for (int i = 0; i < m->nnode && y + FACT_H <= PART_END; i++, y += FACT_H) {
        if (m->node[i].port)
            snprintf(s, sizeof s, "port %d", m->node[i].port);
        else
            snprintf(s, sizeof s, "app");
        draw_fact(y, m->node[i].name, s, C_MUTED);
    }
}

/* Security posture & exposure: works identically for macOS, Linux, Windows. */
static void posture_row(int y, const char *label, const char *val, int warn)
{
    draw_fact(y, label, val && val[0] ? val : "Not given", warn ? C_GOLD : val && val[0] ? C_FG : C_DIM);
}

static void file_posture(void)
{
    const maclink_t *m = maclink();
    int y = PART_TOP;
    int exp_n = maclink_int(ML_EXPOSED, -1);
    posture_row(y, "Firewall", m->fact[ML_FIREWALL], strcmp(m->fact[ML_FIREWALL], "off") == 0); y += FACT_H;
    posture_row(y, "Encryption", m->fact[ML_ENCRYPT], strcmp(m->fact[ML_ENCRYPT], "off") == 0); y += FACT_H;
    posture_row(y, "Integrity", m->fact[ML_INTEGRITY], strcmp(m->fact[ML_INTEGRITY], "off") == 0); y += FACT_H;
    posture_row(y, "Remote SSH", m->fact[ML_SSH], strcmp(m->fact[ML_SSH], "on") == 0); y += FACT_H;
    posture_row(y, "Screen share", m->fact[ML_SCREEN], strcmp(m->fact[ML_SCREEN], "on") == 0); y += FACT_H;
    posture_row(y, "Mic / Cam",
                (m->fact[ML_MIC][0] || m->fact[ML_CAM][0])
                    ? (strcmp(m->fact[ML_MIC], "on") == 0 && strcmp(m->fact[ML_CAM], "on") == 0 ? "Both on"
                       : strcmp(m->fact[ML_CAM], "on") == 0 ? "Camera on"
                       : strcmp(m->fact[ML_MIC], "on") == 0 ? "Mic on" : "Off")
                    : "",
                strcmp(m->fact[ML_MIC], "on") == 0 || strcmp(m->fact[ML_CAM], "on") == 0);
    y += FACT_H;
    posture_row(y, "Exposed ports", m->fact[ML_EXPOSED], exp_n > 0); y += FACT_H;
    posture_row(y, "Local ports", m->fact[ML_LOCAL], 0);
}

static void draw_file(void)
{
    static const char *const title[PAGES] = { "THE FILE", "WHAT IT DOES", "WAYS IN", "POSTURE" };
    const maclink_t *m = maclink();
    char s[40];
    draw_header("YOUR MAC");
    snprintf(s, sizeof s, "%d / %d", page + 1, PAGES);
    draw_info(note ? note : !m->up ? "NO AGENT CONNECTED" : title[page], note || !m->up ? C_GOLD : C_MUTED, s, C_DIM);
    if (page == 0)
        file_facts();
    else if (page == 1)
        file_watch();
    else if (page == 2)
        file_doors();
    else
        file_posture();
    draw_help(!m->up ? "" : "PLAY: CONTROL IT");
}

static void draw_level(void)
{
    char s[32];
    draw_header("BREAK IN");
    draw_info(note ? note : "HOW DEEP", note ? C_GOLD : C_MUTED, "", C_DIM);
    for (int i = 0; i < 3; i++) {
        int b = settings_load_int(best_key[i], 0);
        s[0] = '\0';
        if (b > 0)
            snprintf(s, sizeof s, "%d:%02d", b / 60, b % 60);
        draw_row2(PART_TOP + i * PART_ROW2, i == level, level_name[i], level_what[i], C_MUTED, s, C_GOLD);
    }
    int y = PART_TOP + 3 * PART_ROW2 + 12;
    text_mid(&font_g9, 12, y, 16, "Made from what runs on it now.", C_MUTED, 216);
    text_mid(&font_g9, 12, y + 17, 16, "Get to the core before it finds you.", C_MUTED, 216);
    text_mid(&font_g9, 12, y + 34, 16, "Then it does what you say.", C_MUTED, 216);
    draw_help("PLAY: GO IN");
}

static const char *second_line(const ml_act_t *a, uint32_t *c)
{
    static char s[80];
    *c = C_MUTED;
    if (strcmp(asked, a->id) == 0 && asked[0]) {
        const maclink_t *m = maclink();
        if (answered_at && m->why[0] && now - answered_at < 6000) {
            *c = C_WARN;
            return m->why;
        }
        if (!answered_at && now - asked_at >= ANSWER_MS) {
            *c = C_WARN;
            return "No answer";
        }
        if (answered_at && a->kind == ML_TAP)
            return "Done";
        if (!answered_at && a->kind == ML_TAP)
            return "Asked";
    }
    if (a->kind == ML_PICK) {
        if (a->val >= 0 && a->val < a->nopt)
            return a->opt[a->val];
        if (!a->nopt)
            return "Nothing to choose now";
        snprintf(s, sizeof s, a->nopt == 1 ? "%d choice" : "%d choices", a->nopt);
        return s;
    }
    return a->kind == ML_LEVEL ? "" : a->kind == ML_FLIP ? "Play turns it on and off" : "Play does it";
}

static void draw_control(void)
{
    const maclink_t *m = maclink();
    char s[16];
    draw_header("CONTROL");
    snprintf(s, sizeof s, "%d / %d", row + 1, n_rows());
    if (note)
        draw_info(note, C_GOLD, s, C_DIM);
    else
        draw_info_name(macui_name(), s, C_DIM);
    for (int k = 0; k < ROWS && top + k < n_rows(); k++) {
        int i = top + k, y = PART_TOP + k * PART_ROW2, sel = i == row;
        if (!i) {
            draw_row2(y, sel, "Save posture report", "Writes host_posture.txt", C_MUTED, "", C_GOLD);
            continue;
        }
        const ml_act_t *a = &m->act[i - 1];
        uint32_t c;
        const char *l2 = second_line(a, &c);
        s[0] = '\0';
        if (a->kind == ML_LEVEL && a->val >= 0)
            snprintf(s, sizeof s, "%d%%", a->val);
        else if (a->kind == ML_FLIP && a->val >= 0)
            snprintf(s, sizeof s, a->val ? "ON" : "OFF");
        /* The bar of a level is its second line. */
        draw_row2(y, sel, a->title, a->kind == ML_LEVEL && !l2[0] ? " " : l2, c, s, a->kind == ML_FLIP && a->val == 1 ? C_GOLD : C_FG);
        if (a->kind == ML_LEVEL && !l2[0])
            for (int b = 0; b < 36; b++)
                gfx_rect(12 + b * 6, y + 24, 4, 7, b * 100 < a->val * 36 ? (sel ? adjusting ? C_ON_ACC : C_ON : C_FG) :
                         sel ? C_MUTED : C_TRACK);
    }
    draw_scroll(PART_TOP, PART_END - PART_TOP, top, ROWS, n_rows());
    const ml_act_t *a = row ? &m->act[row - 1] : NULL;
    draw_help(adjusting ? "PREV / NEXT: SET · PLAY: KEEP" : !a ? "PLAY: SAVE REPORT" : a->kind == ML_LEVEL ? "PLAY: CHANGE" :
              a->kind == ML_PICK ? "PLAY: CHOOSE" : a->kind == ML_FLIP ? "PLAY: CHANGE" : "PLAY: DO IT");
}

static void draw_pick(void)
{
    const ml_act_t *a = &maclink()->act[row - 1];
    char s[16];
    draw_header("CHOOSE");
    snprintf(s, sizeof s, "%d / %d", pick + 1, a->nopt);
    draw_info(a->title, C_MUTED, s, C_DIM);
    for (int k = 0; k < PICKS && pick_top + k < a->nopt; k++) {
        int i = pick_top + k;
        draw_row1(PART_TOP + k * PART_ROW1, i == pick, a->opt[i], i == a->val ? "Now" : "", 1);
    }
    draw_scroll(PART_TOP, PICKS * PART_ROW1, pick_top, PICKS, a->nopt);
    draw_help("PLAY: THIS ONE");
}

static void draw_show(void)
{
    char s[40];
    int left = SHOW_S - (int)((now - show_at) / 1000), up = maclink()->show;
    draw_header("TAKEOVER");
    draw_info(up ? "ON ITS SCREEN NOW" : "STARTING", up ? C_GOLD : C_MUTED, "", C_DIM);
    macui_icon(120, 118, 8, C_FG, C_GOLD);
    text_mid(&font_g11, 120 - gfx_text_width(&font_g11, "V1") / 2, 90, 36, "V1", C_INK_DARK, 0);
    snprintf(s, sizeof s, "Act %d", acts_shown);
    gfx_text_scaled(&font_g11, 12, 204, s, C_FG, 2);
    text_mid(&font_g9, 12, 218, 18, "Look at the Mac.", C_MUTED, 216);
    text_mid(&font_g9, 12, 236, 18, "Back, or the cable out, ends it.", C_MUTED, 216);
    snprintf(s, sizeof s, "It ends by itself in %d s", left > 0 ? left : 0);
    text_mid(&font_g9, 12, 254, 18, s, C_MUTED, 216);
    draw_help("PLAY: NEXT ACT");
}

void macui_draw(void)
{
    if (at == AT_PUZZLE) {
        breach_draw();
        return;
    }
    gfx_clear(C_BG);
    if (at == AT_LEVEL)
        draw_level();
    else if (at == AT_CONTROL)
        draw_control();
    else if (at == AT_PICK && row > 0 && row <= maclink()->nact)
        draw_pick();
    else if (at == AT_SHOW)
        draw_show();
    else
        draw_file();
}

const char *macui_screen_name(void)
{
    static const char *const n[] = { "mac:file", "mac:level", "", "mac:control", "mac:pick", "mac:show" };
    return at == AT_PUZZLE ? breach_screen_name() : n[at];
}

const char *macui_cursor_name(void)
{
    const maclink_t *m = maclink();
    if (at == AT_LEVEL)
        return level_name[level];
    if (at == AT_CONTROL)
        return !row ? "Save posture report" : m->act[row - 1].title;
    if (at == AT_PICK && row > 0 && row <= m->nact && pick < m->act[row - 1].nopt)
        return m->act[row - 1].opt[pick];
    return macui_name();
}
