/* Live controller line -> HID boot-keyboard wire bytes (hidctl.c), the
 * "drive from a phone" relay. The sink records every 8-byte report, so this
 * checks the whole parse -> press/release path with no device and no gadget.
 * Usage IDs are the standard boot-keyboard ones (h=0x0b, ENTER=0x28, ...). */
#include <stdio.h>
#include <string.h>

#include "hidctl.h"

static int fails;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

/* Recording sink, with an optional abort point to test sink back-pressure. */
#define MAXREP 64
static uint8_t g_rep[MAXREP][8];
static int g_n;
static int g_abort_at = -1;   /* sink returns 7 when g_n reaches this */

static int rec(void *ctx, const uint8_t r[8])
{
    (void)ctx;
    if (g_abort_at >= 0 && g_n == g_abort_at)
        return 7;
    if (g_n < MAXREP)
        memcpy(g_rep[g_n], r, 8);
    g_n++;
    return 0;
}

static int is_zero(const uint8_t r[8])
{
    for (int i = 0; i < 8; i++)
        if (r[i])
            return 0;
    return 1;
}

static hidctl_t H;
static void reset(void)
{
    g_n = 0;
    g_abort_at = -1;
    memset(g_rep, 0, sizeof g_rep);
    hidctl_init(&H, rec, NULL);
}

int main(void)
{
    /* T hello -> 5 chars, press+release each = 10 reports */
    reset();
    {
        int rc = hidctl_feed(&H, "T hello");
        check(rc == 0, "T hello runs clean");
        check(g_n == 10, "T hello -> 10 reports");
        check(g_rep[0][0] == 0 && g_rep[0][2] == 0x0b, "h: mod 0, usage 0x0b");
        check(is_zero(g_rep[1]), "release after h is all-zero");
        check(g_rep[8][2] == 0x12, "last press is o (0x12)");
        check(is_zero(g_rep[9]), "release after o is all-zero");
    }

    /* T Hi -> capital H carries shift */
    reset();
    {
        int rc = hidctl_feed(&H, "T Hi");
        check(rc == 0 && g_n == 4, "T Hi -> 4 reports");
        check(g_rep[0][0] == 0x02 && g_rep[0][2] == 0x0b, "H: LSHIFT + 0x0b");
        check(g_rep[2][0] == 0 && g_rep[2][2] == 0x0c, "i: no mod, 0x0c");
    }

    /* K ENTER -> one chord, press then release */
    reset();
    {
        int rc = hidctl_feed(&H, "K ENTER");
        check(rc == 0 && g_n == 2, "K ENTER -> 2 reports");
        check(g_rep[0][0] == 0 && g_rep[0][2] == 0x28, "ENTER usage 0x28");
        check(is_zero(g_rep[1]), "ENTER released");
    }

    /* K GUI r -> modifier + key in one chord */
    reset();
    {
        int rc = hidctl_feed(&H, "K GUI r");
        check(rc == 0 && g_n == 2, "K GUI r -> 2 reports");
        check(g_rep[0][0] == 0x08 && g_rep[0][2] == 0x15, "GUI(0x08) + r(0x15)");
    }

    /* K CTRL ALT DELETE -> two modifiers OR'd with a key */
    reset();
    {
        int rc = hidctl_feed(&H, "K CTRL ALT DELETE");
        check(rc == 0 && g_n == 2, "K CTRL ALT DELETE -> 2 reports");
        check(g_rep[0][0] == 0x05 && g_rep[0][2] == 0x4c, "CTRL|ALT(0x05) + DEL(0x4c)");
    }

    /* K CTRL ! -> a shifted char merges its shift with the modifier */
    reset();
    {
        int rc = hidctl_feed(&H, "K CTRL !");
        check(rc == 0 && g_n == 2, "K CTRL ! -> 2 reports");
        check(g_rep[0][0] == 0x03 && g_rep[0][2] == 0x1e, "CTRL|SHIFT(0x03) + 1(0x1e)");
    }

    /* comments and blank lines emit nothing */
    reset();
    check(hidctl_feed(&H, "") == 0 && g_n == 0, "empty line: no reports");
    check(hidctl_feed(&H, "   ") == 0 && g_n == 0, "spaces only: no reports");
    check(hidctl_feed(&H, "# just a note") == 0 && g_n == 0, "comment: no reports");

    /* R: one raw report verbatim, NO release */
    reset();
    {
        int rc = hidctl_feed(&H, "R 0100000000000000");
        check(rc == 0 && g_n == 1, "R -> exactly 1 report, no auto-release");
        check(g_rep[0][0] == 0x01 && is_zero(g_rep[0] + 1), "R byte 0 = 0x01, rest 0");
    }
    reset();
    {
        uint8_t want[8] = {0x00, 0, 0x04, 0x05, 0, 0, 0, 0};
        int rc = hidctl_feed(&H, "R 0000040500000000");
        check(rc == 0 && g_n == 1 && memcmp(g_rep[0], want, 8) == 0, "R packs all 8 bytes");
    }

    /* errors: nothing emitted, err set */
    reset();
    {
        int rc = hidctl_feed(&H, "R 00");
        check(rc == -1 && g_n == 0 && H.err[0], "R with short hex -> error");
    }
    reset();
    check(hidctl_feed(&H, "R 0g0000000000000") == -1 && g_n == 0, "R with non-hex -> error");
    reset();
    check(hidctl_feed(&H, "K NOPEKEY") == -1 && g_n == 0, "K unknown key -> error");
    reset();
    check(hidctl_feed(&H, "Z whatever") == -1 && g_n == 0, "unknown command -> error");
    reset();
    check(hidctl_feed(&H, "T a\tb") == -1 && g_n == 0, "T with non-printable -> error");
    reset();
    check(hidctl_feed(&H, "K a b c d e f g") == -1 && g_n == 0, "K too many keys -> error");

    /* sink back-pressure: a non-zero sink return stops mid-line */
    reset();
    g_abort_at = 2;
    {
        int rc = hidctl_feed(&H, "T abc");
        check(rc == 7, "sink abort is returned by feed");
        check(g_n == 2, "feed stops at the aborting report");
    }

    /* U (Unicode) mac mode: 'é' U+00E9 -> hold Option, type "00e9".
     * usages: '0'=0x27 'e'=0x08 '9'=0x26, Option mod = 0x04. */
    reset();
    hidctl_set_uni(&H, HIDCTL_UNI_MAC);
    {
        int rc = hidctl_feed(&H, "U \xC3\xA9");   /* é in UTF-8 */
        check(rc == 0, "U e-acute (mac) runs clean");
        check(g_n == 9, "U mac -> 9 reports (4 hex x press+release + Option up)");
        check(g_rep[0][0] == 0x04 && g_rep[0][2] == 0x27, "mac r0: Option+'0'");
        check(g_rep[1][0] == 0x04 && g_rep[1][2] == 0, "mac r1: key up, Option still held");
        check(g_rep[4][2] == 0x08, "mac r4: 'e'");
        check(g_rep[6][2] == 0x26, "mac r6: '9'");
        check(is_zero(g_rep[8]), "mac r8: Option released");
    }

    /* U linux mode: Ctrl+Shift+U, minimal hex "e9", Enter.
     * Ctrl+Shift = 0x03, 'u' = 0x18, Enter = 0x28. */
    reset();
    hidctl_set_uni(&H, HIDCTL_UNI_LINUX);
    {
        int rc = hidctl_feed(&H, "U \xC3\xA9");
        check(rc == 0, "U e-acute (linux) runs clean");
        check(g_n == 8, "U linux -> 8 reports (Ctrl+Shift+U, e, 9, Enter)");
        check(g_rep[0][0] == 0x03 && g_rep[0][2] == 0x18, "linux r0: Ctrl+Shift+U");
        check(g_rep[2][2] == 0x08, "linux r2: 'e'");
        check(g_rep[4][2] == 0x26, "linux r4: '9'");
        check(g_rep[6][2] == 0x28, "linux r6: Enter commits");
    }

    /* U with bad UTF-8 emits nothing. */
    reset();
    hidctl_set_uni(&H, HIDCTL_UNI_MAC);
    check(hidctl_feed(&H, "U \xFF\xFE") == -1 && g_n == 0, "U bad UTF-8 -> error, nothing emitted");

    /* ASCII through U (mac): 'A' U+0041 -> Option "0041". */
    reset();
    hidctl_set_uni(&H, HIDCTL_UNI_MAC);
    check(hidctl_feed(&H, "U A") == 0 && g_n == 9, "U ASCII 'A' (mac) -> 9 reports");

    printf(fails ? "\nFAILED (%d)\n" : "\nOK\n", fails);
    return fails ? 1 : 0;
}
