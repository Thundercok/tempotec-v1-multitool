/* Remote control of the running player from the V1's own shell (and so from
 * a computer over ADB): a line protocol on a FIFO, and a state file the
 * player rewrites after each command.
 *
 *   player --ctl next              client: send one line, wait for the
 *   player --ctl status            player's answer, print the state file
 *
 * Wire format, one command per line, ASCII, at most RC_LINE_MAX bytes:
 *
 *   toggle | play | pause | next | prev
 *   vol + | vol - | vol N
 *   eq off | eq N                  N: index in the state file's eq.N list
 *   xf off|low|medium|high|0..3    crossfeed level
 *   rg off|track|album             ReplayGain mode
 *   screen on|off|toggle
 *   cast on|off|toggle             Wi-Fi listen link (cast.h); the state file carries cast=URL
 *   now                            open Now Playing (and wake the screen)
 *   seek S                         jump to S seconds into the loaded file
 *   rescan                         read the card again (new songs show up);
 *                                  answers at once, the reading goes on
 *   reread                         drop the tag cache and read every file again
 *   art                            write the track's cover to RC_ART_PATH
 *   status                         change nothing, just answer
 *   place NAME                     the notebook (diag.h): a new session here
 *   note TEXT                      a note in it; UTF-8, may hold '#'
 *   snap                           the networks and devices heard last
 *   export                         notebook and black box to <card>/fieldlog
 *   diag                           what the V1 knows about itself, as JSON, to
 *                                  RC_DIAG_PATH and RC_BBOX_PATH
 *
 * Any line may end in " #TOKEN" (1..12 digits). The player copies TOKEN into
 * the state file as req=TOKEN, so a client knows the answer is its own.
 *
 * This file has no UI or device dependency: the parser, line assembler,
 * state formatter, FIFO server and client are all host-testable. */
#ifndef PLAYER_REMOTE_H
#define PLAYER_REMOTE_H

#include <stddef.h>
#include <stdio.h>

#define RC_LINE_MAX 128
#define RC_TOKEN_MAX 13                 /* 12 digits + NUL */
#define RC_EQ_LIST_MAX 32               /* profiles listed in the state file */
#define RC_NAME_MAX 64

/* Where the running player listens. /tmp is tmpfs on the V1 and writable. */
#define RC_FIFO_PATH "/tmp/v1ctl"
#define RC_STATE_PATH "/tmp/v1ctl.state"
/* `art` writes the cover here (JPEG or PNG bytes as found, at most
 * RC_ART_MAX); the host reads it with `adb pull` (the V1's adbd has no
 * working exec-out, docs/hardware.md). */
#define RC_ART_PATH "/tmp/v1ctl.art"
#define RC_ART_MAX (4u << 20)
#define RC_DIAG_PATH "/tmp/v1ctl.diag"
#define RC_BBOX_PATH "/tmp/v1ctl.bbox"

typedef enum {
    RC_NONE = 0,
    RC_TOGGLE,
    RC_PLAY,
    RC_PAUSE,
    RC_NEXT,
    RC_PREV,
    RC_VOL_UP,
    RC_VOL_DOWN,
    RC_VOL_SET,      /* arg: absolute volume step */
    RC_EQ_OFF,
    RC_EQ_SET,       /* arg: AutoEQ profile index */
    RC_XF_SET,       /* arg: 0..3 */
    RC_RG_SET,       /* arg: 0 off, 1 track, 2 album */
    RC_SCREEN_ON,
    RC_SCREEN_OFF,
    RC_SCREEN_TOGGLE,
    RC_SHOW_NOW,
    RC_STATUS,
    RC_SEEK,         /* arg: seconds into the file */
    RC_ART,
    RC_RESCAN,
    RC_REREAD,
    RC_CAST_ON,      /* Wi-Fi listen link */
    RC_CAST_OFF,
    RC_CAST_TOGGLE,
    RC_PLACE,        /* text */
    RC_NOTE,         /* text */
    RC_SNAP,
    RC_EXPORT,
    RC_DIAG
} rc_verb_t;

typedef struct {
    rc_verb_t verb;
    int arg;
    char token[RC_TOKEN_MAX];  /* "" when the line had none */
    char text[RC_LINE_MAX + 1];  /* the rest of the line, for place and note */
} rc_cmd_t;

/* Parses one line (no newline needed; trailing CR/space ignored).
 * Returns 0 on success. On failure returns -1, writes a short reason to err,
 * and still fills out->token when the line carried a valid one, so the error
 * can be answered to the right client. */
int rc_parse(const char *line, rc_cmd_t *out, char *err, size_t ecap);

/* Splits a byte stream into lines. A line longer than RC_LINE_MAX is
 * dropped whole (up to its newline) and reported with overflow = 1. */
typedef struct {
    char buf[RC_LINE_MAX + 1];
    size_t len;
    int discarding;
} rc_reader_t;

typedef void (*rc_line_fn)(const char *line, int overflow, void *ctx);
void rc_reader_init(rc_reader_t *r);
void rc_reader_feed(rc_reader_t *r, const char *data, size_t n, rc_line_fn fn, void *ctx);

/* What the player reports after each command. */
typedef struct {
    char token[RC_TOKEN_MAX];
    int ok;
    char err[RC_NAME_MAX];
    const char *state;           /* "playing" | "paused" | "stopped" */
    int vol, vol_max;
    char track[256];             /* path of the loaded track, "" if none */
    int eq_on;
    char eq_name[RC_NAME_MAX];   /* active AutoEQ profile, "" if none */
    int xf;                      /* 0..3 */
    int rg;                      /* 0..2 */
    int screen;                  /* 1 on */
    const char *usb;             /* "off" | "storage" | "dac" */
    int pos_ms, len_ms;          /* into the loaded file; len 0 when unknown */
    int rate;                    /* sample rate of the track, 0 if none */
    char title[256], artist[256], album[256];   /* tags, "" when untagged */
    char codec[8];               /* "FLAC" | "MP3" | "" */
    int cue;                     /* 1: a CUE track; pos/len still count the file */
    int qn;                      /* tracks waiting in the play queue */
    char cast[64];               /* listen link while on ("http://IP:8080/?k=KEY"), "on" without an address, "" off */
    char field[80];              /* the open notebook session, "" if none */
    int eq_count;                /* profiles on the card (may exceed the list) */
    int eq_listed;
    char eq_list[RC_EQ_LIST_MAX][RC_NAME_MAX];
} rc_state_t;

/* key=value lines; control characters in strings become '?'. Returns the
 * length written, or -1 if it did not fit. */
int rc_format_state(const rc_state_t *s, char *out, size_t cap);

/* Server side (the player). Creates the FIFO (mode 0600, replacing a stale
 * one) and opens it read-write and non-blocking, so the player holds a
 * writer itself: no EOF when a client leaves, and a client's write never
 * blocks while the player runs. Returns the fd or -1. */
/* 1 if a running player holds the FIFO at fifo_path open (a second
 * rc_server_open would take the path from it and both players would run),
 * 0 if there is none or only a stale FIFO. Opens and closes a write end;
 * the holder's read-write fd sees no EOF. */
int rc_server_running(const char *fifo_path);
int rc_server_open(const char *fifo_path);
void rc_server_close(int fd, const char *fifo_path);
/* Reads whatever is pending (call when select says readable). Returns 0, or
 * -1 on a read error other than EAGAIN. */
int rc_server_poll(int fd, rc_reader_t *r, rc_line_fn fn, void *ctx);
/* Writes the state text to path atomically (temp file + rename). */
int rc_write_state(const char *path, const char *text);
/* Same for bytes (the cover for `art`). */
int rc_write_bytes(const char *path, const void *data, size_t n);

/* Client side (`player --ctl ...`). Checks the command locally, sends it
 * with a fresh token, and waits up to timeout_ms for a state file carrying
 * that token, which it prints to out. The first line printed is always
 * "ok" or "err <reason>". Exit codes: */
enum {
    RC_EXIT_OK = 0,
    RC_EXIT_USAGE = 2,       /* bad command, nothing sent */
    RC_EXIT_NOT_RUNNING = 3, /* no FIFO, or no reader on it */
    RC_EXIT_REFUSED = 4,     /* the player answered ok=0 */
    RC_EXIT_TIMEOUT = 5      /* sent, no answer in time */
};
int rc_client(const char *fifo_path, const char *state_path, const char *command,
              int timeout_ms, FILE *out);

#endif
