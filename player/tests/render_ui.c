/* Host check of the UI: drives the screens with the same actions the keys
 * send, and writes each screen as raw RGB565 for tests/raw_to_png.py.
 * Usage: render_ui CARD_ROOT OUT_DIR */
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

static void sleep_ms(long ms)
{
    struct timespec ts = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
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

int main(int argc, char **argv)
{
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
    settings_set_dir(out);
    /* Pin the old defaults (Max volume Off, Volume at start Last used) that
     * these checks were written against; the new defaults are -12 / -24 dB. */
    settings_save_int("maxvol", 0);
    settings_save_int("bootvol", 0);
    if (engine_start(10) != 0)
        return 1;
    ui_splash("Reading the card\u2026");
    shot(out, "0-splash");
    ui_init(root);

    /* No card mounted at start (missing, or a filesystem the player cannot
     * mount): empty lists say so instead of "No music on the card". */
    ui_set_card_missing(1);
    check(strcmp(ui_library_empty_text(), "No card found") == 0,
          "with no card mounted the empty Library says No card found");
    ui_set_card_missing(0);
    check(strcmp(ui_library_empty_text(), "No card found") != 0,
          "with the card mounted the empty Library does not blame the card");

    /* 0. A start opens Home; nothing to resume yet, cursor on Library. */
    ui_draw();
    shot(out, "0-home");
    ui_action(ACT_PLAYPAUSE);                 /* Library: its group */
    check(strcmp(ui_screen(), "group") == 0, "Library opens its group");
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
    check(power_release(POWER_HOLD_MS) == ACT_BACK, "1 s Power hold is ACT_BACK");

    /* 7. Saved volume is written to the settings folder. */
    int saved = -1;
    check(settings_load_volume(&saved) == 0 && saved == 8, "volume 8 saved");

    engine_halt();
    sleep_ms(100);
    check(engine_state() == ENG_STOPPED, "halt stops playback");

    /* A fresh start reopens the folder of the last track, cursor on it. */
    char last[1024];
    check(settings_load_last(last, sizeof last) == 0, "last track saved");
    ui_init(root);
    const char *slash = strrchr(last, '/');
    check(slash && strncmp(ui_dir(), last, (size_t)(slash - last)) == 0 &&
              ui_dir()[slash - last] == '\0',
          "restart opens the last track's folder");
    check(slash && strcmp(ui_cursor_name(), slash + 1) == 0, "cursor on the last track");
    check(engine_state() == ENG_STOPPED, "restart does not start playback");

    /* A saved path outside the card root is ignored. */
    settings_save_last("/elsewhere/x.flac");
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
    ui_action(ACT_BACK);        /* to the root, cursor on the folder left (the last) */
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

    /* Back at the card root opens the Library group it came from. */
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0, "Back at the root opens the Library group");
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
    check(strcmp(ui_screen(), "group") == 0, "Back at the card root returns to the Library group");
    ui_home(8);                               /* Lists > Favourites */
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
    ui_mark(300000);
    ui_tick(300000 + 1000);                   /* the press does not skip later */
    check(engine_state() == ENG_PLAYING, "still playing after the seek");
    ui_draw();
    shot(out, "14-seek");

    /* Playback settings: shuffle and repeat are saved. */
    ui_action(ACT_BACK);                      /* to Favourites */
    ui_action(ACT_BACK);                      /* to the Lists group */
    ui_home(9);                               /* Settings > Playback */
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);                 /* Shuffle on */
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);                 /* Repeat All */
    ui_draw();
    shot(out, "15-playback");
    check(settings_load_int("shuffle", 0) == 1, "shuffle saved");
    check(settings_load_int("repeat", 0) == 1, "repeat All saved");
    ui_action(ACT_PLAYPAUSE);                 /* Repeat One */
    ui_action(ACT_PLAYPAUSE);                 /* Repeat Off, so the queue test ends */
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0, "Back from Playback returns to its group");
    ui_action(ACT_NEXT);                      /* Settings */
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);                 /* timeout 30 s -> 1 min */
    check(settings_load_int("timeout", 1) == 2, "screen timeout saved");
    ui_mark(400000);
    ui_tick(400000 + SCREEN_TIMEOUT_MS + 1);
    check(ui_wants_draw(), "1 min timeout: still on after 30 s");
    ui_draw();
    shot(out, "16-settings");

    /* Queue: from the library, "Add to queue" and "Play next". */
    ui_action(ACT_BACK);                      /* the Settings group */
    ui_action(ACT_BACK);                      /* Home, cursor on Settings */
    check(strcmp(ui_screen(), "home") == 0, "Back from a group opens Home");
    ui_action(ACT_NEXT);                      /* the Tools card */
    ui_action(ACT_NEXT);                      /* wraps to the Now Playing card */
    ui_action(ACT_NEXT);                      /* Library */
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAYPAUSE);                 /* the card root, cursor on the last folder */
    ui_action(ACT_NEXT);                      /* wraps to Album One */
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_NEXT);                      /* 02 Tone.mp3 */
    check(strcmp(ui_cursor_name(), "02 Tone.mp3") == 0, "in Album One on 02");
    menu_pick(1);
    check(ui_queue_len() == 1, "Add to queue");
    ui_action(ACT_PREV);                      /* 01 */
    menu_pick(0);
    check(ui_queue_len() == 2, "Play next");
    menu_pick(4);                             /* Show queue */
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
    ui_home(2);                               /* Library > Artists */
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
    check(strcmp(ui_cursor_name(), "All tracks") == 0, "an artist's albums start with All tracks");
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
    ui_home(3);                               /* Library > Albums */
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
    for (int i = 0; i < 3; i++)               /* A -> D */
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 17; i++)              /* D -> U */
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    check(ui_results() == 2, "typing DU finds Duet and the Duets album");
    ui_draw();
    shot(out, "29-search");
    for (int i = 0; i < 22; i++)              /* U -> A, then OK, then DEL (left of A) */
        ui_action(ACT_PREV);
    ui_action(ACT_PLAYPAUSE);                 /* DEL */
    check(ui_results() > 2, "DEL takes a letter off: D matches more");
    ui_search("tone band");
    check(ui_results() == 2, "every word must match (title or artist)");
    ui_search("zzzz");
    check(ui_results() == 0, "no match");
    ui_search("DU");
    ui_action(ACT_PLAY_HOLD);                 /* into the results */
    check(strcmp(ui_screen(), "search") == 0 && !ui_menu_open(), "hold on the letters opens the results");
    ui_draw();
    shot(out, "30-results");
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    check(engine_state() == ENG_PLAYING && ui_playlist_len() == 2, "a result plays, the results are the list");

    /* Recent and Most played: a track counts after half of it (2 s file). */
    char played[1024];
    snprintf(played, sizeof played, "%s", ui_now_path());
    int before_plays = ui_plays_of(played);
    sleep_ms(1300);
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
    shot(out, "33-group-library");
    ui_home(0);
    for (int i = 0; i < 3; i++)
        ui_action(ACT_NEXT);                  /* 03 Audio Lab card */
    ui_draw();
    shot(out, "33-home-cards");

    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "group") == 0,
          "the Audio Lab card opens the Audio Lab group");

    ui_home(28);                              /* Lists > Shuffle all */
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);
    check(strcmp(ui_screen(), "now") == 0 && engine_state() == ENG_PLAYING && ui_playlist_len() > 3,
          "Shuffle all under Lists plays every song");

    /* Settings, page 2: the Wi-Fi row opens the list; PLAY joins a WPA2 network to the password entry. */
    ui_home(10);                          /* the SETTINGS group, on Settings */
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 3; i++)
        ui_action(ACT_NEXT);                  /* Wi-Fi row (USB storage moved to Tools) */
    ui_draw();
    shot(out, "35-settings-page2");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "wifi") == 0, "Wi-Fi row opens the Wi-Fi list");
    wifi_test_add_ap("Nha Tro Xanh C-L2", "WPA2", -50);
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
    check(strcmp(ui_screen(), "settings") == 0, "Back from Wi-Fi returns to Settings");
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

    /* Delete: Play held in Now Playing, the last item, then a confirm that
     * starts on Cancel. */
    char gone[1024];
    snprintf(gone, sizeof gone, "%s", ui_now_path());
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_PREV);                      /* wraps to "Delete..." */
    ui_action(ACT_PLAYPAUSE);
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
        ui_action(ACT_PLAY_HOLD);
        ui_action(ACT_PREV);
        ui_action(ACT_PLAYPAUSE);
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
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_PREV);
    ui_action(ACT_PLAYPAUSE);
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

    /* USB storage: Settings > USB storage hands the card to a fake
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

    /* Key lock + USB storage RO toggle in Settings, then Tools > USB storage
     * hands the card to fake v1-usbdisk with --ro; eject brings it back. */
    char usb_dir[1024];
    snprintf(usb_dir, sizeof usb_dir, "%s", ui_dir());
    long t = 2000000;
    ui_home(10);                              /* Settings */
    ui_mark(t);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);                      /* Key lock */
    ui_action(ACT_PLAYPAUSE);
    check(settings_load_int("keylock", 1) == 0, "key lock off saved");
    ui_action(ACT_PLAYPAUSE);
    check(settings_load_int("keylock", 0) == 1, "key lock on saved");
    for (int i = 0; i < 6; i++)
        ui_action(ACT_NEXT);                  /* row 8: USB storage */
    check(strcmp(ui_setting_row(), "USB storage: Read/write") == 0,
          "Settings: USB storage row defaults to Read/write");
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_setting_row(), "USB storage: Read-only") == 0 &&
              ui_usb_get_ro() == 1 && settings_load_int("usb_ro", 0) == 1,
          "Settings: USB storage Read-only toggled and saved");
    unlink(rof);                              /* confirm v1-usbdisk writes ro=1 on export */
    ui_home(12);                              /* Tools > USB storage */
    ui_mark(t);
    ui_action(ACT_PLAYPAUSE);
    sleep_ms(200);                            /* the engine thread stops */
    check(strcmp(ui_screen(), "usb") == 0 && engine_state() == ENG_STOPPED,
          "Tools > USB storage stops playback and opens its screen");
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
    check(strcmp(ui_screen(), "home") == 0, "Eject on the computer gives the card back");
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
    ui_home(28);                              /* Lists > Shuffle all */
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
    ui_draw();
    shot(out, "31b-plug");
    ui_mark(t);
    ui_action(ACT_NEXT);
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
    ui_sim_plug(0);
    check(!ui_plug_shown(), "plug: the cable out closes it");
    ui_sim_plug(1);
    ui_action(ACT_NEXT);                      /* USB storage */
    ui_action(ACT_PLAYPAUSE);
    check(ui_plug_shown() && engine_state() == ENG_PLAYING,
          "plug: USB storage while playing asks once, music on");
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
    ui_mark(t);
    ui_sim_plug(0);
    ui_sim_plug(1);
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);                      /* USB DAC */
    check(strcmp(ui_plug_row(), "USB DAC") == 0, "plug: third row is USB DAC");
    ui_action(ACT_PLAYPAUSE);
    check(!ui_plug_shown() && strcmp(ui_screen(), "dac") == 0, "plug: USB DAC opens the DAC screen");
    ui_action(ACT_BACK);
    ui_browse(root);
    ui_sim_plug(0);
    ui_sim_plug(1);
    ui_action(ACT_PREV);                      /* Home */
    check(strcmp(ui_plug_row(), "Home") == 0, "plug: Prev wraps to Home");
    ui_action(ACT_PLAYPAUSE);
    check(!ui_plug_shown() && strcmp(ui_screen(), "home") == 0, "plug: Home goes to Home");
    ui_sim_plug(0);
    unsetenv("PLAYER_SYSROOT");

    /* ReplayGain (default Track; Album in Playback). */
    const char *rgf = getenv("RG_FILE");
    if (rgf) {
        engine_play(rgf);
        sleep_ms(300);
        check(engine_gain_cb() == -654, "ReplayGain: the track gain by default");
        ui_home(9);                           /* Playback */
        ui_action(ACT_PLAYPAUSE);
        for (int i = 0; i < 7; i++)
            ui_action(ACT_NEXT);              /* ReplayGain */
        ui_action(ACT_PLAYPAUSE);             /* Track -> Album */
        check(settings_load_int("replaygain", 1) == 2 && engine_gain_cb() == -800,
              "ReplayGain: Album saved and used");
        ui_draw();
        shot(out, "34-replaygain");
        ui_action(ACT_PLAYPAUSE);             /* Album -> Off */
        check(engine_gain_cb() == 0, "ReplayGain: Off");
        ui_action(ACT_BACK);
        engine_halt();
        sleep_ms(100);                        /* the engine thread stops */
    }
    /* Next folder: at the end of Album One (repeat off, shuffle off) the
     * player goes on to Album Two, gapless. */
    ui_home(9);                               /* Playback */
    ui_action(ACT_PLAYPAUSE);
    if (settings_load_int("shuffle", 0))
        ui_action(ACT_PLAYPAUSE);             /* Shuffle off */
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);                      /* Next folder */
    ui_action(ACT_PLAYPAUSE);
    check(settings_load_int("chain", 0) == 1 && settings_load_int("shuffle", 1) == 0,
          "next folder on saved (shuffle off)");
    for (int i = 0; i < 7; i++)
        ui_action(ACT_NEXT);                  /* row 9: the list scrolls */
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
        ui_action(ACT_PLAY_HOLD);
        ui_action(ACT_NEXT);
        ui_action(ACT_NEXT);                  /* Clear queue */
        ui_action(ACT_PLAYPAUSE);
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
    ui_home(9);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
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

    /* A-B repeat from the Now Playing menu, on the 5 s 01 Sine.flac. */
    ui_browse(one);
    ui_action(ACT_PLAYPAUSE);                 /* 01 Sine.flac */
    sleep_ms(300);
    check(strcmp(ui_screen(), "now") == 0 && strstr(ui_now_path(), "01 Sine") != NULL,
          "Now Playing for A-B");
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_PREV);
    ui_action(ACT_PREV);                      /* A-B repeat: set A */
    ui_action(ACT_PLAYPAUSE);
    unsigned long long a_ms = engine_elapsed_ms();
    sleep_ms(1300);
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_PREV);
    ui_action(ACT_PREV);                      /* A-B repeat: set B */
    ui_action(ACT_PLAYPAUSE);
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
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_PREV);
    ui_action(ACT_PREV);                      /* A-B repeat off */
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 25 && engine_elapsed_ms() <= a_ms + 1600; i++) {
        sleep_ms(100);
        ui_tick(951000);
    }
    check(engine_elapsed_ms() > a_ms + 1300, "A-B off: plays on past B");

    /* Max volume -6 dB: Vol+ stops at 18 of 20, and the cap is saved. */
    ui_home(9);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 8; i++)
        ui_action(ACT_NEXT);                  /* Max volume */
    ui_action(ACT_PLAYPAUSE);
    check(settings_load_int("maxvol", 0) == 1, "max volume -6 dB saved");
    int vol_before = engine_volume();
    for (int i = 0; i < 25; i++)
        ui_action(ACT_VOL_UP);
    check(engine_volume() == VOL_MAX - 2, "Vol+ stops at the max volume");
    ui_draw();
    shot(out, "38-maxvol");
    for (int i = 0; i < 4; i++)
        ui_action(ACT_PLAYPAUSE);             /* -12, -18, -24 dB, Off */
    check(settings_load_int("maxvol", 1) == 0 && engine_volume() == VOL_MAX - 8,
          "a lower cap turns the volume down; Off saved");
    while (engine_volume() > vol_before)
        ui_action(ACT_VOL_DOWN);
    ui_action(ACT_BACK);
    engine_halt();
    sleep_ms(100);

    /* Fade ramp: up from silence, down to silence, unity left alone. */
    {
        int16_t fb[2 * 200];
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
    ui_home(9);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 9; i++)
        ui_action(ACT_NEXT);                  /* Fade */
    ui_action(ACT_PLAYPAUSE);                 /* 0.3 s */
    ui_action(ACT_PLAYPAUSE);                 /* 0.6 s */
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
    ui_home(9);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 9; i++)
        ui_action(ACT_NEXT);
    for (int i = 0; i < 3; i++)
        ui_action(ACT_PLAYPAUSE);             /* 1 s, 2 s, Off */
    check(settings_load_int("fade", 1) == 0, "fade off saved");
    ui_action(ACT_BACK);

    /* Balance: Play on the row edits it, Next moves the sound right. */
    ui_home(9);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 10; i++)
        ui_action(ACT_NEXT);                  /* Balance */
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
    check(settings_load_int("balance", 0) == -BAL_MAX_HD && strcmp(ui_screen(), "settings") == 0,
          "Back leaves the edit, keeps the value, stays on the page");
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < BAL_MAX_HD; i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    check(engine_balance() == 0 && settings_load_int("balance", 1) == 0, "balance back to centre");

    /* Volume at start: -24 dB is used at the next start, whatever was saved. */
    ui_action(ACT_NEXT);                      /* Volume at start */
    for (int i = 0; i < 3; i++)
        ui_action(ACT_PLAYPAUSE);             /* -12, -18, -24 dB */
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

    /* Equalizer: Playback > Equalizer (the last row) opens its page. */
    {
        eq_params_t ep;
        ui_home(9);
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_PREV);                  /* wraps to the last row */
        check(strcmp(ui_setting_row(), "Equalizer: Off") == 0, "Playback: Equalizer row, Off at first");
        ui_action(ACT_PLAYPAUSE);
        check(strcmp(ui_setting_row(), "Equalizer: Off") == 0, "Play opens the EQ page on its switch");
        ui_mark(2100000);                     /* past the A-B test's clock (t = 2000000) */
        ui_tick(2100000 + 3000);              /* so the A-B toast goes */
        ui_draw();
        shot(out, "55-eq");
        ui_action(ACT_NEXT);                  /* Preset */
        ui_action(ACT_PLAYPAUSE);             /* Flat -> Bass */
        check(strcmp(ui_setting_row(), "Preset: Bass") == 0, "Preset: Flat -> Bass");
        check(eq_saved(&ep) == 0 && ep.on && eq_preset_of(&ep) == 1, "Bass saved, and picking it turned the EQ on");
        for (int i = 0; i < EQ_N_PRESETS - 1; i++)
            ui_action(ACT_PLAYPAUSE);         /* ... Warm, then Flat (no Custom yet) */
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
        ui_home(9);
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_PREV);
        ui_action(ACT_PLAYPAUSE);             /* EQ page */
        for (int i = 0; i < 4; i++)
            ui_action(ACT_NEXT);              /* Band 1 */
        check(strcmp(ui_setting_row(), "Band 1: Low 100 0.0") == 0, "Band 1 row: low shelf 100 Hz, 0 dB");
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
        check(strcmp(ui_setting_row(), "Band 1: Peak 125 +3.0") == 0, "Play after the type ends the edit");
        check(eq_saved(&ep) == 0 && ep.band[0].type == EQ_PEAK && ep.band[0].freq == 125 &&
                  ep.band[0].gain_hd == 6 && ep.band[0].q100 == 100 && ep.preamp_hd == -12,
              "band 1 saved: peak 125 Hz +3 dB Q 1");
        eq_params_t mine = ep;
        for (int i = 0; i < 3; i++)
            ui_action(ACT_PREV);              /* Preset */
        check(strcmp(ui_setting_row(), "Preset: Custom") == 0, "an edited band shows Custom");

        /* Preset row leaves Custom for Flat, and comes back to it after Warm. */
        ui_action(ACT_PLAYPAUSE);
        check(strcmp(ui_setting_row(), "Preset: Flat") == 0, "Custom -> Flat");
        for (int i = 0; i < EQ_N_PRESETS; i++)
            ui_action(ACT_PLAYPAUSE);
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
        ui_home(9);
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_PREV);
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
        ui_home(9);
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_PREV);                  /* Equalizer */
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
        check(strcmp(ui_setting_row(), "Bad: Load") == 0, "profiles sorted by name: Bad first");
        ui_action(ACT_PLAYPAUSE);
        check(strcmp(ui_screen(), "settings") == 0 && strcmp(ui_setting_row(), "Bad: Load") == 0 &&
                  eq_saved(&ep) == 0 && !ep.on,
              "a file with no filters: refused, EQ left alone");
        ui_action(ACT_NEXT);
        check(strcmp(ui_setting_row(), "Test Phones: Load") == 0, "Test Phones (name without ParametricEQ)");
        ui_draw();
        shot(out, "59-autoeq-list");
        ui_action(ACT_PLAYPAUSE);
        check(strcmp(ui_setting_row(), "AutoEQ: Test Phones") == 0, "loaded: back on the AutoEQ row, its name shown");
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
        check(strcmp(ui_setting_row(), "Test Phones: Load") == 0, "the list opens on the last profile");
        ui_action(ACT_PLAYPAUSE);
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
        ui_home(9);
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_PREV);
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

    /* Crossfeed: Playback > Crossfeed (above Equalizer), Off by default. A
     * left-only 100 Hz track: off, the right stays silent; High puts the
     * left's level less 6 dB in the right. */
    {
        const char *xff = getenv("XF_FILE");
        ui_home(9);
        ui_action(ACT_PLAYPAUSE);
        ui_action(ACT_PREV);
        ui_action(ACT_PREV);                  /* Crossfeed */
        check(strcmp(ui_setting_row(), "Crossfeed: Off") == 0, "Playback: Crossfeed row, Off by default");
        if (xff) {
            engine_play(xff);
            sleep_ms(400);
            audio_host_peak_ch(0);
            audio_host_peak_ch(1);
            sleep_ms(400);
            int l0 = audio_host_peak_ch(0), r0 = audio_host_peak_ch(1);
            check(l0 > 1000 && r0 == 0 && !engine_xf_active(), "crossfeed off: the right stays silent");
            for (int i = 0; i < 3; i++)
                ui_action(ACT_PLAYPAUSE);     /* Low, Medium, High */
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
            ui_action(ACT_PLAYPAUSE);         /* Off */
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

    /* Buttons: swap the volume keys in Now Playing; menus keep them. */
    ui_home(10);
    ui_action(ACT_PLAYPAUSE);                 /* open Settings */                              /* Settings */
    for (int i = 0; i < 4; i++)
        ui_action(ACT_NEXT);                  /* Buttons */
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);                      /* Vol + key */
    ui_action(ACT_PLAYPAUSE);                 /* Volume - */
    ui_action(ACT_NEXT);                      /* Vol - key */
    for (int i = 0; i < 4; i++)
        ui_action(ACT_PLAYPAUSE);             /* Play, Prev, Next, Volume + */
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
    ui_home(10);
    ui_action(ACT_PLAYPAUSE);                 /* open Settings */
    for (int i = 0; i < 4; i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_NEXT);                      /* Prev key */
    for (int i = 0; i < 4; i++)
        ui_action(ACT_PLAYPAUSE);             /* Next, Vol +, Vol -, Play/Pause */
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
    ui_home(10);
    ui_action(ACT_PLAYPAUSE);                 /* open Settings */
    for (int i = 0; i < 4; i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 5; i++)
        ui_action(ACT_NEXT);                  /* Reset keys */
    ui_action(ACT_PLAYPAUSE);
    check(settings_load_int("key_prev", 0) == 1 && settings_load_int("key_volup", 0) == 3 &&
              settings_load_int("key_voldown", 0) == 4,
          "Reset keys saves the default");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "settings") == 0, "Back from Buttons is Settings");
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
    ui_home(10);
    ui_action(ACT_PLAYPAUSE);                 /* Settings */
    for (int i = 0; i < 5; i++)
        ui_action(ACT_NEXT);                  /* Artists list */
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
    ui_home(10);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 5; i++)
        ui_action(ACT_NEXT);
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
    ui_action(ACT_PLAY_HOLD);
    for (int i = 0; i < 3; i++)
        ui_action(ACT_PREV);                  /* Show lyrics */
    ui_action(ACT_PLAYPAUSE);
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
    ui_action(ACT_PLAY_HOLD);
    for (int i = 0; i < 3; i++)
        ui_action(ACT_PREV);                  /* Show cover */
    ui_action(ACT_PLAYPAUSE);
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
    ui_action(ACT_PLAY_HOLD);
    for (int i = 0; i < 3; i++)
        ui_action(ACT_PREV);                  /* Show waves */
    ui_action(ACT_PLAYPAUSE);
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
        ui_action(ACT_PLAY_HOLD);
        for (int i = 0; i < 3; i++)
            ui_action(ACT_PREV);              /* Show spectrum */
        ui_action(ACT_PLAYPAUSE);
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

        /* USB DAC simulated/dry-run honest state */
        ui_dac_open();
        check(strcmp(ui_screen(), "dac") == 0, "USB DAC screen opens");
        {
            v1_uac2_state_t dst;
            v1_dac_probe_t dpr;
            check(ui_dac_set_streaming(1) == 0, "USB DAC enters dry-run state cleanly");
            ui_dac_get_state(&dst);
            ui_dac_get_probe(&dpr);
            check(dst.simulated == 1 && dst.hw_i2c_applied == 0 &&
                  dst.gadget_bound == 0 && dst.host_connected == 0 &&
                  dpr.simulated == 1,
                  "USB DAC explicitly marks host/unbound state as simulated dry-run");
            ui_draw();
            check(ui_dac_set_streaming(0) == 0, "USB DAC returns to standby");
        }
        ui_action(ACT_BACK);
        check(strcmp(ui_screen(), "home") == 0, "Back leaves USB DAC to Home");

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

        ui_hex_open();
        check(strcmp(ui_screen(), "hex") == 0, "Hex Viewer screen opens");
        char hsha[68] = "";
        check(ui_hex_hash() == 0, "Hex Viewer computes SHA-256 on active card file");
        ui_hex_status(NULL, NULL, NULL, NULL, NULL, 0, hsha, sizeof hsha);
        check(strlen(hsha) == 64, "Hex Viewer SHA-256 digest is 64 hex characters");
        ui_draw();
        shot(out, "70-hex-sha");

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
            ui_hex_open();
            int hcount = 0, found_big = -1;
            ui_hex_status(NULL, &hcount, NULL, NULL, NULL, 0, NULL, 0);
            for (int i = 0; i < hcount; i++) {
                char hname[64] = "";
                ui_hex_select(i);
                ui_hex_status(NULL, NULL, NULL, NULL, hname, sizeof hname, hsha, sizeof hsha);
                if (strcmp(hname, "big_5mib.bin") == 0) {
                    found_big = i;
                    break;
                }
            }
            check(found_big >= 0 && strcmp(hsha, exp_big) == 0 && strcmp(hsha, exp_4m) != 0,
                  "Hex Viewer hashes full 5 MiB card file without 4 MiB truncation");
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
    }

    /* Stop if no key (2 h by default): music left playing on battery with
     * no key. This fake poweroff fails, so the keys must come back. */
    tf = fopen(poff, "w");
    fprintf(tf, "#!/bin/sh\ntouch '%s'\nexit 1\n", marker);
    fclose(tf);
    ui_set_battery(60, 0);
    ui_home(9);                               /* Playback */
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 6; i++)
        ui_action(ACT_NEXT);                  /* Stop if no key */
    ui_draw();
    shot(out, "33b-playidle");
    ui_action(ACT_PLAYPAUSE);                 /* 2 h -> 3 h */
    check(settings_load_int("playidle", 0) == 3, "stop if no key: 3 h saved");
    for (int i = 0; i < 4; i++)
        ui_action(ACT_PLAYPAUSE);             /* 4 h, Off, 1 h, 2 h */
    check(settings_load_int("playidle", 0) == 2, "stop if no key: back to 2 h");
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
    check(access(marker, F_OK) == 0 && engine_state() != ENG_PLAYING,
          "no key for 2 h on battery: stops and powers off");
    check(!ui_powering_off(), "a failed power off gives the keys back");
    sleep_ms(100);                            /* the engine thread stops */
    unlink(marker);

    /* Sleep timer 15 min, "At sleep end: Power off" (the default): pauses,
     * warns 30 s, then powers off, even on the charger. A key in the 30 s
     * keeps it on, paused. */
    long q = p + 2 * h2 + 10000;
    check(settings_load_int("sleepoff", 1) == 1, "at sleep end: power off by default");
    engine_play(song);
    sleep_ms(200);
    ui_set_battery(60, 1);
    ui_mark(q);                               /* the screen on, so keys act */
    ui_tick(q);
    ui_home(9);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 3; i++)
        ui_action(ACT_NEXT);                  /* Sleep timer */
    ui_action(ACT_PLAYPAUSE);                 /* 15 min */
    ui_action(ACT_BACK);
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
    ui_home(9);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 3; i++)
        ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);                 /* 15 min again */
    ui_action(ACT_BACK);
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

    /* Tools > System Info: opens, pages with NEXT, scrolls, Back to the group. */
    ui_home(32);
    ui_action(ACT_PLAYPAUSE);
    check(strcmp(ui_screen(), "sysinfo") == 0, "Tools > System Info opens its screen");
    ui_draw();
    shot(out, "34-sysinfo-sys");
    ui_action(ACT_NEXT);
    ui_draw();
    shot(out, "35-sysinfo-mounts");
    ui_action(ACT_NEXT);
    ui_action(ACT_VOL_DOWN);
    ui_draw();
    shot(out, "36-sysinfo-procs");
    ui_action(ACT_NEXT);
    ui_action(ACT_VOL_DOWN);
    ui_draw();
    shot(out, "37-sysinfo-power");
    ui_action(ACT_NEXT);
    ui_draw();
    check(ui_screen() && strcmp(ui_screen(), "sysinfo") == 0, "NEXT after POWER stays in System Info");
    ui_action(ACT_BACK);
    check(strcmp(ui_screen(), "group") == 0, "Back from System Info returns to the Tools group");

    /* Auto power off: 10 min after the last key with nothing playing. */
    ui_home(9);                               /* Playback */
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 5; i++)
        ui_action(ACT_NEXT);                  /* Auto power off */
    ui_action(ACT_PLAYPAUSE);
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
    engine_shutdown();
    gfx_close();

    printf(fails ? "FAILED\n" : "PASS\n");
    return fails ? 1 : 0;
}
