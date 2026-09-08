#include <time.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "blescan.h"
#include "chime.h"

static int pass, fail;
#define OK(c, m) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", m, __LINE__); } } while (0)

/* the clicks go nowhere here */
static unsigned wrote;
int audio_open(unsigned r, unsigned c) { (void)r; (void)c; return 0; }
int audio_write(const int16_t *b, unsigned f) { (void)b; wrote += f; return 0; }
void audio_close(void) {}

static uint8_t pk[300];
/* One report in one packet; id is the last address byte. */
static int say(blescan_t *b, int id, int rssi, const void *adv, int n, long now)
{
    uint8_t h[] = { 4, 0x3e, (uint8_t)(12 + n), 2, 1, 3, 1, (uint8_t)id, 0x4f, 3, 4, 5, 6, (uint8_t)n };
    memcpy(pk, h, sizeof h);
    memcpy(pk + sizeof h, adv, (size_t)n);
    pk[sizeof h + (size_t)n] = (uint8_t)rssi;
    return blescan_packet(b, pk, sizeof h + (size_t)n + 1, now);
}
#define SAY(b, id, rssi, adv, now) say(b, id, rssi, adv, (int)sizeof(adv) - 1, now)

static void script(const char *path, const char *body)
{
    FILE *f = fopen(path, "w");
    if (!f)
        return;
    fprintf(f, "#!/bin/sh\n%s", body);
    fclose(f);
    chmod(path, 0755);
}

/* Polls until Bluetooth has started or failed. */
static int settle(blescan_t *b)
{
    int rc = 0;
    for (int i = 0; i < 500 && rc == 0 && blehw_starting(); i++) {
        usleep(10000);
        rc = blehw_poll(b, 0);
    }
    return rc;
}

int main(void)
{
    blescan_t b;
    blescan_init(&b);
    static const char lone[] = "\x1e\xff\x4c\x00\x12\x19\x10" "aaaaaaaaaaaaaaaaaaaaaaaa";
    static const char near[] = "\x07\xff\x4c\x00\x12\x02\x00\x01";
    static const char phone[] = "\x02\x01\x1a\x0a\xff\x4c\x00\x10\x05\x01\x02\x03\x04\x05";
    static const char pods[] = "\x08\xff\x4c\x00\x07\x03\x01\x02\x03";
    static const char watch[] = "\x03\x19\xc1\x00\x09\x09My Watch";
    OK(SAY(&b, 1, -60, lone, 0) == 1 && b.n == 1 && b.d[0].kind == BLE_TAG, "Find My away from its owner");
    SAY(&b, 2, -60, near, 0);
    SAY(&b, 3, -60, phone, 0);
    SAY(&b, 4, -60, pods, 0);
    OK(b.d[1].kind == BLE_FINDMY && b.d[2].kind == BLE_APPLE && b.d[3].kind == BLE_AIRPODS, "Apple kinds");
    SAY(&b, 4, -60, phone, 0);
    OK(b.d[3].kind == BLE_AIRPODS && b.n == 4, "a general message does not undo an exact one");
    SAY(&b, 5, -60, watch, 0);
    char l[48];
    ble_label(&b.d[4], l, sizeof l);
    OK(b.d[4].kind == BLE_WATCH && strcmp(l, "My Watch") == 0, "name and appearance");
    ble_label(&b.d[3], l, sizeof l);
    OK(strcmp(l, "AirPods 4F04") == 0, "no name: kind and the end of the address");
    SAY(&b, 6, -60, "\x03\x03\x2c\xfe", 0);
    SAY(&b, 7, -60, "\x05\x16\x5a\xfd\x01\x02", 0);
    SAY(&b, 8, -60, "\x03\xff\x06\x00", 0);
    SAY(&b, 9, -60, "\x05\xff\x4c\x00\x02\x15", 0);
    OK(b.d[5].kind == BLE_FASTPAIR && b.d[6].kind == BLE_SMARTTAG && b.d[7].kind == BLE_WINDOWS &&
       b.d[8].kind == BLE_BEACON, "other makers");
    SAY(&b, 10, -60, "\x0a\x09 Lo\xe1\xbb\x87\x01\xff ", 0);
    OK(strcmp(b.d[9].name, " Lo\xe1\xbb\x87") == 0, "a name keeps whole letters and no control codes");
    SAY(&b, 11, -60, "\x1f\x09" "aaaaaaaaaaaaaaaaaaaaaaaaaaaaa\xe1", 0);
    OK(strlen(b.d[10].name) == 29, "a letter cut by the packet is left out");

    /* tags and their owners */
    static const struct { const char *adv; int n, kind, away; } tg[] = {
        { "\x04\x16\x5a\xfd\x13", 5, BLE_SMARTTAG, 1 },
        { "\x04\x16\x5a\xfd\x12", 5, BLE_SMARTTAG, 0 },
        { "\x04\x16\x5a\xfd\x15", 5, BLE_SMARTTAG, 0 },
        { "\x04\x16\xaa\xfe\x41", 5, BLE_GOOGLE, 1 },
        { "\x04\x16\xaa\xfe\x40", 5, BLE_GOOGLE, 0 },
        { "\x04\x16\xaa\xfe\x10", 5, BLE_BEACON, 0 },
        { "\x05\x16\xb2\xfc\x02\x00", 6, BLE_TRACKER, 1 },
        { "\x05\x16\xb2\xfc\x02\x01", 6, BLE_TRACKER, 0 },
        { "\x03\x16\xb2\xfc", 4, BLE_TRACKER, 0 },
        { "\x03\x03\xed\xfe\x05\x16\xed\xfe\x02\x00", 10, BLE_TILE, 1 },
        { "\x05\x16\x33\xfe\x00\x01", 6, BLE_CHIPOLO, 1 },
    };
    blescan_t g;
    blescan_init(&g);
    for (unsigned i = 0; i < sizeof tg / sizeof tg[0]; i++) {
        say(&g, (int)i, -60, tg[i].adv, tg[i].n, 0);
        OK(g.d[i].kind == tg[i].kind && g.d[i].away == tg[i].away, ble_kind_text(tg[i].kind));
    }
    OK(b.d[0].away && !b.d[1].away && ble_is_tag(BLE_TAG) && !ble_is_tag(BLE_FINDMY), "Find My: away, near");
    say(&g, 0, -60, tg[1].adv, tg[1].n, 0);
    OK(!g.d[0].away, "its owner came back");

    /* broken packets */
    int n = b.n;
    OK(say(&b, 20, 127, "", 0, 0) == 0 && b.n == n, "no strength: ignored");
    SAY(&b, 21, -60, "\x09\x09" "ab", 0);
    OK(b.d[b.n - 1].name[0] == '\0', "a field longer than the packet");
    SAY(&b, 22, -60, phone, 0);
    n = b.n;
    int bad = 0;
    for (size_t k = 0; k < 28; k++)
        bad += blescan_packet(&b, pk, k, 0);
    pk[13] = 200;
    bad += blescan_packet(&b, pk, 29, 0);
    pk[1] = 0x0e;
    bad += blescan_packet(&b, pk, 29, 0);
    OK(!bad && b.n == n, "cut packets");
    srand(1);
    for (int i = 0; i < 300000; i++) {
        size_t len = (size_t)(rand() % 259);
        uint8_t *x = malloc(len + 1);
        for (size_t j = 0; j < len; j++)
            x[j] = (uint8_t)rand();
        if (len > 4) {
            x[0] = 4;
            x[1] = 0x3e;
            x[2] = (uint8_t)(len - 3);
            x[3] = 2;
            x[4] = (uint8_t)(1 + rand() % 4);
        }
        if (len > 14)
            x[13] = (uint8_t)(rand() % 32);
        blescan_packet(&b, x, len, i);
        free(x);
    }
    OK(b.n <= BLE_MAX, "noise does not overflow the list");

    /* two reports in one packet */
    blescan_init(&b);
    uint8_t two[] = { 4, 0x3e, 22, 2, 2, 0, 0, 1, 0, 0, 0, 0, 0, 0, (uint8_t)-40,
                      0, 0, 2, 0, 0, 0, 0, 0, 0, (uint8_t)-70 };
    OK(blescan_packet(&b, two, sizeof two, 0) == 2 && b.n == 2 && ble_dbm(&b.d[0]) == -40 &&
       ble_dbm(&b.d[1]) == -70, "two reports in one packet");

    /* strength */
    blescan_init(&b);
    SAY(&b, 1, -80, "", 0);
    for (int i = 0; i < 5; i++)
        SAY(&b, 1, -40, "", 0);
    int up = ble_dbm(&b.d[0]);
    SAY(&b, 1, -80, "", 0);
    int one = up - ble_dbm(&b.d[0]);
    OK(up > -45 && one >= 5 && one <= 9, "follows a rise quickly, one weak message only a little");
    blescan_init(&b);
    SAY(&b, 1, -50, "", 0);
    SAY(&b, 1, -90, "", 2000);
    SAY(&b, 1, -90, "", 4000);
    OK(ble_dbm(&b.d[0]) <= -79, "a tag that speaks every 2 s is followed as well");
    int pr = 0, last = 5000, ok = 1;
    for (int d = -110; d <= -20; d++) {
        ok &= ble_percent(d) >= pr && ble_click_ms(d) <= last;
        pr = ble_percent(d);
        last = ble_click_ms(d);
    }
    OK(ok && ble_click_ms(-110) == 1200 && ble_click_ms(-35) == 45, "closer: more clicks");

    /* list */
    blescan_init(&b);
    SAY(&b, 1, -60, "", 0);
    SAY(&b, 2, -57, "", 0);
    SAY(&b, 3, -40, "", 0);
    blescan_sort(&b);
    OK(b.d[0].addr[0] == 3 && b.d[1].addr[0] == 1 && b.d[2].addr[0] == 2,
       "sorted, a small difference moves nothing");
    uint8_t keep[6];
    memcpy(keep, b.d[1].addr, 6);
    SAY(&b, 3, -40, "", BLE_GONE_MS);
    OK(blescan_expire(&b, BLE_GONE_MS + 1, keep) && b.n == 2 && blescan_find(&b, keep) == 1,
       "silent ones go, the followed one stays");
    blescan_init(&b);
    for (int i = 0; i < BLE_MAX; i++)
        SAY(&b, i, -90 + i / 2, "", 0);
    SAY(&b, 100, -95, "", 0);
    OK(b.n == BLE_MAX && b.d[0].addr[0] == 0, "full: a weaker one stays out");
    SAY(&b, 101, -50, "", 0);
    OK(b.n == BLE_MAX && b.d[0].addr[0] == 101, "full: a stronger one takes the weakest place");

    /* clicks */
    static int16_t st[2 * 48000];
    int left = 0, pos = -1, clicks = 0, peak = 0, same = 1, quiet = 1000;
    ble_click_fill(st, 48000, 48000, 100, 6000, &left, &pos);
    for (int i = 0; i < 48000; i++) {
        int v = abs(st[2 * i]);
        peak = v > peak ? v : peak;
        same &= st[2 * i] == st[2 * i + 1];
        if (v && quiet > 480)
            clicks++;
        quiet = v ? 0 : quiet + 1;
    }
    OK(clicks == 10 && peak == 6000 && same, "ten clicks a second at 100 ms, both ears, no louder than asked");
    left = 48000;
    pos = -1;
    ble_click_fill(st, 4800, 48000, 45, 6000, &left, &pos);
    int heard = 0;
    for (int i = 0; i < 9600; i++)
        heard |= st[i];
    OK(heard, "coming close cuts the old wait short");
    left = 0;
    pos = -1;
    ble_click_fill(st, 48000, 48000, 0, 6000, &left, &pos);
    heard = 0;
    for (int i = 0; i < 96000; i++)
        heard |= st[i];
    OK(!heard, "nothing heard: silence");
    OK(blegeiger_start() == 0 && blegeiger_on() && blegeiger_start() == 0, "start");
    blegeiger_set(-40, 1);
    blegeiger_stop();
    blegeiger_stop();
    OK(!blegeiger_on(), "stop");

    /* the notes of Profiler */
    static chime_t bell;
    static int16_t cs[2 * 48000];
    chime_hit(&bell, 48000, 5, 1.0f, -1.0f, 100);
    chime_fill(&bell, cs, 48000);
    int early = 0, lp = 0, rp = 0, cross = 0, tail = 0;
    for (int i = 0; i < 48000; i++) {
        int l = abs(cs[2 * i]), r = abs(cs[2 * i + 1]);
        early |= i < 4800 && (l || r);
        lp = l > lp ? l : lp;
        rp = r > rp ? r : rp;
        cross += i > 4801 && i < 9600 && (cs[2 * i - 2] < 0) != (cs[2 * i] < 0);
        tail |= i > 4800 + 24000 && l;
    }
    OK(!early && lp > 5000 && lp <= 7000 && rp == 0 && !tail, "a note waits, sounds on its side, and ends");
    OK(cross >= 103 && cross <= 106, "note 5 is C5, 523 Hz");
    for (int i = 0; i < 40; i++)
        chime_hit(&bell, 48000, i, 1.0f, 0, 0);
    chime_fill(&bell, cs, 48000);
    lp = 0;
    for (int i = 0; i < 96000; i++)
        lp = abs(cs[i]) > lp ? abs(cs[i]) : lp;
    OK(lp <= 14000, "a crowd stays below -7 dB");
    OK(chime_start() == 0 && chime_on(), "the bells start");
    chime_play(3, 0.5f, 0, 0);
    chime_stop();
    OK(!chime_on(), "and stop");

    /* what Apple devices say about themselves */
    blescan_init(&b);
    SAY(&b, 1, -50, "\x0a\xff\x4c\x00\x10\x05\x3b\x1c\x02\x03\x04", 0);
    const ble_dev_t *q = &b.d[0];
    OK(b.n == 1 && q->act == 12 && q->wifi && !strcmp(ble_act_text(q->act), "In use") && ble_in_use(q->act), "in use, Wi-Fi on");
    SAY(&b, 1, -50, "\x0a\xff\x4c\x00\x10\x05\x33\x18\x02\x03\x04", 10);
    OK(q->act == 4 && !q->wifi && !strcmp(ble_act_text(q->act), "Idle") && !ble_in_use(q->act), "then idle, Wi-Fi not said");
    SAY(&b, 1, -50, "\x07\xff\x4c\x00\x0c\x02\x01\x02", 20);
    OK(q->act == 4 && q->says == BLE_SAYS_HANDOFF, "another message keeps the state");
    SAY(&b, 2, -50, "\x0b\xff\x4c\x00\x09\x02\x01\x02\x10\x02\x34\x04", 0);
    q = &b.d[1];
    OK(q->says == BLE_SAYS_AIRPLAY && q->act == 5 && !strcmp(ble_act_text(q->act), "Unknown state 4"), "two in one; a code nobody knows is a number");
    SAY(&b, 3, -50, "\x0f\xff\x4c\x00\x07\x0a\x01\x0e\x20\x55\x9a\x37\x01\x00\x00\x00", 0);
    q = &b.d[2];
    OK(q->bat[0] == 91 && q->bat[1] == 101 && q->bat[2] == 71, "AirPods: 90, 100, case 70");
    SAY(&b, 4, -50, "\x0f\xff\x4c\x00\x07\x0a\x01\x0e\x20\x55\xf5\x0f\x01\x00\x00\x00", 0);
    OK(b.d[3].bat[0] == 0 && b.d[3].bat[1] == 51 && b.d[3].bat[2] == 0, "AirPods: one in the ear, no case");
    SAY(&b, 5, -50, "\x06\xff\x4c\x00\x10\x05\x3b", 0);
    OK(b.n == 5 && b.d[4].act == 0 && b.d[4].wifi == 0, "a cut message says nothing");
    SAY(&b, 6, -50, "\x0a\xff\x75\x00\x10\x05\x3b\x1c\x02\x03\x04", 0);
    OK(b.d[5].act == 0, "not Apple: not read");
    blescan_init(&b);

    /* our own OS: Bluetooth has to start first */
    char d[] = "/tmp/blescanXXXXXX", cmd[64], ready[64], line[256];
    OK(mkdtemp(d) != NULL, "folder");
    snprintf(cmd, sizeof cmd, "%s/v1-radio", d);
    snprintf(ready, sizeof ready, "%s/ready", d);
    setenv("BLE_RADIO", cmd, 1);
    setenv("BLE_READY", ready, 1);
    OK(blehw_start() == 0 && blehw_on() && !blehw_starting(), "no such program: starts at once");
    blehw_stop();
    script(cmd, "[ \"$1\" = bt-wait ] || exit 9\n[ -e /dev/fd/77 ] && exit 8\nsleep 0.3\n: > \"$BLE_READY\"\n");
    dup2(1, 77);                       /* a file of the player's: must not leak */
    OK(blehw_start() == 0 && blehw_on() && blehw_starting() && blehw_poll(&b, 0) == 0, "Bluetooth off: starts it, does not wait");
    int rc = settle(&b);
    OK(rc == 0 && blehw_on() && !blehw_starting() && access(ready, F_OK) == 0, "then listens");
    blehw_stop();
    OK(!blehw_on(), "stopped");
    OK(blehw_start() == 0 && !blehw_starting(), "already started: at once");
    blehw_stop();
    unlink(ready);
    script(cmd, "exit 1\n");
    OK(blehw_start() == 0 && settle(&b) == -1 && !strcmp(blehw_error(), "Bluetooth did not start") && !blehw_on(), "a failed start says so");
    script(cmd, "exec sleep 20\n");
    OK(blehw_start() == 0 && blehw_starting(), "slow start");
    time_t t0 = time(NULL);
    blehw_stop();
    OK(!blehw_on() && !blehw_starting() && time(NULL) - t0 < 5, "leaving does not wait for it");
    close(77);
    snprintf(line, sizeof line, "rm -r '%s'", d);
    OK(system(line) == 0, "clean");

    printf("%d passed, %d failed\n", pass, fail);
    return fail != 0;
}
