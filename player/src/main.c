/* V1 standalone player. Usage: player [CARD_ROOT]
 * Default card root: /usr/data/mnt/sd_0. Runs until SIGTERM or SIGINT. */
#include <signal.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#ifdef PLAYER_DEVICE
#include <sys/mount.h>
#include <sys/stat.h>
#endif

#include "audio.h"
#include "backlight.h"
#include "engine.h"
#include "gfx.h"
#include "input.h"
#include "settings.h"
#include "ui.h"

#define FB_PATH "/dev/fb0"
#define DEFAULT_ROOT "/usr/data/mnt/sd_0"
#define DEFAULT_STATE "/usr/data/player"
#define SPLASH_MS 250   /* the start screen stays at least this long */

static volatile sig_atomic_t stop_requested;

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

#ifdef PLAYER_DEVICE
/* The boot script in the V1's read-only system image mounts the card as
 * FAT only. An exFAT card (most cards over 32 GB) is left unmounted, so the
 * player mounts it here. Returns 1 if the root is mounted afterwards. */
static int is_mounted(const char *root)
{
    FILE *f = fopen("/proc/mounts", "r");
    if (!f)
        return 0;
    char line[512], pat[300];
    snprintf(pat, sizeof pat, " %s ", root);
    int found = 0;
    while (!found && fgets(line, sizeof line, f))
        found = strstr(line, pat) != NULL;
    fclose(f);
    return found;
}

static int card_mount(const char *root)
{
    if (is_mounted(root))
        return 1;
    static const char *const devs[] = {"/dev/mmcblk0p1", "/dev/mmcblk0"};
    static const char *const opts[] = {"iocharset=utf8", ""};
    mkdir(root, 0755);
    for (int d = 0; d < 2; d++) {
        for (int o = 0; o < 2; o++) {
            if (mount(devs[d], root, "exfat", MS_NOATIME, opts[o]) == 0) {
                fprintf(stderr, "player: mounted %s (exfat) at %s\n", devs[d], root);
                return 1;
            }
        }
        if (mount(devs[d], root, "vfat", MS_NOATIME, "iocharset=utf8") == 0) {
            fprintf(stderr, "player: mounted %s (vfat) at %s\n", devs[d], root);
            return 1;
        }
    }
    fprintf(stderr, "player: no card mounted at %s\n", root);
    return 0;
}
#endif

static void on_signal(int sig)
{
    (void)sig;
    stop_requested = 1;
}

int main(int argc, char **argv)
{
    const char *root = argc > 1 ? argv[1] : DEFAULT_ROOT;
    const char *state = getenv("PLAYER_STATE_DIR");
    settings_set_dir(state ? state : DEFAULT_STATE);

    int volume = 10;
    if (settings_load_volume(&volume) != 0)
        volume = 10;

    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);

    if (gfx_open_device(FB_PATH) != 0) {
        fprintf(stderr, "player: cannot open %s\n", FB_PATH);
        return 1;
    }
    if (input_open() == 0)
        fprintf(stderr, "player: no key devices; buttons will not work\n");
    if (engine_start(volume) != 0) {
        fprintf(stderr, "player: cannot start the playback thread\n");
        gfx_close();
        return 1;
    }

    backlight_init();
    /* Start screen while the card is read, shown at least SPLASH_MS. */
    long t0 = now_ms();
    ui_splash("Reading the card\u2026");
    gfx_present();
#ifdef PLAYER_DEVICE
    card_mount(root);
#endif
    ui_init(root);
    fprintf(stderr, "player: card read in %ld ms\n", now_ms() - t0);
    long left = SPLASH_MS - (now_ms() - t0);
    if (left > 0) {
        struct timespec ts = {left / 1000, (left % 1000) * 1000000L};
        nanosleep(&ts, NULL);
    }
    fprintf(stderr, "player: Home after %ld ms\n", now_ms() - t0);
    ui_mark(now_ms());   /* the screen timeout counts from the start, not from boot */
    /* Test hook: PLAYER_AUTOPLAY=1 presses play on the first entry at start. */
    const char *autoplay = getenv("PLAYER_AUTOPLAY");
    if (autoplay && autoplay[0] == '1')
        ui_action(ACT_PLAYPAUSE);

    while (!stop_requested) {
        int fds[8];
        int nfd = input_fds(fds, 8);
        fd_set rfds;
        FD_ZERO(&rfds);
        int maxfd = -1;
        for (int i = 0; i < nfd; i++) {
            FD_SET(fds[i], &rfds);
            if (fds[i] > maxfd)
                maxfd = fds[i];
        }
        /* Poll the engine 5x a second (faster while a key repeats); repaint on change. */
        int wait = input_wait_ms();
        int uw = ui_wait_ms(now_ms());
        if (uw < wait)
            wait = uw;
        struct timeval tv = {0, wait * 1000};
        select(maxfd + 1, &rfds, NULL, NULL, &tv);

        action_t act;
        while (input_read(&act)) {
            ui_mark(now_ms());
            ui_set_repeat(input_repeats());
            ui_action(act);
        }
        ui_tick(now_ms());

        if (engine_advanced())
            ui_track_advanced();
        if (engine_finished())
            ui_track_finished();
        if (ui_wants_draw()) {
            ui_draw();
            gfx_present();
        }
    }

    ui_shutdown();
    engine_halt();
    engine_shutdown();
    input_close();
    backlight_close();
    gfx_close();
    return 0;
}
