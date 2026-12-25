#include "blescan.h"

#include <stdlib.h>
#include <sys/wait.h>
#include <signal.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "audio.h"

/* ---- what was heard ---- */

void blescan_init(blescan_t *b)
{
    memset(b, 0, sizeof *b);
}

int blescan_find(const blescan_t *b, const uint8_t addr[6])
{
    for (int i = 0; i < b->n; i++)
        if (memcmp(b->d[i].addr, addr, 6) == 0)
            return i;
    return -1;
}

static int by_appearance(unsigned a)
{
    switch (a >> 6) {
    case 1: return BLE_PHONE;
    case 2: return BLE_COMPUTER;
    case 3: return BLE_WATCH;
    case 5: return BLE_TV;
    case 15: return BLE_INPUT;
    case 13: case 17: case 49: return BLE_HEALTH;
    case 33: case 34: case 37: case 41: return BLE_AUDIO;
    default: return BLE_UNKNOWN;
    }
}

static int by_company(const uint8_t *v, int n)
{
    unsigned co = v[0] | (unsigned)v[1] << 8;
    if (co == 0x0006)
        return BLE_WINDOWS;
    if (co != 0x004c)
        return BLE_UNKNOWN;
    /* Apple: a run of type, length, data */
    int kind = BLE_APPLE;
    for (int i = 2; i + 1 < n; i += 2 + v[i + 1]) {
        switch (v[i]) {
        case 0x02: return BLE_BEACON;
        case 0x07: return BLE_AIRPODS;
        case 0x09: kind = BLE_APPLETV; break;
        case 0x12: return v[i + 1] >= 0x19 ? BLE_TAG : BLE_FINDMY;
        }
    }
    return kind;
}

/* An Apple message is not encrypted where it tells the owner's other devices
 * how it is. Only that is read, never the hashes and keys next to it. */
static void apple_state(ble_dev_t *d, const uint8_t *v, int n)
{
    for (int i = 2; i + 1 < n && i + 2 + v[i + 1] <= n; i += 2 + v[i + 1]) {
        const uint8_t *p = v + i + 2;
        int len = v[i + 1];
        if (v[i] == 0x10 && len >= 2) {
            d->act = (uint8_t)((p[0] & 15) + 1);
            d->wifi = (p[1] & 4) != 0;
        } else if (v[i] == 0x07 && len >= 6 && p[0] == 0x01) {
            int b[3] = { p[4] >> 4, p[4] & 15, p[5] & 15 };        /* tens of percent; 15: not there */
            for (int k = 0; k < 3; k++)
                d->bat[k] = (uint8_t)(b[k] <= 10 ? b[k] * 10 + 1 : 0);
        } else if (v[i] == 0x09) {
            d->says |= BLE_SAYS_AIRPLAY;
        } else if (v[i] == 0x0c) {
            d->says |= BLE_SAYS_HANDOFF;
        } else if (v[i] == 0x0e) {
            d->says |= BLE_SAYS_HOTSPOT;
        }
    }
}

const char *ble_act_text(int act)
{
    static char other[24];
    switch (act - 1) {
    case -1: case 0x0: return "Does not say";
    case 0x1: return "Keeps it private";
    case 0x3: return "Idle";
    case 0x5: return "Audio, screen off";
    case 0x7: return "Screen on";
    case 0x9: return "Playing a video";
    case 0xa: return "On a wrist";
    case 0xb: return "In use";
    case 0xd: return "Driving";
    case 0xe: return "On a call";
    }
    snprintf(other, sizeof other, "Unknown state %d", act - 1);
    return other;
}

int ble_act_known(int act)
{
    return act > 1 && strncmp(ble_act_text(act), "Unknown", 7) != 0;
}

int ble_in_use(int act)
{
    int a = act - 1;
    return a == 0x7 || a == 0x9 || a == 0xb || a == 0xd || a == 0xe;
}

static int by_service(unsigned u)
{
    switch (u) {
    case 0xfd59: case 0xfd5a: return BLE_SMARTTAG;
    case 0xfeed: case 0xfeec: return BLE_TILE;
    case 0xfe2c: return BLE_FASTPAIR;
    case 0xfe33: return BLE_CHIPOLO;
    case 0xfcb2: return BLE_TRACKER;
    case 0x180d: return BLE_HEALTH;
    case 0x1812: return BLE_INPUT;
    default: return BLE_UNKNOWN;
    }
}

/* The data a tag sends with its service, after the two bytes of the service:
 * is its owner away? 1, 0, or -1 when this is no such message.
 *   fd5a SmartTag: the low 3 bits are its state, 3 = away for over a day. In the
 *        states before that it has a new address every 15 min.
 *   feaa Find Hub: 40 normal, 41 away. Other first bytes are beacons.
 *   fcb2 IETF DULT draft: the network, then bit 0 set while the owner is near.
 *   fe33 Chipolo: bit 0 of the second byte (from AirGuard's source).
 *   feed Tile: does not say, so it counts as away. */
static int owner_away(unsigned u, const uint8_t *v, int n)
{
    switch (u) {
    case 0xfd5a: return n < 1 ? -1 : (v[0] & 7) == 3;
    case 0xfeaa: return n < 1 || (v[0] & 0xfe) != 0x40 ? -1 : v[0] & 1;
    case 0xfcb2: return n < 2 ? -1 : !(v[1] & 1);
    case 0xfe33: return n < 2 ? -1 : v[1] & 1;
    case 0xfeed: return 1;
    default: return -1;
    }
}

/* Printable text only, cut on a whole letter. */
static void set_name(char out[32], const uint8_t *v, int n)
{
    int k = 0;
    for (int i = 0; i < n;) {
        int len = v[i] < 0x80 ? 1 : (v[i] & 0xe0) == 0xc0 ? 2 : (v[i] & 0xf0) == 0xe0 ? 3 :
                  (v[i] & 0xf8) == 0xf0 ? 4 : 0;
        int ok = len && i + len <= n && !(len == 1 && (v[i] < 0x20 || v[i] == 0x7f));
        for (int j = 1; ok && j < len; j++)
            ok = (v[i + j] & 0xc0) == 0x80;
        if (!ok) {
            i++;
            continue;
        }
        if (k + len > 31)
            break;
        memcpy(out + k, v + i, (size_t)len);
        k += len;
        i += len;
    }
    while (k && out[k - 1] == ' ')
        k--;
    out[k] = '\0';
}

static void read_adv(ble_dev_t *d, const uint8_t *v, int n)
{
    int maker = BLE_UNKNOWN, service = BLE_UNKNOWN, looks = BLE_UNKNOWN;
    for (int i = 0; i < n;) {
        int len = v[i];
        if (!len || i + 1 + len > n)
            break;
        int type = v[i + 1];
        const uint8_t *p = v + i + 2;
        int k = len - 1;
        if ((type == 0x09 || (type == 0x08 && !d->name[0])) && k > 0) {
            set_name(d->name, p, k);
        } else if (type == 0xff && k >= 2) {
            maker = by_company(p, k);
            if (p[0] == 0x4c && p[1] == 0)
                apple_state(d, p, k);
            if (maker == BLE_TAG || maker == BLE_FINDMY)
                d->away = maker == BLE_TAG;
        } else if (type == 0x19 && k >= 2) {
            looks = by_appearance(p[0] | (unsigned)p[1] << 8);
        } else if (type == 0x02 || type == 0x03) {
            for (int j = 0; j + 1 < k && !service; j += 2)
                service = by_service(p[j] | (unsigned)p[j + 1] << 8);
        } else if (type == 0x16 && k >= 2) {
            unsigned u = p[0] | (unsigned)p[1] << 8;
            int a = owner_away(u, p + 2, k - 2);
            if (a >= 0)
                d->away = (uint8_t)a;
            if (!service)
                service = u != 0xfeaa ? by_service(u) : a >= 0 ? BLE_GOOGLE : BLE_BEACON;
        }
        i += 1 + len;
    }
    int kind = service ? service : looks ? looks : maker;
    /* An iPhone sends several messages in turn: the general one does not undo
     * what a more exact one said. */
    if (kind && !(kind == BLE_APPLE && d->kind))
        d->kind = (uint8_t)kind;
}

static void report(blescan_t *b, const uint8_t *addr, int random, int rssi,
                   const uint8_t *adv, int n, long now)
{
    int i = blescan_find(b, addr);
    if (i < 0) {
        if (b->n < BLE_MAX) {
            i = b->n++;
        } else {                   /* full: the weakest one goes, if weaker */
            i = 0;
            for (int j = 1; j < b->n; j++)
                if (b->d[j].level < b->d[i].level)
                    i = j;
            if (b->d[i].level >= rssi * 16)
                return;
        }
        memset(&b->d[i], 0, sizeof b->d[i]);
        memcpy(b->d[i].addr, addr, 6);
        b->d[i].random = (uint8_t)random;
        b->d[i].level = (int16_t)(rssi * 16);
        b->d[i].first_ms = now;
    }
    ble_dev_t *d = &b->d[i];
    /* The strength jumps about by 10 dB, so it is smoothed; a rise counts more
     * than a fall, and one message counts more when they come seldom. */
    int diff = rssi * 16 - d->level;
    long gap = now - d->last_ms;
    int part = (diff > 0 ? 40 : 20) + (int)(gap < 0 || !d->seen ? 0 : gap > 1000 ? 30 : gap * 30 / 1000);
    d->level = (int16_t)(d->level + diff * part / 100);
    d->rssi = (int8_t)rssi;
    d->last_ms = now;
    d->seen++;
    read_adv(d, adv, n);
}

int blescan_packet(blescan_t *b, const uint8_t *p, size_t len, long now)
{
    /* 04 3e <len> 02 <reports> then for each: type, address type, address,
     * data length, data, strength */
    if (len < 5 || p[0] != 0x04 || p[1] != 0x3e || p[3] != 0x02 || (size_t)p[2] + 3 > len)
        return 0;
    size_t end = (size_t)p[2] + 3, i = 5;
    int got = 0;
    for (int k = 0; k < p[4]; k++) {
        if (i + 9 > end)
            break;
        int n = p[i + 8];
        if (i + 9 + (size_t)n + 1 > end)
            break;
        int rssi = (int8_t)p[i + 9 + n];
        if (rssi < 0 && rssi >= -120) {          /* 127: not known */
            report(b, p + i + 2, p[i + 1] & 1, rssi, p + i + 9, n, now);
            got++;
        }
        i += 10 + (size_t)n;
    }
    b->reports += (unsigned)got;
    return got;
}

int blescan_expire(blescan_t *b, long now, const uint8_t keep[6])
{
    int k = 0;
    for (int i = 0; i < b->n; i++) {
        if (now - b->d[i].last_ms > BLE_GONE_MS && !(keep && memcmp(b->d[i].addr, keep, 6) == 0))
            continue;
        if (k != i)
            b->d[k] = b->d[i];
        k++;
    }
    int gone = k != b->n;
    b->n = k;
    return gone;
}

void blescan_sort(blescan_t *b)
{
    for (int i = 1; i < b->n; i++) {
        ble_dev_t x = b->d[i];
        int j = i;
        while (j > 0 && x.level > b->d[j - 1].level + 6 * 16) {
            b->d[j] = b->d[j - 1];
            j--;
        }
        b->d[j] = x;
    }
}

int ble_dbm(const ble_dev_t *d)
{
    return (d->level - 8) / 16;
}

int ble_percent(int dbm)
{
    int v = (dbm + 100) * 100 / 65;
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

const char *ble_near_text(int dbm)
{
    return dbm >= -50 ? "Very close" : dbm >= -65 ? "Close" : dbm >= -80 ? "Nearby" : "Far";
}

const char *ble_kind_text(int kind)
{
    static const char *const t[BLE_N_KINDS] = {
        "Unknown", "Find My tag", "Find My", "AirPods", "Apple device", "Apple TV or Mac", "Beacon",
        "SmartTag", "Tile", "Earbuds", "Windows PC", "Audio", "Watch", "Phone", "Computer",
        "Keyboard or mouse", "Health sensor", "TV", "Find Hub tag", "Chipolo", "Tracker tag",
    };
    return kind >= 0 && kind < BLE_N_KINDS ? t[kind] : t[0];
}

int ble_is_tag(int kind)
{
    return kind == BLE_TAG || kind == BLE_SMARTTAG || kind == BLE_TILE || kind == BLE_GOOGLE ||
           kind == BLE_CHIPOLO || kind == BLE_TRACKER;
}

void ble_label(const ble_dev_t *d, char *out, size_t cap)
{
    if (d->name[0])
        snprintf(out, cap, "%s", d->name);
    else
        snprintf(out, cap, "%s %02X%02X", ble_kind_text(d->kind), d->addr[1], d->addr[0]);
}

/* ---- radio ---- */

static char hw_err[64];

const char *blehw_error(void)
{
    return hw_err;
}

/* On our own OS Bluetooth is off until something asks for it with v1-radio,
 * and then needs about 8 s. The vendor's system has no such program and starts
 * Bluetooth itself. */
static pid_t waker;                /* `v1-radio bt-wait`, 0 none */

static const char *env_or(const char *name, const char *def)
{
    const char *v = getenv(name);
    return v && *v ? v : def;
}

/* 1 when Bluetooth is being started, 0 when there is nothing to wait for. */
static int wake_start(void)
{
    const char *cmd = env_or("BLE_RADIO", "/usr/bin/v1-radio");
    if (access(cmd, X_OK) != 0 || access(env_or("BLE_READY", "/tmp/bt_init_ok"), F_OK) == 0)
        return 0;
    pid_t pid = fork();
    if (pid == 0) {
        /* The Bluetooth programs stay behind: they must not hold the player's
         * files (the card, the keys) open. */
        int nul = open("/dev/null", O_RDWR);
        for (int i = 0; i < 3; i++)
            dup2(nul, i);
        for (int i = 3; i < 1024; i++)
            close(i);
        signal(SIGPIPE, SIG_DFL);
        execl(cmd, cmd, "bt-wait", (char *)NULL);
        _exit(127);
    }
    waker = pid > 0 ? pid : 0;
    return waker != 0;
}

/* 1 still starting, 0 done, -1 it failed. */
static int wake_poll(void)
{
    int st = 0;
    pid_t r = waitpid(waker, &st, WNOHANG);
    if (r == 0 || (r < 0 && errno == EINTR))
        return 1;
    waker = 0;
    return r > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0 ? 0 : -1;
}

/* Only stops the waiting: a start that is on its way finishes by itself. */
static void wake_stop(void)
{
    if (!waker)
        return;
    kill(waker, SIGKILL);
    while (waitpid(waker, NULL, 0) < 0 && errno == EINTR)
        ;
    waker = 0;
}

static int hw_open(void);
static int hw_read(blescan_t *b, long now);
static void hw_close(void);
static int hw_is_open(void);

int blehw_start(void)
{
    if (blehw_on())
        return 0;
    hw_err[0] = '\0';
    return wake_start() ? 0 : hw_open();
}

int blehw_poll(blescan_t *b, long now)
{
    if (waker) {
        int w = wake_poll();
        if (w > 0)
            return 0;
        if (w < 0) {
            snprintf(hw_err, sizeof hw_err, "Bluetooth did not start");
            return -1;
        }
        if (hw_open() != 0)
            return -1;
    }
    return hw_read(b, now);
}

void blehw_stop(void)
{
    wake_stop();
    hw_close();
}

int blehw_on(void)
{
    return waker || hw_is_open();
}

int blehw_starting(void)
{
    return waker != 0;
}

#ifdef PLAYER_DEVICE

/* The few constants of <bluetooth/hci.h> that are needed. */
#define HCI_PROTO 1
#define HCI_UP _IOW('H', 201, int)
#define HCI_DOWN _IOW('H', 202, int)
#define HCI_INFO _IOR('H', 211, int)
#define OCF_SCAN_PARAM 0x000b
#define OCF_SCAN_ON 0x000c

struct hci_addr {
    unsigned short family, dev, channel;
};
struct hci_filter {
    uint32_t type, event[2];
    uint16_t opcode;
};
/* struct hci_dev_info: only the flags are read, the rest is room. */
struct hci_info {
    uint16_t dev;
    char name[8];
    uint8_t addr[6];
    uint32_t flags;
    uint8_t rest[128];
};

static int hw_fd = -1, hw_was_up;

/* Sends one command and waits for its answer. The status byte, -1 on none. */
static int hci_cmd(int ocf, const uint8_t *arg, int n)
{
    uint8_t c[16] = { 1, (uint8_t)ocf, 0x08 << 2, (uint8_t)n };
    memcpy(c + 4, arg, (size_t)n);
    if (write(hw_fd, c, (size_t)n + 4) != n + 4)
        return -1;
    for (int tries = 0; tries < 50; tries++) {
        struct pollfd p = { hw_fd, POLLIN, 0 };
        if (poll(&p, 1, 1000) <= 0)
            return -1;
        uint8_t r[260];
        ssize_t k = read(hw_fd, r, sizeof r);
        if (k >= 7 && r[1] == 0x0e && r[4] == c[1] && r[5] == c[2])
            return r[6];
        if (k >= 7 && r[1] == 0x0f && r[5] == c[1] && r[6] == c[2])
            return r[3];
    }
    return -1;
}

static int hw_fail(const char *why)
{
    snprintf(hw_err, sizeof hw_err, "%s", why);
    if (hw_fd >= 0) {
        if (!hw_was_up)
            (void)ioctl(hw_fd, HCI_DOWN, 0);
        close(hw_fd);
        hw_fd = -1;
    }
    return -1;
}

static int hw_open(void)
{
    hw_was_up = 1;
    hw_fd = socket(31 /* AF_BLUETOOTH */, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, HCI_PROTO);
    if (hw_fd < 0)
        return hw_fail("No Bluetooth on this build");
    struct hci_info in;
    memset(&in, 0, sizeof in);
    if (ioctl(hw_fd, HCI_INFO, &in) != 0)
        return hw_fail("The Bluetooth chip is not there");
    hw_was_up = (int)(in.flags & 1);
    if (!hw_was_up && ioctl(hw_fd, HCI_UP, 0) != 0 && errno != EALREADY)
        return hw_fail("Bluetooth did not start");
    struct hci_addr a = { 31, 0, 0 };
    /* events only: command complete, command status, LE */
    struct hci_filter f = { 1u << 4, { 1u << 0x0e | 1u << 0x0f, 1u << (0x3e - 32) }, 0 };
    if (setsockopt(hw_fd, 0 /* SOL_HCI */, 2 /* HCI_FILTER */, &f, sizeof f) != 0 ||
        bind(hw_fd, (struct sockaddr *)&a, sizeof a) != 0)
        return hw_fail("Bluetooth is busy");
    static const uint8_t off[2] = { 0, 0 }, on[2] = { 1, 0 };
    /* passive; every 60 ms listen for 60 ms; no filter */
    static const uint8_t par[7] = { 0, 0x60, 0, 0x60, 0, 0, 0 };
    (void)hci_cmd(OCF_SCAN_ON, off, 2);          /* one may be running */
    int st = hci_cmd(OCF_SCAN_PARAM, par, 7);
    if (st == 0)
        st = hci_cmd(OCF_SCAN_ON, on, 2);
    if (st != 0)
        return hw_fail("Bluetooth would not listen");
    return 0;
}

static int hw_read(blescan_t *b, long now)
{
    if (hw_fd < 0)
        return -1;
    int got = 0;
    for (int i = 0; i < 200; i++) {
        uint8_t p[260];
        ssize_t n = read(hw_fd, p, sizeof p);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && errno == EAGAIN)
            break;
        if (n <= 0) {
            hw_was_up = 1;                       /* leave it alone */
            return hw_fail("Bluetooth stopped");
        }
        got += blescan_packet(b, p, (size_t)n, now);
    }
    return got;
}

static void hw_close(void)
{
    if (hw_fd < 0)
        return;
    static const uint8_t off[2] = { 0, 0 };
    (void)hci_cmd(OCF_SCAN_ON, off, 2);
    if (!hw_was_up)
        (void)ioctl(hw_fd, HCI_DOWN, 0);
    close(hw_fd);
    hw_fd = -1;
}

static int hw_is_open(void)
{
    return hw_fd >= 0;
}

#else /* host builds, Linux too: tests feed packets themselves */

static int sim_on;
static int hw_open(void) { sim_on = 1; return 0; }
static int hw_read(blescan_t *b, long now) { (void)b; (void)now; return sim_on ? 0 : -1; }
static void hw_close(void) { sim_on = 0; }
static int hw_is_open(void) { return sim_on; }

#endif

/* ---- clicks ---- */

int ble_click_ms(int dbm)
{
    int p = ble_percent(dbm), q = 100 - p;
    return 45 + 1155 * q * q / 10000;
}

void ble_click_fill(int16_t *st, unsigned frames, unsigned rate, int gap_ms, int amp,
                    int *left, int *pos)
{
    int gap = (int)(rate / 1000) * gap_ms, len = (int)(rate / 250);   /* 4 ms */
    if (*left > gap)               /* came closer: do not wait out the old gap */
        *left = gap;
    for (unsigned i = 0; i < frames; i++) {
        if (*pos < 0 && gap_ms > 0 && --*left <= 0) {
            *pos = 0;
            *left = gap;
        }
        int v = 0;
        if (*pos >= 0) {
            /* a dying 2 kHz square, softer at its edges than a full step */
            int half = (int)(rate / 4000), e = amp - amp * *pos / len;
            v = (*pos / half) & 1 ? -e : e;
            if (++*pos >= len)
                *pos = -1;
        }
        st[2 * i] = st[2 * i + 1] = (int16_t)v;
    }
}

#define G_RATE 48000u
#define G_CHUNK 960u                /* 20 ms */
#define G_AMP 6000                 /* -15 dB; the volume keys work on the DAC */

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thr;
static int g_alive, g_stop, g_gap;

static void *geiger(void *arg)
{
    (void)arg;
    int left = 0, pos = -1;
    int16_t st[2 * G_CHUNK];
    for (;;) {
        pthread_mutex_lock(&g_mu);
        int stop = g_stop, gap = g_gap;
        pthread_mutex_unlock(&g_mu);
        if (stop)
            break;
        ble_click_fill(st, G_CHUNK, G_RATE, gap, G_AMP, &left, &pos);
        if (audio_write(st, G_CHUNK) != 0)
            break;
    }
    return NULL;
}

int blegeiger_start(void)
{
    if (g_alive)
        return 0;
    if (audio_open(G_RATE, 2) != 0)
        return -1;
    g_stop = 0;
    g_gap = 0;
    if (pthread_create(&g_thr, NULL, geiger, NULL) != 0) {
        audio_close();
        return -1;
    }
    g_alive = 1;
    return 0;
}

void blegeiger_set(int dbm, int heard)
{
    pthread_mutex_lock(&g_mu);
    g_gap = heard ? ble_click_ms(dbm) : 0;
    pthread_mutex_unlock(&g_mu);
}

void blegeiger_stop(void)
{
    if (!g_alive)
        return;
    pthread_mutex_lock(&g_mu);
    g_stop = 1;
    pthread_mutex_unlock(&g_mu);
    pthread_join(g_thr, NULL);
    g_alive = 0;
    audio_close();
}

int blegeiger_on(void)
{
    return g_alive;
}
