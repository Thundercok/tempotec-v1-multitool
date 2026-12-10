/*
 * Interactive host simulator harness for the real TempoTec V1 C player (player/src/).
 * Links directly against player/src C modules without modifying device source files.
 *
 * Usage: player_sim CARD_ROOT STATE_DIR FRAME_RAW_PATH
 *
 * Stdin commands (one per line):
 *   KEY <PLAYPAUSE|PLAY_HOLD|NEXT|PREV|BACK|POWER|VOL_UP|VOL_DOWN> [repeat]
 *   DUMP
 *   QUIT
 *
 * Stdout emits one JSON status line after each rendered frame or status update.
 */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

#include "backlight.h"
#include "engine.h"
#include "gfx.h"
#include "input.h"
#include "settings.h"
#include "ui.h"

/* Simulated backlight hooks (replaces host no-op src/backlight.c so the web preview
 * reflects real screen-off / key-lock / brightness changes from player/src/ui.c). */
static int sim_bl_on = 1;
static int sim_bl_level = 80;

void backlight_init(void) { sim_bl_on = 1; }
void backlight_set(int on) { sim_bl_on = on ? 1 : 0; }
void backlight_level(int v) { sim_bl_level = v; }
void backlight_close(void) { sim_bl_on = 1; }

static volatile sig_atomic_t stop_flag = 0;

static void on_sig(int s)
{
    (void)s;
    stop_flag = 1;
}

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static void json_print_escaped(const char *s)
{
    putchar('"');
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
            if (*p == '"' || *p == '\\') {
                putchar('\\');
                putchar((int)*p);
            } else if (*p == '\n') {
                fputs("\\n", stdout);
            } else if (*p == '\r') {
                fputs("\\r", stdout);
            } else if (*p == '\t') {
                fputs("\\t", stdout);
            } else if (*p < 0x20) {
                printf("\\u%04x", (unsigned)*p);
            } else {
                putchar((int)*p);
            }
        }
    }
    putchar('"');
}

static unsigned long frame_seq = 0;

static void emit_frame_and_status(const char *frame_path, const char *tmp_path, int write_frame)
{
    if (write_frame) {
        if (gfx_dump_raw(tmp_path) == 0) {
            rename(tmp_path, frame_path);
            frame_seq++;
        }
    }

    printf("{\"frame\":%lu,\"screen\":", frame_seq);
    json_print_escaped(ui_screen());
    printf(",\"dir\":");
    json_print_escaped(ui_dir());
    printf(",\"cursor\":");
    json_print_escaped(ui_cursor_name());
    printf(",\"now\":");
    json_print_escaped(ui_now_path());
    printf(",\"vol\":%d,\"state\":%d,\"elapsed\":%llu,\"length\":%llu,\"rate\":%u,\"menu\":%d,\"favs\":%d,\"queue\":%d,\"bl_on\":%d,\"bl_level\":%d}\n",
           engine_volume(),
           (int)engine_state(),
           engine_elapsed_ms(),
           engine_length_ms(),
           engine_rate(),
           ui_menu_open(),
           ui_favorites(),
           ui_queue_len(),
           sim_bl_on,
           sim_bl_level);
    fflush(stdout);
}

static action_t parse_action(const char *name)
{
    if (strcmp(name, "PLAYPAUSE") == 0) return ACT_PLAYPAUSE;
    if (strcmp(name, "PLAY_HOLD") == 0) return ACT_PLAY_HOLD;
    if (strcmp(name, "NEXT") == 0)      return ACT_NEXT;
    if (strcmp(name, "PREV") == 0)      return ACT_PREV;
    if (strcmp(name, "BACK") == 0)      return ACT_BACK;
    if (strcmp(name, "POWER") == 0)     return ACT_POWER;
    if (strcmp(name, "VOL_UP") == 0)    return ACT_VOL_UP;
    if (strcmp(name, "VOL_DOWN") == 0)  return ACT_VOL_DOWN;
    return ACT_NONE;
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "usage: %s CARD_ROOT STATE_DIR FRAME_RAW_PATH\n", argv[0]);
        return 2;
    }
    const char *card_root = argv[1];
    const char *state_dir = argv[2];
    const char *frame_path = argv[3];

    char tmp_path[1024];
    snprintf(tmp_path, sizeof tmp_path, "%s.tmp", frame_path);

    signal(SIGTERM, on_sig);
    signal(SIGINT, on_sig);
    signal(SIGPIPE, SIG_IGN);

    settings_set_dir(state_dir);
    int volume = 12;
    if (settings_load_volume(&volume) != 0)
        volume = 12;

    if (gfx_open_memory(240, 320) != 0) {
        fprintf(stderr, "player_sim: gfx_open_memory failed\n");
        return 1;
    }
    if (engine_start(volume) != 0) {
        fprintf(stderr, "player_sim: engine_start failed\n");
        gfx_close();
        return 1;
    }

    backlight_init();
    ui_init(card_root);
    ui_index_wait();
    ui_mark(now_ms());
    ui_draw();
    emit_frame_and_status(frame_path, tmp_path, 1);

    char inbuf[1024];
    size_t inlen = 0;
    int last_bl = sim_bl_on;
    long last_emit = now_ms();

    while (!stop_flag) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);

        int wait = ui_wait_ms(now_ms());
        if (wait < 20) wait = 20;
        if (wait > 80) wait = 80;
        struct timeval tv = { 0, wait * 1000 };

        int sel = select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv);
        int force_emit = 0;

        if (sel > 0 && FD_ISSET(STDIN_FILENO, &rfds)) {
            ssize_t n = read(STDIN_FILENO, inbuf + inlen, sizeof(inbuf) - 1 - inlen);
            if (n <= 0) {
                if (n == 0 || errno != EINTR)
                    break;
            } else {
                inlen += (size_t)n;
                inbuf[inlen] = '\0';

                char *line = inbuf;
                char *nl;
                while ((nl = strchr(line, '\n')) != NULL) {
                    *nl = '\0';
                    if (strncmp(line, "QUIT", 4) == 0) {
                        stop_flag = 1;
                        break;
                    } else if (strncmp(line, "DUMP", 4) == 0) {
                        force_emit = 1;
                    } else if (strncmp(line, "KEY ", 4) == 0) {
                        char act_name[32] = {0};
                        int rep = 0;
                        if (sscanf(line + 4, "%31s %d", act_name, &rep) >= 1) {
                            action_t act = parse_action(act_name);
                            if (act != ACT_NONE) {
                                ui_mark(now_ms());
                                ui_set_repeat(rep > 0 ? rep : 0);
                                ui_action(act);
                                force_emit = 1;
                            }
                        }
                    }
                    line = nl + 1;
                }
                size_t rem = strlen(line);
                if (rem > 0 && line != inbuf)
                    memmove(inbuf, line, rem);
                inlen = rem;
                if (inlen >= sizeof(inbuf) - 1)
                    inlen = 0;
            }
        }

        if (stop_flag)
            break;

        long t = now_ms();
        ui_tick(t);
        if (engine_advanced()) {
            ui_track_advanced();
            force_emit = 1;
        }
        if (engine_finished()) {
            ui_track_finished();
            force_emit = 1;
        }

        int bl_changed = (sim_bl_on != last_bl);
        last_bl = sim_bl_on;

        if (ui_wants_draw()) {
            ui_draw();
            emit_frame_and_status(frame_path, tmp_path, 1);
            last_emit = t;
        } else if (force_emit || bl_changed) {
            emit_frame_and_status(frame_path, tmp_path, 1);
            last_emit = t;
        } else if (engine_state() == ENG_PLAYING && (t - last_emit) >= 250) {
            emit_frame_and_status(frame_path, tmp_path, 0);
            last_emit = t;
        }
    }

    ui_shutdown();
    engine_halt();
    engine_shutdown();
    backlight_close();
    gfx_close();
    return 0;
}
