#include "bthp.h"
#include "proc.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "btdac.h"

#define START_MS 25000             /* the V1 loads the radio firmware at boot */
#define SEARCH_MS 30000
#define PAIR_MS 30000
#define CONNECT_MS 20000
#define SOUND_MS 12000             /* connected, but no sound link yet */
#define STOP_MS 3000
#define INFO_MS 1000               /* between two looks at the link */
#define CHECK_MS 10000             /* the same once it is up */
#define IDLE_OFF_MS 180000         /* on with nothing linked: radio off */

/* Pauses before each try to get lost headphones back. */
static const long again_ms[] = {4000, 10000, 20000, 40000, 60000};
#define N_AGAIN (int)(sizeof again_ms / sizeof again_ms[0])

static const char *env_or(const char *name, const char *def)
{
    const char *v = getenv(name);
    return v && *v ? v : def;
}

static void say(bthp_t *b, const char *cmd, const char *mac)
{
    char l[64];
    int n = snprintf(l, sizeof l, "%s%s%s\n", cmd, mac ? " " : "", mac ? mac : "");
    if (b->in >= 0 && write(b->in, l, (size_t)n) != n) {
        /* the child is gone; reading from it says so */
    }
}

static void fail(bthp_t *b, const char *why)
{
    snprintf(b->msg, sizeof b->msg, "%s", why);
}

/* ---- devices ---- */

static bthp_dev_t *find(bthp_t *b, const char *mac)
{
    for (int i = 0; i < b->ndev; i++)
        if (strcmp(b->dev[i].mac, mac) == 0)
            return &b->dev[i];
    return NULL;
}

const bthp_dev_t *bthp_find(const bthp_t *b, const char *mac)
{
    return find((bthp_t *)b, mac);
}

static void drop(bthp_t *b, bthp_dev_t *d)
{
    int i = (int)(d - b->dev);
    memmove(d, d + 1, sizeof *d * (size_t)(b->ndev - i - 1));
    b->ndev--;
    b->cur = -1;
}

static bthp_dev_t *add(bthp_t *b, const char *mac)
{
    bthp_dev_t *d = find(b, mac);
    if (d)
        return d;
    if (b->ndev == BTHP_MAX) {         /* full: a thing that is no headphone goes */
        int i = 0;
        while (i < b->ndev && (b->dev[i].audio || b->dev[i].paired))
            i++;
        if (i == b->ndev)
            return NULL;
        drop(b, &b->dev[i]);
    }
    d = &b->dev[b->ndev++];
    memset(d, 0, sizeof *d);
    snprintf(d->mac, sizeof d->mac, "%s", mac);
    return d;
}

/* The name bluetoothctl makes up from an address: "02-00-00-00-00-03". */
static int made_up(const char *name, const char *mac)
{
    if (strlen(name) != 17)
        return 0;
    for (int i = 0; i < 17; i++)
        if (name[i] != (mac[i] == ':' ? '-' : mac[i]))
            return 0;
    return 1;
}

static void go(bthp_t *b, bthp_state_t s, long ms)
{
    b->state = s;
    b->until = b->now + ms;
}

static void linked(bthp_t *b, const char *mac)
{
    if (b->searching) {
        say(b, "scan off", NULL);
        b->searching = 0;
    }
    snprintf(b->mac, sizeof b->mac, "%s", mac);
    snprintf(b->want, sizeof b->want, "%s", mac);
    b->msg[0] = '\0';
    b->next = b->now;
    b->codec[0] = '\0';
    b->rate = b->bits = 0;
    b->nudged = 0;
    go(b, HP_LINKED, SOUND_MS);
}

/* The link is down, or never came up. again: they went by themselves. */
static void unlinked(bthp_t *b, int again)
{
    b->rate = b->bits = 0;
    b->codec[0] = '\0';
    b->mac[0] = '\0';
    b->idle_from = b->now;
    if (again && b->want[0] && b->retry < N_AGAIN) {
        b->next = b->now + again_ms[b->retry++];
    } else {
        if (again && b->want[0])
            fail(b, "They do not answer");
        b->retry = 0;
    }
    go(b, HP_READY, 0);
}

static void link_now(bthp_t *b, const char *mac)
{
    if (b->searching) {                /* a search starves the connection */
        say(b, "scan off", NULL);
        b->searching = 0;
    }
    snprintf(b->mac, sizeof b->mac, "%s", mac);
    const bthp_dev_t *d = find(b, mac);
    if (d && d->paired) {
        say(b, "connect", mac);
        go(b, HP_CONNECTING, CONNECT_MS);
    } else {
        say(b, "pair", mac);
        go(b, HP_PAIRING, PAIR_MS);
    }
}

/* One property of a device, from "info" or a [CHG] line. */
static void prop(bthp_t *b, bthp_dev_t *d, const char *p)
{
    int yes = strstr(p, ": yes") != NULL;
    if (strncmp(p, "Name: ", 6) == 0 || strncmp(p, "Alias: ", 7) == 0) {
        const char *v = strchr(p, ':') + 2;
        if (*v && !made_up(v, d->mac)) {
            size_t n = strlen(v);
            if (n >= sizeof d->name) {
                n = sizeof d->name - 1;
                while (n && ((unsigned char)v[n] & 0xC0) == 0x80)
                    n--;               /* whole letters only */
            }
            memcpy(d->name, v, n);
            d->name[n] = '\0';
        }
    } else if (strncmp(p, "Class: ", 7) == 0) {
        d->audio |= ((strtoul(p + 7, NULL, 16) >> 8) & 0x1f) == 4;     /* audio/video */
    } else if (strncmp(p, "Icon: audio", 11) == 0) {
        d->audio = 1;
    } else if (strncmp(p, "UUID", 4) == 0) {
        d->audio |= strstr(p, "0000110b-") != NULL;                    /* audio sink */
    } else if (strncmp(p, "RSSI: ", 6) == 0) {
        d->near = 1;
    } else if (strncmp(p, "Paired: ", 8) == 0) {
        d->paired = yes;
        if (yes && b->state == HP_PAIRING && strcmp(d->mac, b->mac) == 0) {
            say(b, "trust", d->mac);
            say(b, "connect", d->mac);
            go(b, HP_CONNECTING, CONNECT_MS);
        }
    } else if (strncmp(p, "Connected: ", 11) == 0) {
        d->connected = yes;
        if (yes) {
            /* Headphones we know may come by themselves when turned on. (While
             * we connect, this is only the radio link: "Connection successful"
             * is the rest.) */
            if (b->state == HP_READY && d->audio && d->paired)
                linked(b, d->mac);
        } else if ((b->state == HP_LINKED || b->state == HP_ON) && strcmp(d->mac, b->mac) == 0) {
            unlinked(b, 1);
        }
    }
}

static void failed(bthp_t *b, const char *l)
{
    int pairing = b->state == HP_PAIRING;
    if (!pairing && strstr(l, "AlreadyConnected")) {
        char m[18];
        memcpy(m, b->mac, sizeof m);
        linked(b, m);
        return;
    }
    if (pairing && strstr(l, "AlreadyExists")) {
        say(b, "connect", b->mac);
        go(b, HP_CONNECTING, CONNECT_MS);
        return;
    }
    if (strstr(l, "InProgress"))       /* bluetoothd is on it; the time limit holds */
        return;
    if (!b->retry)
        fail(b, pairing ? "Pairing did not work" : "They do not answer");
    unlinked(b, b->retry > 0);
}

void bthp_line(bthp_t *b, const char *raw)
{
    char l[256], mac[18];
    bt_clean_line(raw ? raw : "", l, sizeof l);
    if (l[0] == '\t') {
        if (b->cur >= 0 && b->cur < b->ndev)
            prop(b, &b->dev[b->cur], l + 1);
        return;
    }
    b->cur = -1;
    if (strstr(l, "(yes/no)")) {
        /* Only what we asked for ourselves; a stranger gets no answer but no. */
        say(b, b->state == HP_PAIRING || b->state == HP_CONNECTING ? "yes" : "no", NULL);
        return;
    }
    if (strstr(l, "Enter PIN code")) {
        say(b, b->state == HP_PAIRING ? "0000" : "", NULL);
        return;
    }
    int connecting = b->state == HP_PAIRING || b->state == HP_CONNECTING;
    if (connecting && (strstr(l, "Failed to pair") || strstr(l, "Failed to connect"))) {
        failed(b, l);
        return;
    }
    if (b->state == HP_CONNECTING && strstr(l, "Connection successful")) {
        char m[18];
        memcpy(m, b->mac, sizeof m);
        linked(b, m);
        return;
    }
    if (connecting && strstr(l, " not available")) {
        if (!b->retry)
            fail(b, "Not found: are they on?");
        unlinked(b, b->retry > 0);
        return;
    }
    if (strstr(l, "Controller ") && strstr(l, "Powered: ")) {
        int on = strstr(l, "Powered: yes") != NULL;
        if (!on && b->state != HP_STARTING && b->state != HP_STOPPING && b->state != HP_OFF) {
            fail(b, "Bluetooth was turned off");
            unlinked(b, 0);
            bthp_stop(b);
        }
        return;
    }
    if (b->state == HP_STARTING && strstr(l, "power on succeeded")) {
        say(b, "discoverable off", NULL);
        say(b, "pairable on", NULL);
        say(b, "devices", NULL);
        b->idle_from = b->now;
        b->next = b->now + 700;        /* "devices" and "info" answer first */
        go(b, HP_READY, 0);
        return;
    }
    if (!bt_find_mac(l, mac))
        return;
    char *rest = strstr(l, mac) + 17;
    while (*rest == ' ')
        rest++;
    if (strncmp(l, "Device ", 7) == 0) {
        if (strncmp(rest, "(public)", 8) == 0 || strncmp(rest, "(random)", 8) == 0) {
            bthp_dev_t *d = find(b, mac);
            b->cur = d ? (int)(d - b->dev) : -1;
        } else if (add(b, mac)) {      /* a line of "devices" */
            say(b, "info", mac);
        }
    } else if (strncmp(l, "[NEW] Device", 12) == 0) {
        bthp_dev_t *d = add(b, mac);
        if (d) {
            char n[80];
            snprintf(n, sizeof n, "Name: %.70s", rest);
            prop(b, d, n);
            d->near = 1;
            say(b, "info", mac);
        }
    } else if (strncmp(l, "[CHG] Device", 12) == 0) {
        bthp_dev_t *d = find(b, mac);
        if (d) {
            prop(b, d, rest);
        } else if (strncmp(rest, "Connected: yes", 14) == 0 && add(b, mac)) {
            say(b, "info", mac);
        }
    } else if (strncmp(l, "[DEL] Device", 12) == 0) {
        bthp_dev_t *d = find(b, mac);
        if (d)
            drop(b, d);
    }
}

int bthp_parse_info(const char *text, char *codec, size_t cap, unsigned *rate, unsigned *bits)
{
    *rate = 0;
    *bits = 16;
    codec[0] = '\0';
    for (const char *p = text; p && *p;) {
        char l[160];
        size_t n = strcspn(p, "\n");
        snprintf(l, sizeof l, "%.*s", (int)(n < sizeof l ? n : sizeof l - 1), p);
        p += n + (p[n] == '\n');
        char *v = strstr(l, ": ");
        if (!v)
            continue;
        *v = '\0';
        v += 2;
        if (strcmp(l, "Sampling") == 0) {
            *rate = (unsigned)strtoul(v, NULL, 10);
        } else if (strcmp(l, "Format") == 0) {
            *bits = strstr(v, "24") || strstr(v, "32") ? 24 : 16;
        } else if (strcmp(l, "Selected codec") == 0) {
            snprintf(codec, cap, "%.*s", (int)strcspn(v, " :"), v);
        }
    }
    return *rate > 0;
}

/* ---- processes ---- */

static void hang_up(bthp_t *b)
{
    if (b->in >= 0)
        close(b->in);
    if (b->outfd >= 0)
        close(b->outfd);
    if (b->ctl > 0) {
        kill(b->ctl, SIGKILL);         /* the radio is off, or it hangs */
        waitpid(b->ctl, NULL, 0);
    }
    if (b->info > 0) {
        kill(b->info, SIGKILL);
        waitpid(b->info, NULL, 0);
    }
    b->ctl = b->info = 0;
    b->in = b->outfd = -1;
    b->buflen = 0;
    b->searching = 0;
    b->ndev = 0;
    b->cur = -1;
    b->mac[0] = '\0';
    b->rate = b->bits = 0;
    b->state = HP_OFF;
}

void bthp_init(bthp_t *b)
{
    memset(b, 0, sizeof *b);
    b->in = b->outfd = b->cur = -1;
}

int bthp_start(bthp_t *b, const char *mac, long now_ms)
{
    if (b->state != HP_OFF)
        return -1;
    int in[2], out[2];
    b->now = now_ms;
    if (pipe(in) < 0)
        return -1;
    if (pipe(out) < 0) {
        close(in[0]);
        close(in[1]);
        return -1;
    }
    pid_t pid = fork();
    if (pid == 0) {
        signal(SIGPIPE, SIG_DFL);
        dup2(in[0], 0);
        dup2(out[1], 1);
        dup2(out[1], 2);
        close(in[0]);
        close(in[1]);
        close(out[0]);
        close(out[1]);
        proc_close_from3();
        const char *c = env_or("BTHP_BTCTL", "bluetoothctl");
        execlp(c, c, (char *)NULL);
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    if (pid < 0) {
        close(in[1]);
        close(out[0]);
        fail(b, "Could not start Bluetooth");
        return -1;
    }
    fcntl(out[0], F_SETFL, fcntl(out[0], F_GETFL) | O_NONBLOCK);
    fcntl(in[1], F_SETFL, fcntl(in[1], F_GETFL) | O_NONBLOCK);
    fcntl(in[1], F_SETFD, FD_CLOEXEC);
    fcntl(out[0], F_SETFD, FD_CLOEXEC);
    b->ctl = pid;
    b->in = in[1];
    b->outfd = out[0];
    b->buflen = 0;
    b->ndev = 0;
    b->msg[0] = '\0';
    b->retry = 0;
    if (mac && mac[0])
        snprintf(b->want, sizeof b->want, "%s", mac);
    b->autoconn = mac && mac[0] ? 10 : 0;   /* looks for what it knows about them */
    b->next = now_ms + 1;              /* 0: the radio was asked for */
    go(b, HP_STARTING, START_MS);
    return 0;
}

void bthp_stop(bthp_t *b)
{
    if (b->state == HP_OFF || b->state == HP_STOPPING)
        return;
    if (b->searching)
        say(b, "scan off", NULL);
    if (b->mac[0])
        say(b, "disconnect", b->mac);
    say(b, "power off", NULL);
    say(b, "quit", NULL);
    b->searching = 0;
    b->rate = b->bits = 0;
    b->retry = 0;
    go(b, HP_STOPPING, STOP_MS);
}

void bthp_quit(bthp_t *b)
{
    bthp_stop(b);
    for (int i = 0; i < STOP_MS / 20 && b->state != HP_OFF; i++) {
        bthp_tick(b, b->now + 20);
        if (b->state != HP_OFF)
            usleep(20000);
    }
    if (b->state != HP_OFF)
        hang_up(b);
}

void bthp_search(bthp_t *b)
{
    if (b->state != HP_READY || b->searching)
        return;
    for (int i = 0; i < b->ndev; i++)
        b->dev[i].near = 0;
    say(b, "menu scan", NULL);
    say(b, "transport bredr", NULL);   /* headphones, not beacons and tags */
    say(b, "back", NULL);
    say(b, "scan on", NULL);
    b->searching = 1;
    b->retry = 0;
    b->msg[0] = '\0';
    b->search_until = b->now + SEARCH_MS;
}

int bthp_connect(bthp_t *b, const char *mac)
{
    if (b->state == HP_OFF || b->state == HP_STARTING || b->state == HP_STOPPING)
        return -1;
    if (b->mac[0] && strcmp(b->mac, mac) != 0) {
        const bthp_dev_t *d = find(b, b->mac);
        if (d && d->connected)
            say(b, "disconnect", b->mac);
    } else if (b->mac[0]) {
        return 0;                      /* already there, or on the way */
    }
    b->retry = 0;
    b->msg[0] = '\0';
    link_now(b, mac);
    return 0;
}

void bthp_disconnect(bthp_t *b)
{
    if (!b->mac[0])
        return;
    say(b, "disconnect", b->mac);
    b->retry = 0;
    unlinked(b, 0);
}

void bthp_forget(bthp_t *b, const char *mac)
{
    if (strcmp(b->mac, mac) == 0) {
        b->retry = 0;
        unlinked(b, 0);
    }
    if (strcmp(b->want, mac) == 0)
        b->want[0] = '\0';
    say(b, "remove", mac);
    bthp_dev_t *d = find(b, mac);
    if (d)
        drop(b, d);
}

static int read_ctl(bthp_t *b)
{
    int got = 0;
    for (;;) {
        ssize_t n = read(b->outfd, b->buf + b->buflen, sizeof b->buf - 1 - b->buflen);
        if (n == 0)
            return -1;                 /* it exited */
        if (n < 0)
            return got;
        got = 1;
        b->buflen += (size_t)n;
        b->buf[b->buflen] = '\0';
        char *s = b->buf, *nl;
        while ((nl = strchr(s, '\n')) != NULL) {
            *nl = '\0';
            bthp_line(b, s);
            s = nl + 1;
        }
        /* A question has no line end. */
        if (strstr(s, "(yes/no): ") || strstr(s, "PIN code: ")) {
            bthp_line(b, s);
            s += strlen(s);
        }
        b->buflen = strlen(s);
        memmove(b->buf, s, b->buflen + 1);
        if (b->buflen + 1 >= sizeof b->buf)
            b->buflen = 0;             /* one huge line: drop it */
    }
}

/* Asks bluealsa about the link, into a file. */
static void ask_info(bthp_t *b, const char *file)
{
    char path[80], m[18];
    snprintf(m, sizeof m, "%s", b->mac);
    for (char *c = m; *c; c++)
        if (*c == ':')
            *c = '_';
    snprintf(path, sizeof path, "/org/bluealsa/hci0/dev_%s/a2dpsrc/sink", m);
    pid_t pid = fork();
    if (pid == 0) {
        int fd = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0644), nul = open("/dev/null", O_RDWR);
        dup2(nul, 0);
        dup2(fd, 1);
        dup2(nul, 2);
        proc_close_from3();
        const char *c = env_or("BTHP_CLI", "bluealsa-cli");
        execlp(c, c, "info", path, (char *)NULL);
        _exit(127);
    }
    b->info = pid > 0 ? pid : 0;
}

static void look_at_link(bthp_t *b)
{
    char file[160];
    snprintf(file, sizeof file, "%s/bthp-info.txt", env_or("BTHP_TMP", "/tmp"));
    if (b->info > 0) {
        int st;
        if (waitpid(b->info, &st, WNOHANG) != b->info)
            return;
        b->info = 0;
        b->next = b->now + INFO_MS;
        char text[1024] = "", codec[16];
        unsigned rate, bits;
        FILE *f = fopen(file, "r");
        if (f) {
            text[fread(text, 1, sizeof text - 1, f)] = '\0';
            fclose(f);
        }
        if (WIFEXITED(st) && WEXITSTATUS(st) == 0 &&
            bthp_parse_info(text, codec, sizeof codec, &rate, &bits)) {
            snprintf(b->codec, sizeof b->codec, "%s", codec);
            b->rate = rate;
            b->bits = bits;
            b->retry = 0;
            b->state = HP_ON;
            b->next = b->now + CHECK_MS;
        } else if (b->state == HP_ON) {
            char m[18];
            memcpy(m, b->mac, sizeof m);
            linked(b, m);              /* the sound link went, the rest did not */
        }
    } else if (b->now >= b->next) {
        ask_info(b, file);
    }
}

int bthp_tick(bthp_t *b, long now_ms)
{
    b->now = now_ms;
    if (b->state == HP_OFF)
        return 0;
    int s0 = b->state, n0 = b->ndev, q0 = b->searching;
    unsigned r0 = b->rate, t0 = b->bits;
    int changed = 0;

    int got = read_ctl(b);
    if (got < 0) {
        int asked = b->state == HP_STOPPING;
        hang_up(b);
        if (!asked)
            fail(b, "Bluetooth stopped");
        return 1;
    }
    changed |= got;

    switch (b->state) {
    case HP_STARTING:
        /* bt_init turns the radio off at its end: not before that. */
        if (b->next && now_ms >= b->next) {
            b->next = now_ms + 500;
            if (access(env_or("BTHP_READY", "/tmp/bt_init_ok"), F_OK) == 0) {
                say(b, "agent off", NULL);
                say(b, "agent NoInputNoOutput", NULL);
                say(b, "default-agent", NULL);
                say(b, "power on", NULL);
                b->next = 0;
            }
        }
        if (now_ms >= b->until) {
            fail(b, "Bluetooth did not start");
            bthp_stop(b);
        }
        break;
    case HP_READY:
        if (b->searching && now_ms >= b->search_until) {
            say(b, "scan off", NULL);
            b->searching = 0;
            b->idle_from = now_ms;
        }
        const bthp_dev_t *w = b->autoconn > 1 ? find(b, b->want) : NULL;
        if (b->autoconn > 1 && now_ms >= b->next && !(w && w->paired)) {
            b->autoconn--;             /* not told yet (a busy start): do not pair again */
            b->next = now_ms + 400;
        } else if ((b->autoconn || b->retry) && now_ms >= b->next && !b->searching) {
            if (b->autoconn && !b->retry)
                b->retry = 1;          /* the first of the tries */
            b->autoconn = 0;
            if (find(b, b->want)) {
                link_now(b, b->want);
            } else {                   /* unpaired meanwhile */
                b->want[0] = '\0';
                b->retry = 0;
            }
        } else if (!b->searching && !b->retry && now_ms - b->idle_from >= IDLE_OFF_MS) {
            bthp_stop(b);
        }
        break;
    case HP_PAIRING:
    case HP_CONNECTING:
        if (now_ms >= b->until) {
            say(b, "disconnect", b->mac);
            failed(b, "");
        }
        break;
    case HP_LINKED:
        look_at_link(b);
        if (b->state == HP_LINKED && !b->nudged && now_ms >= b->until - SOUND_MS + 4000) {
            b->nudged = 1;             /* they came by themselves, without the sound */
            say(b, "connect", b->mac);
        }
        if (b->state == HP_LINKED && now_ms >= b->until) {
            say(b, "disconnect", b->mac);
            fail(b, "They take no music");
            b->retry = 0;
            unlinked(b, 0);
        }
        break;
    case HP_ON:
        look_at_link(b);
        break;
    case HP_STOPPING:
        if (now_ms >= b->until)
            hang_up(b);
        break;
    default:
        break;
    }
    return changed || b->state != (bthp_state_t)s0 || b->ndev != n0 || b->searching != q0 ||
           b->rate != r0 || b->bits != t0;
}

const char *bthp_state_text(const bthp_t *b)
{
    switch (b->state) {
    case HP_OFF: return "Off";
    case HP_STARTING: return "Starting";
    case HP_READY: return b->searching ? "Searching" : b->retry ? "Reconnecting" : "On";
    case HP_PAIRING: return "Pairing";
    case HP_CONNECTING: return b->retry ? "Reconnecting" : "Connecting";
    case HP_LINKED: return "Connecting";
    case HP_ON: return "Connected";
    default: return "Stopping";
    }
}
