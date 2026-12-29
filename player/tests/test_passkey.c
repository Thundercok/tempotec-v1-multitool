/* The security key's threads (src/passkey.c), with a pty for /dev/hidg0 and this test as
 * the browser at the other end. The page's part is in tests/render_ui.c. */
#define _GNU_SOURCE       /* posix_openpt and the rest of the pty, on Linux */
#include <stdio.h>
#include <stdlib.h>
#include <termios.h>
#include <unistd.h>

#include "../src/passkey.c"

static int pass, fail, host;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static void put(uint32_t cid, int c, const char *b, size_t n)
{
    uint8_t r[64] = {(uint8_t)(cid >> 24), (uint8_t)(cid >> 16), (uint8_t)(cid >> 8), (uint8_t)cid, (uint8_t)c,
                     (uint8_t)(n >> 8), (uint8_t)n};
    memcpy(r + 7, b, n);
    if (write(host, r, 64) != 64)
        fail++;
}

/* The next report that is not a "still here" (those are counted). */
static int alive;
static int get(uint8_t r[64], int ms)
{
    size_t k = 0;
    for (; ms > 0; ms -= 5) {
        ssize_t n = read(host, r + k, 64 - k);
        if (n > 0 && (k += (size_t)n) == 64) {
            if (r[4] != 0xbb)
                return 1;
            alive += r[7] == 2;
            k = 0;
        }
        if (n <= 0)
            usleep(5000);
        passkey_tick(clock_ms(), 0);
    }
    return 0;
}

int main(void)
{
    char dir[] = "/tmp/passkeyXXXXXX", c[64];
    uint8_t r[64], one[32];
    struct termios t;
    if (!mkdtemp(dir))
        return 1;
    settings_set_dir(dir);
    host = posix_openpt(O_RDWR | O_NOCTTY);
    if (host < 0 || grantpt(host) || unlockpt(host))
        return 1;
    setenv("PLAYER_HIDG", ptsname(host), 1);
    int side = open(ptsname(host), O_RDWR | O_NOCTTY);      /* raw: bytes as they are */
    tcgetattr(side, &t);
    cfmakeraw(&t);
    tcsetattr(side, TCSANOW, &t);
    fcntl(host, F_SETFL, O_NONBLOCK);

    OK(serve_start() == 0, "begins");
    memcpy(one, env.device, 32);
    put(0xffffffff, 0x86, "abcdefgh", 8);
    OK(get(r, 2000) && r[4] == 0x86 && memcmp(r + 7, "abcdefgh", 8) == 0 && r[18] == 1, "a channel");
    put(1, 0x90, "\x04", 1);
    OK(get(r, 2000) && r[4] == 0x90 && r[7] == 0, "what it is");
    while (get(r, 60)) { }
    put(1, 0x90, "\x0b", 1);
    OK(!get(r, 400) && asked == W_ASK && alive >= 2, "a question: the browser hears that it waits for a person");
    came = 0;
    passkey_action(ACT_PLAYPAUSE, 1000000, 0);
    OK(get(r, 2000) && r[4] == 0x90 && r[6] == 1 && r[7] == 0 && !asked, "Play: yes");
    put(1, 0x90, "\x0b", 1);
    get(r, 200);
    put(1, 0x91, "", 0);
    OK(get(r, 2000) && r[7] == 0x2d, "the browser gives up");
    passkey_tick(clock_ms(), 0);
    OK(!asked && passkey_say() != NULL, "and the question goes");
    put(1, 0x90, "\x0b", 1);
    get(r, 200);
    long t0 = clock_ms();
    serve_stop();
    OK(clock_ms() - t0 < 1500 && dev < 0 && cstate == C_IDLE, "the cable goes in the middle of a question: it lets go");
    memset(env.device, 0, 32);
    snprintf(c, sizeof c, "%s", dir);
    OK(serve_start() == 0, "begins again");
    put(0xffffffff, 0x86, "abcdefgh", 8);
    OK(get(r, 2000) && r[4] == 0x86, "and answers");
    serve_stop();
    char p[320];
    struct stat st;
    settings_path(p, sizeof p, "passkey_id");
    OK(stat(p, &st) == 0 && st.st_size == 32 && (st.st_mode & 077) == 0, "its secret is kept, for nobody else");
    int fd = open(p, O_RDONLY);
    OK(read(fd, r, 32) == 32 && memcmp(r, one, 32) == 0, "and the same one");
    close(fd);
    close(side);
    unlink(p);
    rmdir(dir);
    printf("passkey: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
