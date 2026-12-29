/* V1 standalone player. Usage: player [CARD_ROOT]
 * Default card root: /usr/data/mnt/sd_0. Runs until SIGTERM or SIGINT.
 * Exits 2 on an option it does not know, 3 if a player already runs.
 *
 * Remote control client (remote.h), for a shell on the V1 or adb:
 *   player --ctl [--timeout MS] COMMAND...      e.g. player --ctl next */
#include <signal.h>
#include <time.h>
#include <unistd.h>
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
#include "diag.h"
#include "engine.h"
#include "faults.h"
#include "gfx.h"
#include "mac_ui.h"
#include "input.h"
#include "prof_ui.h"
#include "remote.h"
#include "settings.h"
#include "ui.h"
#include "usbdac.h"

#define FB_PATH "/dev/fb0"
#define DEFAULT_ROOT "/usr/data/mnt/sd_0"
#define DEFAULT_STATE "/usr/data/player"
#define BOOT_SHOWN "/run/v1-picture"
#define SPLASH_MS 250   /* the start screen stays at least this long */
#define USAGE                                                         \
    "Usage: player [CARD_ROOT]          run the player (default " DEFAULT_ROOT ")\n" \
    "       player --ctl [--timeout MS] COMMAND   remote control, e.g. player --ctl status\n" \
    "       player --ctl help                     the remote commands\n"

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

/* Remote paths; overridable for tests on a host. */
static const char *ctl_fifo(void)
{
    const char *p = getenv("PLAYER_CTL_FIFO");
    return p && p[0] ? p : RC_FIFO_PATH;
}

static const char *ctl_state(void)
{
    const char *p = getenv("PLAYER_CTL_STATE");
    return p && p[0] ? p : RC_STATE_PATH;
}

static int ctl_main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_IGN);   /* the player can go away mid-write */
    int timeout = 1500, i = 2;
    if (i + 1 < argc && strcmp(argv[i], "--timeout") == 0) {
        timeout = atoi(argv[i + 1]);
        if (timeout < 50 || timeout > 30000)
            timeout = 1500;
        i += 2;
    }
    char line[RC_LINE_MAX + 1];
    size_t at = 0;
    line[0] = '\0';
    for (; i < argc; i++) {
        size_t n = strlen(argv[i]);
        if (at + n + 1 > RC_LINE_MAX) {
            printf("err line too long\n");
            return RC_EXIT_USAGE;
        }
        if (at)
            line[at++] = ' ';
        memcpy(line + at, argv[i], n + 1);
        at += n;
    }
    if (!at) {
        printf("err usage: player --ctl [--timeout MS] COMMAND (player --ctl help)\n");
        return RC_EXIT_USAGE;
    }
    int rc = rc_client(ctl_fifo(), ctl_state(), line, timeout, stdout);
    fflush(stdout);
    return rc;
}

static const char *card_root;

/* The card's folder. NULL without a card: a file would land on the internal flash. */
static const char *card_ready(void)
{
#ifdef PLAYER_DEVICE
    if (!is_mounted(card_root))
        return NULL;
#endif
    return card_root;
}

/* The commands that are for diag.h, not for the player. 1 when it was one. */
static int on_diag_command(const rc_cmd_t *cmd, char *err, size_t cap, int *ok)
{
    char dir[1024];
    switch (cmd->verb) {
    case RC_PLACE:
        *ok = diag_place(cmd->text, err, cap) == 0;
        return 1;
    case RC_NOTE:
        *ok = diag_note(cmd->text, err, cap) == 0;
        return 1;
    case RC_SNAP:
        *ok = diag_snap(profui_on() ? profui_scan() : NULL, err, cap) == 0;
        return 1;
    case RC_EXPORT:
        if (!card_ready()) {
            snprintf(err, cap, "no card");
            *ok = 0;
            return 1;
        }
        snprintf(dir, sizeof dir, "%s/fieldlog", card_root);
        *ok = diag_export(dir, err, cap) == 0;
        return 1;
    case RC_DIAG:
        *ok = diag_report(RC_DIAG_PATH) == 0 && bb_export_json(diag_blackbox(), RC_BBOX_PATH) == 0;
        if (!*ok)
            snprintf(err, cap, "cannot write %s", RC_DIAG_PATH);
        return 1;
    default:
        return 0;
    }
}

/* One command from the FIFO: apply it, then answer in the state file. */
static void on_remote_line(const char *line, int overflow, void *ctx)
{
    (void)ctx;
    static rc_state_t st;
    static char text[8192];
    rc_cmd_t cmd;
    char err[RC_NAME_MAX];
    int ok;
    memset(&cmd, 0, sizeof cmd);
    if (overflow) {
        snprintf(err, sizeof err, "line too long");
        ok = 0;
    } else if (rc_parse(line, &cmd, err, sizeof err) != 0) {
        ok = 0;
    } else if (!on_diag_command(&cmd, err, sizeof err, &ok)) {
        ok = ui_remote(&cmd, err, sizeof err) == 0;
    }
    memset(&st, 0, sizeof st);
    ui_remote_state(&st);
    diag_session_text(st.field, sizeof st.field);
    snprintf(st.token, sizeof st.token, "%s", cmd.token);
    st.ok = ok;
    snprintf(st.err, sizeof st.err, "%s", ok ? "" : err);
    if (rc_format_state(&st, text, sizeof text) < 0 || rc_write_state(ctl_state(), text) != 0)
        fprintf(stderr, "player: cannot write %s\n", ctl_state());
}

static void on_signal(int sig)
{
    (void)sig;
    stop_requested = 1;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--ctl") == 0)
        return ctl_main(argc, argv);
    if (argc > 1 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        printf("%s", USAGE);
        return 0;
    }
    if (argc > 2 || (argc > 1 && argv[1][0] == '-')) {
        /* Taken as the card root, an option started a whole second player. */
        fprintf(stderr, "player: unknown option or extra argument '%s'\n%s", argv[argc > 2 ? 2 : 1], USAGE);
        return 2;
    }
    if (rc_server_running(ctl_fifo())) {
        /* A second player would take the FIFO, the screen and the keys from
         * the first one while both keep running (seen 2026-12-14). */
        fprintf(stderr, "player: a player is already running (it holds %s); not starting a second one.\n"
                        "player: restart with: adb reboot\n", ctl_fifo());
        return 3;
    }
    const char *root = argc > 1 ? argv[1] : DEFAULT_ROOT;
    const char *state = getenv("PLAYER_STATE_DIR");
    settings_set_dir(state ? state : DEFAULT_STATE);
    card_root = root;
    macui_card(card_ready);

    int volume = 10;
    if (settings_load_volume(&volume) != 0)
        volume = 10;

    signal(SIGPIPE, SIG_IGN);           /* a helper child can go away mid-write */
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

    faults_init();
    /* Start screen while the card is read, shown at least SPLASH_MS.
     * Draw BEFORE backlight_init() so the panel never unblanks onto
     * uninitialized framebuffer memory (static flash at startup). */
    long t0 = now_ms();
    int shown = unlink(BOOT_SHOWN) == 0;
    if (!shown) {
        ui_splash("Reading the card\u2026");
        gfx_present();
    }
    backlight_init();
#ifdef PLAYER_DEVICE
    int card_ok = card_mount(root);
#endif
    ui_init(root);
    ui_set_motion(1);
#ifdef PLAYER_DEVICE
    ui_set_card_missing(!card_ok);
#endif
    fprintf(stderr, "player: card read in %ld ms\n", now_ms() - t0);
    long left = shown ? 0 : SPLASH_MS - (now_ms() - t0);
    if (left > 0) {
        struct timespec ts = {left / 1000, (left % 1000) * 1000000L};
        nanosleep(&ts, NULL);
    }
    fprintf(stderr, "player: Home after %ld ms\n", now_ms() - t0);
    const char *sysroot = getenv("PLAYER_SYSROOT");
    diag_init(sysroot ? sysroot : "", now_ms());
    ui_mark(now_ms());   /* the screen timeout counts from the start, not from boot */
    /* Test hook: PLAYER_AUTOPLAY=1 presses play on the first entry at start. */
    const char *autoplay = getenv("PLAYER_AUTOPLAY");
    if (autoplay && autoplay[0] == '1')
        ui_action(ACT_PLAYPAUSE);

    rc_reader_t rcr;
    rc_reader_init(&rcr);
    int rcfd = rc_server_open(ctl_fifo());
    if (rcfd < 0)
        fprintf(stderr, "player: no remote control (%s)\n", ctl_fifo());

    ui_set_stop(&stop_requested);
    while (!stop_requested) {
        int fds[8];
        int nfd = input_fds(fds, 7);
        if (rcfd >= 0)
            fds[nfd++] = rcfd;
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
        int ready = select(maxfd + 1, &rfds, NULL, NULL, &tv);

        action_t act;
        while (input_read(&act)) {
            ui_mark(now_ms());
            ui_set_repeat(input_repeats());
            ui_action(act);
        }
        if (ready > 0 && rcfd >= 0 && FD_ISSET(rcfd, &rfds) &&
            rc_server_poll(rcfd, &rcr, on_remote_line, NULL) != 0) {
            fprintf(stderr, "player: remote control read failed, closing it\n");
            rc_server_close(rcfd, ctl_fifo());
            rcfd = -1;
        }
        ui_tick(now_ms());
        faults_tick(now_ms());
        diag_tick(now_ms());

        if (engine_advanced())
            ui_track_advanced();
        if (engine_finished())
            ui_track_finished();
        if (ui_wants_draw()) {
            ui_draw();
            gfx_present();
        }
    }

    if (rcfd >= 0)
        rc_server_close(rcfd, ctl_fifo());
    diag_shutdown();
    ui_shutdown();
    usbdac_shutdown();
    char boot[1024];
    settings_path(boot, sizeof boot, "boot.raw");
    if (ui_boot_save(boot) != 0)
        fprintf(stderr, "player: no picture for the next start\n");
    engine_halt();
    engine_shutdown();
    input_close();
    backlight_close();
    gfx_close();
    return 0;
}
