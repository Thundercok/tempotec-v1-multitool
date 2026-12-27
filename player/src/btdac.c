#include "btdac.h"
#include "proc.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define POLL_MS 2000

static const char *env_or(const char *name, const char *def)
{
    const char *v = getenv(name);
    return v && *v ? v : def;
}

/* bt-dac.sh: BTDAC_SCRIPT, else a copy pushed to /usr/data (survives updates),
 * else the one in our OS image. */
static const char *script(void)
{
    const char *v = getenv("BTDAC_SCRIPT");
    if (v && *v)
        return v;
    if (access("/usr/data/player/bin/bt-dac.sh", R_OK) == 0)
        return "/usr/data/player/bin/bt-dac.sh";
    return "/usr/bin/v1-bt-dac";
}

/* ---- parsing (pure) ---- */

/* raw -> out without ESC [ ... letter sequences, CR, and the prompt. */
void bt_clean_line(const char *raw, char *out, size_t cap)
{
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)raw; *p && n + 1 < cap; p++) {
        if (*p == 0x1b) {
            if (p[1] == '[') {
                p += 2;
                while (*p && !isalpha(*p))
                    p++;
                if (!*p)
                    break;
            }
            continue;
        }
        if (*p == '\r' || *p == '\n' || (*p < 0x20 && *p != '\t'))
            continue;
        out[n++] = (char)*p;
    }
    out[n] = '\0';
    /* "[name]# " is the prompt; an event line ("[CHG] Device .. Name: x]# ..")
     * must not lose its own start, or a device name could forge a line. */
    char *pr = strstr(out, "]# ");
    if (pr && out[0] == '[' && strncmp(out, "[CHG] ", 6) != 0 && strncmp(out, "[NEW] ", 6) != 0 &&
        strncmp(out, "[DEL] ", 6) != 0 && strncmp(out, "[agent] ", 8) != 0)
        memmove(out, pr + 3, strlen(pr + 3) + 1);
}

static int is_mac(const char *s)
{
    for (int i = 0; i < 17; i++) {
        if (i % 3 == 2) {
            if (s[i] != ':')
                return 0;
        } else if (!isxdigit((unsigned char)s[i])) {
            return 0;
        }
    }
    return 1;
}

/* First MAC in s, after "Device " if present. */
int bt_find_mac(const char *s, char mac[18])
{
    const char *d = strstr(s, "Device ");
    for (const char *p = d ? d + 7 : s; *p; p++) {
        if (is_mac(p)) {
            memcpy(mac, p, 17);
            mac[17] = '\0';
            return 1;
        }
        if (d)
            break;
    }
    return 0;
}

/* "[CHG] Device AA:BB:CC:DD:EE:FF <what>" and nothing after: a Name or
 * Alias line that merely contains <what> is not it. */
static int chg_is(const char *l, const char *what, char mac[18])
{
    if (strncmp(l, "[CHG] Device ", 13) != 0 || !is_mac(l + 13) || l[13 + 17] != ' ')
        return 0;
    if (strcmp(l + 13 + 18, what) != 0)
        return 0;
    memcpy(mac, l + 13, 17);
    mac[17] = '\0';
    return 1;
}

btd_line_t btdac_parse_agent_line(const char *raw, char mac[18])
{
    char l[200];
    mac[0] = '\0';
    bt_clean_line(raw ? raw : "", l, sizeof l);
    if (strncmp(l, "[agent] ", 8) == 0 &&
        (strstr(l, "Confirm passkey") || strstr(l, "Authorize service") ||
         strstr(l, "Request authorization") || strstr(l, "Request confirmation")))
        return BTD_L_YES;
    if (chg_is(l, "Paired: yes", mac))
        return BTD_L_TRUST;
    if (chg_is(l, "Connected: yes", mac))
        return BTD_L_CONN;
    if (chg_is(l, "Connected: no", mac))
        return BTD_L_DISC;
    return BTD_L_NONE;
}

int btdac_parse_list(const char *text, char *name, size_t ncap, char *mac,
                     char *codec, size_t ccap, unsigned *rate)
{
    if (name && ncap) name[0] = '\0';
    if (mac) mac[0] = '\0';
    if (codec && ccap) codec[0] = '\0';
    if (rate) *rate = 0;
    if (!text)
        return 0;
    const char *p = text;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char l[200];
        snprintf(l, sizeof l, "%.*s", (int)(len < sizeof l - 1 ? len : sizeof l - 1), p);
        p += len + (e ? 1 : 0);
        char *dev = strstr(l, "DEV=");
        if (l[0] == ' ' || !dev || !strstr(l, "PROFILE=a2dp"))
            continue;
        char m[18] = "";
        if (!is_mac(dev + 4))
            continue;
        memcpy(m, dev + 4, 17);
        m[17] = '\0';
        if (mac) memcpy(mac, m, 18);

        /* The next indented line: "Name, trusted, A2DP (AAC), 44100 Hz". */
        char d[200] = "";
        if (*p == ' ') {
            const char *e2 = strchr(p, '\n');
            size_t l2 = e2 ? (size_t)(e2 - p) : strlen(p);
            snprintf(d, sizeof d, "%.*s", (int)(l2 < sizeof d - 1 ? l2 : sizeof d - 1), p);
        }
        char *s = d;
        while (*s == ' ')
            s++;
        if (name && ncap) {
            char *c = strstr(s, ", ");
            size_t n = c ? (size_t)(c - s) : strlen(s);
            if (n >= ncap) n = ncap - 1;
            memcpy(name, s, n);
            name[n] = '\0';
        }
        char *a = strstr(s, "A2DP (");
        if (a && codec && ccap) {
            a += 6;
            size_t n = strcspn(a, ")");
            if (n >= ccap) n = ccap - 1;
            memcpy(codec, a, n);
            codec[n] = '\0';
        }
        if (rate) {
            char *hz = strstr(s, " Hz");
            char *khz = strstr(s, " kHz");
            if (khz) {
                char *q = khz;
                while (q > s && (isdigit((unsigned char)q[-1]) || q[-1] == '.'))
                    q--;
                *rate = (unsigned)(atof(q) * 1000.0 + 0.5);
            } else if (hz) {
                char *q = hz;
                while (q > s && isdigit((unsigned char)q[-1]))
                    q--;
                *rate = (unsigned)atoi(q);
            }
        }
        return 1;
    }
    return 0;
}

/* ---- processes ---- */

static void tmp_path(char *out, size_t cap, const char *leaf)
{
    snprintf(out, cap, "%s/%s", env_or("BTDAC_TMP", "/tmp"), leaf);
}

/* Runs argv with stdout and stderr in file (truncated), stdin /dev/null. */
static pid_t spawn_to_file(char *const argv[], const char *file)
{
    pid_t pid = fork();
    if (pid != 0)
        return pid;
    int fd = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    int nul = open("/dev/null", O_RDONLY);
    if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); }
    if (nul >= 0) dup2(nul, 0);
    proc_close_from3();          /* bt-dac.sh leaves daemons running */
    execvp(argv[0], argv);
    _exit(127);
}

static void read_file(const char *path, char *out, size_t cap)
{
    out[0] = '\0';
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    size_t n = fread(out, 1, cap - 1, f);
    out[n] = '\0';
    fclose(f);
}

/* The last non-empty line of the job's log, for the screen. */
static void last_line(const char *text, char *out, size_t cap)
{
    out[0] = '\0';
    const char *end = text + strlen(text);
    while (end > text && (end[-1] == '\n' || end[-1] == ' '))
        end--;
    const char *st = end;
    while (st > text && st[-1] != '\n')
        st--;
    size_t n = (size_t)(end - st);
    if (n >= cap) n = cap - 1;
    memcpy(out, st, n);
    out[n] = '\0';
}

static void agent_say(btdac_t *b, const char *s)
{
    if (b->agent_in >= 0 && write(b->agent_in, s, strlen(s)) < 0) {
        /* the agent is gone; btdac_tick notices and restarts it */
    }
}

static void agent_stop(btdac_t *b)
{
    if (b->agent > 0) {
        agent_say(b, "quit\n");
        kill(b->agent, SIGTERM);
        waitpid(b->agent, NULL, 0);
    }
    if (b->agent_in >= 0) close(b->agent_in);
    if (b->agent_out >= 0) close(b->agent_out);
    b->agent = 0;
    b->agent_in = b->agent_out = -1;
    b->buflen = 0;
}

static int agent_start(btdac_t *b)
{
    int in[2], out[2];
    if (pipe(in) < 0)
        return -1;
    if (pipe(out) < 0) {
        close(in[0]); close(in[1]);
        return -1;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(in[0]); close(in[1]); close(out[0]); close(out[1]);
        return -1;
    }
    if (pid == 0) {
        dup2(in[0], 0);
        dup2(out[1], 1);
        dup2(out[1], 2);
        close(in[0]); close(in[1]); close(out[0]); close(out[1]);
        proc_close_from3();
        execlp(env_or("BTDAC_BTCTL", "bluetoothctl"), "bluetoothctl", (char *)NULL);
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    fcntl(out[0], F_SETFL, fcntl(out[0], F_GETFL) | O_NONBLOCK);
    fcntl(in[1], F_SETFD, FD_CLOEXEC);
    fcntl(out[0], F_SETFD, FD_CLOEXEC);
    b->agent = pid;
    b->agent_in = in[1];
    b->agent_out = out[0];
    b->buflen = 0;
    agent_say(b, "agent NoInputNoOutput\ndefault-agent\npairable on\ndiscoverable on\n");
    return 0;
}

/* Handles every complete line in b->buf; returns 1 if the screen changed. */
static int agent_lines(btdac_t *b)
{
    int changed = 0;
    char *start = b->buf, *nl;
    b->buf[b->buflen] = '\0';
    while ((nl = strchr(start, '\n')) != NULL) {
        *nl = '\0';
        char mac[18];
        switch (btdac_parse_agent_line(start, mac)) {
        case BTD_L_YES:
            agent_say(b, "yes\n");
            break;
        case BTD_L_TRUST: {
            char cmd[40];
            snprintf(cmd, sizeof cmd, "trust %s\n", mac);
            agent_say(b, cmd);
            b->paired++;
            changed = 1;
            break;
        }
        case BTD_L_CONN:
        case BTD_L_DISC:
            b->next_poll_ms = 0;   /* look at the link now */
            break;
        default:
            break;
        }
        start = nl + 1;
    }
    char m[18];
    if (strstr(start, "(yes/no): ") && btdac_parse_agent_line(start, m) == BTD_L_YES) {
        agent_say(b, "yes\n");         /* a question has no line end */
        start += strlen(start);
    }
    b->buflen = strlen(start);
    memmove(b->buf, start, b->buflen + 1);
    return changed;
}

static int agent_read(btdac_t *b)
{
    int changed = 0;
    for (;;) {
        if (b->buflen + 1 >= sizeof b->buf)
            b->buflen = 0;   /* one huge line: drop it */
        ssize_t n = read(b->agent_out, b->buf + b->buflen, sizeof b->buf - 1 - b->buflen);
        if (n > 0) {
            b->buflen += (size_t)n;
            changed |= agent_lines(b);
            continue;
        }
        if (n == 0) {   /* the agent exited */
            agent_stop(b);
            snprintf(b->msg, sizeof b->msg, "Pairing stopped");
            return 1;
        }
        break;   /* EAGAIN */
    }
    return changed;
}

/* ---- API ---- */

void btdac_init(btdac_t *b)
{
    memset(b, 0, sizeof *b);
    b->agent_in = b->agent_out = -1;
}

int btdac_start(btdac_t *b)
{
    if (b->state != BTD_OFF && b->state != BTD_FAILED)
        return -1;
    char log[160];
    tmp_path(log, sizeof log, "btdac-job.log");
    char *argv[] = {"sh", (char *)script(),
                    "start", NULL};
    b->job = spawn_to_file(argv, log);
    if (b->job < 0) {
        snprintf(b->msg, sizeof b->msg, "Its script did not run");
        b->state = BTD_FAILED;
        return -1;
    }
    b->connected = 0;
    b->name[0] = b->mac[0] = b->codec[0] = '\0';
    b->rate = 0;
    b->paired = 0;
    b->msg[0] = '\0';
    b->state = BTD_STARTING;
    return 0;
}

void btdac_stop(btdac_t *b)
{
    if (b->state == BTD_OFF)
        return;
    if (b->state == BTD_STOPPING) {
        b->fail_after_stop = 0;                     /* asked to leave: OFF when done */
        return;
    }
    if (b->state == BTD_STARTING && b->job > 0) {
        /* Never wait here: start can take a minute (bluetoothctl time-outs)
         * and the screen, keys and remote would freeze. btdac_tick runs stop
         * as soon as start has ended. */
        b->stop_after = 1;
        b->state = BTD_STOPPING;
        return;
    }
    agent_stop(b);
    if (b->poller > 0) {
        kill(b->poller, SIGKILL);
        waitpid(b->poller, NULL, 0);
        b->poller = 0;
    }
    char log[160];
    tmp_path(log, sizeof log, "btdac-job.log");
    char *argv[] = {"sh", (char *)script(),
                    "stop", NULL};
    b->job = spawn_to_file(argv, log);
    b->connected = 0;
    b->state = b->job > 0 ? BTD_STOPPING : BTD_OFF;
}

int btdac_tick(btdac_t *b, long now_ms)
{
    int changed = 0, st;
    char log[160], text[1024];
    tmp_path(log, sizeof log, "btdac-job.log");

    if ((b->state == BTD_STARTING || b->state == BTD_STOPPING) && b->job > 0 &&
        waitpid(b->job, &st, WNOHANG) == b->job) {
        int ok = WIFEXITED(st) && WEXITSTATUS(st) == 0;
        b->job = 0;
        if (b->state == BTD_STOPPING && b->stop_after) {
            /* start has ended (whatever it did): now stop */
            b->stop_after = 0;
            char *argv[] = {"sh", (char *)script(), "stop", NULL};
            b->job = spawn_to_file(argv, log);
            if (b->job <= 0) {
                b->job = 0;
                b->state = BTD_OFF;
            }
        } else if (b->state == BTD_STOPPING) {
            b->state = b->fail_after_stop ? BTD_FAILED : BTD_OFF;
            b->fail_after_stop = 0;
        } else if (ok && agent_start(b) == 0) {
            b->state = BTD_READY;
            b->next_poll_ms = now_ms;
        } else {
            read_file(log, text, sizeof text);
            last_line(text, b->msg, sizeof b->msg);
            if (!b->msg[0])
                snprintf(b->msg, sizeof b->msg, ok ? "Pairing did not start" : "Its script failed");
            b->state = BTD_FAILED;
            if (ok) {   /* sink is up but nothing can pair: undo it, without waiting */
                char *argv[] = {"sh", (char *)script(), "stop", NULL};
                pid_t p = spawn_to_file(argv, log);
                if (p > 0) {
                    b->job = p;
                    b->state = BTD_STOPPING;
                    b->fail_after_stop = 1;
                }
            }
        }
        changed = 1;
    }

    if (b->state != BTD_READY)
        return changed;

    if (b->agent_out >= 0)
        changed |= agent_read(b);

    /* The link: ask `bluealsa-aplay -L` every POLL_MS, into a file. */
    char list[160];
    tmp_path(list, sizeof list, "btdac-list.txt");
    if (b->poller > 0 && waitpid(b->poller, &st, WNOHANG) == b->poller) {
        b->poller = 0;
        read_file(list, text, sizeof text);
        char name[40], mac[18], codec[16];
        unsigned rate;
        int c = btdac_parse_list(text, name, sizeof name, mac, codec, sizeof codec, &rate);
        if (c != b->connected || (c && (strcmp(name, b->name) || rate != b->rate ||
                                        strcmp(codec, b->codec)))) {
            b->connected = c;
            snprintf(b->name, sizeof b->name, "%s", c ? name : "");
            snprintf(b->mac, sizeof b->mac, "%s", c ? mac : "");
            snprintf(b->codec, sizeof b->codec, "%s", c ? codec : "");
            b->rate = c ? rate : 0;
            changed = 1;
        }
    }
    if (b->poller == 0 && now_ms >= b->next_poll_ms) {
        char *argv[] = {(char *)env_or("BTDAC_APLAY", "bluealsa-aplay"), "-L", NULL};
        b->poller = spawn_to_file(argv, list);
        if (b->poller < 0)
            b->poller = 0;
        b->next_poll_ms = now_ms + POLL_MS;
    }
    return changed;
}

const char *btdac_state_text(const btdac_t *b)
{
    switch (b->state) {
    case BTD_STARTING: return "Starting…";
    case BTD_READY: return b->connected ? "Connected" : "Waiting for phone";
    case BTD_STOPPING: return "Stopping…";
    case BTD_FAILED: return "Failed";
    default: return "Off";
    }
}
