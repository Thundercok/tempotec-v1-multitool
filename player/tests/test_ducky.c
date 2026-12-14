/* Ducky-script engine: character and key maps, STRING/STRINGLN, key chords,
 * DELAY, DEFAULTDELAY, REPEAT, comments, and errors. Pure: no device. */
#include <stdio.h>
#include <string.h>

#include "ducky.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

#define MAXEV 8192
static ducky_event_t evs[MAXEV];
static int nev;
static int abort_after = -1;   /* sink returns 7 once this many events seen */

static int sink(void *ctx, const ducky_event_t *ev)
{
    (void)ctx;
    if (nev < MAXEV)
        evs[nev] = *ev;
    nev++;
    if (abort_after >= 0 && nev >= abort_after)
        return 7;
    return 0;
}

static int run(const char *s, ducky_status_t *st)
{
    nev = 0;
    return ducky_run(s, sink, NULL, st);
}

static int is_keys(int i, uint8_t mod, uint8_t k0)
{
    return i < nev && evs[i].kind == DUCKY_EV_KEYS &&
           evs[i].rep.mod == mod && evs[i].rep.keys[0] == k0;
}

static int is_delay(int i, unsigned ms)
{
    return i < nev && evs[i].kind == DUCKY_EV_DELAY && evs[i].ms == ms;
}

int main(void)
{
    ducky_status_t st;

    /* character map */
    {
        hid_report_t r;
        check(ducky_char_report('a', &r) == 0 && r.mod == 0 && r.keys[0] == 0x04, "char a");
        check(ducky_char_report('A', &r) == 0 && r.mod == HID_MOD_LSHIFT && r.keys[0] == 0x04, "char A = shift+a");
        check(ducky_char_report('1', &r) == 0 && r.mod == 0 && r.keys[0] == 0x1e, "char 1");
        check(ducky_char_report('!', &r) == 0 && r.mod == HID_MOD_LSHIFT && r.keys[0] == 0x1e, "char ! = shift+1");
        check(ducky_char_report(' ', &r) == 0 && r.keys[0] == 0x2c, "char space");
        check(ducky_char_report('/', &r) == 0 && r.mod == 0 && r.keys[0] == 0x38, "char /");
        check(ducky_char_report('\n', &r) == -1, "newline has no US key");
        check(ducky_char_report(0xe9, &r) == -1, "non-ASCII has no US key");
    }

    /* key names */
    {
        hid_report_t r;
        check(ducky_key_report("ENTER", &r) == 0 && r.keys[0] == 0x28 && r.mod == 0, "ENTER");
        check(ducky_key_report("gui", &r) == 0 && r.mod == HID_MOD_LGUI && r.keys[0] == 0, "GUI is a modifier");
        check(ducky_key_report("F12", &r) == 0 && r.keys[0] == 0x45, "F12");
        check(ducky_key_report("r", &r) == 0 && r.keys[0] == 0x15, "single char r");
        check(ducky_key_report("NOPE", &r) == -1, "unknown name");
    }

    /* STRING */
    check(run("STRING ab", &st) == 0, "STRING runs");
    check(nev == 2 && is_keys(0, 0, 0x04) && is_keys(1, 0, 0x05), "STRING ab = a then b");

    /* STRING keeps spaces inside the text */
    check(run("STRING a b", &st) == 0 && nev == 3 &&
          is_keys(0, 0, 0x04) && is_keys(1, 0, 0x2c) && is_keys(2, 0, 0x05), "STRING keeps inner space");

    /* STRINGLN appends Enter */
    check(run("STRINGLN hi", &st) == 0 && nev == 3 &&
          is_keys(0, 0, 0x0b) && is_keys(1, 0, 0x0c) && is_keys(2, 0, 0x28), "STRINGLN hi + Enter");

    /* key chords */
    check(run("GUI r", &st) == 0 && nev == 1 && is_keys(0, HID_MOD_LGUI, 0x15), "GUI r");
    check(run("CTRL ALT DELETE", &st) == 0 && nev == 1 &&
          evs[0].rep.mod == (HID_MOD_LCTRL | HID_MOD_LALT) && evs[0].rep.keys[0] == 0x4c,
          "CTRL ALT DELETE");
    check(run("ENTER", &st) == 0 && nev == 1 && is_keys(0, 0, 0x28), "bare ENTER");

    /* DELAY */
    check(run("DELAY 250", &st) == 0 && nev == 1 && is_delay(0, 250), "DELAY 250");
    check(run("DELAY 0", &st) == -1, "DELAY 0 is an error");
    check(run("DELAY 999999999", &st) == -1, "DELAY over cap is an error");

    /* DEFAULTDELAY prepends before each command */
    check(run("DEFAULTDELAY 50\nSTRING x\nENTER", &st) == 0, "DEFAULTDELAY runs");
    check(nev == 4 && is_delay(0, 50) && is_keys(1, 0, 0x1b) &&
          is_delay(2, 50) && is_keys(3, 0, 0x28), "default delay before each command");

    /* DELAY lines do not get the default-delay prefix */
    check(run("DEFAULTDELAY 50\nDELAY 10", &st) == 0 && nev == 1 && is_delay(0, 10),
          "no default prefix before a DELAY line");

    /* comments and blank lines */
    check(run("REM hello\n# also a comment\n\nSTRING a", &st) == 0 && nev == 1 && is_keys(0, 0, 0x04),
          "REM, # and blank lines skipped");

    /* REPEAT replays the previous command line */
    check(run("ENTER\nREPEAT 2", &st) == 0 && nev == 3 &&
          is_keys(0, 0, 0x28) && is_keys(1, 0, 0x28) && is_keys(2, 0, 0x28), "REPEAT 2 after ENTER = 3");
    check(run("REPEAT 3", &st) == -1 && st.line == 1, "REPEAT with no previous command fails");
    check(run("DELAY 5\nREPEAT 1", &st) == 0 && nev == 2 && is_delay(0, 5) && is_delay(1, 5),
          "REPEAT replays a DELAY line");

    /* errors carry a line number */
    check(run("STRING ok\nNOPEKEY", &st) == -1 && st.line == 2, "unknown key line -> error at line 2");
    check(run("STRING caf\xc3\xa9", &st) == -1 && st.line == 1, "non-ASCII in STRING -> error");

    /* a long chord: too many keys */
    check(run("a b c d e f g", &st) == -1, "more than 6 keys in a chord fails");
    check(run("a b c d e f", &st) == 0 && nev == 1 && evs[0].rep.keys[5] == 0x09, "exactly 6 keys ok");

    /* sink abort is propagated */
    abort_after = 2;
    check(run("STRING abcd", &st) == 7, "sink abort value propagated");
    abort_after = -1;

    /* an empty script does nothing */
    check(run("", &st) == 0 && nev == 0, "empty script, no events");

    /* dry-run validator counts lines, commands, chords, and total ms */
    ducky_summary_t sum;
    check(ducky_validate("REM demo\nDELAY 100\nSTRINGLN hi\n", &sum) == 0 &&
              sum.lines == 3 && sum.commands == 2 && sum.chords == 3 && sum.total_ms == 100,
          "ducky_validate counts lines, commands, chords, and delay ms");
    check(ducky_validate("STRING ok\nBADTOKEN\n", &sum) == -1 && sum.status.line == 2,
          "ducky_validate reports syntax error line");

    /* deterministic keystroke jitter emits bounded delay events after chords */
    ducky_opts_t opts = { 25u, 1337u };
    nev = 0;
    int jrc = ducky_run_opts("STRING ab", &opts, sink, NULL, &st);
    int saw_jitter = 0, jitter_ok = 1;
    for (int i = 0; i < nev; i++) {
        if (evs[i].kind == DUCKY_EV_DELAY) {
            saw_jitter = 1;
            if (evs[i].ms > 25u) jitter_ok = 0;
        }
    }
    check(jrc == 0 && saw_jitter && jitter_ok, "ducky_run_opts emits bounded keystroke jitter");

    printf(fails ? "ducky: %d FAILED\n" : "ducky: all checks OK\n", fails);
    return fails ? 1 : 0;
}
