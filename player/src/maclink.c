#include "maclink.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SILENT_MS 6000
#define ALIVE_MS 2000
#define TRY_MS 500

static maclink_t m;
static char in_path[128] = "/tmp/v1mac.in", out_path[128] = "/tmp/v1mac.out";
static int in_fd = -1, out_fd = -1, on, changed;
static long now, heard_at, said_at, try_at, hi_at;

static char buf[ML_LINE];
static int len, skip;

/* Lists arrive a line at a time and count when they are whole. */
static breach_node_t new_node[BREACH_NODES];
static int want_node, got_node;
static ml_act_t new_act[ML_ACTS];
static int want_act, got_act;
static char new_opt[ML_OPTS][32], opt_id[13];
static int want_opt, got_opt;

static const char *const fact_key[ML_FACTS] = { "os", "chip", "up", "app", "battery", "power", "cpu", "mem", "disk",
                                                "vol", "mute", "out", "net", "procs",
                                                "firewall", "encrypt", "integrity", "ssh", "screen",
                                                "mic", "cam", "exposed", "local" };

void maclink_dir(const char *dir)
{
    snprintf(in_path, sizeof in_path, "%s/v1mac.in", dir);
    snprintf(out_path, sizeof out_path, "%s/v1mac.out", dir);
}

const maclink_t *maclink(void) { return &m; }

static int fifo(const char *path)
{
    struct stat st;
    if (lstat(path, &st) == 0 && unlink(path) != 0)
        return -1;
    return mkfifo(path, 0600);
}

static void forget(void)
{
    memset(&m, 0, sizeof m);
    want_node = want_act = want_opt = got_node = got_act = got_opt = 0;
}

int maclink_open(long now_ms)
{
    if (on)
        return 0;
    forget();
    len = skip = 0;
    now = now_ms;
    heard_at = said_at = now;
    try_at = hi_at = now - ALIVE_MS;
    if (fifo(in_path) != 0 || fifo(out_path) != 0 ||
        (in_fd = open(in_path, O_RDWR | O_NONBLOCK | O_CLOEXEC)) < 0) {
        unlink(in_path);
        unlink(out_path);
        return -1;
    }
    on = 1;
    return 0;
}

static void hang_up(void)
{
    if (out_fd >= 0)
        close(out_fd);
    out_fd = -1;
}

void maclink_close(void)
{
    if (!on)
        return;
    hang_up();
    close(in_fd);
    in_fd = -1;
    unlink(in_path);
    unlink(out_path);
    forget();
    on = 0;
}

int maclink_send(const char *fmt, ...)
{
    char s[ML_LINE + 1];
    va_list ap;
    if (out_fd < 0)
        return -1;
    va_start(ap, fmt);
    int n = vsnprintf(s, sizeof s - 1, fmt, ap);
    va_end(ap);
    if (n <= 0 || n >= ML_LINE)
        return -1;
    s[n++] = '\n';
    if (write(out_fd, s, (size_t)n) != n) {      /* under PIPE_BUF: whole or not at all */
        if (errno != EAGAIN)
            hang_up();
        return -1;
    }
    said_at = now;
    return 0;
}

int maclink_int(ml_fact_t f, int none)
{
    char *end;
    long v = strtol(m.fact[f], &end, 10);
    return end == m.fact[f] || *end ? none : (int)v;
}

/* The next word; *s goes to what follows it. */
static int word(const char **s, char *out, size_t cap)
{
    size_t n = strcspn(*s, " ");
    if (!n || n >= cap)
        return 0;
    memcpy(out, *s, n);
    out[n] = '\0';
    *s += n;
    if (**s == ' ')
        (*s)++;
    return 1;
}

static int number(const char **s, long lo, long hi, long *v)
{
    char w[16], *end;
    if (!word(s, w, sizeof w))
        return 0;
    *v = strtol(w, &end, 10);
    return !*end && *v >= lo && *v <= hi;
}

/* Cut at a whole letter. */
static void copy(char *out, size_t cap, const char *s)
{
    size_t n = strlen(s);
    if (n >= cap)
        for (n = cap - 1; n && ((unsigned char)s[n] & 0xc0) == 0x80; n--)
            ;
    memcpy(out, s, n);
    out[n] = '\0';
}

static ml_act_t *act_of(const char *id)
{
    for (int i = 0; i < m.nact; i++)
        if (strcmp(m.act[i].id, id) == 0)
            return &m.act[i];
    return NULL;
}

static void acts_whole(void)
{
    for (int i = 0; i < got_act; i++) {          /* what is known of one stays */
        const ml_act_t *o = act_of(new_act[i].id);
        if (!o || o->kind != new_act[i].kind)
            continue;
        new_act[i].val = o->val;
        new_act[i].nopt = o->nopt;
        memcpy(new_act[i].opt, o->opt, sizeof o->opt);
    }
    memcpy(m.act, new_act, sizeof m.act);
    m.nact = got_act;
    want_act = 0;
}

static void opts_whole(void)
{
    ml_act_t *a = act_of(opt_id);
    if (a) {
        memcpy(a->opt, new_opt, sizeof a->opt);
        a->nopt = got_opt;
    }
    want_opt = 0;
}

void maclink_line(const char *line, long now_ms)
{
    const char *s = line;
    char w[16], id[13];
    long v;
    now = now_ms;
    if (!word(&s, w, sizeof w))
        return;
    heard_at = now;
    if (strcmp(w, "hello") == 0) {
        char sd[16], *end;
        if (!number(&s, 1, 1, &v) || !word(&s, sd, sizeof sd) || !*s)
            return;
        unsigned long long seed = strtoull(sd, &end, 10);
        if (*end || !seed || seed > 0xffffffffull)
            return;
        forget();
        m.up = 1;
        m.seed = (uint32_t)seed;
        copy(m.model, sizeof m.model, s);
        changed = 1;
        return;
    }
    if (!m.up) {                                 /* we came later than it did */
        if (now - hi_at >= ALIVE_MS) {
            hi_at = now;
            maclink_send("hi 1");
        }
        return;
    }
    if (strcmp(w, "fact") == 0 && word(&s, id, sizeof id)) {
        for (int i = 0; i < ML_FACTS; i++)
            if (strcmp(id, fact_key[i]) == 0) {
                copy(m.fact[i], sizeof m.fact[i], s);
                changed = 1;
            }
    } else if (strcmp(w, "nodes") == 0 && number(&s, 4, BREACH_NODES, &v)) {
        want_node = (int)v;
        got_node = 0;
    } else if (strcmp(w, "node") == 0 && want_node && word(&s, id, sizeof id) && number(&s, 0, 65535, &v) && *s) {
        copy(new_node[got_node].name, sizeof new_node[0].name, s);
        new_node[got_node].port = strcmp(id, "port") == 0 ? (int)v : 0;
        if (++got_node == want_node) {
            memcpy(m.node, new_node, sizeof m.node);
            m.nnode = got_node;
            want_node = 0;
            changed = 1;
        }
    } else if (strcmp(w, "acts") == 0 && number(&s, 0, 1000, &v)) {
        want_act = (int)(v < ML_ACTS ? v : ML_ACTS);
        got_act = 0;
        if (!want_act)
            acts_whole();
        changed = 1;
    } else if (strcmp(w, "act") == 0 && want_act && word(&s, id, sizeof id) && word(&s, w, sizeof w) && *s) {
        ml_act_t *a = &new_act[got_act];
        memset(a, 0, sizeof *a);
        copy(a->id, sizeof a->id, id);
        copy(a->title, sizeof a->title, s);
        a->kind = strcmp(w, "level") == 0 ? ML_LEVEL : strcmp(w, "flip") == 0 ? ML_FLIP :
                  strcmp(w, "pick") == 0 ? ML_PICK : ML_TAP;
        a->val = -1;
        if (++got_act == want_act) {
            acts_whole();
            changed = 1;
        }
    } else if (strcmp(w, "opts") == 0 && word(&s, id, sizeof id) && number(&s, 0, 1000, &v)) {
        copy(opt_id, sizeof opt_id, id);
        want_opt = (int)(v < ML_OPTS ? v : ML_OPTS);
        got_opt = 0;
        if (!want_opt)
            opts_whole();
        changed = 1;
    } else if (strcmp(w, "opt") == 0 && want_opt && word(&s, id, sizeof id) && strcmp(id, opt_id) == 0 &&
               number(&s, 0, 1000, &v) && *s) {
        if (v != got_opt)
            return;                              /* beyond what fits, or out of order */
        copy(new_opt[got_opt], sizeof new_opt[0], s);
        if (++got_opt == want_opt) {
            opts_whole();
            changed = 1;
        }
    } else if (strcmp(w, "val") == 0 && word(&s, id, sizeof id) && number(&s, 0, 1000, &v)) {
        ml_act_t *a = act_of(id);
        if (a && a->kind != ML_TAP) {
            a->val = (int)v;
            changed = 1;
        }
    } else if (strcmp(w, "gate") == 0 && word(&s, w, sizeof w)) {
        if (strcmp(w, "wait") == 0 && number(&s, 0, 3600, &v)) {
            m.gate = v ? ML_WAIT : ML_SHUT;
            m.gate_until = now + v * 1000;
        } else if (strcmp(w, "open") == 0) {
            m.gate = ML_OPEN;
        } else if (strcmp(w, "shut") == 0) {
            m.gate = ML_SHUT;
        }
        changed = 1;
    } else if (strcmp(w, "did") == 0 && word(&s, id, sizeof id) && word(&s, w, sizeof w)) {
        copy(m.did, sizeof m.did, id);
        copy(m.why, sizeof m.why, strcmp(w, "ok") == 0 ? "" : *s ? s : "Not possible now");
        m.did_at = now;
        m.dids++;
        changed = 1;
    } else if (strcmp(w, "show") == 0) {
        m.show = strcmp(s, "on") == 0;
        changed = 1;
    }
}

void maclink_set(int act, int val)
{
    if (act >= 0 && act < m.nact)
        m.act[act].val = val;
}

static void feed(const char *p, ssize_t n)
{
    for (ssize_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)p[i];
        if (c == '\n') {
            buf[len] = '\0';
            if (!skip && len)
                maclink_line(buf, now);
            len = skip = 0;
        } else if (c == '\r' || skip) {
            continue;
        } else if (len + 1 >= ML_LINE) {
            skip = 1;                            /* too long: none of it counts */
        } else {
            buf[len++] = (char)(c < 32 || c == 127 ? '?' : c);
        }
    }
}

int maclink_tick(long now_ms)
{
    char b[1024];
    if (!on)
        return 0;
    now = now_ms;
    changed = 0;
    if (out_fd < 0 && now - try_at >= TRY_MS) {  /* only while somebody reads: nothing old waits in it */
        try_at = now;
        out_fd = open(out_path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (out_fd >= 0) {
            hi_at = now;
            maclink_send("hi 1");
        }
    }
    if (out_fd >= 0) {
        struct pollfd p = { .fd = out_fd, .events = 0 };
        if (poll(&p, 1, 0) > 0 && p.revents & (POLLERR | POLLHUP | POLLNVAL))
            hang_up();
    }
    for (int i = 0; i < 32; i++) {
        ssize_t n = read(in_fd, b, sizeof b);
        if (n <= 0)
            break;
        feed(b, n);
    }
    if (m.up && now - heard_at >= SILENT_MS) {
        m.up = m.show = 0;
        m.gate = ML_SHUT;
        changed = 1;
    }
    if (m.gate == ML_WAIT && now >= m.gate_until) {
        m.gate = ML_SHUT;
        changed = 1;
    }
    if (now - said_at >= ALIVE_MS)
        maclink_send("alive");
    return changed;
}
