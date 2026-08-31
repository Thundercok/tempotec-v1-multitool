/* The Ducky engine -> HID boot-keyboard wire bytes. Expected usage IDs are
 * taken from the engine itself (ducky_char_report / ducky_key_report), so this
 * checks the pipeline and the 8-byte packing, not a hand-copied key table. */
#include <stdio.h>
#include <string.h>

#include "ducky.h"
#include "hidkbd.h"

static int fails;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

/* Sink: turn each KEYS event into a press+release on the HID endpoint. */
static int sink(void *ctx, const ducky_event_t *ev)
{
    if (ev->kind == DUCKY_EV_KEYS)
        return hidkbd_press((hidkbd_t *)ctx, &ev->rep);
    return 0;   /* delays don't touch the wire */
}

static int is_zero(const uint8_t r[8])
{
    for (int i = 0; i < 8; i++)
        if (r[i])
            return 0;
    return 1;
}

static int eq8(const uint8_t a[8], const uint8_t b[8]) { return memcmp(a, b, 8) == 0; }

int main(void)
{
    /* packing a chord into the boot report */
    {
        hid_report_t rep = {0};
        rep.mod = HID_MOD_LGUI;
        rep.keys[0] = 0x15;   /* arbitrary usage */
        uint8_t w[8];
        hidkbd_pack(&rep, w);
        uint8_t want[8] = {HID_MOD_LGUI, 0, 0x15, 0, 0, 0, 0, 0};
        check(eq8(w, want), "pack: [mod,0,keys...]");
    }

    /* STRING "hi": press h, release, press i, release */
    {
        hidkbd_t *k = hidkbd_open(NULL);
        ducky_status_t st;
        int rc = ducky_run("STRING hi\n", sink, k, &st);
        check(rc == 0, "STRING runs clean");
        check(hidkbd_log_count(k) == 4, "STRING hi -> 4 reports (2 keystrokes)");

        hid_report_t rh, ri;
        ducky_char_report('h', &rh);
        ducky_char_report('i', &ri);
        uint8_t wh[8], wi[8], got[8];
        hidkbd_pack(&rh, wh);
        hidkbd_pack(&ri, wi);
        int ok = 1;
        if (hidkbd_log_at(k, 0, got) || !eq8(got, wh)) ok = 0;
        if (hidkbd_log_at(k, 1, got) || !is_zero(got)) ok = 0;
        if (hidkbd_log_at(k, 2, got) || !eq8(got, wi)) ok = 0;
        if (hidkbd_log_at(k, 3, got) || !is_zero(got)) ok = 0;
        check(ok, "STRING hi bytes: h,release,i,release");
        hidkbd_close(k);
    }

    /* a chord line "GUI r": one keystroke, LGUI modifier + r's usage */
    {
        hidkbd_t *k = hidkbd_open(NULL);
        int rc = ducky_run("GUI r\n", sink, k, NULL);
        check(rc == 0 && hidkbd_log_count(k) == 2, "GUI r -> 1 keystroke");
        hid_report_t rr;
        ducky_char_report('r', &rr);
        uint8_t got[8];
        int ok = (hidkbd_log_at(k, 0, got) == 0);
        ok = ok && got[0] == HID_MOD_LGUI && got[2] == rr.keys[0];
        check(ok, "GUI r: modifier GUI + key r");
        if (hidkbd_log_at(k, 1, got) == 0)
            check(is_zero(got), "GUI r releases");
        else
            check(0, "GUI r releases");
        hidkbd_close(k);
    }

    /* STRINGLN x: types x then Enter (4 reports), 3rd is Enter's usage */
    {
        hidkbd_t *k = hidkbd_open(NULL);
        ducky_run("STRINGLN x\n", sink, k, NULL);
        check(hidkbd_log_count(k) == 4, "STRINGLN x -> x + Enter");
        hid_report_t ent;
        int have_enter = (ducky_key_report("ENTER", &ent) == 0);
        uint8_t wen[8], got[8];
        hidkbd_pack(&ent, wen);
        int ok = have_enter && hidkbd_log_at(k, 2, got) == 0 && eq8(got, wen);
        check(ok, "STRINGLN appends Enter");
        hidkbd_close(k);
    }

    printf(fails ? "hidkbd: %d FAILED\n" : "hidkbd: all checks OK\n", fails);
    return fails ? 1 : 0;
}
