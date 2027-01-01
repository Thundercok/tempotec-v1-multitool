#include "remote.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static void set_err(char *err, size_t ecap, const char *msg)
{
    if (err && ecap)
        snprintf(err, ecap, "%s", msg);
}

/* 1..4 decimal digits, nothing else. */
static int parse_num(const char *w, int *out)
{
    size_t n = strlen(w);
    if (n == 0 || n > 4)
        return -1;
    int v = 0;
    for (size_t i = 0; i < n; i++) {
        if (w[i] < '0' || w[i] > '9')
            return -1;
        v = v * 10 + (w[i] - '0');
    }
    *out = v;
    return 0;
}

static int is_word(const char *w, const char *lit)
{
    return w && strcmp(w, lit) == 0;
}

/* "place NAME" and "note TEXT" take the rest of the line as it is. */
static rc_verb_t text_verb(const char *line)
{
    return strncmp(line, "place ", 6) == 0 ? RC_PLACE : strncmp(line, "note ", 5) == 0 ? RC_NOTE : RC_NONE;
}

int rc_parse(const char *line, rc_cmd_t *out, char *err, size_t ecap)
{
    memset(out, 0, sizeof *out);
    set_err(err, ecap, "");
    if (!line) {
        set_err(err, ecap, "empty");
        return -1;
    }
    size_t n = strlen(line);
    if (n > RC_LINE_MAX) {
        set_err(err, ecap, "line too long");
        return -1;
    }
    char buf[RC_LINE_MAX + 1];
    memcpy(buf, line, n + 1);
    while (n > 0 && (buf[n - 1] == '\r' || buf[n - 1] == '\n' || buf[n - 1] == ' '))
        buf[--n] = '\0';

    /* Optional trailing " #TOKEN". */
    char *hash = strrchr(buf, '#');
    if (hash) {
        if (hash == buf || hash[-1] != ' ') {
            set_err(err, ecap, "bad token");
            return -1;
        }
        size_t tl = strlen(hash + 1);
        if (tl == 0 || tl > RC_TOKEN_MAX - 1) {
            set_err(err, ecap, "bad token");
            return -1;
        }
        for (size_t i = 1; i <= tl; i++) {
            if (hash[i] < '0' || hash[i] > '9') {
                set_err(err, ecap, "bad token");
                return -1;
            }
        }
        memcpy(out->token, hash + 1, tl + 1);
        *hash = '\0';
        n = (size_t)(hash - buf);
        while (n > 0 && buf[n - 1] == ' ')
            buf[--n] = '\0';
    }

    rc_verb_t tv = text_verb(buf);
    if (tv != RC_NONE) {
        const char *t = strchr(buf, ' ');
        while (*t == ' ')
            t++;
        for (const char *p = t; *p; p++)
            if ((unsigned char)*p < 0x20 || *p == 0x7f) {
                set_err(err, ecap, "bad byte");
                return -1;
            }
        out->verb = tv;
        snprintf(out->text, sizeof out->text, "%s", t);
        return 0;
    }

    /* At most two words; any control byte is an error. */
    char *w[3] = {0};
    int nw = 0;
    for (char *p = buf; *p;) {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || c > 0x7e) {
            set_err(err, ecap, "bad byte");
            return -1;
        }
        if (c == ' ') {
            *p++ = '\0';
            continue;
        }
        if (nw == 3) {
            set_err(err, ecap, "too many words");
            return -1;
        }
        w[nw++] = p;
        while (*p && *p != ' ') {
            unsigned char d = (unsigned char)*p;
            if (d < 0x20 || d > 0x7e) {
                set_err(err, ecap, "bad byte");
                return -1;
            }
            p++;
        }
    }
    if (nw == 0) {
        set_err(err, ecap, "empty");
        return -1;
    }
    if (nw == 3) {
        set_err(err, ecap, "too many words");
        return -1;
    }
    const char *verb = w[0], *a = nw > 1 ? w[1] : NULL;

    static const struct { const char *name; rc_verb_t v; } bare[] = {
        {"toggle", RC_TOGGLE}, {"play", RC_PLAY}, {"pause", RC_PAUSE},
        {"next", RC_NEXT},     {"prev", RC_PREV}, {"now", RC_SHOW_NOW},
        {"status", RC_STATUS}, {"art", RC_ART}, {"rescan", RC_RESCAN},
        {"reread", RC_REREAD},
        {"snap", RC_SNAP}, {"export", RC_EXPORT}, {"diag", RC_DIAG},
    };
    for (size_t i = 0; i < sizeof bare / sizeof bare[0]; i++) {
        if (strcmp(verb, bare[i].name) == 0) {
            if (a) {
                set_err(err, ecap, "takes no argument");
                return -1;
            }
            out->verb = bare[i].v;
            return 0;
        }
    }
    if (!a) {
        set_err(err, ecap, strcmp(verb, "vol") == 0 || strcmp(verb, "eq") == 0 ||
                                   strcmp(verb, "xf") == 0 || strcmp(verb, "rg") == 0 ||
                                   strcmp(verb, "screen") == 0 || strcmp(verb, "seek") == 0 ||
                                   strcmp(verb, "cast") == 0 || strcmp(verb, "note") == 0 ||
                                   strcmp(verb, "place") == 0
                               ? "missing argument"
                               : "unknown command");
        return -1;
    }
    if (strcmp(verb, "vol") == 0) {
        if (is_word(a, "+")) {
            out->verb = RC_VOL_UP;
            return 0;
        }
        if (is_word(a, "-")) {
            out->verb = RC_VOL_DOWN;
            return 0;
        }
        if (parse_num(a, &out->arg) == 0) {
            out->verb = RC_VOL_SET;
            return 0;
        }
        set_err(err, ecap, "vol wants +, - or a number");
        return -1;
    }
    if (strcmp(verb, "eq") == 0) {
        if (is_word(a, "off")) {
            out->verb = RC_EQ_OFF;
            return 0;
        }
        if (parse_num(a, &out->arg) == 0) {
            out->verb = RC_EQ_SET;
            return 0;
        }
        set_err(err, ecap, "eq wants off or a profile index");
        return -1;
    }
    if (strcmp(verb, "xf") == 0) {
        static const char *const lv[] = {"off", "low", "medium", "high"};
        for (int i = 0; i < 4; i++) {
            if (is_word(a, lv[i])) {
                out->verb = RC_XF_SET;
                out->arg = i;
                return 0;
            }
        }
        int v;
        if (parse_num(a, &v) == 0 && v <= 3) {
            out->verb = RC_XF_SET;
            out->arg = v;
            return 0;
        }
        set_err(err, ecap, "xf wants off, low, medium, high or 0..3");
        return -1;
    }
    if (strcmp(verb, "rg") == 0) {
        static const char *const md[] = {"off", "track", "album"};
        for (int i = 0; i < 3; i++) {
            if (is_word(a, md[i])) {
                out->verb = RC_RG_SET;
                out->arg = i;
                return 0;
            }
        }
        set_err(err, ecap, "rg wants off, track or album");
        return -1;
    }
    if (strcmp(verb, "seek") == 0) {
        if (parse_num(a, &out->arg) == 0) {
            out->verb = RC_SEEK;
            return 0;
        }
        set_err(err, ecap, "seek wants seconds (0..9999)");
        return -1;
    }
    if (strcmp(verb, "screen") == 0) {
        if (is_word(a, "on"))
            out->verb = RC_SCREEN_ON;
        else if (is_word(a, "off"))
            out->verb = RC_SCREEN_OFF;
        else if (is_word(a, "toggle"))
            out->verb = RC_SCREEN_TOGGLE;
        else {
            set_err(err, ecap, "screen wants on, off or toggle");
            return -1;
        }
        return 0;
    }
    if (strcmp(verb, "cast") == 0) {
        if (is_word(a, "on"))
            out->verb = RC_CAST_ON;
        else if (is_word(a, "off"))
            out->verb = RC_CAST_OFF;
        else if (is_word(a, "toggle"))
            out->verb = RC_CAST_TOGGLE;
        else {
            set_err(err, ecap, "cast wants on, off or toggle");
            return -1;
        }
        return 0;
    }
    set_err(err, ecap, "unknown command");
    return -1;
}

void rc_reader_init(rc_reader_t *r)
{
    memset(r, 0, sizeof *r);
}

void rc_reader_feed(rc_reader_t *r, const char *data, size_t n, rc_line_fn fn, void *ctx)
{
    for (size_t i = 0; i < n; i++) {
        char c = data[i];
        if (c == '\n') {
            if (r->discarding) {
                fn("", 1, ctx);
                r->discarding = 0;
            } else {
                r->buf[r->len] = '\0';
                fn(r->buf, 0, ctx);
            }
            r->len = 0;
            continue;
        }
        if (r->discarding)
            continue;
        if (r->len >= RC_LINE_MAX) {
            r->discarding = 1;
            r->len = 0;
            continue;
        }
        if (c == '\0') {      /* a NUL would hide the rest of the line */
            r->discarding = 1;
            r->len = 0;
            continue;
        }
        r->buf[r->len++] = c;
    }
}

/* Appends "key=value\n" with control characters in value replaced. */
static int put(char *out, size_t cap, size_t *at, const char *key, const char *val)
{
    if (*at >= cap)
        return -1;
    int k = snprintf(out + *at, cap - *at, "%s=", key);
    if (k < 0 || (size_t)k >= cap - *at)
        return -1;
    *at += (size_t)k;
    for (const unsigned char *p = (const unsigned char *)(val ? val : ""); *p; p++) {
        if (*at + 1 >= cap)
            return -1;
        out[(*at)++] = (*p < 0x20 || *p == 0x7f) ? '?' : (char)*p;
    }
    if (*at + 1 >= cap)
        return -1;
    out[(*at)++] = '\n';
    out[*at] = '\0';
    return 0;
}

static int put_int(char *out, size_t cap, size_t *at, const char *key, int v)
{
    char num[16];
    snprintf(num, sizeof num, "%d", v);
    return put(out, cap, at, key, num);
}

int rc_format_state(const rc_state_t *s, char *out, size_t cap)
{
    size_t at = 0;
    if (!cap)
        return -1;
    out[0] = '\0';
    if (put(out, cap, &at, "req", s->token) || put_int(out, cap, &at, "ok", s->ok ? 1 : 0) ||
        put(out, cap, &at, "err", s->err) ||
        put(out, cap, &at, "state", s->state ? s->state : "stopped") ||
        put_int(out, cap, &at, "vol", s->vol) || put_int(out, cap, &at, "vol_max", s->vol_max) ||
        put(out, cap, &at, "track", s->track) || put_int(out, cap, &at, "eq_on", s->eq_on) ||
        put(out, cap, &at, "eq_name", s->eq_name) || put_int(out, cap, &at, "xf", s->xf) ||
        put_int(out, cap, &at, "rg", s->rg) || put_int(out, cap, &at, "screen", s->screen) ||
        put(out, cap, &at, "usb", s->usb ? s->usb : "off") ||
        put_int(out, cap, &at, "pos_ms", s->pos_ms) || put_int(out, cap, &at, "len_ms", s->len_ms) ||
        put_int(out, cap, &at, "rate", s->rate) || put(out, cap, &at, "title", s->title) ||
        put(out, cap, &at, "artist", s->artist) || put(out, cap, &at, "album", s->album) ||
        put(out, cap, &at, "codec", s->codec) || put_int(out, cap, &at, "cue", s->cue) ||
        put_int(out, cap, &at, "qn", s->qn) || put(out, cap, &at, "cast", s->cast) ||
        put(out, cap, &at, "field", s->field) ||
        put_int(out, cap, &at, "eq.count", s->eq_count))
        return -1;
    int listed = s->eq_listed < 0 ? 0 : s->eq_listed > RC_EQ_LIST_MAX ? RC_EQ_LIST_MAX : s->eq_listed;
    for (int i = 0; i < listed; i++) {
        char key[16];
        snprintf(key, sizeof key, "eq.%d", i);
        if (put(out, cap, &at, key, s->eq_list[i]))
            return -1;
    }
    return (int)at;
}

int rc_server_running(const char *fifo_path)
{
    int fd = open(fifo_path, O_WRONLY | O_NONBLOCK);
    if (fd < 0)
        return 0;   /* ENOENT: none; ENXIO: a FIFO nobody reads */
    struct stat st;
    int alive = fstat(fd, &st) == 0 && S_ISFIFO(st.st_mode);
    close(fd);
    return alive;
}

int rc_server_open(const char *fifo_path)
{
    struct stat st;
    if (lstat(fifo_path, &st) == 0 && unlink(fifo_path) != 0)
        return -1;
    if (mkfifo(fifo_path, 0600) != 0)
        return -1;
    int fd = open(fifo_path, O_RDWR | O_NONBLOCK);
    if (fd < 0) {
        unlink(fifo_path);
        return -1;
    }
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    return fd;
}

void rc_server_close(int fd, const char *fifo_path)
{
    if (fd >= 0)
        close(fd);
    if (fifo_path)
        unlink(fifo_path);
}

int rc_server_poll(int fd, rc_reader_t *r, rc_line_fn fn, void *ctx)
{
    char buf[512];
    for (int rounds = 0; rounds < 64; rounds++) {   /* bounded: at most 32 KiB per call */
        ssize_t k = read(fd, buf, sizeof buf);
        if (k > 0) {
            rc_reader_feed(r, buf, (size_t)k, fn, ctx);
            continue;
        }
        if (k < 0 && errno == EINTR)
            continue;
        if (k < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
            return -1;
        return 0;
    }
    return 0;
}

int rc_write_state(const char *path, const char *text)
{
    return rc_write_bytes(path, text, strlen(text));
}

int rc_write_bytes(const char *path, const void *data, size_t n)
{
    const char *bytes = data;
    char tmp[512];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp)
        return -1;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0)
        return -1;
    size_t done = 0;
    while (done < n) {
        ssize_t k = write(fd, bytes + done, n - done);
        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0) {
            close(fd);
            unlink(tmp);
            return -1;
        }
        done += (size_t)k;
    }
    if (close(fd) != 0 || rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

static long mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Reads the state file; returns its length, or -1. */
static int read_state(const char *path, char *buf, size_t cap)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    size_t at = 0;
    while (at + 1 < cap) {
        ssize_t k = read(fd, buf + at, cap - 1 - at);
        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0)
            break;
        at += (size_t)k;
    }
    close(fd);
    buf[at] = '\0';
    return (int)at;
}

/* Copies the value of "key=" from state text into out ("" if absent). */
static void state_value(const char *text, const char *key, char *out, size_t cap)
{
    size_t kl = strlen(key);
    out[0] = '\0';
    for (const char *p = text; p && *p;) {
        if (strncmp(p, key, kl) == 0 && p[kl] == '=') {
            const char *v = p + kl + 1, *e = strchr(v, '\n');
            size_t n = e ? (size_t)(e - v) : strlen(v);
            if (n >= cap)
                n = cap - 1;
            memcpy(out, v, n);
            out[n] = '\0';
            return;
        }
        p = strchr(p, '\n');
        if (p)
            p++;
    }
}

static const char rc_help[] =
    "commands (player --ctl COMMAND):\n"
    "  toggle | play | pause | next | prev\n"
    "  vol + | - | N           DAC volume\n"
    "  eq off | N              N: index in the status eq list\n"
    "  xf off|low|medium|high  crossfeed\n"
    "  rg off|track|album      ReplayGain\n"
    "  screen on|off|toggle\n"
    "  cast on|off|toggle      Wi-Fi listen link\n"
    "  seek S                  S seconds into the track\n"
    "  rescan                  read the card again\n"
    "  reread                  read every tag again\n"
    "  now | art | status\n"
    "  place NAME              notebook: a new session at this place\n"
    "  note TEXT               a note in it\n"
    "  snap                    the networks and devices heard last, into it\n"
    "  export                  notebook and black box to the card, in fieldlog\n"
    "  diag                    what the V1 knows about itself: " RC_DIAG_PATH ", " RC_BBOX_PATH "\n";

int rc_client(const char *fifo_path, const char *state_path, const char *command,
              int timeout_ms, FILE *out)
{
    rc_cmd_t cmd;
    char err[RC_NAME_MAX];
    if (strcmp(command, "help") == 0) {   /* answered here; no player needed */
        fputs(rc_help, out);
        return RC_EXIT_OK;
    }
    /* A '#' in a note is no token; with one behind it the parser sees that. */
    int free_text = text_verb(command) != RC_NONE;
    char probe[RC_LINE_MAX + 8];
    snprintf(probe, sizeof probe, "%s%s", command, free_text ? " #1" : "");
    if (rc_parse(probe, &cmd, err, sizeof err) != 0) {
        fprintf(out, "err %s%s\n", err,
                strcmp(err, "unknown command") == 0 ? " (player --ctl help)" : "");
        return RC_EXIT_USAGE;
    }
    if (cmd.token[0] && !free_text) {
        fprintf(out, "err the token is added by the client\n");
        return RC_EXIT_USAGE;
    }
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    char token[RC_TOKEN_MAX];
    snprintf(token, sizeof token, "%u%06u", (unsigned)getpid() % 100000u,
             (unsigned)((ts.tv_nsec / 1000) % 1000000));

    char line[RC_LINE_MAX + 2];
    int ln = snprintf(line, sizeof line, "%s #%s\n", command, token);
    if (ln < 0 || ln > RC_LINE_MAX) {
        fprintf(out, "err line too long\n");
        return RC_EXIT_USAGE;
    }

    int fd = open(fifo_path, O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        /* ENXIO: the FIFO exists but no player holds it open. */
        fprintf(out, "err player not running\n");
        return RC_EXIT_NOT_RUNNING;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISFIFO(st.st_mode)) {
        close(fd);
        fprintf(out, "err %s is not a FIFO\n", fifo_path);
        return RC_EXIT_NOT_RUNNING;
    }
    ssize_t k;
    do
        k = write(fd, line, (size_t)ln);   /* <= PIPE_BUF: one atomic write */
    while (k < 0 && errno == EINTR);
    close(fd);
    if (k != ln) {
        fprintf(out, "err player busy (FIFO full)\n");
        return RC_EXIT_TIMEOUT;
    }

    static char text[8192];
    char got[RC_TOKEN_MAX + 1];
    long deadline = mono_ms() + timeout_ms;
    for (;;) {
        if (read_state(state_path, text, sizeof text) >= 0) {
            state_value(text, "req", got, sizeof got);
            if (strcmp(got, token) == 0) {
                char ok[4], why[RC_NAME_MAX];
                state_value(text, "ok", ok, sizeof ok);
                if (strcmp(ok, "1") == 0) {
                    fprintf(out, "ok\n%s", text);
                    return RC_EXIT_OK;
                }
                state_value(text, "err", why, sizeof why);
                fprintf(out, "err %s\n%s", why[0] ? why : "refused", text);
                return RC_EXIT_REFUSED;
            }
        }
        if (mono_ms() >= deadline)
            break;
        struct timespec nap = {0, 20 * 1000000L};
        nanosleep(&nap, NULL);
    }
    fprintf(out, "err timeout (player did not answer)\n");
    return RC_EXIT_TIMEOUT;
}
