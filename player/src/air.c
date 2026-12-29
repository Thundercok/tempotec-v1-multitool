#include "air.h"

#include <string.h>

void air_start(air_t *a, uint64_t salt, long now)
{
    memset(a, 0, sizeof *a);
    a->salt = salt;
    a->slot = a->step = now;
}

static int free_note(const air_t *a, int router)
{
    /* routers low, all others high; neighbours far apart as long as there is room */
    static const int low[] = {0, 3, 5, 2, 4, 1}, high[] = {9, 12, 7, 14, 10, 6, 13, 8, 11};
    const int *n = router ? low : high, k = router ? 6 : 9;
    for (int i = 0; i < k; i++) {
        int used = 0;
        for (int j = 0; j < AIR_MAX; j++)
            used |= a->s[j].id && a->s[j].note == n[i];
        if (!used)
            return n[i];
    }
    return n[a->packets % (unsigned)k];
}

static air_sender_t *sender(air_t *a, uint64_t id, long now)
{
    air_sender_t *spare = NULL;
    for (int i = 0; i < AIR_MAX; i++) {
        air_sender_t *s = &a->s[i];
        if (s->id == id)
            return s;
        if (!s->id ? !spare || spare->id : !spare || (spare->id && s->last < spare->last))
            spare = s;                 /* an empty place, else the one silent longest */
    }
    if (spare->id && (now - spare->last < 3000 || spare->id == a->only))
        return NULL;                   /* all talk: no room for one more */
    memset(spare, 0, sizeof *spare);
    return spare;
}

int air_packet(air_t *a, const uint8_t *b, int n, int len, long now)
{
    if (n < 16 || (b[0] & 3))
        return 0;
    const int type = b[0] >> 2 & 3, sub = b[0] >> 4;
    const int rssi = (int16_t)(b[2] | b[3] << 8);    /* the V1's radio puts the level where the duration was */
    if (rssi >= 0 || rssi < -110 || type == 3 || (type == 1 && (sub < 8 || sub > 11)))
        return 0;                      /* an acknowledgement does not say who sent it */
    uint64_t h = 14695981039346656037ULL ^ a->salt;
    for (int i = 10; i < 16; i++)
        h = (h ^ b[i]) * 1099511628211ULL;
    air_sender_t *s = sender(a, h ? h : 1, now);
    if (!s)
        return 0;
    const int beacon = type == 0 && sub == 8, from = type == 2 && (b[1] & 3) == 2;
    a->packets++;
    if (!s->id) {
        s->id = h ? h : 1;
        s->router = beacon || from;
        s->note = free_note(a, s->router);
        s->pan = (float)(h >> 20 & 1023) / 640 - 0.8f;
        s->rssi = rssi;
        s->first = now;
    } else if ((beacon || from) && !s->router) {     /* it is one after all */
        s->router = 1;
        s->note = free_note(a, 1);
    }
    s->rssi += (rssi - s->rssi + (rssi > s->rssi ? 3 : -3)) / 4;
    s->last = now;
    s->packets++;
    s->bytes += (unsigned)len;
    if (beacon) {
        s->beacons++;
        if (!s->name[0] && n > 38 && b[36] == 0 && b[37] > 0 && b[37] <= 32 && 38 + b[37] <= n) {
            int k = 0;
            for (int i = 0; i < b[37]; i++)
                if (b[38 + i] >= ' ' && b[38 + i] != 127)
                    s->name[k++] = (char)b[38 + i];
            s->name[k] = '\0';
        }
    } else {
        s->data++;
    }
    return 1;
}

int air_tick(air_t *a, long now, void (*play)(int, float, float, int))
{
    int moved = 0;
    if (now - a->slot >= AIR_SLOT_MS) {
        a->slot = now;
        for (int i = 0; i < AIR_MAX; i++) {
            air_sender_t *s = &a->s[i];
            if (!s->id)
                continue;
            float near = (float)(s->rssi + 95) / 60;           /* -95 dBm: 0, -35: 1 */
            near = near < 0.05f ? 0.05f : near > 1 ? 1 : near;
            float loud = s->data ? near * (s->data > 8 ? 1 : 0.55f + 0.05f * (float)s->data) : s->beacons ? near * 0.12f : 0;
            s->glow *= 0.8f;
            if (loud > 0 && (!a->only || a->only == s->id)) {
                float *t = &a->trail[a->head][s->note];
                if (loud > *t)
                    *t = loud;
                if (loud > s->glow)
                    s->glow = loud;
                if (play)
                    play(s->note, loud * 0.7f, s->pan, i * 5);
            }
            s->data = s->beacons = 0;
            if (now - s->last > AIR_GONE_MS) {
                if (a->only == s->id)
                    a->only = 0;
                memset(s, 0, sizeof *s);
            }
        }
    }
    while (now - a->step >= AIR_TRAIL_MS) {
        a->step += AIR_TRAIL_MS;
        if (now - a->step > 2000)
            a->step = now;             /* nobody looked for a while */
        a->head = (a->head + 1) % AIR_TRAIL;
        memset(a->trail[a->head], 0, sizeof a->trail[0]);
        moved = 1;
    }
    return moved;
}

int air_list(const air_t *a, int out[AIR_MAX])
{
    int n = 0;
    for (int i = 0; i < AIR_MAX; i++)
        if (a->s[i].id) {
            int k = n++;
            for (; k > 0 && a->s[out[k - 1]].first > a->s[i].first; k--)
                out[k] = out[k - 1];
            out[k] = i;
        }
    return n;
}

void air_only(air_t *a, int i)
{
    a->only = i < 0 || i >= AIR_MAX || a->only == a->s[i].id ? 0 : a->s[i].id;
}

#ifdef PLAYER_DEVICE
#include <arpa/inet.h>
#include <fcntl.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

/* The V1's Wi-Fi firmware is built with monitor mode and the vendor's driver passes the
 * request on (found and tried 2026-12-25, docs/hardware.md). A packet socket then gets all
 * that is on the channel. */
#define WLC_SET_MONITOR 108
struct wl_req { unsigned cmd; void *buf; unsigned len; unsigned char set; unsigned used, needed, driver; };
static int ctl = -1, pkt = -1;

static int monitor(int on)
{
    struct wl_req q = {0};
    struct ifreq r = {0};
    q.cmd = WLC_SET_MONITOR;
    q.buf = &on;
    q.len = sizeof on;
    q.set = 1;
    memcpy(r.ifr_name, "wlan0", 6);
    r.ifr_data = (void *)&q;
    return ioctl(ctl, SIOCDEVPRIVATE, &r);
}

int air_open(void)
{
    struct sockaddr_ll a = {0};
    if (pkt >= 0)
        return 0;
    ctl = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    pkt = socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, htons(ETH_P_ALL));
    a.sll_family = AF_PACKET;
    a.sll_protocol = htons(ETH_P_ALL);
    a.sll_ifindex = (int)if_nametoindex("wlan0");
    if (ctl < 0 || pkt < 0 || !a.sll_ifindex || bind(pkt, (struct sockaddr *)&a, sizeof a) != 0 || monitor(1) != 0) {
        air_close();
        return -1;
    }
    return 0;
}

int air_read(uint8_t *b, int cap, int *whole)
{
    if (pkt < 0)
        return 0;
    int n = (int)recv(pkt, b, (size_t)cap, MSG_TRUNC);
    *whole = n;
    return n <= 0 ? 0 : n < cap ? n : cap;
}

void air_close(void)
{
    if (ctl >= 0) {
        monitor(0);
        close(ctl);
    }
    if (pkt >= 0)
        close(pkt);
    ctl = pkt = -1;
}
#else
int air_open(void) { return -1; }
int air_read(uint8_t *b, int cap, int *whole) { (void)b; (void)cap; (void)whole; return 0; }
void air_close(void) {}
#endif
