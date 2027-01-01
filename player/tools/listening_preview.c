/* Render the real music UI to RGB565 files on the host. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "engine.h"
#include "gfx.h"
#include "index.h"
#include "settings.h"
#include "ui.h"

static int shot(const char *out, const char *name)
{
    char path[1024];
    if (snprintf(path, sizeof path, "%s/%s.raw", out, name) >= (int)sizeof path)
        return -1;
    ui_draw();
    return gfx_dump_raw(path);
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "usage: %s card settings output\n", argv[0]);
        return 1;
    }
    if (gfx_open_memory(240, 320) != 0 || engine_start(10) != 0)
        return 1;
    settings_set_dir(argv[2]);
    settings_save_int("compact", 0);
    char last[1024];
    if (snprintf(last, sizeof last, "%s/Jazz/Blue Hour/01 - Blue Hour.flac", argv[1]) >= (int)sizeof last)
        return 1;
    settings_save_last(last);
    settings_save_int("lastpos", 12);
    settings_save_int("last_screen", 2); /* MODE_NOW: restore without starting audio */
    ui_set_motion(0);
    ui_init(argv[1]);
    index_wait();
    ui_tick(1);
    int result = shot(argv[3], "resume");
    ui_home(0);
    result |= shot(argv[3], "home");

    char folder[1024];
    if (snprintf(folder, sizeof folder, "%s/Jazz/Blue Hour", argv[1]) >= (int)sizeof folder)
        return 1;
    ui_browse(folder);
    ui_action(ACT_NEXT);
    result |= shot(argv[3], "browse");

    ui_home(58);
    ui_action(ACT_PLAYPAUSE);
    result |= shot(argv[3], "pinned");
    /* The default pins are Crossfade, Readability and Compact lists. */
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE);
    ui_browse(folder);
    ui_action(ACT_NEXT);
    result |= shot(argv[3], "compact");

    ui_home(2);
    ui_action(ACT_PLAYPAUSE);
    result |= shot(argv[3], "artists");

    /* Start a silent fixture and use the normal controls to fill the queue. */
    ui_browse(folder);
    ui_action(ACT_PLAYPAUSE);
    for (int i = 0; i < 100 && engine_state() == ENG_STOPPED; i++)
        usleep(10000);
    ui_tick(1000);
    result |= shot(argv[3], "now");
    ui_now_view_set(4); /* Focus */
    result |= shot(argv[3], "focus");
    ui_action(ACT_PLAY_HOLD);
    result |= shot(argv[3], "controls");
    ui_action(ACT_BACK);
    ui_browse(folder);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_PLAYPAUSE); /* Play next */
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE); /* Add to queue */
    ui_home(0);
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_NEXT);
    ui_action(ACT_NEXT);
    ui_action(ACT_PLAYPAUSE); /* Queue */
    ui_tick(5000); /* Clear the queue notification before capturing. */
    result |= shot(argv[3], "queue");
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_NEXT); /* Reorder added songs */
    result |= shot(argv[3], "queue-menu");
    ui_action(ACT_PLAYPAUSE);
    ui_action(ACT_NEXT);
    result |= shot(argv[3], "queue-move");
    ui_action(ACT_PLAYPAUSE); /* Keep the new order. */
    ui_action(ACT_PLAY_HOLD);
    ui_action(ACT_PREV); /* Clear added songs */
    ui_action(ACT_PLAYPAUSE);
    result |= shot(argv[3], "queue-clear");
    ui_shutdown();
    engine_shutdown();
    gfx_close();
    return result != 0;
}
