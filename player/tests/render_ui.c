/* Host check of the UI: drives the screens with the same actions the keys
 * send, and writes each screen as raw RGB565 for tests/raw_to_png.py.
 * Usage: render_ui CARD_ROOT OUT_DIR */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "backlight.h"
#include "engine.h"
#include "gfx.h"
#include "input.h"
#include "settings.h"
#include "ui.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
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
    settings_set_dir(out);
    if (engine_start(10) != 0)
        return 1;
    ui_init(root);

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

    /* 4b. Power turns the screen off; a key wakes it and keeps its action. */
    ui_action(ACT_POWER);
    check(!ui_wants_draw(), "screen off after POWER in Now Playing");
    ui_action(ACT_PLAYPAUSE);
    check(ui_wants_draw(), "a key wakes the screen");
    check(engine_state() == ENG_PLAYING, "the waking key also acts (resumes)");
    ui_action(ACT_PLAYPAUSE);
    ui_draw();

    /* 5. Back to the browser, which stays in the folder. */
    ui_action(ACT_BACK);
    ui_draw();
    shot(out, "5-back");

    /* 5b. Power: a short press is screen off, a hold of 1 s is back to the browser. */
    check(power_release(200) == ACT_POWER, "short Power press is ACT_POWER");
    check(power_release(POWER_HOLD_MS) == ACT_BACK, "1 s Power hold is ACT_BACK");

    /* 7. Saved volume is written to the settings folder. */
    int saved = -1;
    check(settings_load_volume(&saved) == 0 && saved == 8, "volume 8 saved");

    engine_halt();
    sleep_ms(100);
    check(engine_state() == ENG_STOPPED, "halt stops playback");
    engine_shutdown();
    gfx_close();

    printf(fails ? "FAILED\n" : "PASS\n");
    return fails ? 1 : 0;
}
