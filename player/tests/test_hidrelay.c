/* The authenticated Wi-Fi relay (hidrelay.c): token gate -> hidctl -> hidkbd.
 * On a host build hidkbd records every 8-byte report, so this checks the whole
 * auth + feed + dead-man path with no socket and no gadget. Usage IDs are the
 * boot-keyboard ones (h=0x0b, i=0x0c, ENTER=0x28). */
#include <stdio.h>
#include <string.h>

#include "hidrelay.h"

static int fails;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

static int is_zero(const uint8_t r[8])
{
    for (int i = 0; i < 8; i++)
        if (r[i])
            return 0;
    return 1;
}

static const char *TOK = "s3cr3t-token";

/* A fresh writer + relay for each case (counts start at zero). The previous
 * kbd is intentionally leaked; the test process is short-lived. */
static hidkbd_t *KB;
static hidrelay_t R;
static char REP[128];
static void fresh(void)
{
    KB = hidkbd_open(NULL);          /* host build: a recording writer */
    hidrelay_init(&R, KB, TOK, 0);   /* hold 0: no real sleeps in the test */
}
static hidrelay_rc feed(const char *line)
{
    return hidrelay_line(&R, line, REP, sizeof REP);
}
static int at(unsigned i, uint8_t out[8]) { return hidkbd_log_at(KB, i, out); }

int main(void)
{
    uint8_t r[8];

    /* A command before auth is refused and drops the link; nothing is typed. */
    fresh();
    check(feed("T hello") == HIDRELAY_CLOSE, "pre-auth command -> CLOSE");
    check(strncmp(REP, "ERR auth required", 17) == 0, "pre-auth command -> ERR auth required");
    check(hidkbd_log_count(KB) == 0, "pre-auth command types nothing");
    check(!hidrelay_is_authed(&R), "still locked");

    /* Wrong token drops the link. */
    fresh();
    check(feed("AUTH wrong") == HIDRELAY_CLOSE, "wrong token -> CLOSE");
    check(strncmp(REP, "ERR auth", 8) == 0, "wrong token -> ERR auth");
    check(!hidrelay_is_authed(&R), "wrong token stays locked");

    /* Empty AUTH (no token) is a wrong token, not an unlock. */
    fresh();
    check(feed("AUTH ") == HIDRELAY_CLOSE, "empty AUTH -> CLOSE");
    check(!hidrelay_is_authed(&R), "empty AUTH stays locked");

    /* A blank/comment line before auth is tolerated (keepalive), stays locked. */
    fresh();
    check(feed("") == HIDRELAY_OK, "pre-auth blank -> OK");
    check(feed("# hi") == HIDRELAY_OK, "pre-auth comment -> OK");
    check(!hidrelay_is_authed(&R), "blank/comment don't unlock");
    check(hidkbd_log_count(KB) == 0, "blank/comment type nothing");

    /* Correct token unlocks; a trailing newline on the token is stripped. */
    fresh();
    check(feed("AUTH s3cr3t-token\n") == HIDRELAY_OK, "correct token -> OK");
    check(strncmp(REP, "OK auth", 7) == 0, "correct token -> OK auth");
    check(hidrelay_is_authed(&R), "unlocked");

    /* Once authed, T types: 'hi' = h press+release, i press+release = 4 reports. */
    check(feed("T hi") == HIDRELAY_OK, "authed T hi -> OK");
    check(hidkbd_log_count(KB) == 4, "T hi -> 4 reports");
    at(0, r); check(r[0] == 0 && r[2] == 0x0b, "report 0 = h down");
    at(1, r); check(is_zero(r), "report 1 = release");
    at(2, r); check(r[2] == 0x0c, "report 2 = i down");
    at(3, r); check(is_zero(r), "report 3 = release");
    check(R.reports == 4, "reports counter = 4");

    /* A chord: K ENTER = press 0x28 then release. */
    check(feed("K ENTER") == HIDRELAY_OK, "authed K ENTER -> OK");
    check(hidkbd_log_count(KB) == 6, "K ENTER -> 2 more reports");
    at(4, r); check(r[2] == 0x28, "ENTER down");
    at(5, r); check(is_zero(r), "ENTER release");

    /* A parse error keeps the link and types nothing new. */
    check(feed("K NOPEKEY") == HIDRELAY_OK, "bad chord keeps link (OK)");
    check(strncmp(REP, "ERR", 3) == 0, "bad chord -> ERR reply");
    check(hidkbd_log_count(KB) == 6, "bad chord types nothing");

    /* Blank and comment while authed are no-ops. */
    check(feed("") == HIDRELAY_OK && feed("# note") == HIDRELAY_OK, "authed blank/comment -> OK");
    check(hidkbd_log_count(KB) == 6, "authed blank/comment type nothing");

    /* A redundant AUTH while authed is a no-op, not a keystroke. */
    check(feed("AUTH s3cr3t-token") == HIDRELAY_OK, "second AUTH -> OK no-op");
    check(hidkbd_log_count(KB) == 6, "second AUTH types nothing");

    /* Dead-man release writes one all-keys-up report. */
    unsigned before = hidkbd_log_count(KB);
    hidrelay_release(&R);
    check(hidkbd_log_count(KB) == before + 1, "release writes one report");
    at(before, r); check(is_zero(r), "release report is all-zero");

    /* Reset re-locks for a new controller but keeps the token working. */
    hidrelay_reset(&R);
    check(!hidrelay_is_authed(&R), "reset re-locks");
    check(feed("T x") == HIDRELAY_CLOSE, "after reset, command needs auth again");
    check(feed("AUTH s3cr3t-token") == HIDRELAY_OK, "after reset, same token still unlocks");

    /* A raw held report (R) is sent verbatim with no auto-release; the relay's
     * dead-man is what clears it. */
    fresh();
    feed("AUTH s3cr3t-token");
    check(feed("R 0100000000000000") == HIDRELAY_OK, "authed R raw -> OK");
    check(hidkbd_log_count(KB) == 1, "R raw -> exactly 1 report (no release)");
    {
        uint8_t want[8] = {0x01, 0, 0, 0, 0, 0, 0, 0};
        at(0, r);
        check(memcmp(r, want, 8) == 0, "R raw = LCTRL held");
    }
    hidrelay_release(&R);
    at(1, r); check(is_zero(r), "dead-man clears the held key");

    /* MODE switches the Unicode method at runtime and survives a reset. */
    fresh();
    feed("AUTH s3cr3t-token");
    check(feed("MODE linux") == HIDRELAY_OK && strncmp(REP, "OK mode linux", 13) == 0, "MODE linux -> OK");
    check(R.uni == HIDCTL_UNI_LINUX, "relay uni is now linux");
    {
        unsigned b = hidkbd_log_count(KB);
        feed("U \xC3\xA9");   /* e-acute via linux: Ctrl+Shift+U, e, 9, Enter = 8 reports */
        check(hidkbd_log_count(KB) - b == 8, "U via relay (linux) -> 8 reports");
    }
    hidrelay_reset(&R);
    feed("AUTH s3cr3t-token");
    check(R.uni == HIDCTL_UNI_LINUX, "reset keeps uni=linux");
    check(feed("MODE nope") == HIDRELAY_OK && strncmp(REP, "ERR mode", 8) == 0, "MODE bad -> ERR, link kept");

    printf(fails ? "\nFAILED %d\n" : "\nOK\n", fails);
    return fails ? 1 : 0;
}
