/* Host check of the UI: drives the screens with the same actions the keys
 * send, and writes each screen as raw RGB565 for tests/raw_to_png.py.
 * Usage: render_ui CARD_ROOT OUT_DIR */
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>

#include "audio.h"
#include "backlight.h"
#include "cover.h"
#include "engine.h"
#include "gfx.h"
#include "index.h"
#include "wifi_ui.h"
#include "input.h"
#include "remote.h"
#include "settings.h"
#include "tags.h"
#include "toolbox.h"
#include "ui.h"
#include "ui_theme.h"
#include "ble_ui.h"
#include "prof_ui.h"
#include "breach_ui.h"
#include "maclink.h"
#include "chime.h"
#include "tag_ui.h"
#include "library.h"
#include "bthp_stub.h"
#include "sync_stub.h"
#include "diag.h"
#include "serial_ui.h"
#include "deck.h"
#include "deck_ui.h"
#include "room_ui.h"
#include "safe.h"
#include "passkey.h"
#include "air_ui.h"
#include "lab_ui.h"
#include "usbdac.h"
#include "btdac.h"
#include "usbkey.h"
#include <stdint.h>

#define SKIP_WAIT_TEST_MS 500   /* past SKIP_WAIT_MS (420) in ui.c */

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

/* Play hold opens the options menu; pick item i. */
static void menu_pick(int i)
{
    ui_action(ACT_PLAY_HOLD);
    for (int k = 0; k < i; k++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
}

/* The settings row under the cursor is the one called label. */
static int row_is(const char *label)
{
    size_t n = strlen(label);
    const char *r = ui_setting_row();
    return strncmp(r, label, n) == 0 && r[n] == ':';
}

/* Next, until the cursor is on the row called label. */
static int row_to(const char *label)
{
    for (int i = 0; i < 24; i++) {
        if (row_is(label))
            return 1;
        ui_action(ACT_NEXT);
    }
    printf("FAIL no settings row \"%s\", on %s at \"%s\"%s\n", label, ui_screen(), ui_cursor_name(), ui_plug_shown() ? ", the plug pop-up over it" : "");
    fails++;
    return 0;
}

/* The list behind a Home card, the cursor on the row called label (NULL: the
 * first). "Buttons" is the page under Settings. */
static void set_open(const char *card, const char *label)
{
    static const char *const cards[] = {"Music", "Sound", "Connect", "Settings", "Deck"};
    static const struct { const char *name, *rows; } deck[] = {      /* behind the Deck; the card may be one of them */
        {"Logins", "2FA Vault,Passkey"}, {"Around you", "Profiler,Wi-Fi sound,Tag Watch,Net Diag"},
        {"Computer", "Snoop log,Wake a PC,Rescue ISO,Recover files,USB Serial"},
        {"Programs", "Scripts,Live lab,Doom"}, {"Signals", "IR Blaster,Signal Gen,Modem"}};
    const char *in_deck = NULL;
    for (int i = 0; i < 5; i++)
        if (strcmp(card, deck[i].name) == 0 || (label && strcmp(card, "Deck") == 0 && strstr(deck[i].rows, label)))
            in_deck = deck[i].name;
    if (in_deck)
        card = "Deck";
    int buttons = strcmp(card, "Buttons") == 0, lists = strcmp(card, "Lists") == 0;
    static const char *const in_lists[] = {"New songs", "Unplayed", "History", "Most played", "Rated songs"};
    for (int i = 0; i < 5 && label && strcmp(card, "Music") == 0; i++)
        lists |= strcmp(label, in_lists[i]) == 0;
    ui_home(0);
    for (int i = 0; i < 5; i++) {
        ui_action(ACT_NEXT);
        if (strcmp(cards[i], buttons ? "Settings" : lists ? "Music" : card) == 0)
            break;
    }
    ui_action(ACT_PLAYPAUSE);
    if (buttons) {
        row_to("Buttons");
        ui_action(ACT_PLAYPAUSE);
    }
    if (lists || in_deck) {
        row_to(lists ? "Lists" : in_deck);
        ui_action(ACT_PLAYPAUSE);
    }
    if (label)
        row_to(label);
}

/* The quick panel over Now Playing: Next until its row reads `want`
 * ("Shuffle: On"), then closed again. */
static void quick_to(const char *want)
{
    size_t n = strcspn(want, ":");
    ui_home(0);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAY_HOLD);
    for (int i = 0; i < 16 && strncmp(ui_quick_row(), want, n) != 0; i++)
        ui_action(ACT_NEXT);
    for (int i = 0; i < 16 && strcmp(ui_quick_row(), want) != 0; i++)
        ui_action(ACT_PLAYPAUSE);
    if (strcmp(ui_quick_row(), want) != 0) {
        printf("FAIL quick panel: wanted \"%s\", got \"%s\"\n", want, ui_quick_row());
        fails++;
    }
    ui_action(ACT_PLAY_HOLD);
}

static void order_to(int shuffle, const char *repeat)
{
    quick_to(shuffle ? "Shuffle: On" : "Shuffle: Off");
    quick_to(repeat);
}

/* Now Playing: the quick panel open, on the row called label. */
static void quick_row_to(const char *label)
{
    size_t n = strlen(label);
    ui_action(ACT_PLAY_HOLD);
    for (int i = 0; i < 16 && strncmp(ui_quick_row(), label, n) != 0; i++)
        ui_action(ACT_NEXT);
    if (strncmp(ui_quick_row(), label, n) != 0) {
        printf("FAIL quick panel: no row \"%s\"\n", label);
        fails++;
    }
}

/* Play on a row of the quick panel, and the panel closed again. */
static void quick_play(const char *label)
{
    quick_row_to(label);
    ui_action(ACT_PLAYPAUSE);
    if (ui_quick_row()[0])
        ui_action(ACT_PLAY_HOLD);
}

/* The next value of a row of the quick panel, kept, and the panel closed. */
static void quick_next(const char *label)
{
    quick_row_to(label);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAY_HOLD);
}

/* A setting with more than two values, the cursor on it: n steps to the next
 * value (n < 0: to the one before), kept. */
static void turn(int n)
{
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < (n < 0 ? -n : n); i++)
        ui_action(n < 0 ? ACT_PREV : ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
}

void ui_btdac_sim(const btdac_t *b);         /* ui.c, not on the V1 */

/* As long as the music takes for ms. It runs SPEED times faster here: nine tenths
 * of this test were waiting for it. Short steps poll for something else, in real time.
 * Set audio_host_speed to 1 where a song has to last while other programs start. */
#define SPEED 3
extern volatile int audio_host_speed;
static void real_ms(long ms)                 /* by the clock, as the engine's own wait after a pause */
{
    struct timespec ts = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
}
static void sleep_ms(long ms)
{
    real_ms(ms >= 50 ? (ms + audio_host_speed - 1) / audio_host_speed : ms);
}
static void play_to(unsigned long long ms)   /* until the song is there, however busy the computer is */
{
    for (int i = 0; i < 1000 && engine_elapsed_ms() < ms && engine_state() == ENG_PLAYING; i++)
        real_ms(5);
}

/* A number for what is drawn under the header (its clock goes on). */
static uint32_t screen_sum(void)
{
    char p[64];
    snprintf(p, sizeof p, "/tmp/v1-screen-sum-%d.raw", (int)getpid());
    uint32_t h = 2166136261u;
    if (gfx_dump_raw(p) != 0)
        return 0;
    FILE *f = fopen(p, "rb");
    if (!f)
        return 0;
    fseek(f, 60L * 240 * 2, SEEK_SET);
    for (int c; (c = fgetc(f)) != EOF;)
        h = (h ^ (uint32_t)c) * 16777619u;
    fclose(f);
    unlink(p);
    return h;
}

static void shot(const char *dir, const char *name)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s.raw", dir, name);
    if (gfx_dump_raw(path) != 0) {
        printf("FAIL cannot write %s\n", path);
        fails++;
    }
    if (ui_wants_draw())
        ui_draw();
}

#define SCR_MAX (320 * 240 * 4)

/* What is drawn now, as bytes; 0 when it cannot be read. */
static size_t screen_read(const char *dir, unsigned char *buf)
{
    char p[1024];
    snprintf(p, sizeof p, "%s/screen.tmp", dir);
    if (gfx_dump_raw(p) != 0)
        return 0;
    FILE *f = fopen(p, "rb");
    size_t n = f ? fread(buf, 1, SCR_MAX, f) : 0;
    if (f)
        fclose(f);
    unlink(p);
    return n;
}

/* The help bar is the last 26 rows: a hairline, then one plain colour behind
 * the words. The screen's dither repeats every 4 pixels both ways. */
static int help_bar_ok(const char *dir)
{
    static unsigned char s[SCR_MAX];
    size_t n = screen_read(dir, s), row = n / 320, px = row / 240;
    if (!n)
        return 0;
    for (int y = 294; y < 320; y++)
        for (int x = 0; x < 240; x++) {
            if (y > 294 && x >= 10 && x < 230)
                continue;                     /* the words */
            int y0 = y > 294 ? 296 + y % 4 : 294;
            if (memcmp(s + y * row + x * px, s + y0 * row + x % 4 * px, px) != 0)
                return 0;
        }
    return memcmp(s + 294 * row, s + 298 * row, 4 * px) != 0;
}

/* The saved "eq" settings file, parsed; -1 when missing or unreadable. */
static int eq_saved(eq_params_t *p)
{
    char path[1024], text[512];
    settings_path(path, sizeof path, "eq");
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = '\0';
    eq_defaults(p);
    return eq_parse(text, p);
}

/* Plugs a computer into a made-up root and says whether the USB screen opened. */
static int usb_opens(const char *out, const char *name)
{
    char root[600], path[700];
    snprintf(root, sizeof root, "%s/%s", out, name);
    mkdir(root, 0755);
    snprintf(path, sizeof path, "%s/tmp", root);
    mkdir(path, 0755);
    snprintf(path, sizeof path, "%s/tmp/v1_laptop_diag.txt", root);
    remove(path);
    ui_usb_inspect_set_root(root);
    (void)ui_usb_inspect_poll();
    FILE *f = fopen(path, "w");
    if (!f)
        return -1;
    fputs("host=mac\nos=macOS 15\ncpu=8 cores\n", f);
    fclose(f);
    (void)ui_usb_inspect_poll();
    int open = ui_usb_inspect_shown();
    if (open) {
        ui_draw();
        shot(out, "79-usb-inspector");
    }
    remove(path);
    ui_usb_inspect_set_root("/nonexistent");
    return open;
}

/* ---- Bluetooth headphones, against the stand-ins ---- */

static char hpd[700];

static void hp_file(const char *leaf, const char *body)
{
    char p[800];
    snprintf(p, sizeof p, "%s/%s", hpd, leaf);
    FILE *f = fopen(p, "w");
    if (!f)
        return;
    fputs(body, f);
    fclose(f);
    chmod(p, 0755);
}

static int hp_gone(const char *leaf)
{
    char p[800];
    snprintf(p, sizeof p, "%s/%s", hpd, leaf);
    return remove(p);
}

static int hp_said(const char *what)
{
    char p[800], text[8192] = "";
    snprintf(p, sizeof p, "%s/said", hpd);
    FILE *f = fopen(p, "r");
    if (!f)
        return 0;
    text[fread(text, 1, sizeof text - 1, f)] = '\0';
    fclose(f);
    return strstr(text, what) != NULL;
}

/* The songs last 5 s, and a busy computer may take longer to start the stand-ins. */
static void hp_song_lasts(void)
{
    if (engine_state() == ENG_PLAYING && engine_elapsed_ms() > 2500)
        engine_seek(0);
}

/* Ticks until the toast has `want` in it, for up to `ticks` * 10 ms. */
static int hp_until(long *t, long step, int ticks, const char *want)
{
    for (int i = 0; i < ticks; i++) {
        ui_mark(*t += step);
        ui_tick(*t);
        if (strstr(ui_toast_text(), want))
            return 1;
        hp_song_lasts();
        sleep_ms(10);
    }
    return 0;
}

static int same_file(const char *a, const char *b)
{
    FILE *f = fopen(a, "rb"), *g = fopen(b, "rb");
    int same = f && g, c = 0;
    while (same && c != EOF)
        same = (c = getc(f)) == getc(g);
    if (f)
        fclose(f);
    if (g)
        fclose(g);
    return same;
}

/* s seconds of use at one percentage; a key now and then keeps it awake. */
static void use_for(long *t, long s, int pct)
{
    ui_set_battery(pct, 0);
    for (long i = 0; i < s; i += 5) {
        ui_mark(*t += 5000);
        ui_tick(*t);
    }
}

/* What a device says, as the radio would hand it over. */
static void hear(int id, int rssi, const char *adv, int n, long t)
{
    uint8_t p[64] = { 4, 0x3e, (uint8_t)(12 + n), 2, 1, 3, 1, (uint8_t)id, 0x4f, 3, 4, 5, 6, (uint8_t)n };
    memcpy(p + 14, adv, (size_t)n);
    p[14 + n] = (uint8_t)rssi;
    blescan_packet(profui_scan(), p, (size_t)n + 15, t);
}

static void hear_in(blescan_t *b, int id, int rssi, const char *adv, int n, long t)
{
    /* an address that never changes: public (type 0) */
    uint8_t p[64] = { 4, 0x3e, (uint8_t)(12 + n), 2, 1, 3, 0, (uint8_t)id, 0x4f, 3, 4, 5, 6, (uint8_t)n };
    memcpy(p + 14, adv, (size_t)n);
    p[14 + n] = (uint8_t)rssi;
    blescan_packet(b, p, (size_t)n + 15, t);
}

static void step(long *t, long ms)
{
    *t += ms;
    ui_mark(*t);                       /* the screen stays on */
    ui_tick(*t);
}

/* Is the screen lit? A dark one never wants to draw. */
static int light(void)
{
    ui_say("");
    return ui_wants_draw();
}

/* n checks of Tag Watch at one place, with the tags 1..tags near. */
static void tag_checks(long *t, int place, int tags, int n)
{
    static const char tag[] = "\x1e\xff\x4c\x00\x12\x19\x10" "aaaaaaaaaaaaaaaaaaaaaaaa";
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < 200 && !tagui_listening(); i++)
            ui_tick(*t += 1000);
        for (int i = 0; i < 4; i++)
            hear_in(tagui_scan(), 10 * place + i, -70, "", 0, *t);
        for (int i = 1; i <= tags; i++)
            hear_in(tagui_scan(), i, -60 - i, tag, sizeof tag - 1, *t);
        for (int i = 0; i < 20 && tagui_listening(); i++)
            ui_tick(*t += 1000);
    }
}

static void test_tags(const char *out, long *clock)
{
    long t = *clock;
    ui_mark(t);
    ui_tick(t);
    ui_home(0);
    ui_action(ACT_BACK);
    ui_home(37);
    check(strcmp(ui_cursor_name(), "Tag Watch") == 0, "Tools has Tag Watch");
    ui_action(ACT_PLAYPAUSE);
    step(&t, 100);
    check(strcmp(ui_screen(), "tags") == 0 && !tagui_on() && !tagui_listening(), "Tag Watch: off until asked");
    ui_draw();
    shot(out, "87-tags-off");
    ui_action(ACT_PLAYPAUSE);
    step(&t, 100);
    check(tagui_on() && tagui_listening() && settings_load_int("tagwatch", 0) == 1, "Tag Watch: on, listens at once, saved");
    ui_draw();
    shot(out, "88-tags-on");
    ui_action(ACT_BACK);
    check(strcmp(ui_cursor_name(), "Tag Watch") == 0 && tagui_listening(), "Tag Watch: goes on after Back");

    /* the Profiler takes the radio, and gives it back */
    ui_home(41);
    ui_action(ACT_PLAYPAUSE);
    check(profui_on() && !tagui_listening(), "Tag Watch: lets the Profiler have the radio");
    for (int i = 0; i < 300; i++)
        step(&t, 1000);
    check(profui_on() && !tagui_listening() && blehw_on(), "Tag Watch: waits while the Profiler is open");
    ui_action(ACT_BACK);
    ui_home(0);
    step(&t, 1000);
    check(tagui_listening(), "Tag Watch: then goes on");

    tag_checks(&t, 1, 2, 7);
    check(tagui_watch()->n == 2 && strcmp(ui_screen(), "home") == 0 && !tagwatch_alerts(tagui_watch()),
          "Tag Watch: tags that only stay near do not alert");
    check(!light(), "Tag Watch: checks leave the screen dark");
    tag_checks(&t, 2, 1, 2);
    check(strcmp(ui_screen(), "tags") == 0 && light() && strcmp(ui_cursor_name(), "Find My tag 4F01") == 0,
          "Tag Watch: the one that comes along lights the screen");
    ui_draw();
    shot(out, "89-tags-alert");
    ui_action(ACT_PLAYPAUSE);
    check(tagwatch_alerts(tagui_watch()) == 1, "Tag Watch: the first Play only asks");
    ui_draw();
    shot(out, "90-tags-ask");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "tags") == 0 && tagwatch_alerts(tagui_watch()) == 1, "Tag Watch: Back is no");
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);
    check(!tagwatch_alerts(tagui_watch()) && tagui_watch()->t[0].mine, "Tag Watch: Play again is yes");
    ui_draw();
    shot(out, "91-tags-mine");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "home") == 0, "Tag Watch: Back returns to where the alert came up");

    /* an alert waits while something else is on the screen */
    tag_checks(&t, 2, 1, 5);                  /* the other tag was left behind */
    tag_checks(&t, 2, 2, 7);                  /* and is met again */
    check(strcmp(ui_screen(), "home") == 0, "Tag Watch: one that was left behind starts over");
    ui_home(32);
    ui_action(ACT_BACK);                      /* wakes the screen if it is off */
    ui_home(32);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "sysinfo") == 0, "System Info is open");
    tag_checks(&t, 3, 2, 2);
    check(tagwatch_alerts(tagui_watch()) == 1 && strcmp(ui_screen(), "sysinfo") == 0, "Tag Watch: does not break in there");
    ui_home(0);
    step(&t, 100);
    check(strcmp(ui_screen(), "tags") == 0, "Tag Watch: comes up afterwards");

    ui_action(ACT_BACK);
    ui_home(37);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);
    check(!tagui_on() && !tagui_listening() && !tagui_watch()->n && settings_load_int("tagwatch", 1) == 0 && !blehw_on(),
          "Tag Watch: off forgets everything and frees the radio");
    ui_home(0);
    step(&t, 100);
    *clock = t;
}

static void test_profiler(const char *out, long *clock)
{
    static const char lone[] = "\x1e\xff\x4c\x00\x12\x19\x10" "aaaaaaaaaaaaaaaaaaaaaaaa";
    static const char pods[] = "\x0f\xff\x4c\x00\x07\x0a\x01\x0e\x20\x55\x9a\x37\x01\x00\x00\x00";
    static const char used[] = "\x0a\xff\x4c\x00\x10\x05\x3b\x1c\x02\x03\x04";
    static const char idle[] = "\x0a\xff\x4c\x00\x10\x05\x33\x1c\x02\x03\x04";
    static const char call[] = "\x0a\xff\x4c\x00\x10\x05\x3e\x1c\x02\x03\x04";
    blescan_t *b = profui_scan();
    const prof_event_t *e;
    long t = *clock;
    ui_mark(t);
    ui_tick(t);
    ui_home(0);
    ui_action(ACT_BACK);
    ui_home(41);
    wifi_off();
    wifi_test_clear_aps();
    wifi_test_add_ap_ex("Quan Ca Phe", "a4:11:22:33:44:01", 2437, "WPA2", -49, "[WPA2-PSK-CCMP]");
    wifi_test_add_ap_ex("Cafe Free", "b8:11:22:33:44:02", 2437, "OPEN", -68, "[ESS]");
    wifi_test_add_ap_ex("", "c0:11:22:33:44:03", 5180, "WPA3", -80, "[SAE]");
    check(strcmp(ui_cursor_name(), "Profiler") == 0, "Tools has the Profiler");
    ui_action(ACT_PLAYPAUSE);
    check(profui_on() && strcmp(ui_screen(), "profiler") == 0, "Profiler opens and listens");
    step(&t, 1000);
    ui_draw();
    shot(out, "87-profiler-empty");
    for (int k = 0; k < 4; k++) {
        hear_in(b, 1, -47, used, sizeof used - 1, t);
        hear_in(b, 2, -58, pods, sizeof pods - 1, t);
        hear_in(b, 3, -84, lone, sizeof lone - 1, t);
        hear_in(b, 4, -66, idle, sizeof idle - 1, t);
        for (int i = 5; i < 20; i++)
            hear_in(b, i, -60 - 2 * i, i % 3 ? "" : idle, i % 3 ? 0 : (int)sizeof idle - 1, t);
        step(&t, 1500);
    }
    check(b->n == 19 && strcmp(profui_cursor_name(), "This place") == 0, "Profiler: starts on this place");
    check(wifi_radio_on() && !profui_events(&e), "Profiler: turns Wi-Fi on; who was here already is not news");
    ui_draw();
    shot(out, "93-profiler-here");
    ui_action(ACT_NEXT);
    check(strstr(profui_cursor_name(), "4F01") != NULL, "Profiler: then the nearest");
    ui_draw();
    shot(out, "88-profiler-map");
    ui_action(ACT_NEXT);
    check(strstr(profui_cursor_name(), "4F02") != NULL, "Profiler: Next goes to the next one");
    step(&t, 100);
    ui_draw();
    shot(out, "89-profiler-next");
    prof_row_t r[PROF_ROWS];
    int n = prof_rows(&b->d[1], t, r), bat = 0, box = 0;
    for (int i = 0; i < n; i++) {
        bat |= !strcmp(r[i].what, "Battery") && !strcmp(r[i].val, "90% and 100%");
        box |= !strcmp(r[i].what, "Case") && !strcmp(r[i].val, "70%");
    }
    check(bat && box, "Profiler: AirPods say their batteries");
    ui_action(ACT_PREV);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(profui_screen_name(), "profiler:target") == 0 && !blegeiger_on() && profui_changes() == 1,
          "Profiler: Play opens its file, silent");
    hear_in(b, 1, -47, idle, sizeof idle - 1, t);
    step(&t, 2000);
    hear_in(b, 1, -47, call, sizeof call - 1, t);
    step(&t, 2000);
    check(profui_changes() == 3, "Profiler: the file keeps what it changed to");
    step(&t, 1000);
    step(&t, 1000);
    check(profui_events(&e) == 1 && strncmp(e[0].text, "On a call: ", 11) == 0 && strstr(e[0].text, "4F01"),
          "Profiler: a state that lasts is news, a short one is not");
    ui_draw();
    shot(out, "90-profiler-target");
    ui_action(ACT_PLAYPAUSE);
    check(blegeiger_on() && !strcmp(profui_screen_name(), "profiler:hunt"), "Profiler: Play hunts it, with clicks");
    ui_action(ACT_BACK);
    check(!blegeiger_on() && !strcmp(profui_screen_name(), "profiler:target"), "Profiler: Back from the hunt is its file");
    ui_action(ACT_BACK);
    check(!blegeiger_on() && strcmp(profui_screen_name(), "profiler") == 0 && strstr(profui_cursor_name(), "4F01"),
          "Profiler: Back is on the map again, on the same one");
    hear_in(b, 3, -40, lone, sizeof lone - 1, t);
    for (int i = 0; i < 20; i++) {
        hear_in(b, 3, -40, lone, sizeof lone - 1, t);
        step(&t, 1500);
    }
    check(b->n == 1, "Profiler: who falls silent leaves the map");
    step(&t, 9000);
    check(strcmp(profui_cursor_name(), "This place") == 0, "Profiler: with no key pressed the frame stays where it is");
    ui_action(ACT_NEXT);
    check(strstr(profui_cursor_name(), "4F03") != NULL, "Profiler: Next goes to the tag");
    step(&t, 700);
    ui_draw();
    shot(out, "97-profiler-still");
    ui_action(ACT_PLAYPAUSE);
    step(&t, 2000);
    ui_draw();
    shot(out, "91-profiler-tag");
    for (int i = 0; i < 40; i++)
        step(&t, 1000);
    check(b->n == 1, "Profiler: an open file stays when the device falls silent");
    ui_draw();
    shot(out, "92-profiler-quiet");
    ui_action(ACT_BACK);
    int gone = 0;
    for (int i = profui_events(&e) - 1; i >= 0; i--)
        gone += strncmp(e[i].text, "Gone: ", 6) == 0;
    check(gone >= 5, "Profiler: who leaves is news");
    for (int k = 0; k < 40; k++) {
        hear_in(b, 41, -50, used, sizeof used - 1, t);
        for (int i = 42; i < 46 + k % 9; i++)
            hear_in(b, i, -90, i % 3 ? idle : used, sizeof idle - 1, t);
        step(&t, 5000);
    }
    int come = 0, weak = 0;
    for (int i = profui_events(&e) - 1; i >= 0; i--) {
        come += strncmp(e[i].text, "New: ", 5) == 0 && strstr(e[i].text, "4F29");
        weak += strstr(e[i].text, "4F2A") != NULL;
    }
    check(come == 1 && !weak, "Profiler: who comes is news once, a weak signal is not");
    while (strcmp(profui_cursor_name(), "This place") != 0)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(profui_screen_name(), "profiler:place") == 0, "Profiler: Play on this place tells what happened");
    ui_draw();
    shot(out, "94-profiler-place");
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    check(!strcmp(profui_screen_name(), "profiler:channels"), "Profiler: the Wi-Fi channels are behind this place");
    ui_action(ACT_NEXT);
    check(wifi_selected_channel() == 1, "Channels: Next goes along them");
    for (int i = 0; i < 5; i++)
        ui_action(ACT_NEXT);
    step(&t, 100);
    ui_draw();
    shot(out, "98-profiler-channels");
    {
        char csv[1100];
        snprintf(csv, sizeof csv, "%s/bssids.csv", out);
        wifi_set_csv_path(csv);
        int was = wifi_csv_exports();
        ui_action(ACT_PLAYPAUSE);
        check(wifi_csv_exports() == was + 1 && access(csv, F_OK) == 0, "Channels: Play saves the list");
        wifi_set_csv_path(NULL);
    }
    ui_action(ACT_BACK);
    check(!strcmp(profui_screen_name(), "profiler:place") && profui_on(), "Channels: Back is this place");
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    check(chime_on() && profui_singing(), "Profiler: Play lets them sing");
    ui_action(ACT_BACK);
    check(chime_on(), "Profiler: they sing on the map too");
    for (int i = 0; i < 8 && !strstr(profui_cursor_name(), "4F"); i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);
    check(!chime_on() && blegeiger_on(), "Profiler: the clicks take the jack from them");
    ui_action(ACT_BACK);
    check(chime_on() && !blegeiger_on(), "Profiler: and give it back");
    ui_action(ACT_BACK);
    while (strcmp(profui_cursor_name(), "This place") != 0)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PREV);
    ui_action(ACT_PLAYPAUSE);
    check(!chime_on() && !profui_singing(), "Profiler: Play again: quiet");
    ui_action(ACT_BACK);
    ui_action(ACT_PREV);
    check(strcmp(profui_cursor_name(), "Hidden network") == 0, "Profiler: the networks come after the devices");
    ui_action(ACT_PREV);
    check(strcmp(profui_cursor_name(), "Cafe Free") == 0, "Profiler: a network by its name");
    ui_draw();
    shot(out, "95-profiler-wifi");
    ui_action(ACT_PLAYPAUSE);
    step(&t, 1000);
    check(strcmp(profui_screen_name(), "profiler:network") == 0, "Profiler: a network has a file too");
    ui_draw();
    shot(out, "96-profiler-network");
    wifi_test_clear_aps();
    for (int i = 0; i < 30; i++)
        step(&t, 1000);
    check(strcmp(profui_cursor_name(), "Cafe Free") == 0, "Profiler: its file stays when the network is gone");
    ui_action(ACT_BACK);
    check(strcmp(profui_cursor_name(), "This place") == 0, "Profiler: and the map has no such network");
    ui_action(ACT_BACK);
    check(!profui_on() && !blehw_on() && b->n == 0 && strcmp(ui_cursor_name(), "Profiler") == 0,
          "Profiler: Back turns the radio off and forgets everybody");
    check(profui_events(&e) == 0 && !chime_on(), "Profiler: the news is forgotten too");
    ui_action(ACT_PLAYPAUSE);
    ui_home(0);
    step(&t, 100);
    check(!profui_on() && !blehw_on(), "Profiler: leaving another way stops it too");
    wifi_off();
    *clock = t;
}

/* The owner's Mac on the cable: this test is the Mac (docs/breach.md). */
static int mac_in = -1, mac_out = -1;

static void mac_says(const char *s)
{
    if (write(mac_in, s, strlen(s)) != (ssize_t)strlen(s))
        check(0, "Mac: the line takes it");
}

static const char *mac_hears(void)
{
    static char b[16384];
    ssize_t n = read(mac_out, b, sizeof b - 1);
    b[n > 0 ? n : 0] = '\0';
    return b;
}

static void with_mac(long *t, int n, long ms)        /* the Mac stays there */
{
    for (int i = 0; i < n; i++) {
        mac_says("alive\n");
        step(t, ms);
    }
}

static int volume_now(void)
{
    static rc_state_t st;
    ui_remote_state(&st);
    return st.vol;
}

static void mac_row(const char *title)
{
    for (int i = 0; i < 60 && strcmp(profui_cursor_name(), title) != 0; i++)
        ui_action(ACT_NEXT);
    check(strcmp(profui_cursor_name(), title) == 0, title);
}

static void test_mac(const char *out, long *clock)
{
    const char *heard;
    static const char used[] = "\x0a\xff\x4c\x00\x10\x05\x3b\x1c\x02\x03\x04";
    long t = *clock;
    char p[1024];
    const prof_event_t *e;
    blescan_t *b = profui_scan();
    void (*old)(int) = signal(SIGPIPE, SIG_IGN);
    maclink_dir(out);
    ui_home(0);
    ui_action(ACT_BACK);
    ui_home(41);
    ui_action(ACT_PLAYPAUSE);
    check(profui_on(), "Mac: the Profiler opens");
    snprintf(p, sizeof p, "%s/v1mac.out", out);
    mac_out = open(p, O_RDONLY | O_NONBLOCK);
    snprintf(p, sizeof p, "%s/v1mac.in", out);
    mac_in = open(p, O_WRONLY | O_NONBLOCK);
    check(mac_out >= 0 && mac_in >= 0, "Mac: finds the player's FIFOs");
    step(&t, 600);
    check(strcmp(mac_hears(), "hi 1\n") == 0, "Mac: the V1 says hi");
    ui_action(ACT_NEXT);
    check(strcmp(profui_cursor_name(), "This place") == 0, "Mac: not on the map before it said hello");
    mac_says("hello 1 20261226 MacBook Air\nfact os macOS 26.5\nfact chip Apple M3\nfact up 187200\nfact app Safari\n"
             "fact battery 83\nfact power cable\nfact cpu 34\nfact mem 62\nfact disk 71\nfact vol 45\nfact mute 0\n"
             "fact out MacBook Air Speakers\nfact net wifi\nfact procs 512\ngate shut\n");
    for (int k = 0; k < 4; k++) {
        for (int i = 60; i < 68; i++)
            hear_in(b, i, -40 - 5 * (i - 60), i % 3 ? used : "", i % 3 ? (int)sizeof used - 1 : 0, t);
        with_mac(&t, 1, 1500);
    }
    check(profui_events(&e) && strcmp(e[0].text, "On the cable: MacBook Air") == 0, "Mac: it is news");
    ui_action(ACT_NEXT);
    check(strcmp(profui_cursor_name(), "MacBook Air") == 0, "Mac: the first on the map after this place");
    with_mac(&t, 3, 300);
    ui_draw();
    shot(out, "100-mac-map");
    ui_action(ACT_NEXT);
    check(strstr(profui_cursor_name(), "4F3C") != NULL, "Mac: then the nearest device");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(profui_screen_name(), "profiler:target") == 0 && strstr(profui_cursor_name(), "4F3C"),
          "Mac: a device's file is still that device's");
    ui_action(ACT_BACK);
    ui_action(ACT_PREV);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(profui_screen_name(), "mac:file") == 0, "Mac: Play opens its file");
    ui_draw();
    shot(out, "101-mac-file");
    mac_says("nodes 7\nnode port 5000 ControlCenter\nnode port 49152 rapportd\nnode port 631 cupsd\nnode port 8080 node\n"
             "node app 0 Safari\nnode app 0 Visual Studio Code\nnode app 0 Ứng dụng ghi chú\n");
    for (int i = 0; i < 60; i++) {
        snprintf(p, sizeof p, "fact cpu %d\nfact mem %d\n%s", 20 + i * 7 % 60, 55 + i % 9,
                 i == 20 ? "fact app Xcode\n" : i == 40 ? "fact app Notes\n" : i == 50 ? "fact app Safari\n" : "");
        mac_says(p);
        step(&t, 2000);
    }
    ui_action(ACT_NEXT);
    ui_draw();
    shot(out, "102-mac-watch");
    ui_action(ACT_NEXT);
    ui_draw();
    shot(out, "103-mac-doors");
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
    mac_hears();
    int vol;

    /* The Mac decides that the gate is open. */
    mac_says("gate open\nacts 7\nact vol level Volume\nact mute flip Mute\nact out pick Sound output\nact front pick Bring to the front\n"
             "act play tap Play or pause\nact say pick Say something\nact lock tap Lock the screen\nval vol 45\nval mute 0\n"
             "opts out 2\nopt out 0 MacBook Air Speakers\nopt out 1 Headphones\nval out 0\n"
             "opts front 7\nopt front 0 Safari\nopt front 1 Xcode\nopt front 2 Notes\nopt front 3 Mail\nopt front 4 Music\n"
             "opt front 5 Terminal\nopt front 6 Finder\n");
    with_mac(&t, 2, 300);
    ui_draw();
    shot(out, "107-mac-yours");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(profui_screen_name(), "mac:control") == 0 && !strcmp(profui_cursor_name(), "Save posture report"),
          "Mac: Play controls it");
    mac_row("Volume");
    mac_hears();
    ui_action(ACT_PLAYPAUSE);
    vol = volume_now();
    ui_action(ACT_VOL_UP);
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
    with_mac(&t, 1, 200);
    check((heard = mac_hears()) && strstr(heard, "do vol 60\n") && !strstr(heard, "vol 50") && volume_now() == vol, "Mac: its volume, and only the last value goes out");
    ui_draw();
    shot(out, "108-mac-control");
    ui_action(ACT_PREV);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(mac_hears(), "do vol 55\n") == 0, "Mac: Play ends it, with the value sent");
    ui_action(ACT_VOL_UP);
    check(volume_now() == vol + 1, "Mac: and the keys are the V1's volume again");
    ui_action(ACT_VOL_DOWN);
    mac_row("Mute");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(mac_hears(), "do mute 1\n") == 0, "Mac: on");
    mac_says("val mute 1\ndid mute ok\n");
    step(&t, 100);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(mac_hears(), "do mute 0\n") == 0, "Mac: off");
    mac_row("Bring to the front");
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PREV);
    check(strcmp(profui_screen_name(), "mac:pick") == 0 && !strcmp(profui_cursor_name(), "Finder"), "Mac: a list to choose from");
    ui_draw();
    shot(out, "109-mac-pick");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(mac_hears(), "do front 6\n") == 0 && !strcmp(profui_screen_name(), "mac:control"), "Mac: the choice goes out");
    mac_row("Lock the screen");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(mac_hears(), "do lock\n") == 0, "Mac: an action");
    mac_says("did lock no It is locked already\n");
    step(&t, 100);
    ui_draw();
    shot(out, "110-mac-refused");
    mac_says("acts 2\nact vol level Volume\nact mute flip Mute\n");
    step(&t, 100);
    check(strcmp(profui_cursor_name(), "Mute") == 0, "Mac: a shorter list keeps the cursor inside");
    for (int i = 0; i < 4; i++)
        step(&t, 2000);
    check(strcmp(profui_screen_name(), "mac:file") == 0, "Mac: the cable out: its file stays, control is gone");
    ui_draw();
    shot(out, "112-mac-unplugged");
    ui_action(ACT_BACK);
    check(strcmp(profui_cursor_name(), "This place") == 0 && profui_events(&e) && !strcmp(e[0].text, "Unplugged: Your Mac"),
          "Mac: and it is off the map");
    mac_says("hello 1 7 MacBook Air\ngate open\n");
    step(&t, 100);
    mac_hears();
    ui_action(ACT_NEXT);
    check(strcmp(profui_cursor_name(), "MacBook Air") == 0, "Mac: back on the line");
    ui_home(0);
    step(&t, 100);
    check(!profui_on() && !maclink()->up, "Mac: leaving in any way lets go of it");
    close(mac_in);
    close(mac_out);
    signal(SIGPIPE, old);
    wifi_off();
    *clock = t;
}

static void sys_open(const char *row)
{
    for (int i = 0; i < 9 && strcmp(ui_cursor_name(), row) != 0; i++)
        ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), row) == 0, row);
    ui_action(ACT_PLAYPAUSE);
}

/* Tools > This V1: how it is, and its pages behind the rows. */
static void test_this_v1(const char *out, long *clock)
{
    long t = *clock;
    ui_mark(t);
    ui_home(0);
    ui_action(ACT_BACK);
    blackbox_t *bb = (blackbox_t *)(uintptr_t)diag_blackbox();
    static const char *const what[] = {"Wi-Fi on", "Joined Quan Ca Phe", "Bluetooth on", "USB connected"};
    long wall = (long)time(NULL);
    bb_init(bb);
    bb_record_boot(bb, 4120, wall - 9000);
    for (int i = 0; i < 24; i++)
        bb_log_event(bb, i == 20 ? BB_EV_CRASH : BB_EV_WIFI, t, wall - 7000 + i * 280,
                     i == 20 ? "crash: signal 11 in player" : what[i % 4]);
    for (int i = 0; i < 90; i++) {
        bb_sample_t *h = &bb->hist[bb->hist_head];
        memset(h, 0, sizeof *h);
        h->cpu_pct = (uint8_t)(12 + i % 9 + (i > 40 && i < 55 ? 50 : 0));
        h->mem_pct = (uint8_t)(48 + i / 6);
        bb->hist_head = (bb->hist_head + 1) % BB_HIST_LEN;
        bb->hist_count++;
    }
    ui_home(32);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "sysinfo") == 0 && strcmp(ui_cursor_name(), "What happened") == 0, "Tools > This V1 opens");
    step(&t, 2100);
    step(&t, 2100);
    ui_draw();
    shot(out, "34-v1-now");
    ui_action(ACT_PREV);
    check(strcmp(ui_cursor_name(), "Machine") == 0, "This V1: Prev wraps to the last row");
    ui_action(ACT_PLAYPAUSE);
    step(&t, 2100);
    ui_draw();
    shot(out, "35-v1-machine");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "sysinfo") == 0 && strcmp(ui_cursor_name(), "Machine") == 0, "This V1: Back is the rows, on the same one");
    sys_open("What happened");
    step(&t, 2100);
    ui_draw();
    shot(out, "36-v1-past");
    for (int i = 0; i < 40; i++)
        ui_action(ACT_NEXT);
    ui_draw();
    shot(out, "36-v1-past-end");
    ui_action(ACT_BACK);
    sys_open("Card");
    check(strcmp(ui_screen(), "storage") == 0, "This V1: Card");
    ui_draw();
    shot(out, "37-v1-card");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "sysinfo") == 0 && strcmp(ui_cursor_name(), "Card") == 0, "This V1: Back from Card is This V1");
    sys_open("Programs");
    ui_draw();
    ui_action(ACT_BACK);
    sys_open("Machine");
    ui_action(ACT_NEXT);                      /* disks */
    ui_draw();
    shot(out, "35-v1-disks");
    for (int i = 0; i < 30; i++) {            /* through its lists and round again */
        ui_action(ACT_NEXT);
        ui_draw();
    }
    ui_action(ACT_PREV);
    check(strcmp(ui_cursor_name(), "Machine") == 0, "This V1: Machine has its disks and power as pages");
    ui_action(ACT_HOME);
    check(strcmp(ui_screen(), "home") == 0, "This V1: hold Power is Home, from a page too");
    set_open("Settings", "Battery");
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0, "Battery opened from Settings goes back there");
    ui_home(0);
    *clock = t;
}

/* Search: goes to the key named, plays it in. How many steps it took. */
static int type_key(const char *k)
{
    int n = 0;
    while (strcmp(ui_cursor_name(), k) != 0 && n < 50) {
        ui_action(ACT_NEXT);
        n++;
    }
    ui_action(ACT_PLAYPAUSE);
    return n;
}

/* What used to wait for the volume keys, which are always the volume. */
static void test_hold_tools(const char *out, long *clock)
{
    long t = *clock;
    v1_serial_console_t con;
    ui_home(24);
    ui_action(ACT_PLAYPAUSE);
    ui_serial_get_state(&con);
    int baud = con.baud;
    ui_action(ACT_PLAY_HOLD);
    check(ui_menu_open(), "USB Serial: hold Play has the rest");
    ui_action(ACT_PLAYPAUSE);
    ui_serial_get_state(&con);
    check(con.baud != baud && ui_menu_open(), "USB Serial: Play turns the speed, the menu stays");
    ui_draw();
    shot(out, "38-hold-serial");
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    ui_serial_get_state(&con);
    check(con.frozen && !ui_menu_open(), "USB Serial: the text can be held");
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    ui_home(21);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PREV);
    check(ui_netdiag_view() == 2, "Net Diag: Prev goes to Reach");
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    ui_draw();
    shot(out, "39-hold-netdiag");
    int had = ui_netdiag_exported();
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    check(!had && ui_netdiag_exported() && !ui_menu_open(), "Net Diag: saves from the menu");
    ui_draw();
    shot(out, "39-netdiag-reach");
    ui_home(22);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAY_HOLD);
    check(ui_menu_open(), "Rescue ISO: hold Play looks again");
    ui_action(ACT_PLAYPAUSE);
    ui_draw();
    shot(out, "39-iso");
    ui_home(25);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAY_HOLD);
    check(ui_menu_open(), "New songs: hold Play has the song's menu");
    ui_draw();
    shot(out, "39-hold-new");
    ui_home(0);
    *clock = t;
}

/* Music plays on in the Profiler, but for the time that it makes sounds itself. */
static void test_profiler_music(const char *card, long *clock)
{
    static const char used[] = "\x0a\xff\x4c\x00\x10\x05\x3b\x1c\x02\x03\x04";
    char song[900], now[900];
    long t = *clock;
    snprintf(song, sizeof song, "%s/Album One", card);
    ui_browse(song);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(700);
    snprintf(now, sizeof now, "%s", ui_now_path());
    ui_home(41);
    ui_action(ACT_PLAYPAUSE);
    hear_in(profui_scan(), 1, -47, used, sizeof used - 1, t);
    step(&t, 1500);
    unsigned long long at = engine_elapsed_ms();
    check(profui_on() && engine_state() == ENG_PLAYING && at >= 500, "Profiler: the music plays on");
    ui_action(ACT_PLAYPAUSE);                 /* this place */
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(profui_screen_name(), "profiler:channels") == 0 && engine_state() == ENG_PLAYING,
          "Profiler: and over the Wi-Fi channels");
    ui_action(ACT_BACK);
    ui_action(ACT_BACK);
    for (int i = 0; i < 6 && !strstr(profui_cursor_name(), "4F01"); i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    at = engine_elapsed_ms();
    ui_action(ACT_PLAYPAUSE);
    check(blegeiger_on() && engine_state() != ENG_PLAYING, "Profiler: the clicks of a hunt take its place");
    sleep_ms(300);
    ui_action(ACT_BACK);
    sleep_ms(200);
    check(!blegeiger_on() && profui_on() && engine_state() == ENG_PLAYING && strcmp(ui_now_path(), now) == 0 &&
              engine_elapsed_ms() + 200 >= at && engine_elapsed_ms() < at + 900,
          "Profiler: then it goes on where it was");
    ui_action(ACT_PLAYPAUSE);
    check(blegeiger_on(), "Profiler: another hunt");
    ui_action(ACT_HOME);
    step(&t, 100);
    sleep_ms(200);
    check(!profui_on() && !blegeiger_on() && engine_state() == ENG_PLAYING && strcmp(ui_screen(), "home") == 0,
          "Profiler: hold Power during a hunt: Home, and the music is back");
    ui_action(ACT_HOME);                      /* the song */
    ui_action(ACT_PLAYPAUSE);
    unsigned long long held = engine_elapsed_ms();
    ui_home(41);
    ui_action(ACT_PLAYPAUSE);
    step(&t, 1500);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PREV);
    ui_action(ACT_PLAYPAUSE);
    check(chime_on(), "Profiler: the notes, with the music paused");
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    check(!chime_on() && engine_state() != ENG_PLAYING, "Profiler: what was paused does not start by itself");
    ui_home(0);
    step(&t, 100);
    ui_action(ACT_PLAYPAUSE);
    if (engine_state() != ENG_PLAYING)
        ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    check(engine_state() == ENG_PLAYING && strcmp(ui_now_path(), now) == 0 && engine_elapsed_ms() + 100 >= held,
          "Profiler: and Play goes on from where it was paused");
    ui_home(0);
    step(&t, 100);
    *clock = t;
}

/* The tools that make a sound borrow the jack from the song. */
static void test_borrow(const char *card, long *clock)
{
    char song[900], now[900];
    long t = *clock;
    snprintf(song, sizeof song, "%s/Album One", card);
    ui_browse(song);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(600);
    snprintf(now, sizeof now, "%s", ui_now_path());
    ui_home(17);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 3; i++)
        ui_action(ACT_NEXT);
    unsigned long long at = engine_elapsed_ms();
    ui_action(ACT_PLAYPAUSE);
    check(strncmp(ui_toast_text(), "Sent: ", 6) == 0, "IR Blaster: sends while a song plays");
    sleep_ms(250);
    check(engine_state() == ENG_PLAYING && strcmp(ui_now_path(), now) == 0 && engine_elapsed_ms() + 200 >= at &&
              engine_elapsed_ms() < at + 1500,
          "IR Blaster: and the song goes on where it was");
    ui_home(18);
    ui_action(ACT_PLAYPAUSE);
    check(ui_siggen_start() == 0 && ui_siggen_running() && engine_state() != ENG_PLAYING, "Signal Gen: a tone takes its place");
    sleep_ms(200);
    ui_action(ACT_BACK);
    sleep_ms(250);
    check(!ui_siggen_running() && engine_state() == ENG_PLAYING && strcmp(ui_now_path(), now) == 0,
          "Signal Gen: Back ends the tone, the song is back");
    ui_home(0);
    step(&t, 100);
    *clock = t;
}

/* Music that is mostly artists with one song, and lists that say how many there are. */
static void test_many(const char *out, const char *card)
{
    const idx_t *x = index_get();
    int fresh = 0, one = 0, more = 0;
    for (int i = 0; i < x->n; i++)
        fresh += ui_plays_of(x->t[i].path) == 0;
    set_open("Music", "Unplayed");
    ui_action(ACT_PLAYPAUSE);
    check(ui_smart_track_count() == fresh, "Unplayed: all of them");
    char seen[64] = "";
    int twice = 0;
    ui_smart_entry_t e;
    for (int i = 0; i < ui_smart_track_count() && i < 60; i++) {
        if (ui_smart_get_track(i, &e) != 0 || ui_plays_of(e.path) != 0)
            twice = 1;
        for (int k = 0; k < x->n && k < 60; k++)
            if (strcmp(x->t[k].path, e.path) == 0) {
                twice |= seen[k];
                seen[k] = 1;
            }
    }
    check(!twice, "Unplayed: each once, none that was played");
    set_open("Music", "Artists");
    ui_action(ACT_PLAYPAUSE);
    char first[128];
    snprintf(first, sizeof first, "%s", ui_cursor_name());
    for (int i = 0; i < 40; i++) {
        char who[128], what[200];
        snprintf(who, sizeof who, "%s", ui_cursor_name());
        if (i && strcmp(who, first) == 0)
            break;
        ui_action(ACT_PLAYPAUSE);
        if (strcmp(ui_screen(), "tracks") == 0) {
            if (!one++) {
                ui_draw();
                shot(out, "21-artist-one-album");
            }
        } else {
            more++;
        }
        ui_action(ACT_BACK);
        snprintf(what, sizeof what, "Artists: Back from %s is the artist", who);
        if (strcmp(ui_screen(), "artists") != 0 || strcmp(ui_cursor_name(), who) != 0)
            check(0, what);
        ui_action(ACT_NEXT);
    }
    check(one && more, "Artists: one album: its songs at once; more: the albums");
    ui_home(0);
    (void)card;
}

/* EQ files on the card: from one to the next while a song plays. */
static void test_own_eqs(const char *card, const char *out, long *clock)
{
    static const char *const file[] = {"Zen 3 Balanced", "Zen 3 Broken", "Zen 3 Clear", "Zen 3 Deep"};
    char dirp[900], p[4][1100], got[400] = "";
    snprintf(dirp, sizeof dirp, "%s/EQ", card);
    int made = mkdir(dirp, 0755) == 0;
    for (int i = 0; i < 4; i++) {
        snprintf(p[i], sizeof p[i], "%s/%s ParametricEQ.txt", dirp, file[i]);
        FILE *f = fopen(p[i], "w");
        if (i == 1)
            fputs("nothing\n", f);
        else
            fprintf(f, "Preamp: -4.0 dB\nFilter 1: ON PK Fc 250 Hz Gain -%d.0 dB Q 0.70\n", i + 1);
        fclose(f);
    }
    ui_autoeq_apply(-1);
    check(ui_autoeq_count() == 4, "own EQs: four files on the card");
    char song[900];
    snprintf(song, sizeof song, "%s/Album One", card);
    ui_browse(song);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    quick_row_to("Equalizer: Off");
    for (int i = 0; i < 4; i++) {
        ui_action(ACT_PLAYPAUSE);
        snprintf(got + strlen(got), sizeof got - strlen(got), "%s|", ui_quick_row() + strlen("Equalizer: "));
        if (i == 1) {
            step(clock, 3000);
            ui_draw();
            shot(out, "71-quick-own-eq");
        }
    }
    check(strcmp(got, "Zen 3 Balanced|Zen 3 Clear|Zen 3 Deep|Bass|") == 0,
          "own EQs: each Play is the next file, a broken one is passed over, then the presets");
    int turns = 0, twice = 0;
    while (turns < 20 && strcmp(ui_quick_row(), "Equalizer: Off") != 0) {
        ui_action(ACT_PLAYPAUSE);
        twice += strstr(ui_quick_row(), "Zen") != NULL;
        turns++;
    }
    check(turns < 20 && twice <= 1, "own EQs: and round to Off");
    ui_action(ACT_BACK);
    for (int i = 0; i < 4; i++)
        unlink(p[i]);
    if (made)
        rmdir(dirp);
    (void)ui_autoeq_count();
    ui_autoeq_apply(-1);
    ui_home(0);
}

static void test_radar(const char *out, long *clock)
{
    static const char tag[] = "\x1e\xff\x4c\x00\x12\x19\x10" "aaaaaaaaaaaaaaaaaaaaaaaa";
    static const char pods[] = "\x08\xff\x4c\x00\x07\x03\x01\x02\x03";
    static const char phone[] = "\x0a\xff\x4c\x00\x10\x05\x01\x02\x03\x04\x05";
    static const char watch[] = "\x03\x19\xc1\x00\x0f\x09" "\xc4\x90" "\xe1\xbb\x93" "ng h" "\xe1\xbb\x93" " A";
    long t = *clock;
    ui_mark(t);
    ui_tick(t);
    ui_home(0);
    ui_action(ACT_BACK);                      /* wakes the screen if it is off */
    wifi_test_clear_aps();
    ui_home(41);
    ui_mark(t);
    ui_tick(t);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);
    check(profui_on() && strcmp(profui_screen_name(), "profiler:list") == 0, "List: two presses from the map");
    ui_draw();
    shot(out, "80-radar-empty");
    for (int k = 0; k < 4; k++) {
        hear(1, -88, tag, sizeof tag - 1, t);
        hear(2, -47, pods, sizeof pods - 1, t);
        hear(3, -60, phone, sizeof phone - 1, t);
        hear(4, -72, watch, sizeof watch - 1, t);
        hear(5, -80, phone, sizeof phone - 1, t);
        hear(6, -84, phone, sizeof phone - 1, t);
        hear(7, -93, "", 0, t);
        step(&t, 1500);
    }
    check(profui_scan()->n == 7 && strcmp(ui_cursor_name(), "AirPods 4F02") == 0, "List: strongest first");
    ui_draw();
    shot(out, "81-radar-list");
    for (int i = 0; i < 4; i++)
        ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Find My tag 4F01") == 0, "List: down to the tag");
    for (int k = 0; k < 6; k++) {                 /* it comes closer than all others */
        hear(1, -40, tag, sizeof tag - 1, t);
        hear(2, -47, pods, sizeof pods - 1, t);
        step(&t, 1500);
    }
    check(strcmp(ui_cursor_name(), "Find My tag 4F01") == 0 && profui_scan()->d[0].kind == BLE_TAG,
          "List: the cursor stays on its device when the order changes");
    ui_draw();
    shot(out, "82-radar-tag");
    ui_action(ACT_PLAYPAUSE);
    check(!strcmp(profui_screen_name(), "profiler:target") && strcmp(ui_cursor_name(), "Find My tag 4F01") == 0, "List: Play opens its file");
    ui_action(ACT_PLAYPAUSE);
    check(blegeiger_on() && strcmp(ui_cursor_name(), "Find My tag 4F01") == 0, "Hunt: Play hunts it, with clicks");
    int cold = 0, warm = 0;
    for (int k = 0; k < 80; k++) {
        int r = k < 40 ? -42 - k : -82 + (k - 40);
        hear(1, r, tag, sizeof tag - 1, t);
        step(&t, 500);
        if (k == 30) {
            cold = bleui_trend();
            ui_draw();
            shot(out, "83-radar-colder");
        }
        if (k == 70)
            warm = bleui_trend();
    }
    check(cold < 0 && warm > 0, "Hunt: colder on the way out, warmer on the way back");
    ui_draw();
    shot(out, "84-radar-warmer");
    ui_action(ACT_PLAYPAUSE);
    check(!blegeiger_on() && !strcmp(profui_screen_name(), "profiler:hunt"), "Hunt: Play turns the clicks off, the hunt goes on");
    ui_action(ACT_PLAYPAUSE);
    for (int k = 0; k < 80; k++)
        step(&t, 500);
    check(profui_scan()->n == 1, "Hunt: the hunted device stays when it falls silent, the others go");
    ui_draw();
    shot(out, "85-radar-silent");
    ui_action(ACT_BACK);
    check(!blegeiger_on() && strcmp(profui_screen_name(), "profiler:target") == 0, "Hunt: Back ends it, on its file");
    ui_action(ACT_BACK);
    check(strcmp(profui_screen_name(), "profiler:list") == 0 && strcmp(ui_cursor_name(), "Find My tag 4F01") == 0,
          "List: Back from the file is the list, on the same one");
    ui_action(ACT_BACK);
    check(strcmp(profui_screen_name(), "profiler:place") == 0, "List: Back is this place");
    ui_action(ACT_BACK);
    check(strcmp(profui_screen_name(), "profiler") == 0, "and Back the map");
    ui_action(ACT_BACK);
    check(!profui_on() && profui_scan()->n == 0 && strcmp(ui_cursor_name(), "Profiler") == 0,
          "Back turns the radio off, forgets everybody, and is in Tools");
    ui_action(ACT_PLAYPAUSE);
    hear(2, -47, pods, sizeof pods - 1, t);
    step(&t, 1500);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);
    check(blegeiger_on(), "Hunt: again, from the map");
    ui_action(ACT_HOME);
    step(&t, 100);
    check(!profui_on() && !blegeiger_on() && !blehw_on(), "Hunt: hold Power ends it, clicks and radio too");

    /* our own OS: Bluetooth has to start first */
    char cmd[1100], ready[1100];
    snprintf(cmd, sizeof cmd, "%s/v1-radio", out);
    snprintf(ready, sizeof ready, "%s/bt-ready", out);
    FILE *f = fopen(cmd, "w");
    if (f) {
        fprintf(f, "#!/bin/sh\nwhile [ ! -e '%s' ]; do sleep 0.02; done\n", ready);
        fclose(f);
        chmod(cmd, 0755);
    }
    setenv("BLE_RADIO", cmd, 1);
    setenv("BLE_READY", ready, 1);
    ui_home(41);
    ui_action(ACT_PLAYPAUSE);
    step(&t, 100);
    check(strcmp(ui_screen(), "profiler") == 0 && blehw_starting(), "Profiler: opens while Bluetooth starts");
    ui_draw();
    shot(out, "86-radar-starting");
    f = fopen(ready, "w");
    if (f)
        fclose(f);
    for (int i = 0; i < 300 && blehw_starting(); i++) {
        sleep_ms(10);
        step(&t, 10);
    }
    hear(2, -47, pods, sizeof pods - 1, t);
    step(&t, 1500);
    check(!blehw_starting() && profui_scan()->n == 1, "Profiler: then it listens");
    ui_action(ACT_BACK);
    check(!profui_on(), "Profiler: and closes");
    ui_home(0);
    step(&t, 100);
    unsetenv("BLE_RADIO");
    unsetenv("BLE_READY");
    unlink(cmd);
    unlink(ready);
    *clock = t;
}

static void test_battery(const char *out, long *t)
{
    char p[800], text[256] = "";
    engine_halt();
    ui_set_battery(100, 1);
    for (int i = 0; i < 4; i++)
        ui_tick(*t += 5000);
    set_open("Settings", "Battery");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "battery") == 0, "battery: the screen opens");
    ui_draw();
    shot(out, "45-battery-cable");
    for (int pct = 100; pct > 83; pct--)
        use_for(t, 380, pct);
    use_for(t, 60, 83);
    check(strcmp(ui_screen(), "battery") == 0, "battery: still there");
    ui_draw();
    shot(out, "46-battery");
    settings_path(p, sizeof p, "battery");
    FILE *f = fopen(p, "r");
    if (f) {
        text[fread(text, 1, sizeof text - 1, f)] = '\0';
        fclose(f);
    }
    check(strncmp(text, "1 1 1 ", 6) == 0, "battery: the run is saved");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0 && row_is("Battery"), "battery: Back is Settings, on Battery");
    ui_draw();
    shot(out, "47-battery-row");

    /* The Wi-Fi radio sleeps when nothing uses it, on battery only. */
    snprintf(p, sizeof p, "%s/wifi-test.txt", out);
    f = fopen(p, "w");
    if (f) {
        fputs("Home=12345678\n", f);
        fclose(f);
    }
    wifi_set_user_creds_path(p);
    set_open("Connect", "Wi-Fi");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "wifi") == 0 && wifi_radio_on(), "Wi-Fi: its screen turns the radio on");
    use_for(t, 400, 83);
    check(wifi_radio_on(), "Wi-Fi: on while its screen is open");
    ui_action(ACT_BACK);
    use_for(t, 150, 83);
    check(wifi_radio_on(), "Wi-Fi: still on after 2.5 min");
    use_for(t, 60, 83);
    check(!wifi_radio_on(), "Wi-Fi: off after 3 min unused");
    ui_set_battery(83, 1);
    for (int i = 0; i < 3; i++)
        ui_tick(*t += 5000);
    check(wifi_radio_on(), "Wi-Fi: back with the cable");
    for (int i = 0; i < 100; i++)
        ui_tick(*t += 5000);
    check(wifi_radio_on(), "Wi-Fi: stays on with the cable in");
    settings_save_int("wifisave", 1);
    wifi_off();
    wifi_set_user_creds_path(NULL);
    remove(p);
    ui_set_battery(-1, 0);
    ui_mark(*t);
    ui_home(0);
}

static void test_headphones(const char *out, long *t)
{
    char p[800], mac[32] = "";
    audio_host_speed = 1;
    snprintf(hpd, sizeof hpd, "%s/hp", out);
    mkdir(hpd, 0755);
    setenv("BTHP_TMP", hpd, 1);
    hp_file("ctl", stub);
    hp_file("cli", cli);
    hp_file("ready", "");
    snprintf(p, sizeof p, "%s/ctl", hpd); setenv("BTHP_BTCTL", p, 1);
    snprintf(p, sizeof p, "%s/cli", hpd); setenv("BTHP_CLI", p, 1);
    snprintf(p, sizeof p, "%s/ready", hpd); setenv("BTHP_READY", p, 1);

    rc_cmd_t rc;
    char err[64];
    if (engine_state() != ENG_PLAYING && rc_parse("toggle", &rc, err, sizeof err) == 0)
        (void)ui_remote(&rc, err, sizeof err);
    sleep_ms(100);
    check(engine_state() == ENG_PLAYING, "headphones: music plays before");

    ui_mark(*t += 10);
    ui_tick(*t);
    ui_home(34);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "bthp") == 0, "headphones: the screen opens");
    ui_draw();
    shot(out, "40-bthp-start");
    /* radio on, search, found: as long as the stand-ins take to start */
    for (int i = 0; i < 1200 && (i < 150 || !strstr(ui_cursor_name(), "HOCO")); i++) {
        ui_mark(*t += 10);
        ui_tick(*t);
        hp_song_lasts();
        sleep_ms(10);
    }
    ui_draw();
    shot(out, "41-bthp-found");
    ui_action(ACT_PLAYPAUSE);                 /* the first row: pair */
    check(hp_until(t, 10, 1100, "Music to HOCO BS61"), "headphones: paired, the music goes there");
    sleep_ms(200);
    check(audio_is_bt() && engine_state() == ENG_PLAYING, "headphones: it plays on, there");
    check(settings_load_int("bthp_on", 0) == 1, "headphones: remembered");
    settings_path(p, sizeof p, "bthp_mac");
    FILE *f = fopen(p, "r");
    if (f) {
        if (!fgets(mac, sizeof mac, f))
            mac[0] = '\0';
        fclose(f);
    }
    check(strncmp(mac, A, 17) == 0, "headphones: which ones, too");
    ui_draw();
    shot(out, "42-bthp-on");
    ui_action(ACT_BACK);
    check(audio_is_bt(), "headphones: leaving the screen keeps them");
    ui_draw();
    shot(out, "43-bthp-group");

    /* Their buttons drive the music and nothing else. */
    char scr[32];
    snprintf(scr, sizeof scr, "%s", ui_screen());
    ui_action(ACT_BT_PLAY);
    check(engine_state() == ENG_PAUSED && !strcmp(scr, ui_screen()), "headphones: their Play pauses");
    ui_action(ACT_BT_PLAY);
    check(engine_state() == ENG_PLAYING, "headphones: and plays again");
    ui_action(ACT_BT_STOP);
    check(engine_state() == ENG_PAUSED, "headphones: their Stop pauses");
    ui_action(ACT_BT_STOP);
    check(engine_state() == ENG_PAUSED, "headphones: Stop never starts the music");
    ui_action(ACT_BT_PLAY);

    /* They take nothing: paused, still in the track. */
    unsigned long long at = engine_elapsed_ms();
    setenv("PLAYER_BT_GONE", "1", 1);
    check(hp_until(t, 10, 100, "silent"), "headphones: silent ones are noticed");
    check(engine_state() == ENG_PAUSED && engine_elapsed_ms() + 50 >= at, "headphones: paused, not stopped");
    unsetenv("PLAYER_BT_GONE");
    ui_action(ACT_BT_PLAY);
    sleep_ms(100);
    check(engine_state() == ENG_PLAYING && audio_is_bt(), "headphones: Play goes on there");

    /* The link goes: never out loud through the jack. */
    hp_file("off", "");
    hp_gone("linked");
    check(hp_until(t, 200, 300, "gone: paused"), "headphones: a lost link is said");
    sleep_ms(100);
    check(engine_state() == ENG_PAUSED && !audio_is_bt(), "headphones: paused, not on the jack out loud");

    /* Back in reach: it reconnects, and stays paused. */
    hp_gone("off");
    check(hp_until(t, 200, 600, "Music to"), "headphones: they come back by themselves");
    sleep_ms(50);
    check(audio_is_bt() && engine_state() == ENG_PAUSED, "headphones: still paused then");

    /* The Bluetooth DAC takes the radio; the headphones let go first. */
    ui_home(34);
    ui_action(ACT_PLAYPAUSE);
    ui_draw();
    ui_action(ACT_PLAY_HOLD);
    check(strstr(ui_toast_text(), "Hold again") != NULL, "headphones: forgetting asks twice");
    ui_action(ACT_NEXT);
    ui_action(ACT_PREV);
    ui_action(ACT_PLAY_HOLD);
    check(strstr(ui_toast_text(), "Hold again") != NULL, "headphones: another key takes it back");
    ui_action(ACT_PLAYPAUSE);                 /* disconnect */
    for (int i = 0; i < 20; i++) {
        ui_mark(*t += 10);
        ui_tick(*t);
        sleep_ms(10);
    }
    check(!audio_is_bt() && settings_load_int("bthp_on", 1) == 0, "headphones: Play disconnects, for the next start too");
    hp_gone("known");
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_PLAY_HOLD);
    for (int i = 0; i < 100 && !hp_said("remove " A); i++)
        sleep_ms(10);
    check(strcmp(ui_toast_text(), "Forgotten") == 0 && hp_said("remove " A), "headphones: forgotten");
    ui_draw();
    shot(out, "44-bthp-none");
    engine_halt();                            /* playing music redraws the list anyway */
    ui_mark(*t += 6000);                      /* the toast goes */
    ui_tick(*t);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);                 /* the last row: off */
    check(strcmp(ui_screen(), "group") == 0, "headphones: Turn off leaves the screen");
    ui_draw();                                /* the list says "Stopping" */
    for (int i = 0; i < 100 && !hp_said("power off"); i++) {
        ui_mark(*t += 50);
        ui_tick(*t);
        if (ui_wants_draw())                  /* as the main loop does */
            ui_draw();
        sleep_ms(10);
    }
    check(hp_said("power off"), "headphones: the radio is off");
    for (int i = 0; i < 100; i++) {           /* and the helper gone */
        ui_mark(*t += 50);
        ui_tick(*t);
        if (ui_wants_draw())
            ui_draw();
        sleep_ms(5);
    }
    char seen[800];
    snprintf(seen, sizeof seen, "%s/seen.raw", hpd);
    snprintf(p, sizeof p, "%s/fresh.raw", hpd);
    gfx_dump_raw(seen);
    ui_draw();
    gfx_dump_raw(p);
    check(same_file(seen, p), "headphones: the list is redrawn once they are off");
    audio_host_speed = SPEED;
}

static void run_ms(long *t, int ms);

/* What the Queue screen shows is what plays next. */
static void test_up_next(const char *out, const char *root)
{
    char dir[1024], p[1024], q[1024], a[1024], b[1024];
    long t = 3600000;
    snprintf(dir, sizeof dir, "%s/Album Two", root);
    /* A name longer than 127 bytes has to keep its ending, or it is no song. */
    char lname[1024], from[1200];
    int n = snprintf(lname, sizeof lname, "%s/", dir);
    for (int i = 0; i < 80; i++)
        n += snprintf(lname + n, sizeof lname - (size_t)n, "\xe6\xad\x8c");
    snprintf(lname + n, sizeof lname - (size_t)n, ".flac");
    snprintf(from, sizeof from, "%s/Duet.flac", dir);
    int linked = link(from, lname) == 0;
    ui_mark(t);
    ui_home(0);
    ui_browse(dir);
    ui_action(ACT_PLAYPAUSE);
    run_ms(&t, 200);
    order_to(0, "Repeat: Off");
    check(linked && ui_up_next() == 3, "queue: in order, the 3 songs after the first of 4 (one with a 245 byte name)");
    check(ui_up_next_path(2, p, sizeof p) == 0 && ui_up_next_path(3, p, sizeof p) != 0, "queue: and no more");
    ui_draw();
    quick_play("Queue");
    ui_action(ACT_PLAY_HOLD);                 /* closed by the panel helper: open again */
    if (ui_menu_open())
        ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "queue") == 0, "queue: opens");
    ui_draw();
    shot(out, "80-queue-list");
    /* Next in the queue moves the cursor only; Play is that very song. */
    ui_action(ACT_NEXT);
    ui_up_next_path(1, p, sizeof p);
    ui_action(ACT_PLAYPAUSE);
    run_ms(&t, 200);
    check(strcmp(ui_now_path(), p) == 0 && ui_up_next() == 1, "queue: Play on the second row is that song, one is left");
    /* The long name plays too. */
    ui_home(0);
    ui_browse(dir);
    for (int i = 0; i < 9 && strlen(ui_cursor_name()) < 200; i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    run_ms(&t, 200);
    check(strcmp(ui_now_path(), lname) == 0 && engine_state() == ENG_PLAYING, "a file with a 245 byte name plays");
    /* Repeat goes round; what is shown is what Next gives, shuffled too. */
    for (int sh = 0; sh < 2; sh++) {
        order_to(sh, "Repeat: All");
        int ok = ui_up_next() == 3;
        for (int i = 0; i < 6; i++) {
            ok &= ui_up_next_path(0, p, sizeof p) == 0;
            ui_action(ACT_NEXT);
            run_ms(&t, 600);
            ok &= strcmp(ui_now_path(), p) == 0;
        }
        check(ok, sh ? "queue: shuffled, Next gives the first row, six times" : "queue: repeat all goes round, Next gives the first row");
    }
    /* Its menu: play next, take out, and songs added by hand come first. */
    order_to(0, "Repeat: All");
    ui_up_next_path(0, a, sizeof a);
    ui_up_next_path(2, b, sizeof b);
    quick_row_to("Queue");
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PREV);                      /* wraps to the last row */
    ui_action(ACT_PLAY_HOLD);
    ui_draw();
    shot(out, "80-queue-menu");
    ui_action(ACT_NEXT);                      /* Play next, or Reorder then Play next */
    if (ui_queue_len() == 0)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);                 /* Play next */
    if (ui_queue_len() == 0) {
        ui_action(ACT_PLAY_HOLD);
        ui_action(ACT_NEXT);
        ui_action(ACT_PLAYPAUSE);
    }
    ui_up_next_path(0, p, sizeof p);
    ui_up_next_path(1, q, sizeof q);
    check(strcmp(p, b) == 0 && strcmp(q, a) == 0 && ui_up_next() == 3 && ui_queue_len() == 1,
          "queue: Play next brings the last song to the top, once");
    run_ms(&t, 2500);
    ui_draw();
    shot(out, "80-queue-added");
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAY_HOLD);
    for (int i = 0; i < (ui_queue_len() > 1 ? 5 : 4); i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);                 /* Remove from queue: a */
    int gone = ui_up_next() == 2;
    for (int i = 0; i < 2; i++)
        gone &= ui_up_next_path(i, p, sizeof p) == 0 && strcmp(p, a) != 0;
    check(gone && access(a, F_OK) == 0, "queue: Remove takes it out of what plays, the file stays");
    ui_action(ACT_BACK);
    /* The last song: it says so. */
    order_to(0, "Repeat: Off");
    ui_home(0);
    ui_browse(dir);
    ui_action(ACT_PREV);
    ui_action(ACT_PLAYPAUSE);
    run_ms(&t, 200);
    ui_action(ACT_NEXT);                      /* the added song is used up first */
    run_ms(&t, 600);
    quick_row_to("Queue");
    printf("INFO last: %s\n", ui_quick_row());
    ui_action(ACT_PLAYPAUSE);
    ui_draw();
    shot(out, "80-queue-last");
    unlink(lname);
    engine_halt();
    sleep_ms(100);
    ui_home(0);
}

/* A long pause lets go of the sound device, and Play goes on from there. A tool
 * that opened it in between keeps it. */
static void test_let_go(const char *root)
{
    char dir[1024];
    audio_stats_t s;
    snprintf(dir, sizeof dir, "%s/Album Two", root);
    engine_set_idle(1);
    ui_home(0);
    ui_browse(dir);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(300);
    audio_get_stats(&s);
    int open = s.rate != 0;
    engine_toggle_pause();
    real_ms(500);
    audio_get_stats(&s);
    check(open && s.rate != 0, "pause: the sound device stays open for a while");
    real_ms(900);
    audio_get_stats(&s);
    check(s.rate == 0 && engine_state() == ENG_PAUSED, "pause: then it is let go");
    unsigned long long at = engine_elapsed_ms();
    engine_toggle_pause();
    sleep_ms(300);
    audio_get_stats(&s);
    check(s.rate != 0 && engine_state() == ENG_PLAYING && engine_elapsed_ms() >= at &&
          engine_elapsed_ms() < at + 1500, "pause: Play opens it again and goes on from there");
    engine_halt();
    sleep_ms(100);
    audio_open(48000, 2);                     /* a tool */
    real_ms(1400);
    audio_get_stats(&s);
    check(s.rate == 48000, "pause: what a tool has open is not closed under it");
    audio_close();
    engine_set_idle(30);
    ui_home(0);
}

/* The whole of what plays next, as one text. */
static void up_text(char *out, size_t size)
{
    char p[1024];
    size_t n = 0;
    out[0] = '\0';
    for (int i = 0; ui_up_next_path(i, p, sizeof p) == 0 && n < size; i++)
        n += (size_t)snprintf(out + n, size - n, "%s\n", strrchr(p, '/') + 1);
}

/* The V1 goes off and on, and Play on Home goes on. */
static void off_and_on(const char *root, long *t)
{
    ui_shutdown();
    engine_halt();
    sleep_ms(60);
    ui_init(root);
    ui_index_wait();
    ui_home(0);
    ui_mark(*t += 1000);
    ui_action(ACT_PLAYPAUSE);
    run_ms(t, 200);
}

/* Off and on again: the same list, in the same shuffled order, on the song. */
static void test_kept_list(const char *out, const char *root)
{
    static char was[65536], is[65536];
    char song[1024], p[1024], first[1024];
    long t = 7200000;
    ui_index_wait();
    ui_home(0);
    ui_mark(t);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_PLAYPAUSE);                 /* Shuffle all songs */
    run_ms(&t, 200);
    ui_action(ACT_NEXT);
    run_ms(&t, 3000);                         /* one song on; long enough to be kept */
    snprintf(song, sizeof song, "%s", ui_now_path());
    up_text(was, sizeof was);
    int n = ui_up_next();
    off_and_on(root, &t);
    up_text(is, sizeof is);
    check(n > 4 && strcmp(ui_now_path(), song) == 0 && strcmp(was, is) == 0,
          "off and on: all songs, shuffled, go on in the same order");
    ui_draw();
    shot(out, "81-kept-list");
    /* Off at once, before it was written in peace. */
    order_to(0, "Repeat: Off");
    up_text(was, sizeof was);
    off_and_on(root, &t);
    up_text(is, sizeof is);
    check(strcmp(was, is) == 0, "off and on: the order that was changed last");
    /* A song put in from the queue is on no list: after it the list goes on. */
    order_to(1, "Repeat: Off");
    ui_up_next_path(2, p, sizeof p);
    ui_up_next_path(0, first, sizeof first);
    quick_row_to("Queue");
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_NEXT);
    if (ui_queue_len() == 0)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);                 /* Play next */
    if (ui_queue_len() == 0) {
        ui_action(ACT_PLAY_HOLD);
        ui_action(ACT_NEXT);
        ui_action(ACT_PLAYPAUSE);
    }
    ui_action(ACT_BACK);
    ui_action(ACT_NEXT);
    run_ms(&t, 600);
    int queued = strcmp(ui_now_path(), p) == 0;
    up_text(was, sizeof was);
    off_and_on(root, &t);
    up_text(is, sizeof is);
    int back = strcmp(ui_now_path(), p) == 0 && strcmp(was, is) == 0;
    ui_action(ACT_NEXT);
    run_ms(&t, 600);
    check(queued && back && strcmp(ui_now_path(), first) == 0, "off and on: during a song from the queue, the list goes on after it");
    /* A song that left the card in between is passed over. */
    char away[1100];
    ui_up_next_path(0, first, sizeof first);
    ui_up_next_path(1, p, sizeof p);
    n = ui_up_next();
    snprintf(away, sizeof away, "%s.away", first);
    rename(first, away);
    off_and_on(root, &t);
    ui_index_wait();
    char q[1024] = "";
    ui_up_next_path(0, q, sizeof q);
    printf("INFO gone: %d -> %d, next %s\n", n, ui_up_next(), q);
    int passed = ui_up_next() == n - 1 && strcmp(q, p) == 0;
    ui_action(ACT_NEXT);
    run_ms(&t, 600);
    check(passed && strcmp(ui_now_path(), p) == 0, "off and on: a song that left the card is passed over");
    order_to(0, "Repeat: Off");
    rename(away, first);
    ui_shutdown();
    engine_halt();
    sleep_ms(60);
    ui_init(root);                            /* the index has it again */
    ui_index_wait();
    ui_home(0);
}

/* The quick panel over Now Playing (hold Play). The EQ is off and its bands
 * are the Test Phones profile's here, crossfeed off, speed 1x. */
static void test_quick(const char *out, const char *song_dir)
{
    eq_params_t ep;
    settings_save_int("shuffle", 0);
    settings_save_int("repeat", 0);
    ui_browse(song_dir);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(300);
    order_to(0, "Repeat: Off");
    ui_home(0);
    ui_action(ACT_PLAYPAUSE);                 /* Now Playing */
    check(strcmp(ui_screen(), "now") == 0 && ui_quick_row()[0] == '\0', "quick: closed at first");
    ui_draw();
    shot(out, "70-quick-before");
    ui_tick(955000);
    ui_action(ACT_PLAY_HOLD);
    for (int i = 0; i < 16 && strcmp(ui_quick_row(), "Shuffle: Off") != 0; i++)
        ui_action(ACT_NEXT);
    check(strcmp(ui_quick_row(), "Shuffle: Off") == 0 && !ui_menu_open() && engine_state() == ENG_PLAYING,
          "quick: hold Play opens it on Shuffle, the song goes on");
    ui_draw();                                /* the first frame: still below the screen */
    static unsigned char s0[SCR_MAX], s1[SCR_MAX];
    size_t n0 = screen_read(out, s0);
    ui_tick(960000);                          /* it is up, and the toasts are gone */
    ui_say("");
    ui_draw();
    size_t n1 = screen_read(out, s1), row = n1 / 320;
    check(n0 && n0 == n1 && memcmp(s0, s1, 90 * row) == 0 && memcmp(s0 + 100 * row, s1 + 100 * row, 200 * row) != 0,
          "quick: the panel slides up over the lower part, the top stays");
    check(help_bar_ok(out), "quick: it has the help bar");
    shot(out, "70-quick");
    int nf = ui_favorites();
    ui_action(ACT_PLAY_HOLD);
    quick_row_to("Favourite: No");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_quick_row(), "Favourite: Yes") == 0 && ui_favorites() == nf + 1, "quick: Play marks the song");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_quick_row(), "Favourite: No") == 0 && ui_favorites() == nf, "quick: and unmarks it");
    ui_action(ACT_PLAY_HOLD);
    quick_row_to("Equalizer: Off");
    ui_set_repeat(5);
    ui_action(ACT_PLAYPAUSE);
    ui_set_repeat(0);
    check(strcmp(ui_quick_row(), "Equalizer: Off") == 0, "quick: a held Play changes nothing");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_quick_row(), "Equalizer: Bass") == 0 && eq_saved(&ep) == 0 && ep.on && eq_preset_of(&ep) == 1,
          "quick: Play on Equalizer is Bass, heard and saved at once");
    ui_draw();
    shot(out, "71-quick-sound");
    int own = 0;
    for (int i = 0; i < 20 && strcmp(ui_quick_row(), "Equalizer: Off") != 0; i++) {
        ui_action(ACT_PLAYPAUSE);
        own |= strcmp(ui_quick_row(), "Equalizer: Test Phones") == 0;
    }
    check(own && eq_saved(&ep) == 0 && !ep.on, "quick: Play goes on to the owner's own bands, then Off");
    int v = engine_volume();
    ui_action(ACT_VOL_DOWN);
    check(strcmp(ui_quick_row(), "Equalizer: Off") == 0 && engine_volume() == v - 1,
          "quick: Vol- is the volume, as everywhere");
    ui_action(ACT_VOL_UP);
    ui_action(ACT_NEXT);
    check(strcmp(ui_quick_row(), "Speed: 1x") == 0 && engine_volume() == v, "quick: Next is the row below");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_quick_row(), "Speed: 1.25x") == 0 && settings_load_int("speed_pct", 0) == 125 && ui_speed_get() == 125,
          "quick: speed 1.25x saved");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_quick_row(), "Speed: 0.75x") == 0, "quick: speed goes round to 0.75x");
    ui_action(ACT_PLAYPAUSE);

    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_PLAY_HOLD);
    for (int i = 0; i < 16 && strncmp(ui_quick_row(), "Shuffle:", 8) != 0; i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_quick_row(), "Shuffle: On") == 0 && settings_load_int("shuffle", -1) == 1,
          "quick: hold Play, then Play: shuffle is on, saved");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_quick_row(), "Shuffle: Off") == 0 && settings_load_int("shuffle", -1) == 0,
          "quick: Play again: shuffle is off");
    ui_action(ACT_NEXT);
    static const struct { const char *row; int repeat; } rp[] = {
        {"Repeat: All", 1}, {"Repeat: This song", 2}, {"Repeat: Off", 0}};
    for (int i = 0; i < 3; i++) {
        ui_action(ACT_PLAYPAUSE);
        char what[96];
        snprintf(what, sizeof what, "quick: %s, one Play, saved", rp[i].row);
        check(strcmp(ui_quick_row(), rp[i].row) == 0 && settings_load_int("shuffle", -1) == 0 &&
                  settings_load_int("repeat", -1) == rp[i].repeat, what);
        if (i == 0) {
            ui_draw();
            shot(out, "72-quick-order");
        }
    }

    ui_action(ACT_PLAY_HOLD);
    quick_row_to("Sleep timer: Off");
    ui_action(ACT_PLAYPAUSE);
    int m, rem;
    ui_sleep_status(&m, &rem, NULL);
    check(strcmp(ui_quick_row(), "Sleep timer: 15 min") == 0 && m == 15 && rem == 900, "quick: sleep in 15 min");
    for (int i = 0; i < 5; i++)
        ui_action(ACT_PLAYPAUSE);
    ui_sleep_status(&m, NULL, NULL);
    check(strcmp(ui_quick_row(), "Sleep timer: End of song") == 0 && m == -1, "quick: sleep at the end of the track");
    ui_action(ACT_PLAYPAUSE);
    ui_sleep_status(&m, NULL, NULL);
    check(strcmp(ui_quick_row(), "Sleep timer: Off") == 0 && m == 0, "quick: sleep timer off");

    /* The queue opens from here, and Back leads out again: to the song, then
     * to where the song was started, also after a song is played from it. */
    ui_action(ACT_PLAY_HOLD);
    quick_row_to("Queue: ");
    ui_draw();
    shot(out, "72-quick-queue");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "queue") == 0 && ui_quick_row()[0] == '\0', "quick: Play on Queue opens the queue");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "now") == 0, "Back from the queue is the song it was opened over");
    ui_browse(song_dir);
    menu_pick(1);                             /* Add to queue */
    ui_action(ACT_BACK);
    ui_home(0);
    ui_browse(song_dir);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    ui_action(ACT_PLAY_HOLD);
    for (int i = 0; i < 16 && strncmp(ui_quick_row(), "Queue: ", 7) != 0; i++)
        ui_action(ACT_NEXT);
    check(strncmp(ui_quick_row(), "Queue: ", 7) == 0 && atoi(ui_quick_row() + 7) == ui_up_next() && ui_up_next() >= 1,
          "quick: Queue says how many follow");
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);                 /* plays the song in it */
    sleep_ms(200);
    check(strcmp(ui_screen(), "now") == 0, "a song in the queue plays");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "browse") == 0, "Back after that is the list the first song came from, not the queue");
    ui_home(0);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAY_HOLD);
    for (int i = 0; i < 16 && strncmp(ui_quick_row(), "Back to list", 12) != 0; i++)
        ui_action(ACT_PREV);
    check(strncmp(ui_quick_row(), "Back to list", 12) == 0, "quick: Back to list is one Prev away");
    ui_action(ACT_PREV);
    check(strncmp(ui_quick_row(), "Delete song", 11) == 0, "quick: Delete is there");
    ui_tick(965000);
    ui_draw();
    shot(out, "73-quick-end");
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
    check(strncmp(ui_quick_row(), "Shuffle", 7) == 0 && !ui_menu_open(), "quick: Next on the last row wraps to the first");
    ui_action(ACT_POWER);                     /* a short Power press is Back */
    check(ui_quick_row()[0] == '\0' && strcmp(ui_screen(), "now") == 0 && ui_wants_draw(),
          "quick: Back closes it, the screen stays on in Now Playing");

    quick_row_to("View: Spectrum");
    int nv = 0;
    do
        ui_action(ACT_PLAYPAUSE);
    while (++nv < 8 && strcmp(ui_quick_row(), "View: Spectrum") != 0);
    check(nv == 5 && settings_load_int("np_view", 9) == 0, "quick: View, Play goes through all five");
    ui_action(ACT_PLAY_HOLD);

    /* The keys keep their printed jobs in the panel, whatever Buttons says. */
    set_open("Buttons", "Vol - key");
    turn(1);                                  /* Play/Pause */
    ui_home(0);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAY_HOLD);
    v = engine_volume();
    ui_action(ACT_VOL_DOWN);
    check(engine_volume() == v - 1 && engine_state() == ENG_PLAYING,
          "quick: a remapped key keeps its printed job here");
    ui_action(ACT_PLAY_HOLD);
    check(ui_quick_row()[0] == '\0' && !ui_menu_open(), "quick: hold Play again closes it");
    set_open("Buttons", "Reset keys");
    ui_action(ACT_PLAYPAUSE);
    engine_halt();
    sleep_ms(100);
}

/* The progress bar: its shape where the song was heard, flat elsewhere. */
static void test_trail(const char *root)
{
    char dir[1024];
    long t = 2000000;
    snprintf(dir, sizeof dir, "%s/Album One", root);
    int was = ui_now_view_get();
    ui_now_view_set(0);
    ui_home(0);
    ui_browse(dir);
    ui_mark(t);
    ui_action(ACT_PLAYPAUSE);                 /* 01 Sine.flac, 5 s */
    for (int i = 0; i < 16; i++, t += 100) {
        sleep_ms(100);
        ui_mark(t);
        ui_tick(t);
        ui_draw();
    }
    int heard = 0;
    for (int i = 0; i < 72; i++)
        heard += ui_now_trail(i) > 0;
    check(heard >= 8 && heard < 40 && ui_now_trail(71) == 0, "progress: a shape where it was heard, flat ahead");
    check(ui_now_trail(-1) == -1 && ui_now_trail(72) == -1, "progress: 72 slots");
    ui_home(0);                               /* not on this screen: still heard */
    for (int i = 0; i < 12; i++, t += 100) {
        sleep_ms(100);
        ui_mark(t);
        ui_tick(t);
    }
    int later = 0, holes = 0, last = 0;
    for (int i = 0; i < 72; i++) {
        later += ui_now_trail(i) > 0;
        last = ui_now_trail(i) > 0 ? i : last;
    }
    for (int i = 10; i < last; i++)
        holes += ui_now_trail(i) == 0;
    check(later > heard && holes == 0, "progress: goes on behind other screens, with no holes");
    ui_browse(dir);
    ui_action(ACT_NEXT);
    audio_host_speed = 1;                     /* Prev is the song before only in its first 3 s */
    ui_action(ACT_PLAYPAUSE);                 /* another song */
    for (int i = 0; i < 400 && engine_elapsed_ms() > 1000; i++)
        real_ms(5);                           /* the engine has yet to take it */
    ui_tick(t += 1000);
    ui_draw();
    heard = 0;
    for (int i = 0; i < 72; i++)
        heard += ui_now_trail(i) > 0;
    check(heard == 0, "progress: another song starts flat");
    check(ui_now_shift() == 0, "a song opened from a list: its name stands still");
    ui_mark(t += 1000);
    ui_tick(t);
    ui_draw();
    ui_action(ACT_PREV);
    ui_tick(t += 500);                        /* the skip */
    ui_draw();
    check(ui_now_shift() < 0, "Prev: the name comes in from the left");
    audio_host_speed = SPEED;
    ui_tick(t += 200);
    ui_draw();
    check(ui_now_shift() == 0, "and stands in its place soon after");
    ui_now_view_set(was);
    engine_halt();
    sleep_ms(100);
    ui_home(0);
}

static void run_ms(long *t, int ms)
{
    for (int i = 0; i < ms; i += 50) {
        sleep_ms(50);
        ui_mark(*t += 50);
        ui_tick(*t);
    }
}

/* Slips and short cuts: Prev after a Next, the list on the song that plays,
 * the album of a song. */
static void test_shortcuts(const char *out, const char *root)
{
    char dir[1024], first[1024];
    long t = 3000000;
    snprintf(dir, sizeof dir, "%s/Album One", root);
    ui_now_view_set(0);
    ui_home(0);
    ui_browse(dir);
    ui_mark(t);
    ui_tick(t);
    ui_action(ACT_PLAYPAUSE);
    run_ms(&t, 200);
    snprintf(first, sizeof first, "%s", ui_now_path());
    ui_action(ACT_NEXT);
    run_ms(&t, 700);
    check(strcmp(ui_now_path(), first) != 0 && !ui_now_undo(), "undo: a song left in its first 3 s has nothing to go back to");
    ui_action(ACT_PREV);
    run_ms(&t, 700);
    check(strcmp(ui_now_path(), first) == 0 && engine_elapsed_ms() < 2000, "Prev there is the song before, from its start");
    engine_seek(3500);
    run_ms(&t, 100);
    ui_action(ACT_NEXT);
    run_ms(&t, 600);
    check(strcmp(ui_now_path(), first) != 0 && ui_now_undo(), "undo: Next in the middle of a song can be taken back");
    ui_draw();
    shot(out, "79-undo");
    ui_action(ACT_PREV);
    run_ms(&t, 500);
    check(strcmp(ui_now_path(), first) == 0 && engine_elapsed_ms() >= 3400 && !ui_now_undo(),
          "undo: Prev is the song before, where it was left");
    /* Paused: the hint still goes when its time is over. */
    engine_seek(3200);
    run_ms(&t, 100);
    ui_action(ACT_NEXT);
    run_ms(&t, 600);
    ui_action(ACT_PLAYPAUSE);
    run_ms(&t, 200);
    ui_draw();
    ui_mark(t += 11000);
    ui_tick(t);
    check(engine_state() == ENG_PAUSED && ui_wants_draw() && !ui_now_undo(), "undo: paused, the hint is taken away in time");
    /* Shuffle set in between: still the same song and place. */
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PREV);
    run_ms(&t, 600);
    engine_seek(3500);
    run_ms(&t, 100);
    ui_action(ACT_NEXT);
    run_ms(&t, 600);
    order_to(1, "Repeat: Off");
    ui_action(ACT_PREV);
    run_ms(&t, 600);
    check(strcmp(ui_now_path(), first) == 0 && engine_elapsed_ms() >= 3400, "undo: also with Shuffle set in between");
    order_to(0, "Repeat: Off");

    /* Two slips: the place waits two Prev away. */
    order_to(0, "Repeat: All");            /* so that two songs follow */
    ui_home(2);                               /* Test Band, all tracks */
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 9 && strcmp(ui_cursor_name(), "Test Band") != 0; i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 9 && strcmp(ui_cursor_name(), "A Sine Tone") != 0; i++)
        ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "A Sine Tone") == 0, "undo: a list of tracks");
    ui_action(ACT_PLAYPAUSE);
    run_ms(&t, 200);
    snprintf(first, sizeof first, "%s", ui_now_path());
    engine_seek(3500);
    run_ms(&t, 100);
    ui_action(ACT_NEXT);
    run_ms(&t, 600);
    ui_action(ACT_NEXT);
    run_ms(&t, 600);
    check(!ui_now_undo(), "undo: after a second Next, Prev is the song between");
    ui_action(ACT_PREV);
    run_ms(&t, 600);
    check(ui_now_undo(), "undo: and there the place is offered again");
    ui_action(ACT_PREV);
    run_ms(&t, 600);
    check(strcmp(ui_now_path(), first) == 0 && engine_elapsed_ms() >= 3400, "undo: Prev twice takes Next twice back");
    order_to(0, "Repeat: Off");
    /* The last song of a folder: Next goes on to the next folder. */
    int chain = settings_load_int("chain", 0);
    if (!chain) {
        set_open("Settings", "Next folder");
        ui_action(ACT_PLAYPAUSE);
    }
    snprintf(dir, sizeof dir, "%s/Album One", root);
    ui_home(0);
    ui_browse(dir);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    run_ms(&t, 200);
    snprintf(first, sizeof first, "%s", ui_now_path());
    engine_seek(3500);
    run_ms(&t, 100);
    ui_action(ACT_NEXT);
    run_ms(&t, 600);
    check(strstr(ui_now_path(), "/Album Two/") != NULL && ui_now_undo(), "undo: also when Next went on to the next folder");
    ui_action(ACT_PREV);
    run_ms(&t, 600);
    check(strcmp(ui_now_path(), first) == 0 && engine_elapsed_ms() >= 3400, "undo: back in the folder before, at the place");
    if (!chain) {
        set_open("Settings", "Next folder");
        ui_action(ACT_PLAYPAUSE);
    }
    ui_home(0);
    ui_browse(dir);
    ui_action(ACT_PLAYPAUSE);
    run_ms(&t, 200);
    engine_seek(3200);
    run_ms(&t, 100);
    ui_action(ACT_NEXT);
    run_ms(&t, 600);
    ui_tick(t += 11000);
    check(!ui_now_undo(), "undo: only for 10 s");

    /* Back: the list stands on the song that plays, not on the first one. */
    char want[1024];
    snprintf(want, sizeof want, "%s", strrchr(ui_now_path(), '/') + 1);
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "browse") == 0 && strcmp(ui_cursor_name(), want) == 0,
          "Back: the list is on the song that plays");

    /* Same album, and out again. This song has no album: its folder. */
    ui_action(ACT_PLAYPAUSE);
    quick_row_to("Same ");
    run_ms(&t, 200);
    ui_draw();
    shot(out, "79-quick-album");
    check(strcmp(ui_quick_row(), "Same artist: Test Band ›") == 0, "Same artist: for a song with no album");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "tracks") == 0, "Same artist: all by them");
    ui_draw();
    shot(out, "79-same-artist");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(strrchr(ui_now_path(), '/') + 1, want) == 0, "Same artist: the cursor is on the song that plays");
    ui_home(0);
    snprintf(dir, sizeof dir, "%s/S\xc6\xa1n T\xc3\xb9ng M-TP", root);
    ui_browse(dir);
    ui_action(ACT_PLAYPAUSE);
    run_ms(&t, 200);
    snprintf(want, sizeof want, "%s", strrchr(ui_now_path(), '/') + 1);
    quick_row_to("Same ");
    check(strcmp(ui_quick_row(), "Same folder: S\xc6\xa1n T\xc3\xb9ng M-TP ›") == 0,
          "Same folder: the only song of its album and artist");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "browse") == 0 && strcmp(ui_cursor_name(), want) == 0 && ui_quick_row()[0] == '\0',
          "Same folder: opens it, on the song");
    ui_home(0);
    snprintf(dir, sizeof dir, "%s/Album Two", root);
    ui_browse(dir);
    for (int i = 0; i < 9 && strcmp(ui_cursor_name(), "Duet.flac") != 0; i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    run_ms(&t, 200);
    snprintf(first, sizeof first, "%s", ui_now_path());
    quick_row_to("Same ");
    check(strcmp(ui_quick_row(), "Same album: Duets ›") == 0, "Same album: names the album");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "tracks") == 0 && strcmp(ui_cursor_name(), "") != 0, "Same album: its tracks");
    ui_draw();
    shot(out, "79-same-album");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "now") == 0 && strcmp(ui_now_path(), first) == 0,
          "Same album: the cursor is on the song that plays");
    quick_row_to("Same ");
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "now") == 0, "Same album: Back is the song again");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "browse") == 0, "and Back from there the list it came from, no circle");

    /* The same from an artist's album: the list of albums is still theirs. */
    ui_home(2);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 9 && strcmp(ui_cursor_name(), "Test Band") != 0; i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_NEXT);
    snprintf(want, sizeof want, "%s", ui_cursor_name());
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);
    run_ms(&t, 200);
    quick_row_to("Same ");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "tracks") == 0, "Same album: from an artist's album");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "now") == 0, "then the song");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "albums") == 0 && strcmp(ui_cursor_name(), want) == 0, "then the artist's albums, where they were");
    for (int i = 0; i < 8 && strcmp(ui_cursor_name(), "All songs") != 0; i++)
        ui_action(ACT_PREV);
    check(strcmp(ui_cursor_name(), "All songs") == 0, "still the artist's, with All tracks first");
    engine_halt();
    sleep_ms(100);
    ui_home(0);
}

static int lit(void)
{
    static rc_state_t st;
    memset(&st, 0, sizeof st);
    ui_remote_state(&st);
    return st.screen;
}

/* The Snoop log against a made-up cable: one look a second. */
static void link_is(const char *root, const char *state, int secs, long *t)
{
    char p[1100];
    snprintf(p, sizeof p, "%s/sys/class/udc/v1.otg/state", root);
    FILE *f = fopen(p, "w");
    if (f) {
        fprintf(f, "%s\n", state);
        fclose(f);
    }
    for (int i = 0; i < secs; i++)
        ui_tick(*t += 1000);
}

static void snoop_page(const char *out, long *t)
{
    static const char *const dirs[] = {"", "/sys", "/sys/class", "/sys/class/udc", "/sys/class/udc/v1.otg"};
    char r[1024], p[1100];
    snprintf(r, sizeof r, "%s/snoop-sys", out);
    for (int i = 0; i < 5; i++) {
        snprintf(p, sizeof p, "%s%s", r, dirs[i]);
        mkdir(p, 0755);
    }
    setenv("PLAYER_SYSROOT", r, 1);
    link_is(r, "configured", 1, t);
    set_open("Deck", "Snoop log");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "snoop") == 0, "Snoop log opens");
    ui_say("");
    ui_draw();
    shot(out, "66x-snoop-new");
    ui_action(ACT_PLAYPAUSE);
    ui_tick(*t += 1000);
    ui_draw();
    shot(out, "66x-snoop-awake");
    check(lit(), "it says that it began");
    ui_tick(*t += 3000);
    check(!lit(), "then the V1 is dark");
    link_is(r, "suspended", 3600, t);
    link_is(r, "configured", 6, t);
    link_is(r, "suspended", 900, t);
    ui_action(ACT_POWER);
    ui_say("");
    ui_draw();
    shot(out, "66x-snoop-nobody");
    link_is(r, "configured", 380, t);
    link_is(r, "suspended", 4000, t);
    link_is(r, "configured", 40, t);
    link_is(r, "suspended", 2000, t);
    link_is(r, "not attached", 25, t);
    link_is(r, "configured", 90, t);
    check(!ui_plug_shown() && !lit(), "the cable in again: no pop-up, still dark");
    ui_action(ACT_POWER);
    ui_say("");
    ui_draw();
    shot(out, "66x-snoop-woken");
    ui_action(ACT_NEXT);
    ui_draw();
    shot(out, "66x-snoop-down");
    ui_action(ACT_BACK);
    check(strstr(ui_setting_row(), "Woken 3 times") != NULL, "its row says how often");
    ui_action(ACT_HOME);
    ui_say("");
    ui_draw();
    shot(out, "66x-snoop-home");
    set_open("Deck", "Snoop log");
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);
    ui_say("");
    ui_draw();
    shot(out, "66x-snoop-stopped");
    unsetenv("PLAYER_SYSROOT");
    ui_action(ACT_BACK);
    ui_home(0);
}

/* Home's five lists, whole: every screen and every setting has one place. */
static void test_map(const char *out)
{
    static const struct { const char *card, *rows; } want[] = {
        {"Music", "Folders,Artists,Albums,Genres,Playlists,Search,Shuffle all,Favourites,Lists"},
        {"Sound", "Equalizer,Dynamic EQ,Adaptive Loudness,Crossfeed,Balance,Fade,Crossfade,ReplayGain,Max volume,Start volume"},
        {"Connect", "Wi-Fi,Headphones,Throw to TV,BT DAC,USB DAC,USB storage,Card access"},
        {"Settings", "Pinned settings,Screen off,Brightness,Style,Buttons,Battery,Wi-Fi sleep,Auto off,Auto off, music,"
                     "After sleep,Resume,Next folder,Artists list,Device name,This V1,Readability,Compact lists"},
        {"Deck", "Logins,Around you,Computer,Programs,Signals"},
        {"Buttons", "Key lock,Play key,Prev key,Next key,Vol + key,Vol - key,Reset keys"},
        {"Lists", "New songs,Unplayed,History,Most played,Rated songs"},
        {"Logins", "2FA Vault,Passkey"},
        {"Around you", "Profiler,Wi-Fi sound,Tag Watch,Net Diag"},
        {"Computer", "Snoop log,Wake a PC,Rescue ISO,Recover files,USB Serial"},
        {"Programs", "Scripts,Live lab,Doom"},
        {"Signals", "IR Blaster,Signal Gen,Modem"},
    };
    static char seen[64][48];
    int n = 0, twice = 0, bare = 0;
    for (int c = 0; c < 12; c++) {
        char got[512] = "", first[64], row[64], what[128], name[64];
        int start = n;
        set_open(want[c].card, NULL);
        for (int k = 0; k < 20; k++) {
            snprintf(row, sizeof row, "%.*s", (int)strcspn(ui_setting_row(), ":"), ui_setting_row());
            if (k == 0)
                snprintf(first, sizeof first, "%s", row);
            else if (strcmp(row, first) == 0)
                break;
            for (int j = 0; j < n; j++)
                if (strcmp(seen[j], row) == 0) {
                    printf("  twice: %s\n", row);
                    twice = 1;
                }
            if (c != 5 && !ui_card_ok()) {
                printf("  no picture or line: %s\n", row);
                bare = 1;
            }
            if (n < 64)
                snprintf(seen[n++], sizeof seen[0], "%s", row);
            size_t l = strlen(got);
            snprintf(got + l, sizeof got - l, "%s%s", k ? "," : "", row);
            ui_action(ACT_NEXT);
        }
        ui_say("");
        ui_draw();
        snprintf(name, sizeof name, "75-group-%d", c + 1);
        shot(out, name);
        for (int k = 0; k < n - start - 1; k++)
            ui_action(ACT_NEXT);
        ui_draw();
        snprintf(name, sizeof name, "75-group-%d-end", c + 1);
        shot(out, name);
        if (strcmp(got, want[c].rows) != 0)
            printf("  got  %s\n  want %s\n", got, want[c].rows);
        snprintf(what, sizeof what, "%s: its rows, in order", want[c].card);
        check(strcmp(got, want[c].rows) == 0, what);
    }
    check(!twice, "nothing is in two places");
    check(!bare, "every card has a picture and a line about it");

    /* Lists is one step behind Music, and Back goes the same way. */
    set_open("Music", "History");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "recent") == 0, "Lists: History opens");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0 && row_is("History"), "Lists: Back from it is Lists, on History");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0 && row_is("Lists"), "Lists: Back is Music, on Lists");
    ui_action(ACT_PLAYPAUSE);
    check(row_is("History"), "Lists: opens on the row it was left on");
    ui_action(ACT_HOME);
    check(strcmp(ui_screen(), "home") == 0, "Lists: hold Power is Home");

    /* One step back each time, and a list keeps its row. */
    set_open("Buttons", NULL);
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0 && row_is("Buttons"), "Back from Buttons is Settings, on Buttons");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "home") == 0, "Back from Settings is Home");
    ui_action(ACT_PLAYPAUSE);
    check(row_is("Buttons"), "Settings opens again on the row it was left on");
    ui_action(ACT_BACK);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_cursor_name(), "Logins") == 0, "the Deck has a row of its own to remember");
    ui_home(8);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "favs") == 0, "Favourites opens the favourites");
    ui_home(0);
}

static void strip_check(const char *out, const char *what, const char *msg)
{
    static uint8_t a[240 * 320 * 4], b[240 * 320 * 4];
    char p[1024], line[160];
    snprintf(p, sizeof p, "%s/strip.tmp", out);
    ui_say("");
    ui_draw();
    gfx_dump_raw(p);
    FILE *f = fopen(p, "rb");
    size_t na = f ? fread(a, 1, sizeof a, f) : 0;
    if (f)
        fclose(f);
    ui_say(msg);
    ui_draw();
    gfx_dump_raw(p);
    f = fopen(p, "rb");
    size_t nb = f ? fread(b, 1, sizeof b, f) : 0;
    if (f)
        fclose(f);
    unlink(p);
    size_t row = na / 320;
    int shown = na && memcmp(a + 294 * row, b + 294 * row, na - 294 * row) != 0;
    int clean = na == nb && na && memcmp(a, b, 294 * row) == 0;
    snprintf(line, sizeof line, "message strip: %s: at the bottom, title, clock and list stay", what);
    check(shown && clean, line);
}

/* Every screen behind the Home cards opens from its row, and has the one
 * help bar. */
static void put_file(const char *root, const char *name, const char *text)
{
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", root, name);
    FILE *f = fopen(p, "w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

/* The rows of Home's lists that are settings, not screens. */
static int is_setting(const char *name)
{
    static const char *const l[] = {
        "Crossfeed", "Balance", "ReplayGain", "Max volume", "Start volume", "Fade", "Card access",
        "Screen off", "Brightness", "Next folder", "Resume", "After sleep", "Auto off, music", "Auto off",
        "Wi-Fi sleep",
        "Device name", "Style", "Artists list",
        "Dynamic EQ", "Adaptive Loudness", "Crossfade", "Readability", "Compact lists"};
    for (unsigned i = 0; i < sizeof l / sizeof l[0]; i++)
        if (strcmp(l[i], name) == 0)
            return 1;
    return 0;
}

static void test_screens(const char *out, const char *root)
{
    static const char *const files[] = {
        "iso/debian-netinst.iso", "iso/memtest.iso", "iso/rescue.img", "iso/a-very-long-name-for-a-disk-image.iso",
        "ducky-examples/hello.txt", "ducky-examples/notes.txt",
    };
    char p[1024];
    snprintf(p, sizeof p, "%s/iso", root);
    mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/ducky-examples", root);
    mkdir(p, 0755);
    for (int i = 0; i < 6; i++)
        put_file(root, files[i], "REM a test\nDELAY 100\nSTRING hello\n");
    ui_usb_inspect_set_root("/nonexistent");

    static const int behind[] = {25, 19, 41, 56, 45, 17};       /* 6: Lists, behind Music; 7 to 11: the Deck's */
    for (int card = 1; card <= 11; card++) {
        for (int k = 0; k < 20; k++) {
            ui_home(card >= 6 ? behind[card - 6] : 0);
            for (int i = 0; i < card && card < 6; i++)
                ui_action(ACT_NEXT);
            if (card < 6)
                ui_action(ACT_PLAYPAUSE);
            char first[48], name[48], what[128];
            snprintf(first, sizeof first, "%s", ui_cursor_name());
            for (int i = 0; i < k; i++)
                ui_action(ACT_NEXT);
            snprintf(name, sizeof name, "%s", ui_cursor_name());
            if (k && strcmp(name, first) == 0)
                break;
            if (strcmp(name, "Shuffle all") == 0 || strcmp(name, "Doom") == 0 || strcmp(name, "USB storage") == 0 || strcmp(name, "Lists") == 0 || strcmp(name, "Pinned settings") == 0 || card == 5 || is_setting(name))
                continue;                     /* it plays; these have tests of their own; Play changes it */
            ui_action(ACT_PLAYPAUSE);
            ui_say("");
            ui_draw();
            snprintf(what, sizeof what, "%s: opens, with the help bar", name);
            check(strcmp(ui_screen(), "group") != 0 && help_bar_ok(out), what);
            snprintf(what, sizeof what, "78-%d-%02d-%s", card, k, name);
            for (char *c = what; *c; c++)
                if (*c == ' ' || *c == '/')
                    *c = '-';
            shot(out, what);
            for (int i = 0; i < 4 && strcmp(ui_screen(), "group") != 0; i++)
                ui_action(ACT_BACK);
            snprintf(what, sizeof what, "%s: Back returns to its group", name);
            check(strcmp(ui_screen(), "group") == 0, what);
        }
    }
    for (int i = 0; i < 6; i++) {
        snprintf(p, sizeof p, "%s/%s", root, files[i]);
        unlink(p);
    }
    snprintf(p, sizeof p, "%s/iso", root);
    rmdir(p);
    snprintf(p, sizeof p, "%s/ducky-examples", root);
    rmdir(p);
    ui_home(0);
}

/* A setting changed in place: both ways, saved at once, kept by Play or Back. */
static void test_turn(const char *out)
{
    settings_save_int("brightness", 3);
    set_open("Settings", "Brightness");
    int was = settings_load_int("brightness", -1);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_setting_row(), "Brightness: < 4/6 >") == 0, "in place: Play opens the change, the value stays");
    ui_action(ACT_NEXT);
    check(row_is("Brightness") && settings_load_int("brightness", -1) == was + 1, "in place: Next is one more, saved");
    ui_say("");
    ui_draw();
    shot(out, "79-turn");
    ui_action(ACT_PREV);
    ui_action(ACT_PREV);
    check(settings_load_int("brightness", -1) == was - 1, "in place: Prev goes back down");
    int v = engine_volume();
    ui_action(ACT_VOL_DOWN);
    ui_action(ACT_VOL_UP);
    check(engine_volume() == v && strstr(ui_setting_row(), "< 3/6 >") != NULL, "in place: the volume keys stay the volume");
    ui_action(ACT_NEXT);
    ui_action(ACT_BACK);
    check(strcmp(ui_setting_row(), "Brightness: 4/6") == 0, "in place: Back keeps the value and stays on the card");
    ui_action(ACT_NEXT);
    check(row_is("Style"), "in place: then Next moves on");
    set_open("Settings", "Resume");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_setting_row(), "Resume: Off") == 0, "two values: Play swaps them at once");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_setting_row(), "Resume: On") == 0, "two values: and back");
    ui_home(0);
}

static void put_line(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

static long file_size(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 ? (long)st.st_size : -1;
}

static int same_files(const char *p, const char *q)
{
    FILE *a = fopen(p, "rb"), *b = fopen(q, "rb");
    int c = a && b ? 0 : 1;
    while (!c) {
        int x = fgetc(a);
        c = x != fgetc(b);
        if (x == EOF)
            break;
    }
    if (a)
        fclose(a);
    if (b)
        fclose(b);
    return !c;
}

/* What the start-up shows (firmware/os/v1-boot.c). The last test: it ends all. */
static void test_boot(const char *out, const char *card)
{
    char p[1100], q[1100], song[700];
    ui_boot_picture();                        /* ends the power off of the test before */
    ui_init(card);
    ui_index_wait();
    snprintf(song, sizeof song, "%s/Album One", card);
    ui_browse(song);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(1300);
    ui_action(ACT_PLAY_HOLD);
    check(ui_quick_row()[0] != 0, "boot: a song plays, with Controls open");
    snprintf(song, sizeof song, "%s", ui_now_path());
    snprintf(p, sizeof p, "%s/boot.pic", out);
    unlink(p);
    ui_shutdown();
    check(ui_boot_save(p) == 0 && file_size(p) == 240 * 320 * 2 + 2, "boot: the picture is saved at the end");
    shot(out, "99-boot-saved");
    struct stat was, now;
    stat(p, &was);
    check(ui_boot_save(p) == 0 && stat(p, &now) == 0 && was.st_ino == now.st_ino, "boot: the same picture is not written again");

    /* The next start restores the last music screen; Home still matches. */
    ui_init(card);
    ui_index_wait();
    ui_tick(1);
    check(strcmp(ui_screen(), "home") != 0 && song[0], "boot: the player restores the last music screen");
    ui_home(0);
    ui_draw();
    shot(out, "99-boot-home");
    check(strcmp(ui_screen(), "home") == 0, "boot: Home is still there");
    snprintf(q, sizeof q, "%s/99-boot-home.raw", out);
    FILE *a = fopen(p, "rb"), *b = fopen(q, "rb");
    int other = 0, first = -1, last = -1;
    for (int i = 0; a && b && i < 240 * 320; i++) {
        int d = fgetc(a) != fgetc(b);
        d |= fgetc(a) != fgetc(b);
        int y = i / 240;
        if (d && y >= 34 && y < 294) {
            other++;
            first = first < 0 ? y : first;
            last = y;
        }
    }
    if (a)
        fclose(a);
    if (b)
        fclose(b);
    if (other)
        printf("boot: %d pixels differ, rows %d to %d\n", other, first, last);
    check(a && b && !other, "boot: between the top row and the help bar the picture is the real Home");

    /* The one in the image, for a first start. */
    settings_save_int("style", 0);
    ui_splash("Starting");
    shot(out, "99-boot-empty");
    snprintf(q, sizeof q, "%s/99-boot-empty.raw", out);
    check(same_files(q, "../firmware/os/rootfs/etc/v1-boot.raw"), "boot: the image has the same empty Home");
}

/* Power held: Home from anywhere, each screen ended as Back ends it. */
static void test_go_home(const char *song_dir)
{
    static const struct { const char *card, *row; } deep[] = {
        {"Music", "Artists"}, {"Music", "Search"}, {"Connect", "Wi-Fi"}, {"Sound", "Equalizer"}, {"Settings", "Battery"},
        {"Deck", "Profiler"}, {"Deck", "Signal Gen"}, {"Deck", "2FA Vault"}, {"Settings", "This V1"}};
    char what[128];
    for (unsigned i = 0; i < sizeof deep / sizeof deep[0]; i++) {
        set_open(deep[i].card, deep[i].row);
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_PLAYPAUSE);             /* one deeper, where there is one */
        ui_action(ACT_HOME);
        snprintf(what, sizeof what, "hold Power: Home from %s", deep[i].row);
        check(strcmp(ui_screen(), "home") == 0 && !ui_menu_open(), what);
    }
    set_open("Buttons", "Play key");
    ui_action(ACT_PLAYPAUSE);                 /* while a value is changed */
    ui_action(ACT_HOME);
    check(strcmp(ui_screen(), "home") == 0, "hold Power: Home from Buttons");
    set_open("Sound", "Balance");
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_NEXT);
    ui_action(ACT_HOME);
    check(strcmp(ui_screen(), "home") == 0 && settings_load_int("balance", 0) == 1,
          "hold Power: Home from a change in place, the value kept");
    set_open("Sound", "Balance");
    turn(-1);
    ui_browse(song_dir);
    ui_action(ACT_NEXT);
    char at[256];
    snprintf(at, sizeof at, "%s", ui_cursor_name());
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_HOME);
    check(strcmp(ui_screen(), "home") == 0 && !ui_menu_open(), "hold Power: Home from a menu over a folder");
    set_open("Music", "Folders");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_dir(), song_dir) == 0 && strcmp(ui_cursor_name(), at) == 0, "Folders opens where it was left");
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    ui_action(ACT_HOME);
    check(strcmp(ui_screen(), "home") == 0, "hold Power in Now Playing: Home, one hold");
    ui_action(ACT_HOME);
    check(strcmp(ui_screen(), "now") == 0, "hold Power on Home: the song");
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_HOME);
    check(strcmp(ui_screen(), "home") == 0 && !ui_quick_row()[0], "hold Power over Controls: Home, one hold");
    ui_action(ACT_HOME);
    check(!ui_quick_row()[0], "and Controls is not there when the song comes back");
    quick_row_to("Back to list");
    check(strstr(ui_quick_row(), strrchr(song_dir, '/') + 1) != NULL, "Back to list: names the folder");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "browse") == 0 && strcmp(ui_dir(), song_dir) == 0 &&
              strcmp(ui_cursor_name(), strrchr(ui_now_path(), '/') + 1) == 0,
          "Back to list: the folder, on the song");
    if (ui_favorites() == 0) {
        ui_action(ACT_HOME);
        ui_action(ACT_HOME);
        quick_row_to("Favourite: No");
        ui_action(ACT_PLAYPAUSE);
    }
    set_open("Music", "Favourites");
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    ui_action(ACT_HOME);
    ui_action(ACT_HOME);
    quick_row_to("Back to list: Favourites");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "favs") == 0,
          "Back to list: still Favourites after a visit to Home");
    engine_halt();
    sleep_ms(100);
    ui_home(0);
}

static void test_strip(const char *out, const char *song_dir)
{
    const char *msg = "Added to queue";
    ui_home(0);
    strip_check(out, "Home", msg);
    shot(out, "76-strip-home");
    ui_browse(song_dir);
    strip_check(out, "Files", msg);
    shot(out, "76-strip-files");
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(300);
    engine_toggle_pause();
    sleep_ms(200);
    ui_draw();
    strip_check(out, "Now Playing", msg);
    shot(out, "76-strip-now");
    strip_check(out, "a message too long for one line",
                "Could not delete: the card is read-only (check its lock)");
    shot(out, "76-strip-long");
    engine_halt();
    sleep_ms(100);
    set_open("Buttons", NULL);
    strip_check(out, "Settings", "Keys back to default");
    shot(out, "76-strip-settings");
    ui_vault_open();
    ui_vault_set_clock_override(1, 1750000000);
    strip_check(out, "2FA Vault", msg);
    shot(out, "76-strip-vault");
    ui_vault_set_clock_override(0, 0);
    ui_say("");
    ui_home(0);
}

/* Titles in Now Playing: two lines before anything is cut. */
static void title_case(const char *out, const char *dir, int file, int view, const char *name)
{
    settings_save_int("np_view", view);
    ui_now_view_set(view);
    ui_browse(dir);
    for (int i = 0; i < file; i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(250);
    if (view == 2)
        ui_cover_wait();
    ui_draw();
    shot(out, name);
}

static void test_titles(const char *out, const char *root)
{
    char dir[1024], from[1024], to[1200];
    int was = ui_now_view_get();
    snprintf(dir, sizeof dir, "%s/Album One", root);
    title_case(out, dir, 0, 0, "77-title-short");
    check(strcmp(ui_now_title_line(0), "A Sine Tone") == 0 && ui_now_title_line(1)[0] == '\0',
          "a short title keeps one line");
    check(ui_now_title_scale() == 2, "and is twice as large");
    snprintf(dir, sizeof dir, "%s/S\xc6\xa1n T\xc3\xb9ng M-TP", root);
    title_case(out, dir, 0, 0, "77-title-two");
    check(ui_now_title_scale() == 2 && strncmp(ui_now_title_line(0), "Nơi này", 9) == 0 &&
              !strchr(ui_now_title_line(0), '(') && !strchr(ui_now_title_line(1), '(') &&
              strcmp(ui_now_title_note(), "Acoustic Version") == 0,
          "what stands in brackets goes to the artist's line, the name stays large");
    title_case(out, dir, 0, 1, "77-title-two-lyrics");
    title_case(out, dir, 0, 3, "77-title-two-waves");
    snprintf(dir, sizeof dir, "%s/Album One", root);
    title_case(out, dir, 0, 2, "77-title-short-cover");

    /* A name with no tags, longer than two lines, with macOS's split
     * letters and no spaces at the start. */
    snprintf(from, sizeof from, "%s/Album Two/Long Name Track That Goes On And On.flac", root);
    snprintf(dir, sizeof dir, "%s/long", out);
    mkdir(dir, 0755);
    snprintf(to, sizeof to, "%s/%s.flac", dir,
             "Nga\xcc\x80yMu\xcc\x9b" "ao\xcc\x82iE\xcc\x82mVe\xcc\x82\xcc\x80Ha\xcc\x80No\xcc\xa3\xcc\x82iPho\xcc\x82\xcc\x81"
             " Một cái tên bài hát rất dài không vừa hai dòng");
    symlink(from, to);
    title_case(out, dir, 0, 0, "77-title-long");
    check(ui_now_title_scale() == 1 && !ui_now_title_note()[0], "too long for the large size, it takes the normal one");
    const char *l1 = ui_now_title_line(1);
    check(ui_now_title_line(0)[0] && l1[0] && (unsigned char)l1[0] != 0xcc && ((unsigned char)l1[0] & 0xc0) != 0x80,
          "a word too long for the line breaks between whole letters");
    unlink(to);
    rmdir(dir);
    ui_now_view_set(was);
    engine_halt();
    sleep_ms(100);
    ui_home(0);
}

/* The green of the pixel at x, y, 0 to 63: enough to tell paper from ink. */
static int light_at(const char *dir, int x, int y)
{
    static unsigned char s[SCR_MAX];
    size_t n = screen_read(dir, s), at = ((size_t)y * 240 + (size_t)x) * 2;
    return n > at + 1 ? ((s[at + 1] & 7) << 3 | s[at] >> 5) : -1;
}

/* How far apart two colours are in light, as WCAG counts it, times 100. */
static int contrast(uint32_t a, uint32_t b)
{
    double l[2];
    uint32_t c[2] = {a, b};
    for (int i = 0; i < 2; i++) {
        double v[3];
        for (int k = 0; k < 3; k++) {
            double x = (c[i] >> (16 - 8 * k) & 0xFF) / 255.0;
            v[k] = x <= 0.03928 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4);
        }
        l[i] = 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2] + 0.05;
    }
    return (int)(100 * (l[0] > l[1] ? l[0] / l[1] : l[1] / l[0]));
}

/* Every pair of text and ground the screens use reads well in every style. */
static void test_contrast(void)
{
    for (int st = 0; st < UI_ACCENT_COUNT; st++) {
        ui_theme_accent = st;
        const struct { const char *what; uint32_t text, ground; int least; } p[] = {
            {"text", C_FG, C_BG, 1000},           {"soft text", C_SOFT, C_BG, 1000},
            {"second lines", C_MUTED, C_BG, 700}, {"quiet text", C_DIM, C_BG, 400},
            {"quiet text in a well", C_DIM, C_WELL, 380},
            {"live text", C_CYAN, C_BG, 700},     {"on and warn", C_GOLD, C_BG, 420},
            {"wrong", C_WARN, C_BG, 420},
            {"the chosen row", C_ON, C_SURFHI, 1000},
            {"the chosen row's second line", C_ON_SOFT, C_SURFHI, 700},
            {"the chosen row's mark", C_ON_ACC, C_SURFHI, 700},
            {"a tag", C_INK_DARK, C_FG, 1000},    {"a warning title", C_INK_DARK, C_GOLD, 420},
            {"a chosen letter", C_ON_BLUE, C_BLUE, 420},
        };
        for (size_t i = 0; i < sizeof p / sizeof *p; i++) {
            char what[96];
            int c = contrast(p[i].text, p[i].ground);
            snprintf(what, sizeof what, "contrast, style %d: %s %d.%02d", st, p[i].what, c / 100, c % 100);
            check(c >= p[i].least, what);
        }
    }
    ui_theme_accent = UI_ACCENT_PAPER;
}

/* Settings > Style: paper first, then the three dark ones. */
static void test_style(const char *out)
{
    static const char *const names[] = {"Ice Blue", "Amber Pager", "Monochrome", "Paper"};
    char row[64], what[128];
    set_open("Settings", "Style");
    check(strcmp(ui_setting_row(), "Style: Paper") == 0, "style: Paper is the first choice");
    for (int i = 0; i < 4; i++) {
        turn(1);
        ui_say("");
        ui_draw();
        snprintf(row, sizeof row, "Style: %s", names[i]);
        snprintf(what, sizeof what, "style: %s, saved and drawn at once", names[i]);
        int l = light_at(out, 120, 290);      /* empty, under the rows */
        check(strcmp(ui_setting_row(), row) == 0 && settings_load_int("style", -1) == (i + 1) % 4 &&
                  (i == 3 ? l > 50 : l >= 0 && l < 8), what);
        snprintf(what, sizeof what, "80-style-%d", (i + 1) % 4);
        shot(out, what);
        gfx_clear(i == 3 ? 0xF0F0E8 : 0x808080);
        gfx_dim(0, 0, 240, 320);
        l = light_at(out, 120, 160);
        snprintf(what, sizeof what, "style: %s, what lies behind a menu steps back", names[i]);
        check(i == 3 ? l > 40 && l < 60 : l >= 0 && l < 20, what);
    }
    ui_home(0);
}

static int copy_file(const char *from, const char *to)
{
    FILE *a = fopen(from, "rb"), *b = a ? fopen(to, "wb") : NULL;
    char buf[8192];
    size_t n;
    int ok = b != NULL;
    while (ok && (n = fread(buf, 1, sizeof buf, a)) > 0)
        ok = fwrite(buf, 1, n, b) == n;
    if (a)
        fclose(a);
    if (b)
        ok &= fclose(b) == 0;
    return ok ? 0 : -1;
}

static int in_index(const char *path)
{
    const idx_t *x = index_get();
    for (int i = 0; i < x->n; i++)
        if (strcmp(x->t[i].path, path) == 0)
            return 1;
    return 0;
}

int main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_IGN);                 /* as main.c: a helper child can go away */
    if (argc != 3) {
        fprintf(stderr, "usage: %s CARD_ROOT OUT_DIR\n", argv[0]);
        return 2;
    }
    const char *root = argv[1];
    const char *out = argv[2];

    if (gfx_open_memory(240, 320) != 0)
        return 1;
    {   /* a byte cut inside a letter leaves no half letter to draw as U+FFFD */
        char a[] = "Ch\xe1\xba", b[] = "Ch\xe1\xba\xa1y", c[] = "S\xc6", d[] = "abc", e[] = "\xf0\x9f\x8e";
        gfx_utf8_trim_tail(a); gfx_utf8_trim_tail(b); gfx_utf8_trim_tail(c);
        gfx_utf8_trim_tail(d); gfx_utf8_trim_tail(e);
        check(!strcmp(a, "Ch") && !strcmp(b, "Ch\xe1\xba\xa1y") && !strcmp(c, "S") &&
                  !strcmp(d, "abc") && !e[0],
              "a cut UTF-8 letter is dropped from the end, whole letters stay");
        char p[8];
        check(!strcmp(gfx_utf8_prefix(p, sizeof p, "Ch\xe1\xba\xa1y ngay", 4), "Ch") &&
                  !strcmp(gfx_utf8_prefix(p, sizeof p, "Ch\xe1\xba\xa1y ngay", 5), "Ch\xe1\xba\xa1") &&
                  !strcmp(gfx_utf8_prefix(p, sizeof p, "abcdefghij", 99), "abcdefg") &&
                  !strcmp(gfx_utf8_prefix(p, sizeof p, "ab", 99), "ab"),
              "a label cut to N bytes ends on a whole letter");
    }
    audio_host_speed = SPEED;
    {   /* one pixel of room after the last letter is no reason to cut three letters */
        const char *w = "Test Band & Guest feat. Third";
        int ink = gfx_text_ink(&font_g9, w), adv = gfx_text_width(&font_g9, w), whole = 1, cut = 1;
        for (int k = 0; k < 2; k++) {
            int end = gfx_text(&font_g9, 0, 20, w, 0, ink - k);
            whole &= k || end == adv;
            cut &= !k || end < adv;
        }
        check(ink == adv - 1 && whole && cut && gfx_text_fit(&font_g9, w, ink) == (int)strlen(w) &&
                  gfx_text_fit(&font_g9, w, ink - 1) < (int)strlen(w),
              "text is cut only when its ink does not fit");
    }
    settings_set_dir(out);
    /* Pin the old defaults (Max volume Off, Volume at start Last used) that
     * these checks were written against; the new defaults are -12 / -24 dB. */
    settings_save_int("maxvol", 0);
    settings_save_int("bootvol", 0);
    if (engine_start(10) != 0)
        return 1;
    settings_save_int("accent", 1);           /* what the three dark styles used to save */
    ui_splash("Reading the card\u2026");
    check(light_at(out, 3, 3) > 50, "style: the start screen is paper too");
    shot(out, "0-splash");
    settings_save_int("style", 3);
    ui_splash("Reading the card\u2026");
    check(light_at(out, 3, 3) == 0, "style: the start screen follows the saved style");
    settings_save_int("style", 0);
    ui_init(root);
    if (getenv("UI_ONLY") && !strcmp(getenv("UI_ONLY"), "mac")) {      /* while working on it; run_ui.sh does all */
        long mt = 1000;
        test_profiler(out, &mt);
        test_mac(out, &mt);
        return fails != 0;
    }

    /* No card mounted at start (missing, or a filesystem the player cannot
     * mount): empty lists say so instead of "No music on the card". */
    ui_set_card_missing(1);
    check(strcmp(ui_library_empty_text(), "No card found") == 0,
          "with no card mounted the empty Library says No card found");
    ui_set_card_missing(0);
    check(strcmp(ui_library_empty_text(), "No card found") != 0,
          "with the card mounted the empty Library does not blame the card");

    /* 0. A start opens Home; nothing to resume yet, cursor on Music. */
    ui_draw();
    check(light_at(out, 120, 290) > 50, "style: Paper, also where a dark style was saved before");
    shot(out, "0-home");
    ui_action(ACT_PLAYPAUSE);                 /* Music */
    check(strcmp(ui_screen(), "group") == 0, "Music opens its list");
    ui_draw();
    shot(out, "0-group");
    ui_action(ACT_PLAYPAUSE);                 /* Folders */

    /* 1. The card root: folders first, then files. */
    ui_draw();
    shot(out, "1-browse");

    /* 2. Open the first folder. */
    ui_action(ACT_PLAYPAUSE);
    ui_draw();
    shot(out, "2-folder");

    /* 3. Play the first file in it. */
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(400);
    ui_draw();
    check(engine_state() == ENG_PLAYING, "playing after PLAYPAUSE on a file");
    check(engine_elapsed_ms() > 200, "elapsed time advances");
    shot(out, "3-now");

    /* 4. Pause, then turn the volume down twice. */
    ui_action(ACT_PLAYPAUSE);
    check(engine_state() == ENG_PAUSED, "paused after PLAYPAUSE");
    ui_action(ACT_VOL_DOWN);
    ui_action(ACT_VOL_DOWN);
    check(engine_volume() == 8, "volume 10 -> 8 after two VOL_DOWN");
    shot(out, "4-paused");

    /* 4a. Key lock (on by default): with the screen off only Power acts. */
    ui_action(ACT_POWER);
    check(!ui_wants_draw(), "screen off after POWER in Now Playing");
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_VOL_UP);
    ui_action(ACT_NEXT);
    check(!ui_wants_draw() && engine_state() == ENG_PAUSED && engine_volume() == 8,
          "key lock: Play, Vol and Next do nothing with the screen off");
    ui_action(ACT_POWER);
    check(ui_wants_draw() && engine_state() == ENG_PAUSED, "key lock: Power wakes the screen only");

    /* 4b. Lock off: a key wakes the screen and keeps its action. */
    ui_set_lock(0);
    ui_action(ACT_POWER);
    ui_action(ACT_PLAYPAUSE);
    check(ui_wants_draw(), "a key wakes the screen");
    check(engine_state() == ENG_PLAYING, "the waking key also acts (resumes)");
    ui_draw();

    /* 5. Back to the browser, which stays in the folder. */
    ui_action(ACT_BACK);
    ui_draw();
    shot(out, "5-back");

    /* 5a. The first track ends: the engine moves to the queued MP3 by itself. */
    int adv = 0;
    for (int i = 0; i < 80 && !adv; i++) {
        sleep_ms(100);
        adv = engine_advanced();
    }
    check(adv, "engine moves to the queued track without a UI action");
    check(engine_state() == ENG_PLAYING, "still playing after the switch");
    check(usb_opens(out, "usb-play") == 0, "a computer plugged in over music does not take the keys");
    check(engine_length_ms() > 4000 && engine_length_ms() < 6000,
          "switched to the MP3 (length estimated from the bitrate)");

    /* 5b. No key for the timeout: screen off; a key wakes it. */
    ui_mark(1000);
    ui_action(ACT_NEXT);                 /* a key that keeps the screen on and repaints */
    ui_tick(1000 + SCREEN_TIMEOUT_MS - 1);
    check(ui_wants_draw(), "screen still on just before the timeout");
    ui_tick(1000 + SCREEN_TIMEOUT_MS);
    check(!ui_wants_draw(), "screen off after the timeout");
    ui_mark(40000);
    ui_action(ACT_NEXT);
    check(ui_wants_draw(), "a key after the timeout wakes the screen");
    ui_draw();

    /* 5b. Power: a short press is screen off, a hold of 1 s is back to the browser. */
    check(power_release(200) == ACT_POWER, "short Power press is ACT_POWER");
    check(power_release(POWER_HOLD_MS) == ACT_HOME, "1 s Power hold is ACT_HOME");

    /* 7. Saved volume is written to the settings folder. */
    int saved = -1;
    check(settings_load_volume(&saved) == 0 && saved == 8, "volume 8 saved");

    engine_halt();
    sleep_ms(100);
    check(engine_state() == ENG_STOPPED, "halt stops playback");

    /* A fresh start reopens the last music screen, cursor on the last track. */
    char last[1024];
    check(settings_load_last(last, sizeof last) == 0, "last track saved");
    ui_shutdown();
    ui_init(root);
    const char *slash = strrchr(last, '/');
    check(slash && strncmp(ui_dir(), last, (size_t)(slash - last)) == 0 &&
              ui_dir()[slash - last] == '\0',
          "restart opens the last track's folder");
    check(slash && strcmp(ui_cursor_name(), slash + 1) == 0, "cursor on the last track");
    check(engine_state() == ENG_STOPPED, "restart does not start playback");

    /* A saved path outside the card root is ignored. */
    settings_save_last("/elsewhere/x.flac");
    settings_save_int("last_screen", 0);      /* MODE_HOME: no restored music screen */
    ui_init(root);
    check(strcmp(ui_dir(), root) == 0, "a path outside the root opens the root");
    ui_action(ACT_PLAYPAUSE);                 /* Home: Library (nothing to resume) */
    ui_action(ACT_PLAYPAUSE);                 /* Folders */

    /* Vietnamese names, a decomposed (NFD) file name, a long title. */
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
    ui_draw();
    shot(out, "6-root-vi");
    ui_action(ACT_PLAYPAUSE);
    ui_draw();
    shot(out, "7-vi-folder");
    ui_action(ACT_NEXT);
    check(strncmp(ui_cursor_title(), "02", 2) != 0, "a file without tags: no track number in its title");
    ui_action(ACT_PREV);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(1200);
    ui_draw();
    shot(out, "8-vi-now");
    ui_action(ACT_BACK);
    ui_mark(100000);
    ui_tick(100000 + 2000);     /* the volume pill has timed out */
    ui_draw();
    shot(out, "9-mini");
    engine_halt();

    /* Holding Next in a long folder speeds up and shows the big letter. */
    ui_action(ACT_BACK);        /* to the root; the cursor is where the root was left */
    for (int i = 0; i < 8 && strcmp(ui_cursor_name(), "Sơn Tùng M-TP") != 0; i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);        /* a press at the end wraps to the start */
    check(strcmp(ui_cursor_name(), "Album One") == 0, "Next at the end wraps to the first entry");
    ui_action(ACT_PREV);        /* and Prev at the top wraps to the end */
    check(strcmp(ui_cursor_name(), "Sơn Tùng M-TP") == 0, "Prev at the top wraps to the last entry");
    ui_action(ACT_NEXT);
    ui_set_repeat(30);
    ui_action(ACT_NEXT);
    ui_set_repeat(0);
    check(strcmp(ui_cursor_name(), "Sơn Tùng M-TP") == 0, "a held Next jumps several rows");
    ui_draw();
    shot(out, "10-jump");

    /* Back at the card root opens Music, where it came from. */
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0, "Back at the root opens Music");
    ui_draw();
    shot(out, "11-group");

    /* Favourites: hold Play on a track in the library adds it. */
    ui_action(ACT_PLAYPAUSE);                 /* Folders */
    ui_action(ACT_PLAYPAUSE);                 /* into the folder on the cursor */
    check(ui_favorites() == 0, "no favourites at first");
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
    ui_draw();
    shot(out, "12-menu");
    ui_action(ACT_PLAYPAUSE);                 /* menu: Add to favourites */
    check(ui_favorites() == 1, "menu adds a favourite");
    ui_draw();
    shot(out, "12-fav-toast");
    ui_action(ACT_NEXT);
    menu_pick(2);
    check(ui_favorites() == 2, "a second favourite");
    menu_pick(2);
    check(ui_favorites() == 1, "the menu again removes it");
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_BACK);                      /* Back closes the menu, no change */
    check(ui_favorites() == 1, "Back closes the menu");
    ui_mark(200000);
    ui_tick(200000 + 3000);                   /* the toast goes */

    /* Home > Favourites lists it and plays it. */
    ui_action(ACT_BACK);
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0, "Back at the card root returns to Music");
    ui_home(8);                               /* Music > Favourites */
    ui_action(ACT_PLAYPAUSE);
    ui_draw();
    shot(out, "13-favs");
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(300);
    check(engine_state() == ENG_PLAYING, "Play in Favourites plays the track");

    /* Holding Next in Now Playing seeks; a press skips after a moment. */
    unsigned long long before = engine_elapsed_ms();
    ui_set_repeat(0);
    ui_action(ACT_NEXT);
    ui_set_repeat(1);
    ui_action(ACT_NEXT);
    ui_set_repeat(2);
    ui_action(ACT_NEXT);
    ui_set_repeat(0);
    sleep_ms(150);
    check(engine_elapsed_ms() >= before + 3000, "held Next seeks forward");
    check(ui_now_seek_shown() == 1, "and shows the time large meanwhile");
    ui_mark(300000);
    ui_tick(300000 + 1000);                   /* the press does not skip later */
    check(engine_state() == ENG_PLAYING, "still playing after the seek");
    ui_draw();
    shot(out, "14-seek");
    check(ui_now_seek_shown() == 0, "the large time is gone a second after the hold");

    /* Playback settings: shuffle and repeat are saved. */
    ui_action(ACT_BACK);                      /* to Favourites */
    ui_action(ACT_BACK);                      /* to Music */
    order_to(1, "Repeat: All");
    ui_draw();
    shot(out, "15-playback");
    check(settings_load_int("shuffle", 0) == 1, "shuffle saved");
    check(settings_load_int("repeat", 0) == 1, "repeat All saved");
    order_to(1, "Repeat: Off");               /* repeat off, so the queue test ends */
    set_open("Settings", NULL);
    check(row_is("Pinned settings"), "Settings opens on Pinned settings");
    row_to("Screen off");
    turn(1);                                  /* 30 s -> 1 min */
    check(settings_load_int("timeout", 1) == 2, "screen timeout saved");
    ui_mark(400000);
    ui_tick(400000 + SCREEN_TIMEOUT_MS + 1);
    check(ui_wants_draw(), "1 min timeout: still on after 30 s");
    ui_draw();
    shot(out, "16-settings");

    /* Queue: from the library, "Add to queue" and "Play next". */
    ui_action(ACT_BACK);                      /* Home, cursor on Settings */
    check(strcmp(ui_screen(), "home") == 0, "Back from Settings opens Home");
    ui_action(ACT_NEXT);                      /* the Tools card */
    ui_action(ACT_NEXT);                      /* wraps to the Now Playing card */
    ui_action(ACT_NEXT);                      /* Music */
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);                 /* the card root, cursor on the last folder */
    ui_action(ACT_NEXT);                      /* wraps to Album One */
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_NEXT);                      /* 02 Tone.mp3 */
    check(strcmp(ui_cursor_name(), "02 Tone.mp3") == 0, "in Album One on 02");
    check(strcmp(ui_cursor_title(), "Tone E660") == 0, "a folder calls a track by its tag, not its file name");
    {
        /* Files the index does not know: the name has to tell. */
        static const struct { const char *file; int pos; const char *want; } names[] = {
            {"/c/01 Sine.flac", 0, "Sine | "},
            {"/c/01. Sine.flac", 0, "Sine | "},
            {"/c/21 - Yorushika - Hole in the Heart.flac", 0, "Hole in the Heart | Yorushika"},
            {"/c/Judy Garland - Over the Rainbow.mp3", 0, "Over the Rainbow | Judy Garland"},
            {"/c/99 Luftballons.flac", 0, "99 Luftballons | "},
            {"/c/99 Luftballons.flac", 4, "99 Luftballons | "},
            {"/c/12 Tone.flac", 12, "Tone | "},
            {"/c/1-800-273-8255.mp3", 0, "1-800-273-8255 | "},
            {"/c/1999.flac", 0, "1999 | "},
            {"/c/22.flac", 22, "22 | "},
            {"/c/ - flower dance 1.flac", 0, "flower dance 1 | "},
            {"/c/Vol. 2.flac", 0, "Vol. 2 | "},
        };
        for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) {
            const char *got = ui_song_names(names[i].file, names[i].pos);
            char line[200];
            snprintf(line, sizeof line, "%s reads as \"%s\" (got \"%s\")", names[i].file + 3, names[i].want, got);
            check(strcmp(got, names[i].want) == 0, line);
        }
    }
    menu_pick(1);
    check(ui_queue_len() == 1, "Add to queue");
    ui_action(ACT_PREV);                      /* 01 */
    menu_pick(0);
    check(ui_queue_len() == 2, "Play next");
    menu_pick(5);                             /* Show queue */
    ui_mark(500000);
    ui_tick(500000 + 2000);
    ui_draw();
    shot(out, "18-queue");
    ui_action(ACT_PLAYPAUSE);                 /* plays the first now */
    sleep_ms(200);
    check(ui_queue_len() == 1, "Play in the queue takes the track out");
    check(engine_state() == ENG_PLAYING, "and plays it");
    ui_draw();
    shot(out, "19-now-queue");
    /* At the end of the track the next one comes from the queue. */
    int qadv = 0;
    for (int i = 0; i < 80 && !qadv; i++) {
        sleep_ms(100);
        qadv = engine_advanced();
    }
    if (qadv)
        ui_track_advanced();
    check(qadv && ui_queue_len() == 0, "the queue plays next at the end of a track");
    ui_action(ACT_BACK);                      /* Now Playing -> queue */

    /* Resume: a fresh start plays the last track from where it was. */
    engine_seek(2000);
    sleep_ms(100);
    ui_shutdown();
    engine_halt();
    sleep_ms(100);
    ui_init(root);
    ui_home(0);
    ui_draw();
    shot(out, "17-home-resume");
    ui_action(ACT_PLAYPAUSE);                 /* Home opens on Now Playing: resume */
    sleep_ms(200);
    check(engine_state() == ENG_PLAYING, "Play on Home after a restart resumes");
    check(engine_elapsed_ms() >= 1500, "and from the saved position");
    engine_halt();
    sleep_ms(100);

    /* Artists and Albums, from the card index (built in the background). */
    ui_index_wait();
    ui_init(root);
    ui_index_wait();
    ui_draw();
    shot(out, "20-home-index");
    ui_home(2);                               /* Music > Artists */
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_cursor_name(), "Guest") == 0, "Artists: split from \"A & B feat. C\", sorted");
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Sơn Tùng M-TP") == 0, "Artists: next in order");
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Test Band") == 0, "Artists: the artist tag");
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Third") == 0, "Artists: the feat. guest");
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Unknown artist") == 0, "Artists: untagged files grouped");
    ui_action(ACT_PREV);
    ui_action(ACT_PREV);
    ui_draw();
    shot(out, "21-artists");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_cursor_name(), "All songs") == 0, "an artist's albums start with All tracks");
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Duets") == 0, "the shared track's album is under the artist");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_cursor_name(), "Duet") == 0, "album tracks by track number, not file name");
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Second Song") == 0, "track 2 after track 1");
    ui_draw();
    shot(out, "22b-tracknum");
    ui_action(ACT_BACK);
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Unknown album") == 0, "then the albums");
    ui_draw();
    shot(out, "22-albums");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_cursor_name(), "A Sine Tone") == 0, "album tracks by file name, tag titles");
    ui_draw();
    shot(out, "23-tracks");
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    check(engine_state() == ENG_PLAYING, "Play on an album track plays it");
    ui_action(ACT_BACK);                      /* Now Playing -> tracks */
    ui_action(ACT_BACK);                      /* -> albums, on Unknown album */
    menu_pick(1);                             /* Add all to queue */
    check(ui_queue_len() == 2, "Add all to queue adds the album");
    ui_shutdown();
    engine_halt();
    sleep_ms(100);

    /* The artist splitter on real tags from the card. */
    {
        static const struct { const char *tag; int n; const char *a, *b; } cases[] = {
            {"Alan Walker, K-391 & Emelie Hollow", 3, "Alan Walker", "Emelie Hollow"},
            {"Đen Vâu feat. Kimmese & Lynk Lee", 3, "Đen Vâu", "Lynk Lee"},
            {"Anthony Ramos, Leslie Odom, Jr. & Phillipa Soo", 3, "Anthony Ramos", "Phillipa Soo"},
            {"K/DA", 1, "K/DA", "K/DA"},
            {"HUNTR/X, EJAE", 2, "HUNTR/X", "EJAE"},
            {"Shihoko Hirata/Lotus Juice", 2, "Shihoko Hirata", "Lotus Juice"},
            {"Yumi Kawamura/Shihoko Hirata/Lyn/Lotus Juice", 4, "Yumi Kawamura", "Lotus Juice"},
            {"CAROLE & TUESDAY (Vo. Nai Br.XX & Celeina Ann)", 1, "CAROLE & TUESDAY (Vo. Nai Br.XX & Celeina Ann)",
             "CAROLE & TUESDAY (Vo. Nai Br.XX & Celeina Ann)"},
            {"Bradley Jaden (feat. Carrie Hope Fletcher)", 2, "Bradley Jaden", "Carrie Hope Fletcher"},
            {"Earth, Wind & Fire", 1, "Earth, Wind & Fire", "Earth, Wind & Fire"},
            {"Lil Nas X & Jack Harlow", 2, "Lil Nas X", "Jack Harlow"},
            {"(여자)아이들 , Madison Beer(매디슨 비어) , Jaira Burns", 3, "(여자)아이들", "Jaira Burns"},
        };
        char names[ARTIST_SPLIT_MAX][ARTIST_NAME];
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            int n = artist_split(cases[i].tag, names, ARTIST_SPLIT_MAX);
            char what[256];
            snprintf(what, sizeof what, "split \"%s\"", cases[i].tag);
            check(n == cases[i].n && strcmp(names[0], cases[i].a) == 0 &&
                      strcmp(names[n - 1], cases[i].b) == 0, what);
        }
    }

    /* The queue is kept across a restart. */
    ui_init(root);
    check(ui_queue_len() == 2, "the queue is kept across a restart");
    ui_index_wait();
    ui_home(3);                               /* Music > Albums */
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_cursor_name(), "Duets") == 0, "Albums: all albums, sorted");
    ui_draw();
    shot(out, "24-albums-all");


    /* Scrolling titles: a long title waits, then moves. */
    {
        char two[1024];
        snprintf(two, sizeof two, "%s/Album Two", root);
        ui_browse(two);
        for (int i = 0; i < 5 && strstr(ui_cursor_name(), "Long Name") == NULL; i++)
            ui_action(ACT_NEXT);
        check(strstr(ui_cursor_name(), "Long Name") != NULL, "cursor on the long title");
    }
    ui_mark(960000);
    ui_tick(900000);
    ui_draw();
    ui_tick(900000 + 600);
    check(ui_wait_ms(900000 + 600) <= 600, "a long title wakes the loop to start scrolling");
    ui_tick(900000 + 3000);
    check(ui_wants_draw(), "a scrolling title asks for frames");
    ui_draw();
    shot(out, "28-marquee");

    /* Search: letters picked with Next and played in; results as you type. */
    engine_halt();
    ui_search("");
    ui_draw();
    shot(out, "29-search-empty");
    type_key("D");
    int after_d = type_key("U");
    check(ui_results() == 2, "typing DU finds Duet and the Duets album");
    check(after_d == 0, "after D only U finds a song: the cursor is there already");
    ui_draw();
    shot(out, "29-search");
    check(strcmp(ui_cursor_name(), "E") == 0, "the cursor goes to a letter, not to the space");
    int n_du = ui_results();
    type_key("DEL");
    check(ui_results() >= n_du, "DEL takes a letter off: D matches as many or more");
    ui_search("NOI NAY CO ANH");
    check(ui_results() == 1, "Vietnamese is found without its accents");
    ui_search("");
    type_key("N");
    type_key("O");
    type_key("I");
    check(ui_results() == 1, "NOI, letter by letter");
    check(strcmp(ui_cursor_name(), "OK") == 0, "no letter left: the cursor is on OK");
    ui_draw();
    shot(out, "29-search-noi");
    ui_search("FLAC");
    check(ui_results() == 0, "the end of a file name is not a word");
    ui_search("UET");
    check(ui_results() == 0, "a match starts a word");
    ui_search("tone band");
    check(ui_results() == 2, "every word must match (title or artist)");
    ui_search("zzzz");
    check(ui_results() == 0, "no match");
    ui_search("DU");
    ui_action(ACT_PLAY_HOLD);                 /* into the results */
    check(strcmp(ui_screen(), "search") == 0 && !ui_menu_open(), "hold on the letters opens the results");
    ui_draw();
    shot(out, "30-results");
    check(strcmp(ui_cursor_name(), "Duets") == 0, "an album whose name matches stands before the songs");
    ui_action(ACT_PLAY_HOLD);
    check(ui_menu_open(), "and has the menu of an album");
    ui_draw();
    shot(out, "30-results-menu");
    ui_action(ACT_BACK);
    ui_action(ACT_PLAYPAUSE);
    ui_draw();
    shot(out, "30-results-album");
    check(strcmp(ui_screen(), "tracks") == 0 && strcmp(ui_cursor_name(), "Duet") == 0, "Play opens it");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "search") == 0 && strcmp(ui_cursor_name(), "Duets") == 0, "Back is the results, on it");
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    check(engine_state() == ENG_PLAYING && ui_playlist_len() == 2, "a result plays, the results are the list");

    /* Recent and Most played: a track counts after half of it (2 s file). */
    char played[1024];
    snprintf(played, sizeof played, "%s", ui_now_path());
    int before_plays = ui_plays_of(played);
    play_to(1200);
    ui_tick(950000);
    check(ui_plays_of(played) == before_plays + 1, "played past half: counted once");
    ui_tick(950100);
    check(ui_plays_of(played) == before_plays + 1, "and only once");
    check(ui_recent_len() >= 1, "Recent has it");
    engine_halt();
    ui_init(root);
    check(ui_plays_of(played) == before_plays + 1 && ui_recent_len() >= 1, "history kept across a restart");
    ui_home(5);                               /* Recent */
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "recent") == 0, "the Recent tile");
    ui_draw();
    shot(out, "31-recent");
    ui_home(6);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "top") == 0, "the Most played tile");
    ui_draw();
    shot(out, "32-top");
    ui_home(4);
    ui_draw();
    shot(out, "33-group-music");
    ui_home(0);
    for (int i = 0; i < 2; i++)
        ui_action(ACT_NEXT);                  /* the Sound card */
    ui_draw();
    shot(out, "33-home-cards");

    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "group") == 0,
          "the Sound card opens its list");

    check(strcmp(ui_cursor_name(), "Equalizer") == 0, "Sound starts with the Equalizer its card names");
    ui_action(ACT_PLAYPAUSE);
    check(strncmp(ui_setting_row(), "Equalizer", 9) == 0, "it opens the Equalizer page");
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);                 /* the AutoEQ files */
    ui_action(ACT_BACK);
    check(strncmp(ui_setting_row(), "AutoEQ", 6) == 0, "Back from the AutoEQ files: the Equalizer page");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0 && strcmp(ui_cursor_name(), "Equalizer") == 0,
          "Back again: Sound");

    ui_home(28);                              /* Music > Shuffle all */
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    check(strcmp(ui_screen(), "now") == 0 && engine_state() == ENG_PLAYING && ui_playlist_len() > 3,
          "Shuffle all under Music plays every song");

    /* Connect: the Wi-Fi row opens the list; PLAY joins a WPA2 network to the password entry. */
    set_open("Connect", "Wi-Fi");
    ui_draw();
    shot(out, "35-connect-wifi-row");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "wifi") == 0, "Wi-Fi row opens the Wi-Fi list");
    wifi_test_add_ap("Quan Ca Phe C-L2", "WPA2", -50);
    wifi_test_add_ap("Cafe", "OPEN", -70);
    ui_draw();
    shot(out, "35-wifi-list");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "wifi:pass") == 0, "a WPA2 network asks for a password");
    ui_action(ACT_PLAYPAUSE);                 /* adds "a" */
    ui_draw();
    shot(out, "36-wifi-pass");
    ui_action(ACT_BACK);
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0 && row_is("Wi-Fi"), "Back from Wi-Fi returns to Connect");
    engine_halt();
    sleep_ms(100);

    /* Jump by letter: a long hold in Artists goes a letter at a time. */
    ui_index_wait();
    ui_home(2);
    ui_action(ACT_PLAYPAUSE);                 /* Artists */
    for (int i = 0; i < 6 && strcmp(ui_cursor_name(), "Guest") != 0; i++)
        ui_action(ACT_PREV);
    ui_mark(990000);
    ui_tick(990000);
    ui_set_repeat(21);
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Sơn Tùng M-TP") == 0, "held Next: G -> S");
    ui_set_repeat(22);
    ui_action(ACT_NEXT);                      /* between letter steps: no move */
    check(strcmp(ui_cursor_name(), "Sơn Tùng M-TP") == 0, "letters step every third repeat");
    ui_set_repeat(24);
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Test Band") == 0, "S -> T");
    ui_draw();
    shot(out, "34-letter");
    ui_set_repeat(27);
    ui_action(ACT_PREV);
    check(strcmp(ui_cursor_name(), "Sơn Tùng M-TP") == 0, "held Prev at a letter's start: the one before");
    ui_set_repeat(0);

    ui_home(0);
    /* Quick shuffle: Play held on Home shuffles every track on the card. */
    for (int i = 0; i < 4 && strcmp(ui_screen(), "home") != 0; i++)
        ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "home") == 0, "back on Home");
    ui_action(ACT_PLAY_HOLD);
    ui_draw();
    shot(out, "25-home-menu");
    ui_action(ACT_PLAYPAUSE);                 /* "Shuffle all songs" */
    sleep_ms(200);
    check(ui_playlist_len() == 7, "Shuffle all: every track on the card");
    check(engine_state() == ENG_PLAYING && strcmp(ui_screen(), "now") == 0,
          "Shuffle all plays and opens Now Playing");
    check(settings_load_int("shuffle", 0) == 1, "Shuffle all turns shuffle on");

    /* Delete: the last row of the quick panel, then a confirm that
     * starts on Cancel. */
    char gone[1024];
    snprintf(gone, sizeof gone, "%s", ui_now_path());
    quick_play("Delete song");
    ui_draw();
    shot(out, "26-delete-confirm");
    ui_action(ACT_PLAYPAUSE);                 /* Cancel */
    check(access(gone, F_OK) == 0 && !ui_menu_open(), "Cancel keeps the file");
    {   /* the trash cannot be made: the file stays and the toast says why */
        char tr[1100], keep[1100];
        snprintf(tr, sizeof tr, "%s/.trash", root);
        snprintf(keep, sizeof keep, "%s/.trash.keep", root);
        int had = rename(tr, keep) == 0;
        FILE *tf = fopen(tr, "w");               /* a file where the folder goes */
        if (tf)
            fclose(tf);
        quick_play("Delete song");
        ui_action(ACT_PREV);                  /* "Move to trash" */
        ui_action(ACT_PLAYPAUSE);
        check(access(gone, F_OK) == 0 && strncmp(ui_toast_text(), "Could not delete: ", 18) == 0 &&
                  strlen(ui_toast_text()) > 18,
              "Delete that fails keeps the file and says why");
        char nd[1100];
        snprintf(nd, sizeof nd, "%s/netdiag.txt", root);
        mkdir(nd, 0755);                         /* a folder where the export goes */
        check(ui_netdiag_export() != 0 && strncmp(ui_toast_text(), "Export failed: ", 15) == 0,
              "a failed network export says why");
        rmdir(nd);
        unlink(tr);
        if (had)
            rename(keep, tr);
    }
    quick_play("Delete song");
    ui_action(ACT_PREV);                      /* "Move to trash" */
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    char trashed[1100];
    snprintf(trashed, sizeof trashed, "%s/.trash%s", root, gone + strlen(root));
    check(access(gone, F_OK) != 0 && access(trashed, F_OK) == 0, "Delete moves the file to .trash");
    check(ui_playlist_len() == 6, "Delete takes it out of the play list");
    check(strcmp(ui_now_path(), gone) != 0 && engine_state() == ENG_PLAYING,
          "Delete of the playing track plays the next");
    ui_draw();
    shot(out, "27-deleted");
    rename(trashed, gone);                    /* put it back for later runs */

    /* USB storage: Connect > USB storage hands the card to a fake
     * v1-usbdisk; the computer's eject (an empty LUN) brings it back. */
    char tool[1024], lun[1024], rof[1024], poff[1024], marker[1024];
    snprintf(tool, sizeof tool, "%s/fake-usbdisk", out);
    snprintf(lun, sizeof lun, "%s/fake-lun", out);
    snprintf(rof, sizeof rof, "%s/fake-ro", out);
    snprintf(poff, sizeof poff, "%s/fake-poweroff", out);
    snprintf(marker, sizeof marker, "%s/powered-off", out);
    FILE *tf = fopen(tool, "w");
    fprintf(tf,
            "#!/bin/sh\n"
            "cmd=\"$1\"; shift\n"
            "ro=0\n"
            "for a in \"$@\"; do [ \"$a\" = --ro ] && ro=1; done\n"
            "case \"$cmd\" in\n"
            "  on) printf '%%d\\n' \"$ro\" > '%s'; echo /dev/mmcblk0 > '%s' ;;\n"
            "  off) : > '%s' ;;\n"
            "esac\n",
            rof, lun, lun);
    fclose(tf);
    tf = fopen(poff, "w");
    fprintf(tf, "#!/bin/sh\ntouch '%s'\n", marker);
    fclose(tf);
    chmod(tool, 0755);
    chmod(poff, 0755);
    setenv("PLAYER_USBDISK", tool, 1);
    setenv("PLAYER_USB_LUN", lun, 1);
    setenv("PLAYER_USB_RO", rof, 1);
    setenv("PLAYER_POWEROFF", poff, 1);
    unlink(marker);
    unlink(rof);

    /* Key lock + the computer's access, then Connect > USB storage
     * hands the card to fake v1-usbdisk with --ro; eject brings it back. */
    char usb_dir[1024];
    snprintf(usb_dir, sizeof usb_dir, "%s", ui_dir());
    long t = 2000000;
    ui_mark(t);
    set_open("Buttons", "Key lock");
    ui_action(ACT_PLAYPAUSE);
    check(settings_load_int("keylock", 1) == 0, "key lock off saved");
    ui_action(ACT_PLAYPAUSE);
    check(settings_load_int("keylock", 0) == 1, "key lock on saved");
    set_open("Connect", "Card access");
    check(strcmp(ui_setting_row(), "Card access: Read and write") == 0,
          "Connect: the computer may read and write by default");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_setting_row(), "Card access: Read-only") == 0 &&
              ui_usb_get_ro() == 1 && settings_load_int("usb_ro", 0) == 1,
          "Connect: read-only toggled and saved");
    unlink(rof);                              /* confirm v1-usbdisk writes ro=1 on export */
    ui_home(12);                              /* Connect > USB storage */
    ui_mark(t);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);                            /* the engine thread stops */
    check(strcmp(ui_screen(), "usb") == 0 && engine_state() == ENG_STOPPED,
          "Connect > USB storage stops playback and opens its screen");
    ui_tick(t += 1000);                       /* runs "on --detached --ro" */
    {
        char robuf[16] = "";
        FILE *rf = fopen(rof, "r");
        if (rf) {
            if (!fgets(robuf, sizeof robuf, rf))
                robuf[0] = '\0';
            fclose(rf);
        }
        check(robuf[0] == '1', "v1-usbdisk receives --ro and writes lun.0/ro=1");
    }
    check(ui_usb_set_ro(0) == -1 && ui_usb_get_ro() == 1,
          "USB Read-only cannot be mutated while card is exported");
    ui_draw();
    shot(out, "31-usb");
    ui_mark(t);
    ui_action(ACT_BACK);                      /* not ejected: warns only */
    ui_tick(t += 200);
    check(strcmp(ui_screen(), "usb") == 0, "Back before the eject keeps the card out");
    tf = fopen(lun, "w");                     /* the computer ejects */
    fclose(tf);
    ui_tick(t += 1500);                       /* sees the eject */
    ui_tick(t += 1500);                       /* runs "off" */
    check(strcmp(ui_screen(), "group") == 0 && strcmp(ui_cursor_name(), "USB storage") == 0,
          "Eject on the computer gives the card back, and Connect is there again");
    check(ui_usb_set_ro(0) == 0 && ui_usb_get_ro() == 0,
          "USB Read/write restores cleanly after eject");
    check(strcmp(ui_dir(), usb_dir) == 0, "the Library keeps its folder after USB storage");

    /* A v1-usbdisk that refuses says why on the toast (its last line), not
     * just "USB storage failed". */
    {
        char bad[1100];
        snprintf(bad, sizeof bad, "%s/fake-usbdisk-busy", out);
        FILE *bf = fopen(bad, "w");
        fprintf(bf, "#!/bin/sh\n[ \"$1\" = on ] || exit 0\n"
                    "echo 'mounting card'\necho 'card still busy on the V1, not exporting'\nexit 1\n");
        fclose(bf);
        chmod(bad, 0755);
        setenv("PLAYER_USBDISK", bad, 1);
        ui_home(12);
        ui_mark(t += 1000);
        ui_action(ACT_PLAYPAUSE);
        ui_tick(t += 1000);
        check(strstr(ui_toast_text(), "card still busy on the V1") != NULL,
              "a refused USB storage start says why");
        ui_tick(t += 1500);
        ui_tick(t += 1500);
        setenv("PLAYER_USBDISK", tool, 1);
        ui_home(0);
    }

    /* A music sync with a file open on the card: it is stopped before
     * v1-usbdisk runs, and none starts until the card is back. */
    {
        char sroot[1100], open_mark[1100], need[1200];
        snprintf(sroot, sizeof sroot, "%s/sync-root", out);
        snprintf(open_mark, sizeof open_mark, "%s/sync-has-the-card", out);
        snprintf(need, sizeof need, "%s/fake-usbdisk-umount", out);
        FILE *nf = fopen(need, "w");
        fprintf(nf, "#!/bin/sh\n[ \"$1\" = on ] && [ -e '%s' ] && { echo 'card still busy'; exit 1; }\n"
                    "exec '%s' \"$@\"\n", open_mark, tool);
        fclose(nf);
        chmod(need, 0755);
        setenv("PLAYER_USBDISK", need, 1);
        setenv("PLAYER_SYSROOT", sroot, 1);
        sync_stub_tree(sroot);
        pid_t sync = sync_stub_start(sroot, open_mark, 0);
        check(sync > 0 && access(open_mark, F_OK) == 0, "sync: one runs with a file open on the card");
        ui_home(12);
        ui_mark(t += 1000);
        ui_action(ACT_PLAYPAUSE);
        ui_tick(t += 1000);
        check(ui_usb_state() == 2 && access(open_mark, F_OK) != 0, "sync: stopped before USB storage takes the card");
        check(sync_stub_end(sync) == 2, "sync: it ended by itself");
        check(sync_stub_lock(sroot) < 0, "sync: none can start while the computer has the card");
        tf = fopen(lun, "w");
        fclose(tf);
        ui_tick(t += 1500);
        ui_tick(t += 1500);
        int lk = sync_stub_lock(sroot);
        check(ui_usb_state() == 0 && lk >= 0, "sync: it can run again once the card is back");
        if (lk >= 0)
            close(lk);
        unsetenv("PLAYER_SYSROOT");
        setenv("PLAYER_USBDISK", tool, 1);
        ui_home(0);
    }

    /* Plug screen: a cable going in (discharging -> Charging) opens it over
     * Now Playing; Back closes it with the music still playing. A fake
     * sysfs/configfs//proc tree stands in for the V1's. */
    char sysroot[1024], sp[1200];
    snprintf(sysroot, sizeof sysroot, "%s/fake-sys", out);
    {
        static const char *const dirs[] = {
            "", "/sys", "/sys/class", "/sys/class/udc", "/sys/class/udc/13500000.otg_new",
            "/sys/kernel", "/sys/kernel/config", "/sys/kernel/config/usb_gadget",
            "/sys/kernel/config/usb_gadget/adb_demo", "/sys/block", "/sys/block/mmcblk0",
            "/proc", "/proc/412", "/proc/900"};
        for (size_t i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
            snprintf(sp, sizeof sp, "%s%s", sysroot, dirs[i]);
            mkdir(sp, 0755);
        }
        static const char *const files[][2] = {
            {"/sys/class/udc/13500000.otg_new/state", "configured\n"},
            {"/sys/kernel/config/usb_gadget/adb_demo/UDC", "13500000.otg_new\n"},
            {"/proc/412/stat", "412 (adbd) S 1 412 412 0 -1\n"},
            {"/proc/900/stat", "900 (sh) S 412 900 900 0 -1\n"},
            {"/sys/block/mmcblk0/stat", "10 0 800 5 20 0 4096 9 0 10 14\n"}};
        for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
            snprintf(sp, sizeof sp, "%s%s", sysroot, files[i][0]);
            FILE *ff = fopen(sp, "w");
            if (ff) {
                fputs(files[i][1], ff);
                fclose(ff);
            }
        }
    }
    setenv("PLAYER_SYSROOT", sysroot, 1);
    ui_mark(t += 1000);
    ui_home(28);                              /* Music > Shuffle all */
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    ui_tick(t += 100);
    ui_sim_plug(0);                           /* the first reading: baseline only */
    check(!ui_plug_shown(), "plug: the first charging reading opens nothing");
    ui_sim_plug(1);
    check(ui_plug_shown() && strcmp(ui_screen(), "now") == 0 && engine_state() == ENG_PLAYING,
          "plug: a cable going in opens the plug screen over Now Playing, music on");
    check(strcmp(ui_plug_row(), "Charge only") == 0, "plug: the cursor starts on Charge only");
    snprintf(sp, sizeof sp, "%s/sys/block/mmcblk0/stat", sysroot);
    {
        FILE *ff = fopen(sp, "w");                /* 6 MiB written in the next second */
        if (ff) {
            fputs("10 0 800 5 40 0 16384 9 0 10 14\n", ff);
            fclose(ff);
        }
    }
    ui_tick(t += 1000);
    check(ui_wants_draw(), "plug: new card figures repaint the screen");
    ui_tick(t += 200);
    ui_draw();
    shot(out, "31b-plug");
    ui_mark(t);
    ui_action(ACT_NEXT);
    check(strcmp(ui_plug_row(), "USB DAC") == 0, "plug: USB DAC is one of the choices");
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
    check(strcmp(ui_plug_row(), "Charge only") == 0 && strcmp(ui_screen(), "now") == 0,
          "plug: Next wraps the four rows; Now Playing's key map is not used");
    ui_action(ACT_BACK);
    check(!ui_plug_shown() && strcmp(ui_screen(), "now") == 0 && engine_state() == ENG_PLAYING,
          "plug: Back closes it, Now Playing and the music as they were");
    ui_sim_plug(1);
    check(!ui_plug_shown(), "plug: still charging opens nothing again");
    ui_sim_plug(0);
    ui_sim_plug(1);
    ui_action(ACT_POWER);
    check(!ui_plug_shown() && strcmp(ui_screen(), "now") == 0 && engine_state() == ENG_PLAYING,
          "plug: Power closes it too (not the screen off of Now Playing)");
    ui_sim_plug(0);
    ui_sim_plug(1);
    ui_action(ACT_HOME);
    check(!ui_plug_shown() && strcmp(ui_screen(), "home") == 0, "plug: hold Power goes Home through it");
    ui_action(ACT_HOME);
    ui_sim_plug(0);
    ui_sim_plug(1);
    ui_mark(t);
    ui_tick(t += 14000);
    check(ui_plug_shown(), "plug: it waits a while for a key");
    ui_tick(t += 2000);
    check(!ui_plug_shown() && engine_state() == ENG_PLAYING, "plug: no key, it goes by itself");
    ui_mark(t);
    ui_action(ACT_PLAY_HOLD);
    ui_sim_plug(0);
    ui_sim_plug(1);
    check(!ui_plug_shown() && ui_quick_row()[0], "plug: not into Controls");
    ui_action(ACT_BACK);
    ui_tick(t += 400);
    check(ui_plug_shown(), "plug: but right after it");
    /* A charger: no question, one line. */
    ui_sim_plug(0);
    snprintf(sp, sizeof sp, "%s/sys/class/udc/13500000.otg_new/state", sysroot);
    put_line(sp, "not attached\n");
    ui_sim_plug(1);
    for (int i = 0; i < 12; i++) {
        ui_mark(t);
        ui_tick(t += 300);
    }
    check(!ui_plug_shown() && strstr(ui_toast_text(), "Charging"), "plug: a charger only gets one line");
    put_line(sp, "configured\n");              /* a computer that was slow */
    ui_tick(t += 400);
    check(ui_plug_shown(), "plug: a slow computer still gets it");
    ui_sim_plug(0);
    ui_action(ACT_HOME);
    ui_dac_open();
    ui_sim_plug(1);
    check(!ui_plug_shown() && strcmp(ui_screen(), "dac") == 0, "plug: USB DAC already says what the cable is for");
    ui_sim_plug(0);
    ui_action(ACT_HOME);
    ui_action(ACT_HOME);
    check(strcmp(ui_screen(), "now") == 0 && engine_state() == ENG_PLAYING, "plug: the song was left alone");
    /* One pop-up: the cable's own page is behind a row, not a second one on top. */
    ui_usb_inspect_set_root(sysroot);
    ui_sim_plug(1);
    ui_usb_inspect_poll();
    check(ui_plug_shown() && !ui_usb_inspect_shown(), "plug: one pop-up, not two");
    ui_action(ACT_PREV);
    check(strcmp(ui_plug_row(), "Cable details") == 0, "plug: Prev wraps to Cable details");
    ui_action(ACT_PLAYPAUSE);
    check(ui_usb_inspect_shown(), "plug: Cable details opens them");
    ui_tick(t += 1000);
    ui_draw();
    shot(out, "31e-plug-details");
    ui_action(ACT_BACK);
    check(!ui_usb_inspect_shown() && ui_plug_shown(), "plug: Back from there is the pop-up");
    ui_action(ACT_BACK);
    check(!ui_plug_shown() && strcmp(ui_screen(), "now") == 0, "plug: and Back again the song");
    ui_usb_inspect_set_root("/nonexistent");
    ui_mark(t);
    ui_sim_plug(0);
    ui_sim_plug(1);
    ui_sim_plug(0);
    check(!ui_plug_shown(), "plug: the cable out closes it");
    ui_sim_plug(1);
    ui_action(ACT_NEXT);                      /* USB DAC */
    ui_action(ACT_NEXT);                      /* USB storage */
    ui_action(ACT_PLAYPAUSE);
    check(ui_plug_shown() && engine_state() == ENG_PLAYING,
          "plug: USB storage while playing asks once, music on");
    ui_tick(t += 200);
    ui_draw();
    shot(out, "31c-plug-confirm");
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    check(!ui_plug_shown() && strcmp(ui_screen(), "usb") == 0 && engine_state() == ENG_STOPPED,
          "plug: USB storage the second time stops the music and exports the card");
    ui_tick(t += 1000);                       /* runs "on" */
    check(ui_usb_state() == 2, "plug: USB storage on");
    snprintf(sp, sizeof sp, "%s/sys/block/mmcblk0/stat", sysroot);
    {
        FILE *ff = fopen(sp, "w");                /* the computer copies 3 MiB */
        if (ff) {
            fputs("10 0 800 5 60 0 22528 9 0 10 14\n", ff);
            fclose(ff);
        }
    }
    ui_tick(t += 1000);
    ui_draw();
    shot(out, "31d-usb-writes");
    tf = fopen(lun, "w");                     /* the computer ejects */
    fclose(tf);
    ui_tick(t += 1500);
    ui_tick(t += 1500);
    check(strcmp(ui_screen(), "home") == 0, "plug: eject after USB storage gives the card back");
    ui_browse(root);
    ui_mark(t);
    ui_draw();
    ui_sim_plug(0);
    ui_sim_plug(1);
    ui_tick(t += 200);
    ui_draw();
    shot(out, "31f-plug-folder");
    ui_sim_plug(0);
    unsetenv("PLAYER_SYSROOT");

    /* ReplayGain (default Track; Album in Playback). */
    const char *rgf = getenv("RG_FILE");
    if (rgf) {
        engine_play(rgf);
        sleep_ms(300);
        check(engine_gain_cb() == -654, "ReplayGain: the track gain by default");
        set_open("Sound", "ReplayGain");
        turn(1);                              /* Track -> Album */
        check(settings_load_int("replaygain", 1) == 2 && engine_gain_cb() == -800,
              "ReplayGain: Album saved and used");
        ui_draw();
        shot(out, "34-replaygain");
        turn(1);                              /* Album -> Off */
        check(engine_gain_cb() == 0, "ReplayGain: Off");
        ui_action(ACT_BACK);
        engine_halt();
        sleep_ms(100);                        /* the engine thread stops */
    }
    /* Next folder: at the end of Album One (repeat off, shuffle off) the
     * player goes on to Album Two, gapless. */
    order_to(0, "Repeat: Off");
    engine_halt();
    sleep_ms(100);
    set_open("Settings", "Next folder");
    ui_action(ACT_PLAYPAUSE);
    check(settings_load_int("chain", 0) == 1 && settings_load_int("shuffle", 1) == 0,
          "next folder on saved (shuffle off)");
    row_to("Device name");                    /* the last card: the page scrolls */
    ui_draw();
    shot(out, "35-playback-scrolled");
    ui_action(ACT_BACK);
    char one[1024], two_dir[1024];
    snprintf(one, sizeof one, "%s/Album One", root);
    snprintf(two_dir, sizeof two_dir, "%s/Album Two", root);
    ui_browse(one);
    ui_action(ACT_NEXT);                      /* 02 Tone.mp3, the last file */
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(300);
    check(engine_state() == ENG_PLAYING && strstr(ui_now_path(), "02 Tone.mp3") != NULL,
          "plays the last file of Album One");
    if (ui_queue_len() > 0) {                 /* the queue would play first */
        quick_play("Queue");
        ui_action(ACT_PLAY_HOLD);
        ui_action(ACT_PREV);                  /* Clear added songs, the last */
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_PREV);                  /* confirm is the first row; Cancel was marked */
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_BACK);
        check(strcmp(ui_screen(), "now") == 0, "Queue: its own menu clears it, Back is the song");
    }
    check(ui_queue_len() == 0, "queue empty for the next-folder check");
    (void)engine_advanced();                  /* an old switch, if any */
    engine_seek(engine_length_ms() > 1500 ? engine_length_ms() - 1500 : 0);
    int cadv = 0;
    for (int i = 0; i < 60 && !cadv; i++) {
        sleep_ms(100);
        cadv = engine_advanced();
    }
    if (cadv)
        ui_track_advanced();
    check(cadv && strstr(ui_now_path(), "/Album Two/") != NULL &&
          ui_playlist_len() == 3 && engine_state() == ENG_PLAYING,
          "the end of Album One goes on to Album Two, gapless");
    ui_draw();
    shot(out, "36-next-folder");
    set_open("Settings", "Next folder");
    ui_action(ACT_PLAYPAUSE);                 /* Next folder off again */
    check(settings_load_int("chain", 1) == 0, "next folder off saved");
    ui_action(ACT_BACK);

    /* Remote control (remote.h, `player --ctl`): a command means the same on
     * every screen and neither wakes nor switches the screen. */
    {
        rc_cmd_t rc;
        char rerr[64], cur[256];
        static rc_state_t rs;
#define REMOTE(line) (rc_parse(line, &rc, rerr, sizeof rerr) == 0 ? ui_remote(&rc, rerr, sizeof rerr) : -2)
        int vol0 = engine_volume(), xf0 = settings_load_int("crossfeed", 0), rg0 = ui_replaygain_get();
        ui_browse(one);
        ui_action(ACT_PLAYPAUSE);             /* 01 Sine.flac */
        sleep_ms(300);
        ui_action(ACT_BACK);                  /* the browser: a key Next would move the cursor */
        snprintf(cur, sizeof cur, "%s", ui_cursor_name());
        check(strcmp(ui_screen(), "browse") == 0 && strstr(ui_now_path(), "01 Sine") != NULL,
              "remote: playing 01 Sine from the browser");
        int r = REMOTE("next");
        sleep_ms(200);
        check(r == 0 && strstr(ui_now_path(), "02 Tone.mp3") != NULL &&
                  strcmp(ui_screen(), "browse") == 0 && strcmp(ui_cursor_name(), cur) == 0,
              "remote next: next track; screen and cursor stay");
        r = REMOTE("prev");
        sleep_ms(200);
        check(r == 0 && strstr(ui_now_path(), "01 Sine") != NULL && strcmp(ui_screen(), "browse") == 0,
              "remote prev in the first 3 s: previous track, no Now Playing");
        r = REMOTE("pause");
        check(r == 0 && engine_state() == ENG_PAUSED, "remote pause");
        r = REMOTE("pause");
        check(r == 0 && engine_state() == ENG_PAUSED, "remote pause when paused: stays paused");
        r = REMOTE("play");
        check(r == 0 && engine_state() == ENG_PLAYING, "remote play");
        r = REMOTE("toggle");
        int t1 = engine_state() == ENG_PAUSED;
        r |= REMOTE("toggle");
        check(r == 0 && t1 && engine_state() == ENG_PLAYING, "remote toggle twice: paused, then playing");
        r = REMOTE("vol 5");
        check(r == 0 && engine_volume() == 5, "remote vol 5");
        r = REMOTE("vol +");
        check(r == 0 && engine_volume() == 6, "remote vol +");
        r = REMOTE("vol 9999");
        check(r == 0 && engine_volume() <= VOL_MAX && engine_volume() >= 6, "remote vol 9999 clamps to the cap");
        int saved_vol = -1;
        check(settings_load_volume(&saved_vol) == 0 && saved_vol == engine_volume(), "remote volume saved");
        r = REMOTE("screen off");
        check(r == 0 && !ui_wants_draw(), "remote screen off");
        r = REMOTE("next");
        sleep_ms(200);
        check(r == 0 && !ui_wants_draw() && strstr(ui_now_path(), "02 Tone.mp3") != NULL,
              "remote next with the screen off: skips, screen stays off");
        r = REMOTE("screen on");
        check(r == 0 && ui_wants_draw(), "remote screen on");
        ui_draw();
        r = REMOTE("xf medium");
        check(r == 0 && settings_load_int("crossfeed", 0) == 2, "remote crossfeed medium, saved");
        r = REMOTE("rg album");
        check(r == 0 && ui_replaygain_get() == 2, "remote ReplayGain album");
        if (ui_autoeq_count() == 0) {
            r = REMOTE("eq 0");
            check(r == -1 && strcmp(rerr, "no such EQ profile") == 0, "remote eq 0 with no profiles: refused");
        }
        r = REMOTE("status");
        memset(&rs, 0, sizeof rs);
        ui_remote_state(&rs);
        check(r == 0 && strcmp(rs.state, "playing") == 0 && strstr(rs.track, "02 Tone.mp3") != NULL &&
                  rs.vol == engine_volume() && rs.xf == 2 && rs.rg == 2 && rs.screen == 1 &&
                  strcmp(rs.usb, "off") == 0,
              "remote state matches the player");
        check(rs.len_ms > 3000 && rs.pos_ms >= 0 && rs.pos_ms <= rs.len_ms && rs.rate > 0 &&
                  strcmp(rs.codec, "MP3") == 0 && rs.cue == 0 && rs.qn == 0,
              "remote state: position, length, rate, codec, no CUE, empty queue");
        r = REMOTE("seek 2");
        sleep_ms(250);
        unsigned long long el = engine_elapsed_ms();
        check(r == 0 && el >= 2000 && el < 2900, "remote seek 2: two seconds in");
        /* rescan: new songs show, the music and the cursor stay. */
        {
            char from[600], fresh[600], nowp[LIB_PATH];
            snprintf(from, sizeof from, "%s/01 Sine.flac", one);
            snprintf(fresh, sizeof fresh, "%s/00 New.flac", one);
            snprintf(nowp, sizeof nowp, "%s", ui_now_path());
            snprintf(cur, sizeof cur, "%s", ui_cursor_name());
            ui_index_wait();
            int had = index_get()->n;
            check(copy_file(from, fresh) == 0 && !in_index(fresh), "rescan: a new song on the card, not seen yet");
            unsigned long long was = engine_elapsed_ms();
            r = REMOTE("rescan");
            check(r == 0 && engine_state() == ENG_PLAYING && strcmp(ui_now_path(), nowp) == 0 &&
                      engine_elapsed_ms() >= was,
                  "rescan: the track plays on");
            check(strcmp(ui_screen(), "browse") == 0 && strcmp(ui_cursor_name(), cur) == 0,
                  "rescan: screen and cursor stay");
            ui_index_wait();
            check(in_index(fresh) && index_get()->n == had + 1, "rescan: the new song is in the library");
            check(engine_state() == ENG_PLAYING && strcmp(ui_now_path(), nowp) == 0 &&
                      engine_elapsed_ms() >= was && engine_elapsed_ms() < was + 2500,
                  "rescan: same track, same place, when it is done");
            for (int i = 0; i < 20; i++)
                ui_action(ACT_PREV);
            int listed = 0;
            for (int i = 0; i < 20 && !listed; i++) {
                listed = strcmp(ui_cursor_name(), "00 New.flac") == 0;
                if (!listed)
                    ui_action(ACT_NEXT);
            }
            check(listed, "rescan: the open folder lists it");
            unlink(fresh);
            r = REMOTE("rescan");
            ui_index_wait();
            check(r == 0 && index_get()->n == had && !in_index(fresh), "rescan: a song taken off goes away");
            ui_browse(one);
            r = REMOTE("play");
            check(r == 0 && engine_state() == ENG_PLAYING, "rescan: still playing afterwards");
        }
        r = REMOTE("seek 9999");
        sleep_ms(150);
        el = engine_elapsed_ms();
        check(r == 0 && engine_length_ms() > 1000 && el + 1600 >= engine_length_ms(),
              "remote seek past the end: held a second before it");
        r = REMOTE("seek 1");
        sleep_ms(150);
        {
            char cf[512];
            unsigned char *emb = NULL;
            unsigned embn = 0;
            int has = tags_cover(ui_now_path(), &emb, &embn) == 1 || cover_find(ui_now_path(), cf, sizeof cf);
            free(emb);
            unlink(RC_ART_PATH);
            r = REMOTE("art");
            struct stat ast;
            if (has)
                check(r == 0 && stat(RC_ART_PATH, &ast) == 0 && ast.st_size > 0, "remote art: the cover written");
            else
                check(r == -1 && strcmp(rerr, "no cover") == 0 && stat(RC_ART_PATH, &ast) != 0,
                      "remote art: no cover, refused, nothing written");
        }
        r = REMOTE("now");
        check(r == 0 && strcmp(ui_screen(), "now") == 0, "remote now opens Now Playing");
        r = REMOTE("xf 9");
        check(r == -2, "remote: a bad line never reaches the UI");
        REMOTE(xf0 == 0 ? "xf off" : xf0 == 1 ? "xf low" : xf0 == 2 ? "xf medium" : "xf high");
        REMOTE(rg0 == 0 ? "rg off" : rg0 == 1 ? "rg track" : "rg album");
        char vline[16];
        snprintf(vline, sizeof vline, "vol %d", vol0);
        REMOTE(vline);
        check(engine_volume() == vol0 && settings_load_int("crossfeed", -1) == xf0 && ui_replaygain_get() == rg0,
              "remote: volume, crossfeed and ReplayGain put back");
        ui_action(ACT_BACK);
        engine_halt();
        sleep_ms(100);
        ui_draw();
#undef REMOTE
    }

    /* A-B repeat from the quick panel, on the 5 s 01 Sine.flac. */
    ui_browse(one);
    ui_action(ACT_PLAYPAUSE);                 /* 01 Sine.flac */
    sleep_ms(300);
    check(strcmp(ui_screen(), "now") == 0 && strstr(ui_now_path(), "01 Sine") != NULL,
          "Now Playing for A-B");
    quick_row_to("A-B repeat: Off");
    ui_action(ACT_PLAYPAUSE);                 /* A */
    check(strcmp(ui_quick_row(), "A-B repeat: 0:00 - ?") == 0, "A-B: Play sets A, the panel stays open for B");
    unsigned long long a_ms = engine_elapsed_ms();
    for (int i = 0; i < 100 && engine_elapsed_ms() < a_ms + 1300; i++)
        sleep_ms(30);                         /* of music: a busy host plays slower */
    ui_action(ACT_PLAYPAUSE);                 /* B */
    check(strcmp(ui_quick_row(), "A-B repeat: 0:00 - 0:01") == 0, "A-B: Play again sets B");
    ui_tick(949000);
    ui_draw();
    shot(out, "37-ab-quick");
    ui_action(ACT_PLAY_HOLD);
    sleep_ms(100);
    check(engine_elapsed_ms() < a_ms + 600, "setting B jumps back to A");
    ui_draw();
    shot(out, "37-ab-repeat");
    unsigned long long maxel = 0;
    int wrapped = 0, prevel = (int)engine_elapsed_ms();
    for (int i = 0; i < 40; i++) {
        sleep_ms(100);
        ui_tick(950000);
        int el = (int)engine_elapsed_ms();
        if (el < prevel)
            wrapped++;
        prevel = el;
        if ((unsigned long long)el > maxel)
            maxel = el;
    }
    check(wrapped >= 2 && maxel < a_ms + 1300 + 600, "A-B: plays A to B again and again");
    quick_play("A-B repeat");                 /* off */
    for (int i = 0; i < 25 && engine_elapsed_ms() <= a_ms + 1600; i++) {
        sleep_ms(100);
        ui_tick(951000);
    }
    check(engine_elapsed_ms() > a_ms + 1300, "A-B off: plays on past B");

    /* Max volume -6 dB: Vol+ stops at 18 of 20, and the cap is saved. */
    set_open("Sound", "Max volume");
    turn(1);
    check(settings_load_int("maxvol", 0) == 1, "max volume -6 dB saved");
    int vol_before = engine_volume();
    for (int i = 0; i < 25; i++)
        ui_action(ACT_VOL_UP);
    check(engine_volume() == VOL_MAX - 2, "Vol+ stops at the max volume");
    ui_draw();
    shot(out, "38-maxvol");
    turn(4);                                  /* -12, -18, -24 dB, Off */
    check(settings_load_int("maxvol", 1) == 0 && engine_volume() == VOL_MAX - 8,
          "a lower cap turns the volume down; Off saved");
    while (engine_volume() > vol_before)
        ui_action(ACT_VOL_DOWN);
    ui_action(ACT_BACK);
    engine_halt();
    sleep_ms(100);

    /* Fade ramp: up from silence, down to silence, unity left alone. */
    {
        int32_t fb[2 * 200];
        for (int i = 0; i < 400; i++)
            fb[i] = 32767;
        int g = 0;
        fade_ramp(fb, 200, &g, FADE_ONE, FADE_ONE / 100);
        int mono = 1;
        for (int i = 1; i < 200; i++)
            mono &= fb[i * 2] >= fb[i * 2 - 2] && fb[i * 2] == fb[i * 2 + 1];
        check(fb[0] < 100 && fb[398] == 32767 && g == FADE_ONE && mono,
              "fade ramp: rises from silence to full, both sides");
        for (int i = 0; i < 400; i++)
            fb[i] = -32768;
        fade_ramp(fb, 200, &g, 0, FADE_ONE / 100);
        check(g == 0 && fb[398] == 0 && fb[0] < -32000, "fade ramp: falls to silence");
        for (int i = 0; i < 400; i++)
            fb[i] = 1234;
        g = FADE_ONE;
        fade_ramp(fb, 200, &g, FADE_ONE, 1);
        check(fb[0] == 1234 && fb[399] == 1234, "fade ramp: full level leaves samples alone");
    }

    /* Fade 0.6 s: play fades in, pause fades out (state paused at once). */
    set_open("Sound", "Fade");
    turn(2);                                  /* 0.3 s, 0.6 s */
    check(settings_load_int("fade", 0) == 2, "fade 0.6 s saved");
    ui_draw();
    shot(out, "40-fade");
    ui_browse(one);
    ui_action(ACT_PLAYPAUSE);                 /* 01 Sine.flac */
    sleep_ms(200);
    int lv = engine_fade_level();
    check(engine_state() == ENG_PLAYING && lv > 0 && lv < FADE_ONE, "play fades in");
    sleep_ms(800);
    check(engine_fade_level() == FADE_ONE, "fade in reaches full level");
    ui_action(ACT_PLAYPAUSE);                 /* pause, on Now Playing */
    unsigned long long paused_at = engine_elapsed_ms();
    check(engine_state() == ENG_PAUSED && engine_fading_out(), "pause: paused at once, fading out");
    sleep_ms(900);
    unsigned long long after_fade = engine_elapsed_ms();
    check(!engine_fading_out() && engine_fade_level() == 0 && after_fade > paused_at + 300 &&
              after_fade < paused_at + 1000,
          "pause fade ends silent, about 0.6 s on");
    sleep_ms(300);
    check(engine_elapsed_ms() == after_fade, "after the fade, the track stands still");
    ui_action(ACT_PLAYPAUSE);                 /* resume */
    sleep_ms(200);
    lv = engine_fade_level();
    check(engine_state() == ENG_PLAYING && lv > 0 && lv < FADE_ONE, "resume fades in");
    sleep_ms(800);
    check(engine_fade_level() == FADE_ONE, "resume reaches full level");
    ui_set_repeat(0);
    ui_mark(950000);
    ui_action(ACT_NEXT);                      /* skip: fades out, then the next track */
    ui_tick(950000 + SKIP_WAIT_TEST_MS);      /* the key was let go: skip */
    sleep_ms(600);
    check(strstr(ui_now_path(), "02 Tone") != NULL && engine_state() == ENG_PLAYING,
          "a skip with fade on still plays the next track");
    engine_halt();
    sleep_ms(500);
    check(engine_state() == ENG_STOPPED, "stop with fade on: stops after the fade");
    set_open("Sound", "Fade");
    turn(-2);                                 /* back through 0.3 s to Off */
    check(settings_load_int("fade", 1) == 0, "fade off saved");
    ui_action(ACT_BACK);

    /* Balance: Play on the row edits it, Next moves the sound right. */
    set_open("Sound", "Balance");
    ui_action(ACT_PLAYPAUSE);                 /* edit */
    for (int i = 0; i < 3; i++)
        ui_action(ACT_NEXT);
    check(engine_balance() == 3, "balance: Next turns the left down 0.5 dB a step");
    ui_draw();
    shot(out, "41-balance-edit");
    ui_action(ACT_PLAYPAUSE);                 /* keep */
    check(settings_load_int("balance", 0) == 3, "balance L -1.5 dB saved");
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 40; i++)
        ui_action(ACT_PREV);
    check(engine_balance() == -BAL_MAX_HD, "balance stops at 10 dB");
    ui_action(ACT_BACK);                      /* Back keeps it too */
    check(settings_load_int("balance", 0) == -BAL_MAX_HD && strcmp(ui_screen(), "group") == 0,
          "Back leaves the edit, keeps the value, stays in the list");
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < BAL_MAX_HD; i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    check(engine_balance() == 0 && settings_load_int("balance", 1) == 0, "balance back to centre");

    /* Volume at start: -24 dB is used at the next start, whatever was saved. */
    set_open("Sound", "Start volume");
    turn(3);                                  /* -12, -18, -24 dB */
    check(settings_load_int("bootvol", 0) == 3, "volume at start -24 dB saved");
    ui_action(ACT_BACK);
    int vol_keep = engine_volume();
    engine_set_volume(VOL_MAX);
    ui_init(root);
    check(engine_volume() == 12, "start at -24 dB (step 12)");
    settings_save_int("bootvol", 0);
    engine_set_volume(vol_keep);
    ui_init(root);
    check(engine_volume() == vol_keep, "Last used keeps the volume");

    /* Equalizer: Sound > Equalizer opens its page. */
    {
        eq_params_t ep;
        set_open("Sound", "Equalizer");
        check(strcmp(ui_setting_row(), "Equalizer: Off") == 0, "Equalizer: Equalizer row, Off at first");
        ui_action(ACT_PLAYPAUSE);
        check(strcmp(ui_setting_row(), "Equalizer: Off") == 0, "Play opens the EQ page on its switch");
        ui_mark(2100000);                     /* past the A-B test's clock (t = 2000000) */
        ui_tick(2100000 + 3000);              /* so the A-B toast goes */
        ui_draw();
        shot(out, "55-eq");
        ui_action(ACT_NEXT);                  /* Preset */
        ui_action(ACT_PLAYPAUSE);             /* edit */
        ui_action(ACT_NEXT);                  /* Flat -> Bass */
        check(strcmp(ui_setting_row(), "Preset: < Bass >") == 0, "Preset: Play edits it, Next is Bass, heard at once");
        ui_action(ACT_PLAYPAUSE);
        check(strcmp(ui_setting_row(), "Preset: Bass") == 0, "Preset: Play keeps it");
        check(eq_saved(&ep) == 0 && ep.on && eq_preset_of(&ep) == 1, "Bass saved, and picking it turned the EQ on");
        turn(EQ_N_PRESETS - 1);               /* ... Warm, then Flat (no Custom yet) */
        check(strcmp(ui_setting_row(), "Preset: Flat") == 0, "presets come round to Flat");
        ui_action(ACT_NEXT);
        check(strcmp(ui_setting_row(), "AutoEQ: Pick file") == 0, "AutoEQ row under Preset, nothing loaded");

        /* Preamp alone: -6 dB halves what reaches the output. */
        ui_action(ACT_NEXT);                  /* Preamp */
        ui_action(ACT_PLAYPAUSE);             /* edit */
        for (int i = 0; i < 12; i++)
            ui_action(ACT_PREV);
        check(strcmp(ui_setting_row(), "Preamp: < -6.0 dB >") == 0, "preamp edit: Prev 12 times is -6.0 dB");
        ui_action(ACT_PLAYPAUSE);             /* keep */
        check(eq_saved(&ep) == 0 && ep.preamp_hd == -12, "preamp -6 dB saved when the edit ends");
        ui_browse(one);
        ui_action(ACT_PLAYPAUSE);             /* 01 Sine.flac */
        sleep_ms(400);
        audio_host_peak();
        sleep_ms(400);
        int p_eq = audio_host_peak();
        check(engine_eq_active(), "the engine runs the EQ while playing");
        eq_params_t off = ep;
        off.on = 0;
        engine_set_eq(&off);
        sleep_ms(200);
        audio_host_peak();
        sleep_ms(400);
        int p_off = audio_host_peak();
        char what[128];
        snprintf(what, sizeof what, "preamp -6 dB: output peak %d of %d (0.501 expected)", p_eq, p_off);
        check(p_off > 1000 && p_eq > 0.49 * p_off && p_eq < 0.51 * p_off, what);
        check(!engine_eq_active(), "off: the engine bypasses it");
        engine_set_eq(&ep);
        engine_halt();
        sleep_ms(300);

        /* Band 1: gain, frequency, Q, type in turn; Play after the type keeps it. */
        set_open("Sound", "Equalizer");
        ui_action(ACT_PLAYPAUSE);             /* EQ page */
        for (int i = 0; i < 4; i++)
            ui_action(ACT_NEXT);              /* Band 1 */
        check(strcmp(ui_setting_row(), "Band 1: Low, 100 Hz, 0.0 dB") == 0, "Band 1 row: low shelf 100 Hz, 0 dB");
        ui_action(ACT_PLAYPAUSE);             /* edit: gain */
        for (int i = 0; i < 6; i++)
            ui_action(ACT_NEXT);
        check(strcmp(ui_setting_row(), "Band 1 gain: < +3.0 dB >") == 0, "gain: Next 6 times is +3.0 dB");
        ui_action(ACT_PLAYPAUSE);             /* freq */
        ui_action(ACT_NEXT);
        check(strcmp(ui_setting_row(), "Band 1 freq: < 125 Hz >") == 0, "freq: Next is the next 1/3 octave");
        ui_draw();
        shot(out, "56-eq-band-edit");
        ui_action(ACT_PLAYPAUSE);             /* Q */
        ui_action(ACT_NEXT);
        check(strcmp(ui_setting_row(), "Band 1 Q: < Q 1.00 >") == 0, "Q: 0.71 -> 1.00");
        ui_action(ACT_PLAYPAUSE);             /* type */
        ui_action(ACT_PREV);
        check(strcmp(ui_setting_row(), "Band 1 type: < Peak >") == 0, "type: Prev from Low shelf is Peak");
        ui_action(ACT_PLAYPAUSE);             /* past the last field: keep */
        check(strcmp(ui_setting_row(), "Band 1: Peak, 125 Hz, +3.0 dB") == 0, "Play after the type ends the edit");
        check(eq_saved(&ep) == 0 && ep.band[0].type == EQ_PEAK && ep.band[0].freq == 125 &&
                  ep.band[0].gain_hd == 6 && ep.band[0].q100 == 100 && ep.preamp_hd == -12,
              "band 1 saved: peak 125 Hz +3 dB Q 1");
        eq_params_t mine = ep;
        for (int i = 0; i < 3; i++)
            ui_action(ACT_PREV);              /* Preset */
        check(strcmp(ui_setting_row(), "Preset: Custom") == 0, "an edited band shows Custom");

        /* Preset row leaves Custom for Flat, and comes back to it after Warm. */
        turn(1);
        check(strcmp(ui_setting_row(), "Preset: Flat") == 0, "Custom -> Flat");
        turn(EQ_N_PRESETS);
        check(strcmp(ui_setting_row(), "Preset: Custom") == 0 && eq_saved(&ep) == 0 &&
                  memcmp(ep.band, mine.band, sizeof ep.band) == 0 && ep.preamp_hd == mine.preamp_hd,
              "after Warm the Preset row brings the Custom bands back");

        /* Preamp to 0 dB with +3 dB in band 1: the page warns. */
        ui_action(ACT_NEXT);
        ui_action(ACT_NEXT);                  /* Preamp */
        ui_action(ACT_PLAYPAUSE);
        for (int i = 0; i < 12; i++)
            ui_action(ACT_NEXT);
        ui_action(ACT_PLAYPAUSE);
        ui_draw();
        shot(out, "57-eq-boost-warning");
        check(eq_saved(&ep) == 0 && ep.preamp_hd == 0 && eq_boosts(&ep, 44100), "preamp 0 dB with a boost: warned");

        /* Kept across a restart; then switched off for the checks after this. */
        ui_init(root);
        set_open("Sound", "Equalizer");
        check(strcmp(ui_setting_row(), "Equalizer: Custom") == 0, "after a restart: Equalizer Custom");
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_PLAYPAUSE);             /* the switch: off */
        check(strcmp(ui_setting_row(), "Equalizer: Off") == 0 && eq_saved(&ep) == 0 && !ep.on &&
                  ep.band[0].gain_hd == 6,
              "the switch turns it off and keeps the bands");
        ui_action(ACT_BACK);
        check(strcmp(ui_setting_row(), "Equalizer: Off") == 0, "Back returns to the Equalizer row");
        ui_action(ACT_BACK);
    }

    /* AutoEQ: Equalizer > AutoEQ lists ParametricEQ.txt files in EQ/ on the
     * card and fits the picked one onto the five bands. The folder is made
     * here and taken away after, so the library counts stay the same. */
    {
        eq_params_t ep;
        char eqdir[1024], f1[1200], f2[1200];
        set_open("Sound", "Equalizer");
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_NEXT);
        ui_action(ACT_NEXT);                  /* AutoEQ */
        ui_action(ACT_PLAYPAUSE);
        check(strcmp(ui_setting_row(), "No profiles: -") == 0, "AutoEQ with no EQ folder: No profiles");
        ui_draw();
        shot(out, "58-autoeq-empty");
        ui_action(ACT_PLAYPAUSE);             /* nothing to load */
        check(strcmp(ui_setting_row(), "No profiles: -") == 0, "Play on No profiles does nothing");
        ui_action(ACT_BACK);
        check(strcmp(ui_setting_row(), "AutoEQ: Pick file") == 0, "Back returns to the AutoEQ row");

        snprintf(eqdir, sizeof eqdir, "%s/EQ", root);
        mkdir(eqdir, 0755);
        snprintf(f1, sizeof f1, "%s/Test Phones ParametricEQ.txt", eqdir);
        snprintf(f2, sizeof f2, "%s/Bad.txt", eqdir);
        FILE *pf = fopen(f1, "w");
        fputs("Preamp: -6.4 dB\n"
              "Filter 1: ON LSC Fc 105 Hz Gain 6.2 dB Q 0.70\n"
              "Filter 2: ON PK Fc 160 Hz Gain -2.1 dB Q 0.52\n"
              "Filter 3: ON PK Fc 900 Hz Gain 1.0 dB Q 1.10\n"
              "Filter 4: ON PK Fc 2900 Hz Gain 3.1 dB Q 2.10\n"
              "Filter 5: ON PK Fc 4300 Hz Gain -4.0 dB Q 3.80\n"
              "Filter 6: ON PK Fc 6200 Hz Gain 1.5 dB Q 4.00\n"
              "Filter 7: ON HSC Fc 10000 Hz Gain -2.0 dB Q 0.70\n", pf);
        fclose(pf);
        pf = fopen(f2, "w");
        fputs("not a profile\n", pf);
        fclose(pf);

        ui_action(ACT_PLAYPAUSE);
        check(strcmp(ui_setting_row(), "Bad: ") == 0, "profiles sorted by name: Bad first");
        ui_action(ACT_PLAYPAUSE);
        check(strcmp(ui_screen(), "settings") == 0 && strcmp(ui_setting_row(), "Bad: ") == 0 &&
                  eq_saved(&ep) == 0 && !ep.on,
              "a file with no filters: refused, EQ left alone");
        ui_action(ACT_NEXT);
        check(strcmp(ui_setting_row(), "Test Phones: ") == 0, "Test Phones (name without ParametricEQ)");
        ui_draw();
        shot(out, "59-autoeq-list");
        ui_action(ACT_PLAYPAUSE);
        check(strcmp(ui_setting_row(), "Test Phones: In use") == 0, "in use, and the list stays, to compare");
        ui_action(ACT_PLAYPAUSE);
        check(strcmp(ui_setting_row(), "Test Phones: ") == 0 && !ui_autoeq_eq_on(), "Play again: off");
        ui_action(ACT_PLAYPAUSE);
        ui_draw();
        shot(out, "59-autoeq-in-use");
        ui_action(ACT_BACK);
        check(strcmp(ui_setting_row(), "AutoEQ: Test Phones") == 0, "Back: the AutoEQ row has its name");
        check(eq_saved(&ep) == 0 && ep.on && ep.preamp_hd <= -13 && ep.band[0].type == EQ_LOW_SHELF &&
                  ep.band[0].freq == 105 && ep.band[4].type == EQ_HIGH_SHELF && !eq_boosts(&ep, 44100) &&
                  !eq_boosts(&ep, 96000),
              "7 filters folded into 5 bands, saved, on, preamp leaves room");
        ui_draw();
        shot(out, "60-autoeq-loaded");
        ui_action(ACT_PREV);
        ui_action(ACT_PREV);
        check(strcmp(ui_setting_row(), "Equalizer: On") == 0, "loading turned the EQ on");
        for (int i = 0; i < 3; i++)
            ui_action(ACT_NEXT);              /* Preamp */
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_PREV);
        ui_action(ACT_PLAYPAUSE);             /* keep: 0.5 dB lower */
        ui_action(ACT_PREV);
        check(strcmp(ui_setting_row(), "AutoEQ: Pick file") == 0, "an edit after loading: no longer the profile");
        ui_action(ACT_PLAYPAUSE);
        check(strcmp(ui_setting_row(), "Test Phones: ") == 0, "the list opens on the last profile");
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_BACK);
        check(strcmp(ui_setting_row(), "AutoEQ: Test Phones") == 0, "loading it again brings its bands back");
        {   /* a name over 63 bytes: --ctl status names it as the profile list does, whole UTF-8 */
            char f3[1100], stem[80];
            memset(stem, 'A', 62);
            memcpy(stem + 62, "\xc3\xa9\xc3\xa9", 5);
            snprintf(f3, sizeof f3, "%s/%s ParametricEQ.txt", eqdir, stem);
            FILE *lf = fopen(f3, "w");
            fputs("Preamp: -2 dB\nFilter 1: ON PK Fc 1000 Hz Gain -2 dB Q 1\n", lf);
            fclose(lf);
            int nprof = ui_autoeq_count(), idx = -1;
            char nm[RC_NAME_MAX];
            for (int i = 0; i < nprof; i++)
                if (ui_autoeq_profile_name(i, nm, sizeof nm) == 0 && nm[0] == 'A')
                    idx = i;
            rc_state_t ls;
            memset(&ls, 0, sizeof ls);
            check(idx >= 0 && ui_autoeq_apply(idx) == 0, "long-named profile loads");
            ui_remote_state(&ls);
            size_t el = strlen(ls.eq_name);
            check(ls.eq_on && idx < ls.eq_listed && strcmp(ls.eq_name, ls.eq_list[idx]) == 0 &&
                      el > 0 && (unsigned char)ls.eq_name[el - 1] < 0x80,
                  "remote state: long EQ name same as its list entry, not cut inside a UTF-8 letter");
            unlink(f3);
            nprof = ui_autoeq_count();
            for (int i = 0; i < nprof; i++)
                if (ui_autoeq_profile_name(i, nm, sizeof nm) == 0 && strcmp(nm, "Test Phones") == 0)
                    (void)ui_autoeq_apply(i);
            check(strcmp(ui_autoeq_active_name(), "Test Phones") == 0, "Test Phones loaded again");
        }

        unlink(f1);
        unlink(f2);
        rmdir(eqdir);
        ui_init(root);
        set_open("Sound", "Equalizer");
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_NEXT);
        ui_action(ACT_NEXT);
        check(strcmp(ui_setting_row(), "AutoEQ: Test Phones") == 0, "after a restart: AutoEQ Test Phones");
        ui_action(ACT_PREV);
        ui_action(ACT_PREV);
        ui_action(ACT_PLAYPAUSE);             /* the switch: off */
        ui_action(ACT_NEXT);
        ui_action(ACT_NEXT);
        check(strcmp(ui_setting_row(), "AutoEQ: Pick file") == 0 && eq_saved(&ep) == 0 && !ep.on,
              "EQ off: the AutoEQ row no longer names it");
        ui_action(ACT_BACK);
        ui_action(ACT_BACK);
    }

    /* Crossfeed: Sound > Crossfeed, Off by default. A
     * left-only 100 Hz track: off, the right stays silent; High puts the
     * left's level less 6 dB in the right. */
    {
        const char *xff = getenv("XF_FILE");
        set_open("Sound", "Crossfeed");
        check(strcmp(ui_setting_row(), "Crossfeed: Off") == 0, "Equalizer: Crossfeed row, Off by default");
        if (xff) {
            engine_play(xff);
            sleep_ms(400);
            audio_host_peak_ch(0);
            audio_host_peak_ch(1);
            sleep_ms(400);
            int l0 = audio_host_peak_ch(0), r0 = audio_host_peak_ch(1);
            check(l0 > 1000 && r0 == 0 && !engine_xf_active(), "crossfeed off: the right stays silent");
            turn(-1);                         /* back from Off: High */
            check(strcmp(ui_setting_row(), "Crossfeed: High") == 0 && settings_load_int("crossfeed", 0) == 3,
                  "Crossfeed High saved");
            sleep_ms(300);
            audio_host_peak_ch(0);
            audio_host_peak_ch(1);
            sleep_ms(400);
            int l1 = audio_host_peak_ch(0), r1 = audio_host_peak_ch(1);
            char what[160];
            snprintf(what, sizeof what, "crossfeed High: right %d of left %d (about 0.5, -6 dB)", r1, l1);
            check(engine_xf_active() && l1 > 1000 && r1 > 0.45 * l1 && r1 < 0.55 * l1, what);
            ui_draw();
            shot(out, "61-crossfeed");
            turn(1);                          /* Off */
            sleep_ms(300);
            audio_host_peak_ch(1);
            sleep_ms(300);
            check(audio_host_peak_ch(1) == 0 && !engine_xf_active() && settings_load_int("crossfeed", 1) == 0,
                  "crossfeed back off: right silent again, bypassed");
            engine_halt();
            sleep_ms(300);
        }
        ui_action(ACT_BACK);
    }

    ui_index_wait();                          /* take the last ui_init's rescan before the clock runs */
    test_quick(out, one);
    test_map(out);
    test_screens(out, root);
    test_turn(out);
    test_go_home(one);
    test_strip(out, one);
    test_titles(out, root);
    test_trail(root);
    test_shortcuts(out, root);
    test_up_next(out, root);
    test_kept_list(out, root);
    test_let_go(root);
    test_style(out);
    test_contrast();

    /* Buttons: swap the volume keys in Now Playing; menus keep them. */
    set_open("Buttons", "Vol + key");
    turn(1);                                  /* Volume - */
    ui_action(ACT_NEXT);                      /* Vol - key */
    turn(-1);                                 /* Volume + */
    check(settings_load_int("key_volup", 3) == 4 && settings_load_int("key_voldown", 4) == 3,
          "volume keys swapped and saved");
    ui_draw();
    shot(out, "42-buttons");
    int v0 = engine_volume();
    ui_action(ACT_VOL_UP);
    check(engine_volume() == v0 + 1, "a menu keeps the printed volume keys");
    ui_action(ACT_VOL_DOWN);
    ui_browse(one);
    ui_action(ACT_PLAYPAUSE);                 /* Now Playing */
    sleep_ms(200);
    v0 = engine_volume();
    ui_action(ACT_VOL_UP);
    check(engine_volume() == v0 - 1, "Now Playing: Vol + key turns it down");
    ui_action(ACT_VOL_DOWN);
    check(engine_volume() == v0, "Now Playing: Vol - key turns it up");
    /* Prev key to Play/Pause: a press pauses, a held repeat does nothing. */
    set_open("Buttons", "Prev key");
    turn(-1);                                 /* Play/Pause */
    check(settings_load_int("key_prev", 1) == 0, "Prev key does Play/Pause, saved");
    ui_home(0);
    ui_action(ACT_PLAYPAUSE);                 /* the Now Playing card */
    ui_set_repeat(0);
    ui_action(ACT_PREV);
    sleep_ms(100);
    check(engine_state() == ENG_PAUSED, "Prev key pauses in Now Playing");
    ui_set_repeat(3);
    ui_action(ACT_PREV);
    sleep_ms(100);
    check(engine_state() == ENG_PAUSED, "a held repeat of that key does not toggle");
    ui_set_repeat(0);
    set_open("Buttons", "Reset keys");
    ui_action(ACT_PLAYPAUSE);
    check(settings_load_int("key_prev", 0) == 1 && settings_load_int("key_volup", 0) == 3 &&
              settings_load_int("key_voldown", 0) == 4,
          "Reset keys saves the default");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0, "Back from Buttons is Settings");
    ui_action(ACT_BACK);
    engine_halt();
    sleep_ms(100);

    /* Genres: from the tags, untagged files under "Unknown genre". The
     * rescan an earlier ui_init started is taken first. */
    ui_index_wait();
    ui_mark(960000);
    ui_tick(960000 + 3000);                   /* the Buttons toast goes */
    check(index_get()->n == 7, "a rescan reads the file put back after Delete");
    ui_home(14);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "genres") == 0 && strcmp(ui_cursor_name(), "Ambient") == 0,
          "Genres: opens, sorted, Ambient first");
    ui_draw();
    shot(out, "43-genres");
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Pop") == 0, "Genres: Pop second");
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Unknown genre") == 0, "Genres: untagged tracks");
    ui_action(ACT_PREV);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "tracks") == 0 && strcmp(ui_cursor_name(), "Duet") == 0,
          "a genre opens its tracks, in album order");
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Second Song") == 0, "Pop: the second track");
    ui_draw();
    shot(out, "44-genre-tracks");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "genres") == 0 && strcmp(ui_cursor_name(), "Pop") == 0,
          "Back from a genre's tracks is Genres");
    ui_action(ACT_BACK);

    /* Album artist: the Duets album shows its album artist; the Artists list
     * can be made from it (Duet's guests then drop out). */
    ui_home(3);
    ui_action(ACT_PLAYPAUSE);
    ui_draw();
    shot(out, "45-albums-albumartist");
    set_open("Settings", "Artists list");
    ui_action(ACT_PLAYPAUSE);
    check(settings_load_int("aa_list", 0) == 1, "Artists list: Album artist saved");
    ui_draw();
    shot(out, "46-settings-artists-list");
    ui_home(2);
    ui_action(ACT_PLAYPAUSE);
    int guest = 0, band = 0;
    for (int i = 0; i < 8; i++) {
        guest |= strcmp(ui_cursor_name(), "Guest") == 0;
        band |= strcmp(ui_cursor_name(), "Test Band") == 0;
        ui_action(ACT_NEXT);
    }
    check(band && !guest, "Album artist list: Test Band, no Guest");
    set_open("Settings", "Artists list");
    ui_action(ACT_PLAYPAUSE);
    check(settings_load_int("aa_list", 1) == 0, "Artists list: Track artist again");
    ui_home(2);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 8 && strcmp(ui_cursor_name(), "Guest") != 0; i++)
        ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Guest") == 0, "Track artist list: Guest is back");
    ui_action(ACT_BACK);

    /* Playlists: Album Two/Mix.m3u, a relative path with "\\" and one missing. */
    ui_home(15);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "playlists") == 0 && strcmp(ui_cursor_name(), "Mix.m3u") == 0,
          "Playlists: finds Mix.m3u");
    ui_draw();
    shot(out, "47-playlists");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "playlist") == 0 && strcmp(ui_cursor_name(), "01 Sine.flac") == 0,
          "a playlist opens its tracks in its order");
    ui_draw();
    shot(out, "48-playlist");
    ui_action(ACT_NEXT);
    check(strcmp(ui_cursor_name(), "Duet.flac") == 0, "the playlist's second track");
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    check(strcmp(ui_screen(), "now") == 0 && strstr(ui_now_path(), "Duet.flac") != NULL &&
              ui_playlist_len() == 2, "Play: the playlist (2 found) becomes the play list");
    engine_halt();
    sleep_ms(100);

    /* Lyrics: 01 Sine.lrc beside the track, in place of the spectrum. */
    ui_browse(one);
    ui_action(ACT_PLAYPAUSE);                 /* 01 Sine.flac */
    sleep_ms(200);
    quick_next("View");                       /* Show lyrics */
    check(settings_load_int("np_view", 0) == 1, "Show lyrics saved");
    engine_seek(200);
    sleep_ms(150);
    check(strcmp(ui_lyric_now(), "First line") == 0, "lyrics: the first line at 0.2 s");
    engine_seek(1700);
    sleep_ms(150);
    check(strcmp(ui_lyric_now(), "Second line here") == 0, "lyrics: the second line at 1.7 s");
    check(ui_wants_draw(), "a new lyric line asks for a redraw");
    ui_draw();
    shot(out, "49-lyrics");
    engine_seek(3300);
    sleep_ms(150);
    ui_draw();
    shot(out, "50-lyrics-wrap");
    ui_browse(one);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);                 /* 02 Tone.mp3: no lyrics */
    sleep_ms(200);
    check(ui_lyric_now()[0] == '\0', "a track with no lyrics has none");
    ui_draw();
    shot(out, "51-lyrics-none");

    /* Cover: Album One has cover.jpg (made by run_ui.sh), Album Two none,
     * Sơn Tùng M-TP a corrupt folder.jpg the decoder refuses. */
    quick_next("View");                       /* Show cover */
    check(settings_load_int("np_view", 0) == 2, "Show cover saved");
    check(ui_cover_wait() == COVER_OK, "Album One's cover.jpg decodes");
    ui_draw();
    shot(out, "52-cover");
    ui_browse(two_dir);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    check(ui_cover_wait() == COVER_NONE, "Album Two has no cover");
    ui_draw();
    shot(out, "53-cover-none");
    {
        char son[1024];
        snprintf(son, sizeof son, "%s/S\xc6\xa1n T\xc3\xb9ng M-TP", root);
        ui_browse(son);
        ui_action(ACT_PLAYPAUSE);
        sleep_ms(200);
        check(ui_cover_wait() == COVER_BAD, "a corrupt cover shows as unreadable");
        ui_draw();
        shot(out, "54-cover-bad");
    }
    /* Waves (from the meters), then the spectrum, on Sơn Tùng's 01 (a 550 Hz sine at 1/8 of
     * full scale, turned down by the test's volume). */
    quick_next("View");                       /* Show waves */
    check(settings_load_int("np_view", 0) == 3, "Show waves saved");
    {
        long vt = 3000000;
        ui_mark(vt);
        for (int i = 0; i < 4; i++) {
            sleep_ms(150);
            ui_tick(vt += 150);
            ui_draw();
        }
        int pl = ui_meter_db10(0, 1), pr = ui_meter_db10(1, 1), rl = ui_meter_db10(0, 0);
        char what[160];
        snprintf(what, sizeof what, "waves: peak L %.1f R %.1f dBFS, RMS L %.1f (a sine: RMS 3 dB under its peak)",
                 pl / 10.0, pr / 10.0, rl / 10.0);
        check(pl > -600 && pl < -100 && abs(pl - pr) <= 2 && pl - rl >= 20 && pl - rl <= 40 &&
                  !ui_meter_over(0) && !ui_meter_over(1),
              what);
        shot(out, "62-waves");
        quick_next("View");                       /* Focus */
        quick_next("View");                       /* Show spectrum */
        check(settings_load_int("np_view", 1) == 0, "Show spectrum saved");
        for (int i = 0; i < 4; i++) {
            sleep_ms(150);
            ui_tick(vt += 150);
            ui_draw();
        }
        int best = 0;
        for (int b = 1; b < 20; b++)
            if (ui_spec_level(b) > ui_spec_level(best))
                best = b;
        snprintf(what, sizeof what, "spectrum: the 550 Hz sine tops band 8 (420-595 Hz): level %d, band 3 %d",
                 ui_spec_level(8), ui_spec_level(3));
        check(best == 8 && ui_spec_level(8) > 20 && ui_spec_level(3) < ui_spec_level(8) - 30, what);
        shot(out, "63-spectrum-live");
        engine_toggle_pause();
        sleep_ms(100);
        ui_tick(vt += 150);
        ui_draw();
        check(ui_spec_level(8) == 0 && ui_meter_db10(0, 1) <= -1000, "paused: bars and meters drop");
    }
    engine_halt();
    sleep_ms(100);

    /* Audio-to-IR Blaster tool: 24-preset TV/Projector hex library out 3.5 mm jack. */
    {
        ui_ir_open();
        check(strcmp(ui_screen(), "ir") == 0, "IR Blaster tool screen opens");
        ui_draw();
        shot(out, "64-ir-blaster");
        check(ui_ir_set_cat(2) == 0 && ui_ir_cat() == 2 &&
              strcmp(ui_cursor_name(), "Epson Power") == 0,
              "IR Blaster switches library category to Projector (Epson Power)");
        (void)audio_host_peak_ch(0);
        (void)audio_host_peak_ch(1);
        check(ui_ir_set_rate(96000u) == 0, "IR Blaster switches to 96 kHz oversampled carrier");
        check(ui_ir_select(0) == 0 && strcmp(ui_cursor_name(), "LG TV Power") == 0,
              "IR Blaster selects LG TV Power preset");
        check(ui_ir_blast() == 0, "IR Blaster transmits 19 kHz stereo burst when stopped");
        int pk_l = audio_host_peak_ch(0), pk_r = audio_host_peak_ch(1);
        int ir_idx = -1;
        unsigned ir_r = 0, ir_n = 0, ir_fr = 0;
        ui_ir_status(&ir_idx, &ir_r, &ir_n, &ir_fr);
        check(pk_l > 25000 && pk_r > 25000 && ir_r == 96000u && ir_n == 1u && ir_fr > 5000u,
              "IR Blaster writes full-swing differential L/-R 19 kHz stereo PCM frames");
        ui_draw();
        shot(out, "65-ir-blaster-tx");
        check(ui_ir_sweep(2) >= 5, "IR Blaster TV-B-Gone sweeps all projector power codes");
        ui_action(ACT_BACK);
        check(strcmp(ui_screen(), "home") == 0, "Back leaves IR Blaster to Home");
    }

    /* Hardware-Lab Screens: Audio Modem, SigGen, 2FA Vault + QR, Hex/SHA-256, CUE + ReplayGain */
    {
        ui_modem_open();
        check(strcmp(ui_screen(), "modem") == 0, "Audio Modem screen opens");
        check(ui_modem_from_card() == 0 && ui_modem_count() == 1,
              "Audio Modem falls back to built-in default when /card/modem.txt is absent");
        {
            char mpath[1024];
            snprintf(mpath, sizeof mpath, "%s/modem.txt", root);
            FILE *mf = fopen(mpath, "w");
            if (mf) {
                fprintf(mf,
                    "# Audio Modem TX presets\n"
                    "Lab Ping | V1-PING-43131\n"
                    "Drop Key\tKEY=ALPHA-99\n");
                fclose(mf);
            }
            check(ui_modem_reload() == 2 && ui_modem_from_card() == 1,
                  "Audio Modem loads custom messages from /card/modem.txt");
            check(ui_modem_select(1) == 0, "Audio Modem selects second custom message");
            (void)audio_host_peak();
            check(ui_modem_tx() == 0, "Audio Modem streams FSK TX for selected card message");
            int midx = -1, mcnt = 0, mcard = 0;
            unsigned mtx = 0, mfr = 0;
            char mlbl[32] = "", mtxt[64] = "";
            ui_modem_status(&midx, &mcnt, &mcard, &mtx, &mfr, mlbl, sizeof mlbl, mtxt, sizeof mtxt);
            check(midx == 1 && mcnt == 2 && mcard == 1 && mtx == 1 && mfr > 0 &&
                  strcmp(mlbl, "Drop Key") == 0 && strcmp(mtxt, "KEY=ALPHA-99") == 0 &&
                  audio_host_peak() > 1000,
                  "Audio Modem reports TX counter, frames, selected payload, and real FSK audio");
            ui_draw();
            unlink(mpath);
            (void)ui_modem_reload();
        }
        ui_action(ACT_BACK);
        check(strcmp(ui_screen(), "home") == 0, "Back leaves Audio Modem to Home");

        ui_siggen_open();
        check(strcmp(ui_screen(), "siggen") == 0, "SigGen screen opens");
        check(ui_siggen_config(3, 1000u, 1, 2) == 0 && ui_siggen_burst() == 0,
              "SigGen emits 20Hz-20kHz inverted-phase stereo sweep burst");
        check(ui_siggen_config(0, 1000u, 0, 1) == 0 && ui_siggen_start() == 0 && ui_siggen_running() == 1,
              "SigGen continuous output starts on background thread");
        {
            struct timespec ts = { 0, 70000000L }; /* 70 ms (~3 chunks at 48 kHz) */
            nanosleep(&ts, NULL);
        }
        check(ui_siggen_config(1, 440u, 2, 2) == 0 && ui_siggen_running() == 1,
              "SigGen accepts live parameter updates while streaming");
        {
            int sw = -1, sinv = -1, slvl = -1;
            unsigned sf = 0, stx = 0, sfr = 0;
            ui_siggen_status(&sw, &sf, &sinv, &slvl, &stx, &sfr);
            check(sw == 1 && sf == 440u && sinv == 2 && slvl == 2 && sfr > 0 && audio_host_peak() > 1000,
                  "SigGen continuous stream emits real PCM frames");
        }
        ui_draw();
        shot(out, "66-siggen");
        ui_action(ACT_BACK);
        check(ui_siggen_running() == 0 && strcmp(ui_screen(), "home") == 0,
              "Back stops continuous SigGen and returns to Home");

        /* USB DAC: the pump itself is tests/test_usbdac.c; here, its screens. */
        {
            usbdac_info_t d;
            rc_cmd_t rc = {.verb = RC_TOGGLE};
            char err[64];
            memset(&d, 0, sizeof d);
            usbdac_sim(&d);
            ui_dac_open();
            ui_tick(t += 200);
            ui_draw();
            shot(out, "66b-dac-off");
            check(strcmp(ui_screen(), "dac") == 0, "USB DAC screen opens");
            ui_mark(t);
            ui_action(ACT_PLAYPAUSE);
            usbdac_get_info(&d);
            check(d.state == USBDAC_STARTING && engine_state() == ENG_STOPPED, "Play starts it, with the engine stopped");
            ui_draw();
            shot(out, "66c-dac-starting");
            d.state = USBDAC_FAILED;
            snprintf(d.msg, sizeof d.msg, "the USB controller did not bind");
            usbdac_sim(&d);
            ui_tick(t += 200);
            check(ui_wants_draw(), "a start that fails is drawn at once, not left on Starting");
            ui_draw();
            shot(out, "66d-dac-failed");
            d.state = USBDAC_WAITING;
            d.cable_ok = 1;
            d.msg[0] = 0;
            usbdac_sim(&d);
            ui_tick(t += 200);
            ui_draw();
            shot(out, "66e-dac-waiting");
            d.state = USBDAC_PLAYING;
            d.rate = 44100;
            d.bits = 24;
            d.ring_half = 1;
            d.level[0] = 16000;
            d.level[1] = 5200;
            usbdac_sim(&d);
            ui_tick(t += 200);
            ui_draw();
            shot(out, "66f-dac-playing");
            {
                static unsigned char loud[SCR_MAX], still[SCR_MAX];
                d.level[0] = d.level[1] = 0;
                usbdac_sim(&d);
                ui_draw();
                size_t n = screen_read(out, loud);
                d.silent = 1;
                usbdac_sim(&d);
                ui_tick(t += 200);
                check(ui_wants_draw(), "a computer that goes silent is drawn");
                ui_draw();
                shot(out, "66f2-dac-silent");
                check(n && screen_read(out, still) == n && memcmp(loud, still, n) != 0,
                      "and says so, not only with empty meters");
                d.silent = 0;
                d.level[0] = 16000;
                d.level[1] = 1200;
                usbdac_sim(&d);
            }
            int v = engine_volume();
            ui_mark(t);
            ui_action(ACT_VOL_DOWN);
            check(engine_volume() == v - 1, "the volume keys work in USB DAC mode");
            ui_action(ACT_VOL_UP);
            check(ui_remote(&rc, err, sizeof err) != 0, "no song from outside while the computer plays");
            ui_action(ACT_HOME);
            ui_tick(t += 3000);
            ui_draw();
            shot(out, "66g-dac-home");
            {
                static unsigned char a[SCR_MAX], b[SCR_MAX];
                size_t n = screen_read(out, a);
                usbdac_info_t low = d;
                low.level[0] = 1200;
                usbdac_sim(&low);
                ui_draw();
                check(n && screen_read(out, b) == n && memcmp(a, b, n) != 0, "Home shows how loud the computer is");
                usbdac_sim(&d);
            }
            usbdac_get_info(&d);
            check(d.state == USBDAC_PLAYING, "hold Back leaves it playing");
            ui_mark(t);
            check(ui_siggen_start() != 0 && strstr(ui_toast_text(), "USB DAC"), "a tone does not take the jack from it");
            ui_usb_open();
            check(strcmp(ui_screen(), "usb") != 0, "USB storage does not start under it");
            ui_dac_open();
            ui_action(ACT_BACK);
            usbdac_get_info(&d);
            check(d.state == USBDAC_OFF, "Back stops it");
            usbdac_sim(NULL);
        }
        check(strcmp(ui_screen(), "home") == 0, "Back leaves USB DAC to Home");

        /* BT DAC is the same page for a phone; its engine is tests/test_btdac.c. */
        {
            btdac_t b;
            btdac_init(&b);
            ui_btdac_sim(&b);
            ui_draw();
            shot(out, "66g1-btdac-off");
            b.state = BTD_READY;
            b.paired = 2;
            ui_btdac_sim(&b);
            ui_draw();
            shot(out, "66g2-btdac-ready");
            b.connected = 1;
            snprintf(b.name, sizeof b.name, "iPhone");
            snprintf(b.codec, sizeof b.codec, "AAC");
            b.rate = 44100;
            ui_btdac_sim(&b);
            ui_draw();
            shot(out, "66g3-btdac-on");
            snprintf(b.name, sizeof b.name, "Galaxy S24 Ultra của Huy");
            ui_btdac_sim(&b);
            ui_draw();
            shot(out, "66g4-btdac-long");
            btdac_init(&b);
            ui_btdac_sim(&b);
            ui_home(0);
        }

        /* A page comes in from its side, and is where it belongs 110 ms later. */
        {
            static unsigned char m0[SCR_MAX], m1[SCR_MAX];
            ui_home(0);
            ui_say("");
            ui_set_motion(1);
            ui_draw();
            ui_mark(t);
            ui_action(ACT_NEXT);
            ui_tick(t += 10);
            ui_mark(t);
            ui_action(ACT_PLAYPAUSE);
            ui_draw();
            size_t n = screen_read(out, m0), row = n / 320;
            check(ui_trans_shift() > 20, "a deeper page comes in from the right");
            shot(out, "66n-slide");
            ui_tick(t += 60);
            check(ui_wants_draw() && ui_trans_shift() > 0 && ui_trans_shift() < 20, "it slows down on the way");
            ui_tick(t += 60);
            ui_draw();
            check(ui_trans_shift() == 0, "and then stands still");
            (void)screen_read(out, m1);
            check(memcmp(m0, m1, 36 * row) == 0 && memcmp(m0 + 294 * row, m1 + 294 * row, 26 * row) == 0 &&
                  memcmp(m0 + 60 * row, m1 + 60 * row, 200 * row) != 0, "title and bottom bar stand still meanwhile");
            ui_mark(t);
            ui_action(ACT_BACK);
            ui_draw();
            check(ui_trans_shift() < -20, "Back: from the left");
            ui_tick(t += 500);
            ui_draw();
            ui_mark(t);
            ui_action(ACT_NEXT);
            ui_tick(t += 1);
            ui_draw();
            check(ui_glide(), "the mark goes to the next card, it does not jump");
            ui_tick(t += 40);
            ui_draw();
            shot(out, "66n2-glide-slide");
            ui_tick(t += 200);
            ui_draw();
            check(!ui_glide(), "and is there");
            size_t g = screen_read(out, m0);
            ui_set_motion(0);
            ui_draw();
            check(g && screen_read(out, m1) == g && memcmp(m0, m1, g) == 0, "the page then is the same as without");
            ui_set_motion(1);
            ui_set_motion(0);
            ui_tick(t += 500);
            ui_home(0);
        }

        /* Scripts, Recover files and the safe: their own work is in tests of their own. */
        {
            char d[1024], f[1100];
            rv_source_t stick = {"/dev/sda", "SanDisk Ultra", 32010928128ull};
            rv_info_t ri = {RV_RUNNING, 9800000000ull, 32010928128ull, {41, 6, 3, 9, 4}, 7, 0, "0063.jpg, 3.1 MB", ""};
            set_open("Deck", "Scripts");
            ui_action(ACT_PLAYPAUSE);
            check(strcmp(ui_screen(), "scripts") == 0, "Scripts opens");
            ui_say("");
            ui_draw();
            shot(out, "66o-scripts-none");
            ui_action(ACT_BACK);
            snprintf(d, sizeof d, "%s/deck", root);
            mkdir(d, 0755);
            snprintf(f, sizeof f, "%s/home.sh", d);
            put_line(f, "# name: Who is home\n# about: Every machine on this Wi-Fi\necho 'Nhà trọ: 3 máy'; for i in 1 2 3; do echo \"192.168.1.$i  on\"; done\n");
            snprintf(f, sizeof f, "%s/x.sh", d);
            put_line(f, "exit 2\n");
            ui_action(ACT_PLAYPAUSE);
            ui_draw();
            shot(out, "66p-scripts");
            check(strcmp(ui_cursor_name(), "Who is home") == 0, "a script goes by the name it gives itself");
            ui_action(ACT_PLAYPAUSE);
            for (int k = 0; k < 100 && deck_state(NULL, NULL) == DK_RUNNING; k++)
                usleep(20000);
            ui_tick(t += 1000);
            ui_draw();
            shot(out, "66q-script-ran");
            check(deck_state(NULL, NULL) == DK_DONE && deck_lines() == 4, "Play runs it, its words are on the screen");
            ui_action(ACT_BACK);
            check(strcmp(ui_screen(), "scripts") == 0, "Back: the list again");
            ui_action(ACT_BACK);
            snprintf(f, sizeof f, "%s/home.sh", d), unlink(f);
            snprintf(f, sizeof f, "%s/x.sh", d), unlink(f);
            rmdir(d);

            /* A script that types stands in the same list; its page is the one that makes the V1 a keyboard. */
            snprintf(d, sizeof d, "%s/ducky-examples", root);
            mkdir(d, 0755);
            put_file(root, "ducky-examples/b-notes.txt", "STRING hello\n");
            put_file(root, "ducky-examples/a-lock.txt", "GUI l\n");
            set_open("Deck", "Scripts");
            ui_action(ACT_PLAYPAUSE);
            ui_say("");
            ui_draw();
            shot(out, "66w-scripts-typed");
            check(strcmp(ui_cursor_name(), "a-lock.txt") == 0, "scripts that type are in the list, by name");
            ui_action(ACT_NEXT);
            ui_action(ACT_PLAYPAUSE);
            ui_draw();
            shot(out, "66w-typed-page");
            check(strcmp(ui_screen(), "scripts") != 0 && strcmp(ui_screen(), "group") != 0, "Play opens it, nothing is typed yet");
            ui_action(ACT_BACK);
            check(strcmp(ui_screen(), "scripts") == 0 && strcmp(ui_cursor_name(), "b-notes.txt") == 0, "Back: the list, on that script");
            ui_action(ACT_BACK);
            check(strcmp(ui_screen(), "group") == 0 && row_is("Scripts"), "Back: Programs, on Scripts");
            snprintf(f, sizeof f, "%s/b-notes.txt", d), unlink(f);
            snprintf(f, sizeof f, "%s/a-lock.txt", d), unlink(f);
            rmdir(d);

            set_open("Deck", "Recover files");
            ui_action(ACT_PLAYPAUSE);
            check(strcmp(ui_screen(), "recover") == 0, "Recover files opens");
            recui_show(NULL, 0, &(rv_info_t){0});
            ui_draw();
            shot(out, "66r-recover-none");
            recui_show(&stick, 1, NULL);
            ui_draw();
            shot(out, "66s-recover-stick");
            recui_show(&stick, 1, &ri);
            ui_draw();
            shot(out, "66t-recover-runs");
            ui_action(ACT_HOME);
            ui_tick(t += 1000);
            ui_draw();
            shot(out, "66u-home-busy");
            ri.state = RV_DONE, ri.done = ri.total;
            recui_show(&stick, 1, &ri);
            set_open("Deck", "Recover files");
            ui_action(ACT_PLAYPAUSE);
            ui_say("");
            ui_draw();
            shot(out, "66v-recover-done");
            recui_show(NULL, 0, NULL);
            ui_action(ACT_BACK);

            /* A login from the card, kept on the V1. */
            snprintf(f, sizeof f, "%s/logins.txt", root);
            put_line(f, "Lab | an | s3cret | JBSWY3DPEHPK3PXP | ssh an@lab{enter};{pass}{enter};{code}{enter}\nMail | me@example.com | pw12345\n");
            ui_vault_set_clock_override(1, 1750000000);
            ui_vault_open();
            ui_tick(t += 100);
            ui_say("");
            ui_draw();
            shot(out, "66w-login");
            check(ui_vault_count() == 2 && uk_state() == UK_READY, "logins.txt is read, the keyboard gets ready");
            int sent = uk_sent();
            ui_mark(t);
            ui_action(ACT_PLAYPAUSE);
            check(uk_sent() - sent == 11, "Play types the first step: the command and Enter");
            ui_action(ACT_PLAYPAUSE);
            ui_action(ACT_PLAYPAUSE);
            check(uk_sent() - sent == 11 + 7 + 7, "then the password, then the code");
            ui_vault_set_clock_override(1, 1750000000 / 30 * 30 + 28);
            ui_action(ACT_PLAYPAUSE), ui_action(ACT_PLAYPAUSE);
            sent = uk_sent();
            ui_action(ACT_PLAYPAUSE);
            check(uk_sent() == sent, "a code with 2 s left is not typed");
            ui_vault_set_clock_override(1, 1750000000 / 30 * 30 + 31);
            ui_tick(t += 100);
            check(uk_sent() - sent == 7, "the next one is, by itself");
            ui_action(ACT_PLAY_HOLD);
            check(ui_menu_open(), "hold Play: what else it does");
            ui_draw();
            shot(out, "66x0-vault-menu");
            ui_action(ACT_NEXT);
            ui_action(ACT_PLAYPAUSE);
            check(!ui_menu_open() && safe_count() == 2 && safe_exists(), "Keep them on the V1: they are, with nothing to remember");
            ui_say("");
            ui_draw();
            shot(out, "66z-logins-kept");
            unlink(f);
            safe_forget();                     /* as after a restart */
            check(ui_vault_reload() == 2 && ui_vault_from_card(), "the card's file is gone, a restart later they are here");

            /* A passkey: made, used, taken away again, by a site that asks over the cable. */
            static uint8_t a[CTAP_MSG];
            static const uint8_t mk[] = "\x01\xa4\x01\x58\x20" "0123456789abcdef0123456789abcdef"
                "\x02\xa1\x62id\x6agoogle.com" "\x03\xa2\x62id\x43xyz\x64name\x6e" "an@example.com"
                "\x04\x81\xa2\x63" "alg\x26\x64type\x6apublic-key";
            static const uint8_t lg[] = "\x02\xa2\x01\x6agoogle.com" "\x02\x58\x20" "0123456789abcdef0123456789abcdef";
            size_t an = 0;
            ui_action(ACT_BACK);
            set_open("Deck", "Passkey");
            ui_action(ACT_PLAYPAUSE);
            ui_say("");
            ui_tick(t += 100);
            ui_draw();
            shot(out, "66zc-passkey-none");
            check(strcmp(ui_screen(), "passkey") == 0, "Passkey opens, no question asked");
            ui_home(0);
#define SOON(c) for (int k = 0; k < 400 && !(c); k++) usleep(5000), ui_tick(t += 5)
            passkey_sim(mk, sizeof mk - 1);
            SOON(passkey_asked());
            check(strcmp(ui_screen(), "passkey") == 0 && strcmp(ui_cursor_name(), "google.com") == 0, "a site asks: its name comes up, from Home too");
            ui_mark(t += 100);
            ui_action(ACT_PLAYPAUSE);
            check(passkey_asked(), "a Play that was already on its way is not a yes");
            ui_draw();
            shot(out, "66zd-passkey-make");
            ui_mark(t += 1000);
            ui_action(ACT_PLAYPAUSE);
            SOON(passkey_sim_answer(a, &an));
            check(an > 100 && a[0] == 0 && passkey_count() == 1 && ui_vault_reload() == 2, "Play makes it, beside the logins");
            passkey_sim(lg, sizeof lg - 1);
            SOON(passkey_asked());
            ui_say("");
            ui_draw();
            shot(out, "66ze-passkey-login");
            ui_mark(t += 1000);
            ui_action(ACT_PLAYPAUSE);
            an = 0;
            SOON(passkey_sim_answer(a, &an));
            check(an > 100 && a[0] == 0, "and logs in with it");
            passkey_sim(lg, sizeof lg - 1);
            SOON(passkey_asked());
            ui_tick(t += 400000);
            ui_say("");
            check(ui_wants_draw(), "the screen stays lit while a site asks");
            ui_mark(t);                        /* as every real key does: else the light may go before the next one */
            ui_action(ACT_BACK);
            SOON(passkey_sim_answer(a, &an));
            check(an == 1 && a[0] == 0x27 && strcmp(ui_screen(), "passkey") == 0, "Back is no");
            ui_say("");
            ui_mark(t);
            ui_action(ACT_PLAYPAUSE);
            {
                const char *hint = passkey_say();
                check(hint && strstr(hint, "on the site"), "Play on a passkey says where a login begins");
            }
            ui_say("");
            ui_draw();
            shot(out, "66zf-passkeys");
            safe_forget();
            passkey_sim(lg, sizeof lg - 1);
            SOON(passkey_asked());
            ui_mark(t += 1000);
            ui_action(ACT_PLAYPAUSE);
            an = 0;
            SOON(passkey_sim_answer(a, &an));
            check(an > 100 && a[0] == 0 && passkey_count() == 1, "after a restart: still in the file, and in");
            ui_action(ACT_PLAY_HOLD);
            ui_draw();
            shot(out, "66zh-passkey-menu");
            ui_action(ACT_PLAYPAUSE);
            check(ui_menu_open(), "removing one asks first");
            ui_action(ACT_PLAYPAUSE);
            check(passkey_count() == 1, "on Cancel");
            ui_action(ACT_PLAY_HOLD);
            ui_action(ACT_PLAYPAUSE);
            ui_action(ACT_PREV);
            ui_action(ACT_PLAYPAUSE);
            safe_forget();
            check(passkey_count() == 0 && safe_count() == 2, "yes: gone from the file too, the logins stay");
            passkey_sim(lg, sizeof lg - 1);
            SOON(passkey_asked());
            ui_mark(t += 1000);
            ui_action(ACT_PLAYPAUSE);
            SOON(passkey_sim_answer(a, &an));
            check(an == 1 && a[0] == 0x2e, "and no login with it any more");
            /* A file that does not open is left alone. */
            settings_path(f, sizeof f, "safe");
            put_line(f, "V1K1 something else");
            safe_forget();
            passkey_sim(mk, sizeof mk - 1);
            SOON(passkey_asked());
            ui_mark(t += 1000);
            ui_action(ACT_PLAYPAUSE);
            SOON(passkey_sim_answer(a, &an));
            check(an == 1 && a[0] == 0x28, "a damaged file: nothing is made, nothing written over it");
#undef SOON
            settings_path(f, sizeof f, "passkey_id");
            unlink(f);
            settings_path(f, sizeof f, "safe");
            unlink(f);
            safe_forget();
            ui_action(ACT_BACK);
            ui_vault_set_clock_override(0, 0);
            ui_vault_reload();
            ui_home(0);
        }

        /* A long folder: the letters stand at its right. */
        {
            char d[1024], f[1100];
            static const char *const w[] = {"Alley", "Bến cảng", "Chiều", "Dust", "Đêm", "Elm", "Harbor", "Khói", "Lake", "Mưa", "Night",
                                            "Rain", "Sông", "Tide", "Vale", "42 Streets", "Winter", "東京"};
            snprintf(d, sizeof d, "%s/A long one", root), mkdir(d, 0755);
            for (int i = 0; i < 54; i++) {
                snprintf(f, sizeof f, "%s/%s %d", d, w[i % 18], i / 18 + 1);
                mkdir(f, 0755);
                snprintf(f, sizeof f, "%s/%s %d/x.mp3", d, w[i % 18], i / 18 + 1);
                put_line(f, "");
            }
            ui_home(1);
            ui_action(ACT_PLAYPAUSE);          /* into a folder and up: the card is read again */
            ui_action(ACT_BACK);
            for (int i = 0; i < 9 && strcmp(ui_cursor_name(), "A long one"); i++)
                ui_action(ACT_NEXT);
            check(strcmp(ui_cursor_name(), "A long one") == 0, "the long folder is there");
            ui_action(ACT_PLAYPAUSE);
            for (int i = 0; i < 30; i++)
                ui_action(ACT_NEXT);
            ui_say("");
            ui_tick(t += 5000);
            ui_draw();
            shot(out, "5a-long-list");
            for (int i = 0; i < 54; i++) {
                snprintf(f, sizeof f, "%s/%s %d/x.mp3", d, w[i % 18], i / 18 + 1), unlink(f);
                snprintf(f, sizeof f, "%s/%s %d", d, w[i % 18], i / 18 + 1), rmdir(f);
            }
            rmdir(d);
            ui_home(0);
        }

        /* Doom, played by a shell script; the live lab; the Wi-Fi by ear. */
        {
            char d[1024], f[1100], w[1100];
            snprintf(d, sizeof d, "%s/doom", root), mkdir(d, 0755);
            snprintf(f, sizeof f, "%s/fake", d);
            snprintf(w, sizeof w, "%s/doom1.wad", d);
            put_line(f, "#!/bin/sh\necho \"$1|$3|$4\"\nexit 0\n");
            chmod(f, 0755);
            setenv("PLAYER_DOOM", f, 1);
            set_open("Deck", "Doom");
            ui_action(ACT_PLAYPAUSE);
            check(strcmp(ui_screen(), "group") == 0 && strstr(ui_toast_text(), "doom1.wad in"), "Doom without its file: says where it goes");
            ui_draw();
            shot(out, "66zi-doom-nofile");
            put_line(w, "IWAD and more\n");
            ui_say("");
            ui_action(ACT_PLAYPAUSE);
            check(strcmp(ui_screen(), "group") == 0 && !ui_toast_text()[0], "Doom runs, ends, and the Deck is back");
            ui_tick(t += 1000);
            check(strcmp(ui_screen(), "group") == 0 && ui_wants_draw() >= 0, "and nothing switches off");
            put_line(f, "#!/bin/sh\nkill -SEGV $$\n");
            ui_action(ACT_PLAYPAUSE);
            check(strstr(ui_toast_text(), "memory") != NULL, "Doom falls over: the player says so and goes on");
            {
                volatile sig_atomic_t stop = 1;
                time_t was = time(NULL);
                put_line(f, "#!/bin/sh\nsleep 30\n");
                ui_set_stop(&stop);
                ui_action(ACT_PLAYPAUSE);
                check(time(NULL) - was < 4, "the player is told to end while Doom runs: both do");
                ui_set_stop(NULL);
            }
            unsetenv("PLAYER_DOOM");
            unlink(f), unlink(w), rmdir(d);

            unlink(LAB_RUN);
            set_open("Deck", "Live lab");
            ui_action(ACT_PLAYPAUSE);
            ui_say("");
            ui_draw();
            shot(out, "66zj-lab-wait");
            check(strcmp(ui_screen(), "lab") == 0, "Live lab opens and waits");
            mkdir(LAB_DIR, 0755);
            put_line(LAB_NAME, "balls\n");
            put_line(LAB_DIR "/n", "#!/bin/sh\necho 'balls: Play for ten more'; echo '20 balls'; echo 'Chữ có dấu: ổn'\n");
            chmod(LAB_DIR "/n", 0755), rename(LAB_DIR "/n", LAB_RUN);
            ui_tick(t += 500);
            ui_draw();
            shot(out, "66zk-lab-ran");
            check(strcmp(ui_screen(), "lab") == 0 && !ui_toast_text()[0], "a program from the Mac runs by itself");
            put_line(LAB_DIR "/n", "#!/bin/sh\necho 'about to fall'; kill -SEGV $$\n");
            chmod(LAB_DIR "/n", 0755), rename(LAB_DIR "/n", LAB_RUN);
            ui_tick(t += 500);
            ui_draw();
            shot(out, "66zl-lab-crash");
            unlink(LAB_RUN), unlink(LAB_NAME), unlink(LAB_LOG), rmdir(LAB_DIR);
            ui_action(ACT_BACK);

            ui_tick(t += 100);
            set_open("Deck", "Wi-Fi sound");
            ui_action(ACT_PLAYPAUSE);
            ui_say("");
            ui_draw();
            shot(out, "66zm-air-off");
            check(strcmp(ui_screen(), "air") == 0, "Wi-Fi sound opens; no radio here: says so");
            static const struct { int type, dir, rssi, who, every; const char *name; } tk[] = {
                {0x80, 0, -42, 1, 1, "Quan Ca Phe"}, {0x80, 0, -71, 2, 1, "Nhà trọ tầng 2"}, {0x08, 1, -50, 3, 7, NULL},
                {0x08, 1, -63, 4, 13, NULL}, {0x08, 2, -42, 1, 5, NULL}, {0x08, 1, -84, 5, 23, NULL}};
            for (int i = 0; i < 160; i++) {
                for (int k = 0; k < 6; k++) {
                    unsigned char b[90] = {(unsigned char)tk[k].type, (unsigned char)tk[k].dir, (unsigned char)tk[k].rssi, 0xff};
                    b[15] = (unsigned char)tk[k].who;
                    if (tk[k].name)
                        b[37] = (unsigned char)strlen(tk[k].name), memcpy(b + 38, tk[k].name, strlen(tk[k].name));
                    if ((i * 7 + k * 3) % tk[k].every == 0 || (tk[k].every > 1 && i % 40 < 8 && k != 5))
                        airui_sim(b, sizeof b, 300, t);
                }
                ui_tick(t += 50);
            }
            ui_draw();
            shot(out, "66zn-air");
            check(strcmp(ui_cursor_name(), "Quan Ca Phe") == 0, "the first one heard is first, by its name");
            ui_action(ACT_NEXT);
            ui_action(ACT_NEXT);
            ui_action(ACT_PLAYPAUSE);
            ui_draw();
            shot(out, "66zo-air-only");
            check(strncmp(ui_cursor_name(), "Device ", 7) == 0, "a device is called by its note");
            ui_action(ACT_BACK);
            ui_tick(t += 50);
            check(!airui_on() && strcmp(ui_screen(), "group") == 0, "Back lets go of the radio and the jack");
            ui_home(0);
        }

        /* Throw to TV and Wake a PC: the network side is tests/test_throw.c. */
        {
            room_renderer_t tvs[2];
            room_wol_target_t pcs[3];
            memset(tvs, 0, sizeof tvs);
            memset(pcs, 0, sizeof pcs);
            snprintf(tvs[0].name, sizeof tvs[0].name, "Living room TV");
            snprintf(tvs[0].host, sizeof tvs[0].host, "192.168.1.40");
            snprintf(tvs[1].name, sizeof tvs[1].name, "Loa phòng ngủ");
            snprintf(tvs[1].host, sizeof tvs[1].host, "192.168.1.41");
            tvs[0].has_avt = tvs[0].has_rc = tvs[1].has_avt = 1;
            tvs[0].volume = 35;
            tvs[1].volume = -1;
            set_open("Connect", "Throw to TV");
            ui_action(ACT_PLAYPAUSE);
            check(strcmp(ui_screen(), "throw") == 0, "Throw to TV opens");
            roomui_show(NULL, 0, 0);
            ui_say("");
            ui_draw();
            shot(out, "66h-throw-none");
            roomui_show(tvs, 2, 0);
            ui_draw();
            shot(out, "66i-throw-found");
            roomui_show(tvs, 2, 1);
            ui_draw();
            shot(out, "66j-throw-on");
            int v = engine_volume();
            ui_mark(t);
            ui_action(ACT_VOL_UP);
            check(engine_volume() == v, "on its page the volume keys are the TV's");
            ui_action(ACT_BACK);
            check(strcmp(ui_screen(), "group") == 0 && throwui_on(), "Back leaves it playing there");
            ui_action(ACT_VOL_DOWN);
            check(engine_volume() == v - 1, "anywhere else they are the V1's");
            ui_action(ACT_VOL_UP);
            roomui_show(NULL, 0, 0);
            snprintf(pcs[0].name, sizeof pcs[0].name, "Desk PC");
            snprintf(pcs[0].ip, sizeof pcs[0].ip, "192.168.1.10");
            snprintf(pcs[1].name, sizeof pcs[1].name, "NAS");
            snprintf(pcs[1].ip, sizeof pcs[1].ip, "192.168.1.88");
            snprintf(pcs[2].name, sizeof pcs[2].name, "192.168.1.15");
            pcs[1].awake = pcs[2].awake = 1;
            set_open("Deck", "Wake a PC");
            ui_action(ACT_PLAYPAUSE);
            check(strcmp(ui_screen(), "wake") == 0, "Wake a PC opens");
            usleep(50000);
            roomui_show_wake(pcs, 0, 0);
            ui_say("");
            ui_draw();
            shot(out, "66k-wake-none");
            roomui_show_wake(pcs, 2, 3);
            ui_draw();
            shot(out, "66l-wake");
            ui_action(ACT_PLAY_HOLD);
            ui_draw();
            shot(out, "66m-wake-forget");
            ui_action(ACT_BACK);
            check(strcmp(ui_screen(), "wake") == 0, "Back takes the question back, not the page");
            ui_action(ACT_BACK);
            check(strcmp(ui_screen(), "group") == 0, "Back leaves Wake a PC");
            roomui_show_wake(pcs, 0, 0);
            ui_home(0);
        }

        ui_vault_open();
        check(strcmp(ui_screen(), "vault") == 0, "2FA Vault screen opens");
        check(ui_vault_from_card() == 0 && ui_vault_count() == 3,
              "2FA Vault falls back to 3 demo entries when /card/vault.txt is absent");
        int v_idx = -1, v_qr = -1, v_code = -1, v_rem = -1;
        ui_vault_status(&v_idx, &v_qr, &v_code, &v_rem, NULL, 0, NULL, 0);
        check(ui_vault_clock_synced() == 1 && v_code >= 0 && v_code < 1000000 && v_rem >= 1 && v_rem <= 30,
              "2FA Vault computes valid 6-digit RFC 6238 TOTP and countdown");
        ui_draw();
        shot(out, "67-vault-totp");

        /* Unsynced clock warning */
        ui_vault_set_clock_override(1, 1000LL);
        ui_vault_status(&v_idx, &v_qr, &v_code, &v_rem, NULL, 0, NULL, 0);
        check(ui_vault_clock_synced() == 0 && v_code == -1 && v_rem == 0,
              "2FA Vault flags unsynced clock and suppresses bogus TOTP");
        ui_draw();
        shot(out, "67b-vault-unsync");
        ui_vault_set_clock_override(0, 0);

        /* Load real entries from <root>/vault.txt (>3 entries to verify sliding window) */
        char vault_path[1024];
        snprintf(vault_path, sizeof vault_path, "%s/vault.txt", root);
        FILE *vf = fopen(vault_path, "w");
        if (vf) {
            fprintf(vf,
                "# V1 card vault\n"
                "CardKey1 | GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ | RFC Test\n"
                "CardKey2 | JBSWY3DPEHPK3PXP | Lab\n"
                "CardKey3 | MFRGGZDFMZTWQ2LK | VPN\n"
                "otpauth://totp/CardKey4?secret=JBSWY3DPEHPK3PXP&issuer=AutoURI\n");
            fclose(vf);
        }
        check(ui_vault_reload() == 4 && ui_vault_from_card() == 1 && ui_vault_count() == 4,
              "2FA Vault loads 4 entries from /card/vault.txt");
        char vlbl[40] = "";
        check(ui_vault_select(3) == 0, "2FA Vault selects 4th card entry");
        ui_vault_status(&v_idx, &v_qr, &v_code, &v_rem, vlbl, sizeof vlbl, NULL, 0);
        check(v_idx == 3 && strcmp(vlbl, "CardKey4") == 0,
              "2FA Vault displays otpauth:// card entry in sliding list");
        ui_draw();
        shot(out, "67c-vault-card");

        /* QR mode with widened 20px (5-module) pure-white quiet zone */
        check(ui_vault_select(0) == 0 && ui_vault_set_qr(1) == 0,
              "2FA Vault toggles 29x29 QR mode");
        ui_draw();
        shot(out, "68-vault-qr");
        {
            char qr_raw[1024];
            snprintf(qr_raw, sizeof qr_raw, "%s/68-vault-qr.raw", out);
            FILE *qf = fopen(qr_raw, "rb");
            int quiet_white_ok = 0;
            if (qf) {
                uint16_t *fb = malloc(240u * 320u * sizeof(uint16_t));
                if (fb && fread(fb, sizeof(uint16_t), 240u * 320u, qf) == 240u * 320u) {
                    /* Box is x=42..197, y=62..217 (156x156), quiet=20px on all 4 sides */
                    quiet_white_ok = 1;
                    for (int y = 62; y < 82; y++)
                        for (int x = 42; x < 198; x++)
                            if (fb[y * 240 + x] != 0xFFFFu) quiet_white_ok = 0;
                    for (int y = 198; y < 218; y++)
                        for (int x = 42; x < 198; x++)
                            if (fb[y * 240 + x] != 0xFFFFu) quiet_white_ok = 0;
                    for (int y = 62; y < 218; y++) {
                        for (int x = 42; x < 62; x++)
                            if (fb[y * 240 + x] != 0xFFFFu) quiet_white_ok = 0;
                        for (int x = 178; x < 198; x++)
                            if (fb[y * 240 + x] != 0xFFFFu) quiet_white_ok = 0;
                    }
                    /* Verify top-left finder corner module (0,0) is dark at (62,82) */
                    if (fb[82 * 240 + 62] != 0x0000u)
                        quiet_white_ok = 0;
                }
                free(fb);
                fclose(qf);
            }
            check(quiet_white_ok, "2FA Vault QR renders clean 20px (5-module) white quiet zone");
        }
        (void)ui_vault_set_qr(0);
        unlink(vault_path);
        (void)ui_vault_reload();
        ui_action(ACT_BACK);
        check(strcmp(ui_screen(), "home") == 0, "Back leaves 2FA Vault to Home");

        char small[1024];
        snprintf(small, sizeof small, "%s/readme.txt", root);
        ui_file_open(small);
        check(strcmp(ui_screen(), "hex") == 0 && strlen(ui_file_sha()) == 64 && !ui_file_busy(),
              "File: a small one is added up at once");
        ui_draw();
        shot(out, "70-text");
        ui_action(ACT_PLAYPAUSE);
        ui_draw();
        shot(out, "70-hex-sha");
        ui_action(ACT_BACK);
        check(strcmp(ui_screen(), "storage") == 0, "File: Back is Card");

        {   /* Words are shown as words: pages, and the way back over them. */
            char lp[1024];
            snprintf(lp, sizeof lp, "%s/long.txt", root);
            FILE *lf = fopen(lp, "wb");
            for (int i = 1; lf && i <= 60; i++)
                fprintf(lf, i % 7 ? "Line %d\r\n" : "Line %d is a long one, so it goes on over the edge: Nơi này có anh\n", i);
            if (lf)
                fclose(lf);
            ui_file_open(lp);
            uint32_t p1, p2, p3, back;
            ui_draw();
            p1 = screen_sum();
            shot(out, "70-text-long");
            ui_action(ACT_NEXT);
            ui_draw();
            p2 = screen_sum();
            for (int i = 0; i < 30; i++)
                ui_action(ACT_NEXT);
            ui_draw();
            p3 = screen_sum();
            shot(out, "70-text-end");
            ui_action(ACT_NEXT);
            ui_draw();
            check(p1 != p2 && p2 != p3 && p3 == screen_sum(), "File: Next turns the page and stops at the end");
            for (int i = 0; i < 30; i++)
                ui_action(ACT_PREV);
            ui_draw();
            back = screen_sum();
            check(back == p1, "File: Prev goes back over the same pages");
            unlink(lp);
        }
        {   /* A song in Card starts, as everywhere; hold Play has its bytes. */
            ui_home(32);
            ui_action(ACT_PLAYPAUSE);
            sys_open("Card");
            for (int i = 0; i < 40 && strcmp(ui_cursor_name(), "Album One") != 0; i++)
                ui_action(ACT_NEXT);
            ui_action(ACT_PLAYPAUSE);
            ui_draw();
            shot(out, "37-v1-card-in");
            ui_action(ACT_PLAY_HOLD);
            check(strcmp(ui_screen(), "storage") == 0, "Card: hold Play opens Card Actions");
            ui_action(ACT_PLAYPAUSE);         /* Open / inspect */
            check(strcmp(ui_screen(), "hex") == 0, "Card: hold Play on a song has its bytes");
            ui_action(ACT_BACK);
            ui_action(ACT_PLAYPAUSE);
            sleep_ms(200);
            check(strcmp(ui_screen(), "now") == 0 && engine_state() == ENG_PLAYING && ui_playlist_len() == 2,
                  "Card: Play on a song starts it, with its folder");
            engine_halt();
        }

        /* Verify Hex Viewer streams full >4 MiB file without 4 MiB truncation */
        {
            char big_path[1024];
            snprintf(big_path, sizeof big_path, "%s/big_5mib.bin", root);
            FILE *bf = fopen(big_path, "wb");
            if (bf) {
                uint8_t blk_a[4096], blk_b[4096];
                memset(blk_a, 'A', sizeof blk_a);
                memset(blk_b, 'B', sizeof blk_b);
                for (int i = 0; i < 1024; i++)
                    fwrite(blk_a, 1, sizeof blk_a, bf);
                for (int i = 0; i < 256; i++)
                    fwrite(blk_b, 1, sizeof blk_b, bf);
                fclose(bf);
            }
            char exp_big[65] = "", exp_4m[65] = "";
            (void)v1_sha256_file_hex(big_path, exp_big);
            {
                v1_sha256_ctx_t c4;
                uint8_t blk_a[4096];
                memset(blk_a, 'A', sizeof blk_a);
                v1_sha256_init(&c4);
                for (int i = 0; i < 1024; i++)
                    v1_sha256_update(&c4, blk_a, sizeof blk_a);
                v1_sha256_final_hex(&c4, exp_4m);
            }
            char where[1024] = "";
            ui_home(32);
            ui_action(ACT_PLAYPAUSE);
            sys_open("Card");
            for (int i = 0; i < 40 && strcmp(ui_cursor_name(), "big_5mib.bin") != 0; i++)
                ui_action(ACT_NEXT);
            snprintf(where, sizeof where, "%s", ui_cursor_name());
            ui_action(ACT_PLAYPAUSE);
            check(strcmp(where, "big_5mib.bin") == 0 && strcmp(ui_screen(), "hex") == 0 && !ui_file_sha()[0] && !ui_file_busy(),
                  "File: Play in Card opens it; a big one waits to be asked");
            ui_action(ACT_NEXT);
            ui_draw();
            shot(out, "70-file-big");
            ui_action(ACT_PLAYPAUSE);
            int rounds = 0;
            long ft = 1;
            while (ui_file_busy() && rounds < 200) {
                ui_tick(ft++);
                if (++rounds == 20) {
                    ui_draw();
                    shot(out, "70-file-adding");
                }
            }
            check(rounds > 20 && strcmp(ui_file_sha(), exp_big) == 0 && strcmp(ui_file_sha(), exp_4m) != 0,
                  "File: added up piece by piece, all 5 MiB of it");
            ui_action(ACT_BACK);
            ui_tick(ft++);
            if (strcmp(ui_screen(), "storage") == 0 && strcmp(ui_cursor_name(), "big_5mib.bin") != 0)
                for (int i = 0; i < 40 && strcmp(ui_cursor_name(), "big_5mib.bin") != 0; i++)
                    ui_action(ACT_NEXT);
            ui_action(ACT_PLAYPAUSE);         /* open the file again */
            check(strcmp(ui_screen(), "hex") == 0, "File: Play opens it again");
            ui_action(ACT_PLAYPAUSE);         /* start the checksum */
            ui_tick(ft++);
            check(ui_file_busy(), "File: and again");
            ui_action(ACT_HOME);
            ui_tick(ft++);
            check(!ui_file_busy() && strcmp(ui_screen(), "home") == 0, "File: hold Power stops it");
            unlink(big_path);
        }

        /* ReplayGain API + CUE album splitting */
        ui_replaygain_set(2);
        check(ui_replaygain_get() == 2, "ReplayGain API sets Album mode");
        ui_replaygain_set(0);
        char cue_path[1024];
        snprintf(cue_path, sizeof cue_path, "%s/Album One/test_split.cue", root);
        FILE *cf = fopen(cue_path, "w");
        if (cf) {
            fprintf(cf,
                "PERFORMER \"Test Band\"\n"
                "TITLE \"Split Album\"\n"
                "FILE \"01 Sine.flac\" WAVE\n"
                "  TRACK 01 AUDIO\n"
                "    TITLE \"Part One\"\n"
                "    INDEX 01 00:00:00\n"
                "  TRACK 02 AUDIO\n"
                "    TITLE \"Part Two\"\n"
                "    INDEX 01 00:01:00\n"
                "  TRACK 03 AUDIO\n"
                "    TITLE \"Part Three\"\n"
                "    INDEX 01 00:03:00\n");
            fclose(cf);
        }
        check(ui_cue_open_path(cue_path) == 0 && strcmp(ui_screen(), "cue") == 0,
              "CUE Splitter opens single-file album .cue sheet");
        ui_draw();
        shot(out, "71-cue-split");
        check(ui_cue_play_track(0) == 0 && strcmp(ui_now_title(), "01. Part One") == 0,
              "CUE Splitter starts playback at chapter 1 with track title");
        long ct = 2500000;
        ui_mark(ct);
        for (int w = 0; w < 35 && engine_elapsed_ms() < 1150ULL; w++) {
            sleep_ms(50);
            ct += 50;
            ui_tick(ct);
        }
        int c_act = 0, c_nt = 0, c_cur = -1;
        char c_trk[64] = "";
        ui_cue_status(&c_act, &c_nt, &c_cur, NULL, 0, c_trk, sizeof c_trk);
        check(engine_state() == ENG_PLAYING && c_cur == 1 &&
              strcmp(c_trk, "Part Two") == 0 &&
              strcmp(ui_now_title(), "02. Part Two") == 0,
              "CUE live tracking updates title and cursor on chapter boundary crossing");
        /* Next skips from chapter 2 -> chapter 3 */
        ui_mark(ct);
        ui_action(ACT_NEXT);
        ct += SKIP_WAIT_TEST_MS;
        ui_tick(ct);
        sleep_ms(120);
        ui_cue_status(&c_act, &c_nt, &c_cur, NULL, 0, c_trk, sizeof c_trk);
        check(c_cur == 2 && strcmp(ui_now_title(), "03. Part Three") == 0 &&
              engine_elapsed_ms() >= 2800ULL,
              "CUE Next skip jumps to chapter 3 timestamp and title");
        /* Prev within 3s of chapter 3 start skips back to chapter 2 */
        ui_mark(ct);
        ui_action(ACT_PREV);
        ct += SKIP_WAIT_TEST_MS;
        ui_tick(ct);
        sleep_ms(120);
        ui_cue_status(&c_act, &c_nt, &c_cur, NULL, 0, c_trk, sizeof c_trk);
        check(c_cur == 1 && strcmp(ui_now_title(), "02. Part Two") == 0 &&
              engine_elapsed_ms() < 2800ULL,
              "CUE Prev skip jumps back to chapter 2");
        ui_draw();
        engine_halt();
        sleep_ms(100);
        unlink(cue_path);
        ui_action(ACT_BACK);

        /* One FILE per track: the end of one file starts the next track's file. */
        cf = fopen(cue_path, "w");
        if (cf) {
            fprintf(cf,
                "TITLE \"Split Files\"\n"
                "FILE \"01 Sine.flac\" WAVE\n"
                "  TRACK 01 AUDIO\n"
                "    TITLE \"Sine\"\n"
                "    INDEX 01 00:00:00\n"
                "FILE \"02 Tone.mp3\" MP3\n"
                "  TRACK 02 AUDIO\n"
                "    TITLE \"Tone\"\n"
                "    INDEX 01 00:00:00\n");
            fclose(cf);
        }
        check(ui_cue_open_path(cue_path) == 0 && ui_cue_play_track(0) == 0 &&
              strcmp(ui_now_title(), "01. Sine") == 0, "CUE with a FILE per track plays track 1 from its file");
        sleep_ms(150);
        ui_track_finished();                  /* the first file ended */
        sleep_ms(150);
        ui_cue_status(&c_act, &c_nt, &c_cur, NULL, 0, c_trk, sizeof c_trk);
        check(c_cur == 1 && strcmp(ui_now_title(), "02. Tone") == 0 && engine_state() == ENG_PLAYING &&
                  engine_elapsed_ms() < 1000ULL,
              "CUE with a FILE per track goes on with track 2's own file, from its start");
        engine_halt();
        sleep_ms(100);
        unlink(cue_path);
        ui_action(ACT_BACK);
    }

    /* If playing (2 h by default): music left playing on battery with
     * no key. This fake poweroff fails, so the keys must come back. */
    tf = fopen(poff, "w");
    fprintf(tf, "#!/bin/sh\ntouch '%s'\nexit 1\n", marker);
    fclose(tf);
    ui_set_battery(60, 0);
    set_open("Settings", "Auto off, music");
    ui_draw();
    shot(out, "33b-playidle");
    turn(1);                                  /* 2 h -> 3 h */
    check(settings_load_int("playidle", 0) == 3, "off if no key: 3 h saved");
    turn(-1);
    check(settings_load_int("playidle", 0) == 2, "off if no key: back to 2 h");
    ui_action(ACT_BACK);
    char song[1024];
    snprintf(song, sizeof song, "%s/Album One/01 Sine.flac", root);
    engine_play(song);
    sleep_ms(200);
    long p = t + 60000, h2 = 2 * 3600000L;
    ui_mark(p);
    ui_tick(p + h2 - 20000);
    check(!ui_powering_off() && access(marker, F_OK) != 0 && engine_state() == ENG_PLAYING,
          "no key for 2 h, 20 s before: a warning only");
    ui_draw();
    shot(out, "33c-playidle-warn");
    ui_mark(p + h2 - 10000);                  /* a key cancels */
    ui_tick(p + h2 + 1000);
    check(!ui_powering_off() && engine_state() == ENG_PLAYING, "a key starts the 2 h again");
    ui_set_battery(60, 1);
    ui_tick(p + 2 * h2 + 1000);
    check(access(marker, F_OK) != 0 && engine_state() == ENG_PLAYING,
          "on the charger: keeps playing");
    ui_set_battery(60, 0);
    ui_tick(p + 2 * h2 + 2000);
    for (int i = 0; i < 100 && engine_state() == ENG_PLAYING; i++)
        sleep_ms(10);                         /* its own thread stops the music */
    check(access(marker, F_OK) == 0 && engine_state() != ENG_PLAYING,
          "no key for 2 h on battery: stops and powers off");
    check(!ui_powering_off(), "a failed power off gives the keys back");
    sleep_ms(100);                            /* the engine thread stops */
    unlink(marker);

    /* Sleep timer 15 min, "After sleep: Power off" (the default): pauses,
     * warns 30 s, then powers off, even on the charger. A key in the 30 s
     * keeps it on, paused. */
    long q = p + 2 * h2 + 10000;
    check(settings_load_int("sleepoff", 1) == 1, "at sleep end: power off by default");
    engine_play(song);
    sleep_ms(200);
    ui_set_battery(60, 1);
    ui_mark(q);                               /* the screen on, so keys act */
    ui_tick(q);
    quick_to("Sleep timer: 15 min");
    ui_tick(q + 15 * 60000);
    sleep_ms(100);
    check(engine_state() == ENG_PAUSED && access(marker, F_OK) != 0,
          "sleep timer ends: paused, a warning first");
    ui_mark(q + 15 * 60000 + 5000);           /* a key */
    ui_tick(q + 15 * 60000 + 40000);
    check(access(marker, F_OK) != 0 && !ui_powering_off(), "a key at sleep end keeps it on");
    q += 20 * 60000;
    engine_toggle_pause();
    sleep_ms(100);
    ui_mark(q);                               /* the screen on, so keys act */
    ui_tick(q);
    quick_to("Sleep timer: 15 min");
    ui_tick(q + 15 * 60000);
    ui_tick(q + 15 * 60000 + 20000);
    check(access(marker, F_OK) != 0, "20 s after the sleep end: still the warning");
    ui_draw();
    shot(out, "39-sleep-off-warn");
    ui_tick(q + 15 * 60000 + 31000);
    check(access(marker, F_OK) == 0, "30 s after the sleep end: powers off (on the charger too)");
    check(!ui_powering_off(), "the failed power off gives the keys back");
    ui_set_battery(60, 0);
    sleep_ms(100);
    unlink(marker);
    tf = fopen(poff, "w");
    fprintf(tf, "#!/bin/sh\ntouch '%s'\n", marker);
    fclose(tf);
    t = p + 3 * h2;

    test_this_v1(out, &t);
    test_hold_tools(out, &t);
    test_own_eqs(root, out, &t);
    test_many(out, root);
    test_profiler_music(root, &t);
    test_borrow(root, &t);

    test_headphones(out, &t);
    test_battery(out, &t);
    test_radar(out, &t);
    test_profiler(out, &t);
    test_mac(out, &t);
    test_tags(out, &t);

    check(usb_opens(out, "usb-idle") == 1, "with nothing playing it opens the USB screen");

    snoop_page(out, &t);                      /* hours go by: after all that has a timer of its own */

    /* Auto power off: 10 min after the last key with nothing playing. */
    set_open("Settings", "Auto off");
    turn(1);
    check(settings_load_int("autooff", 0) == 1, "auto power off 10 min saved");
    ui_draw();
    shot(out, "32-autooff");
    ui_mark(t);
    ui_tick(t + 10 * 60000 - 20000);
    check(!ui_powering_off() && access(marker, F_OK) != 0, "20 s before: a warning only");
    ui_draw();
    shot(out, "33-autooff-warn");
    ui_mark(t + 10 * 60000 - 10000);          /* a key cancels */
    ui_tick(t + 10 * 60000 + 1000);
    check(!ui_powering_off(), "a key starts the 10 min again");
    ui_tick(t + 20 * 60000);
    check(ui_powering_off() && access(marker, F_OK) == 0, "10 min idle: powers off");
    {
        rc_cmd_t rc;
        char rerr[64];
        check(rc_parse("next", &rc, rerr, sizeof rerr) == 0 && ui_remote(&rc, rerr, sizeof rerr) == -1 &&
                  strcmp(rerr, "powering off") == 0,
              "remote refused while powering off");
    }
    test_boot(out, root);
    engine_shutdown();
    gfx_close();

    printf(fails ? "FAILED\n" : "PASS\n");
    return fails ? 1 : 0;
}
