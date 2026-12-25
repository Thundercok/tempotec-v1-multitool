/* bthp: the lines the V1's bluetoothctl prints (captured 2026-12-25), then
 * whole runs against a stand-in bluetoothctl and bluealsa-cli. */
#include "bthp.h"
#include "bthp_stub.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

#define P "\x1b[0;94m[bluetooth]\x1b[0m# "
#define CHG P "\x1b[K[\x1b[0;93mCHG\x1b[0m] "
#define NEW P "\x1b[K[\x1b[0;92mNEW\x1b[0m] "

static char dir[64];
static long t;

static void put(const char *leaf, const char *body)
{
    char p[128];
    snprintf(p, sizeof p, "%s/%s", dir, leaf);
    FILE *f = fopen(p, "w");
    fputs(body, f);
    fclose(f);
    chmod(p, 0755);
}

static int have(const char *leaf, const char *what)
{
    char p[128], text[4096] = "";
    snprintf(p, sizeof p, "%s/%s", dir, leaf);
    FILE *f = fopen(p, "r");
    if (!f)
        return 0;
    text[fread(text, 1, sizeof text - 1, f)] = '\0';
    fclose(f);
    return strstr(text, what) != NULL;
}

/* Ticks until the state is `s`; each tick is `step` ms of the module's time. */
static int until(bthp_t *b, bthp_state_t s, long step, int ticks)
{
    for (int i = 0; i < ticks && b->state != s; i++) {
        bthp_tick(b, t += step);
        usleep(5000);
    }
    return b->state == s;
}

static void run(bthp_t *b, long step, int ticks)
{
    for (int i = 0; i < ticks; i++) {
        bthp_tick(b, t += step);
        usleep(5000);
    }
}

static const bthp_dev_t *dev(bthp_t *b, const char *mac)
{
    static const bthp_dev_t none;
    const bthp_dev_t *d = bthp_find(b, mac);
    return d ? d : &none;
}

static void tell(bthp_t *b, const char *s)
{
    if (write(b->in, s, strlen(s)) < 0)
        OK(0, "write to the stand-in");
}

static void gone(const char *leaf)
{
    char p[128];
    snprintf(p, sizeof p, "%s/%s", dir, leaf);
    unlink(p);
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    bthp_t b;
    char codec[16];
    unsigned rate, bits;

    /* ---- lines ---- */
    bthp_init(&b);
    b.state = HP_READY;
    bthp_line(&b, NEW "Device " A " 02-00-00-00-00-03");
    OK(b.ndev == 1 && !b.dev[0].name[0] && b.dev[0].near, "new device; the made-up name is no name");
    bthp_line(&b, CHG "Device " A " Name: tai nghe c\xc3\xa1i x\xc3\xa1m");
    OK(!strcmp(b.dev[0].name, "tai nghe c\xc3\xa1i x\xc3\xa1m"), "name, not ASCII");
    bthp_line(&b, CHG "Device " A " Class: 0x00240418");
    OK(b.dev[0].audio, "headphones by their class");
    bthp_line(&b, "Device " PHONE " h");
    bthp_line(&b, "Device " PHONE " (public)");
    bthp_line(&b, "\tClass: 0x007a020c");
    bthp_line(&b, "\tPaired: yes");
    bthp_line(&b, "\tUUID: Audio Source              (0000110a-0000-1000-8000-00805f9b34fb)");
    OK(b.ndev == 2 && b.dev[1].paired && !b.dev[1].audio, "a phone is no headphone");
    bthp_line(&b, "\tUUID: Audio Sink                (0000110b-0000-1000-8000-00805f9b34fb)");
    OK(b.dev[1].audio, "a sink by its service");
    bthp_line(&b, CHG "Controller 02:00:00:00:00:01 Discovering: yes");
    bthp_line(&b, "\tPaired: no");
    OK(b.dev[1].paired, "a loose property line changes nothing");
    bthp_line(&b, CHG "Device " A " RSSI is nil");
    bthp_line(&b, "connect " A);
    bthp_line(&b, NULL);
    OK(b.ndev == 2 && b.state == HP_READY, "echo, nil and NULL do nothing");
    char big[80];
    snprintf(big, sizeof big, "%sx%s", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "\xc3\xa1\xc3\xa1\xc3\xa1");
    char l[160];
    snprintf(l, sizeof l, "[CHG] Device " A " Name: %s", big);
    bthp_line(&b, l);
    OK(strlen(b.dev[0].name) == 46, "a long name ends on a whole letter");
    bthp_line(&b, P "[DEL] Device " A);
    OK(b.ndev == 1 && !strcmp(b.dev[0].mac, PHONE), "gone device");
    for (int i = 0; i < 60; i++) {
        snprintf(l, sizeof l, "[NEW] Device 00:00:00:00:00:%02X x", i);
        bthp_line(&b, l);
    }
    OK(b.ndev == BTHP_MAX && bthp_find(&b, PHONE), "a full list keeps what is paired");

    OK(bthp_parse_info("Format: S24_LE\nSampling: 96000 Hz\nSelected codec: LDAC\n", codec, sizeof codec, &rate, &bits) &&
       rate == 96000 && bits == 24 && !strcmp(codec, "LDAC"), "info, 24 bits");
    OK(!bthp_parse_info("", codec, sizeof codec, &rate, &bits), "info, empty");

    /* ---- runs ---- */
    snprintf(dir, sizeof dir, "/tmp/bthpXXXXXX");
    if (!mkdtemp(dir))
        return 1;
    char p[128];
    setenv("BTHP_TMP", dir, 1);
    put("ctl", stub);
    put("cli", cli);
    snprintf(p, sizeof p, "%s/ctl", dir); setenv("BTHP_BTCTL", p, 1);
    snprintf(p, sizeof p, "%s/cli", dir); setenv("BTHP_CLI", p, 1);
    snprintf(p, sizeof p, "%s/ready", dir); setenv("BTHP_READY", p, 1);

    bthp_init(&b);
    OK(bthp_start(&b, NULL, t) == 0 && b.state == HP_STARTING, "start");
    OK(bthp_start(&b, NULL, t) == -1, "start twice");
    run(&b, 100, 40);
    OK(b.state == HP_STARTING && !have("said", "power on"), "waits for the V1's own Bluetooth start");
    put("ready", "");
    OK(until(&b, HP_READY, 100, 200), "radio on");
    run(&b, 10, 40);
    OK(b.ndev == 1 && !dev(&b, PHONE)->audio && dev(&b, PHONE)->paired, "knows the paired phone, as no headphone");
    OK(have("said", "discoverable off") && have("said", "agent NoInputNoOutput"), "hidden, with its own agent");

    bthp_search(&b);
    OK(b.searching && !strcmp(bthp_state_text(&b), "Searching"), "search");
    for (int i = 0; i < 200 && !dev(&b, A)->audio; i++)
        run(&b, 10, 1);
    OK(dev(&b, A)->audio && !dev(&b, A)->paired && !strcmp(dev(&b, A)->name, "HOCO BS61"), "found, with its name");

    OK(bthp_connect(&b, A) == 0 && b.state == HP_PAIRING && !b.searching, "pairs first, search over");
    OK(until(&b, HP_ON, 20, 400), "paired, connected, sound");
    OK(b.rate == 48000 && b.bits == 16 && !strcmp(b.codec, "AAC") && !strcmp(b.want, A), "codec and rate");
    OK(have("said", "answer yes") && have("said", "trust " A), "the question was answered; trusted");

    tell(&b, "lose\n");
    OK(until(&b, HP_READY, 10, 300) && b.retry == 1, "lost: will try again");
    OK(!strcmp(bthp_state_text(&b), "Reconnecting"), "and says so");
    OK(until(&b, HP_ON, 100, 400), "back by itself");
    OK(b.retry == 0 && !b.msg[0], "clean after that");

    put("off", "");
    tell(&b, "lose\n");
    OK(until(&b, HP_READY, 10, 300), "lost for good");
    for (int i = 0; i < 1500 && (b.retry || b.state != HP_READY); i++)
        run(&b, 500, 1);
    OK(b.state == HP_READY && !b.retry && !strcmp(b.msg, "They do not answer"), "gives up and says why");
    OK(until(&b, HP_OFF, 2000, 400), "radio off when nothing is linked");
    OK(!strcmp(b.want, A), "still knows them");

    gone("off");
    put("slow", "");
    put("said", "");
    OK(bthp_start(&b, A, t) == 0 && until(&b, HP_ON, 20, 900), "start connects to the last ones");
    OK(!have("said", "pair " A), "and never pairs them again, however late their data comes");
    gone("slow");
    bthp_disconnect(&b);
    OK(b.state == HP_READY && !b.retry, "disconnect: no try to get them back");
    run(&b, 200, 60);
    OK(b.state == HP_READY, "and it stays that way");
    tell(&b, "come\n");
    OK(until(&b, HP_ON, 20, 300), "headphones that come by themselves are taken");

    put("mute", "");
    bthp_disconnect(&b);
    run(&b, 10, 30);
    bthp_connect(&b, A);
    OK(until(&b, HP_LINKED, 10, 300) && until(&b, HP_READY, 200, 400) &&
       !strcmp(b.msg, "They take no music"), "connected without sound: says so");
    gone("mute");

    put("off", "");
    bthp_connect(&b, A);
    OK(until(&b, HP_READY, 10, 300) && !strcmp(b.msg, "They do not answer") && !b.retry, "turned off: says so");
    gone("off");

    bthp_forget(&b, A);
    gone("known");
    OK(!bthp_find(&b, A) && !b.want[0], "forget");
    put("nopair", "");
    bthp_search(&b);
    for (int i = 0; i < 200 && !dev(&b, A)->audio; i++)
        run(&b, 10, 1);
    bthp_connect(&b, A);
    OK(until(&b, HP_READY, 10, 300) && !strcmp(b.msg, "Pairing did not work"), "refused pairing");
    gone("nopair");

    bthp_connect(&b, A);
    OK(until(&b, HP_ON, 20, 400), "second try");
    bthp_quit(&b);
    OK(b.state == HP_OFF && b.ctl == 0 && b.in == -1, "quit");
    OK(have("said", "power off"), "the radio went off");

    put("die", "");
    OK(bthp_start(&b, NULL, t) == 0, "start again");
    OK(until(&b, HP_OFF, 100, 300) && !strcmp(b.msg, "Bluetooth stopped"), "the helper died: says so");

    setenv("BTHP_BTCTL", "/nonexistent", 1);
    bthp_start(&b, NULL, t);
    OK(until(&b, HP_OFF, 100, 300) && b.msg[0], "no bluetoothctl at all");

    snprintf(l, sizeof l, "rm -rf %s", dir);
    if (system(l) != 0)
        fail++;
    printf("test_bthp: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
