/* The USB keyboard for a moment (src/usbkey.c), as on the V1, with a made-up switch
 * script and a plain file for the keyboard. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PLAYER_DEVICE
#define UK_LOG "log"
#include "../src/usbkey.c"

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)
static long t = 1;
static int until(uk_state_t s, int ms)
{
    for (; ms > 0 && uk_state() != s; ms -= 5) {
        uk_tick(t += 5);
        usleep(5000);
    }
    return uk_state() == s;
}
static void put(const char *p, const char *b) { FILE *f = fopen(p, "w"); if (f) { fputs(b, f); fclose(f); } }
static size_t size(const char *p) { struct stat s; return stat(p, &s) == 0 ? (size_t)s.st_size : 0; }
static int said(const char *w)
{
    char b[256] = "";
    FILE *f = fopen("calls", "r");
    size_t n = f ? fread(b, 1, 255, f) : 0;
    b[n] = 0;
    if (f)
        fclose(f);
    return strstr(b, w) != NULL;
}

static int started, stopped, no_start;
static int on_start(void) { started++; return no_start ? -1 : 0; }
static void on_stop(void) { stopped++; }

int main(void)
{
    char dir[] = "/tmp/usbkeyXXXXXX";
    if (!mkdtemp(dir) || chdir(dir) != 0)
        return 1;
    put("tool", "echo $1 >> calls\n[ -e refuse ] && { echo no keyboard here; exit 1; }\nsleep 0.05\n");
    put("hidg", "");
    setenv("PLAYER_HID", "tool", 1);
    setenv("PLAYER_HIDG", "hidg", 1);
    ducky_event_t e = {DUCKY_EV_KEYS, {0, {4}}, 0};

    OK(uk_send() == -1, "off: types nothing");
    uk_want(1);
    OK(until(UK_READY, 2000) && said("on"), "on when a page wants it");
    OK(uk_send() == -1, "nothing collected: nothing to type");
    uk_add(NULL, &e);
    uk_add(NULL, &e);
    OK(uk_send() == 0 && uk_state() == UK_TYPING && uk_add(NULL, &e) == -1, "types; what goes out is not added to");
    OK(until(UK_READY, 2000) && size("hidg") == 40 && uk_sent() == 2, "two keys, each pressed and let go, and all keys up at the end");
    int left = 0;
    for (size_t i = 0; i < sizeof ev; i++)
        left |= ((unsigned char *)ev)[i];
    OK(!left, "and nothing of it stays in memory");
    uk_want(0);
    uk_tick(t += 1000);
    uk_want(1);
    uk_tick(t += UK_LINGER_MS);
    OK(uk_state() == UK_READY && !said("off"), "back on the page soon: still on");
    uk_want(0);
    uk_tick(t += 1000);
    uk_tick(t += UK_LINGER_MS);
    OK(until(UK_OFF, 2000) && said("off"), "left for good: off");
    put("refuse", "");
    uk_want(1);
    OK(until(UK_FAILED, 2000) && strcmp(uk_why(), "no keyboard here") == 0, "says why it could not");
    unlink("refuse");
    uk_want(1);
    OK(until(UK_READY, 2000), "and tries again when asked");
    unlink("hidg");
    mkdir("hidg", 0755);
    uk_add(NULL, &e);
    uk_send();
    OK(until(UK_FAILED, 2000) && strstr(uk_why(), "did not take"), "a keyboard that is gone");
    /* The same port as a security key: let go of before each switch, taken up after. */
    rmdir("hidg");
    put("hidg", "");
    unlink("calls");
    uk_hooks(on_start, on_stop);
    uk_want(UK_KEYBOARD);
    until(UK_READY, 2000);
    uk_want(UK_KEY);
    OK(uk_state() == UK_STARTING, "from keyboard to key: not ready at once");
    OK(until(UK_READY, 2000) && said("key") && !said("off") && started == 1 && !stopped, "one switch, and it is served");
    uk_add(NULL, &e);
    OK(uk_send() == -1, "a key does not type");
    uk_clear();
    uk_want(UK_KEYBOARD);
    OK(until(UK_READY, 2000) && stopped == 1 && started == 1, "and back: no longer served");
    uk_want(UK_KEY);
    until(UK_READY, 2000);
    uk_drop();
    OK(until(UK_OFF, 2000) && stopped == 2, "something else needs the port: off");
    no_start = 1;
    uk_want(UK_KEY);
    OK(until(UK_FAILED, 2000) && strstr(uk_why(), "does not answer"), "a key that cannot be opened");
    if (chdir("/") == 0) {
        char c[64];
        snprintf(c, sizeof c, "rm -rf %s", dir);
        if (system(c) != 0)
            fail++;
    }
    printf("usbkey: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
