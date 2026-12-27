/* hidserver — drive the V1's USB HID keyboard from a phone or laptop on the
 * same Wi-Fi. It listens on a TCP port, gates each connection behind a shared
 * token (hidrelay), and types what the controller sends into whatever host the
 * V1 is plugged into. One controller at a time; a controller that goes silent
 * (idle timeout) or disconnects gets its keys released, so nothing stays held
 * on the host.
 *
 * This is a keystroke-injection channel into another machine's keyboard. It is
 * for the owner's own gear only, and the token is the gate: start it with a
 * token (or let it mint and print one), and the controller must send
 * "AUTH <token>" before anything is typed.
 *
 * Bring the gadget up first (tools/device/v1-hid on) so /dev/hidg0 exists; this
 * does not create it. Protocol lines (hidctl grammar): "T <text>",
 * "K <chord>", "R <16hex>", "U <utf8>" (Unicode via the host's input method);
 * plus "AUTH <token>", "MODE mac|linux" and blank/# lines.
 *
 *   hidserver [--port N] [--bind ADDR] [--dev /dev/hidg0] [--hold-ms N]
 *             [--idle SEC] [--token TOK | --token-file PATH]
 *
 * Built for the V1 with the MIPS toolchain and -DPLAYER_DEVICE (see Makefile
 * target `hidserver`). Host builds compile for the syntax check but write to
 * nothing real.
 */
#include "hidrelay.h"
#include "hidkbd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <time.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define LINEBUF 8192
#define REPLYBUF 192

static ssize_t write_all(int fd, const char *p, size_t n)
{
    size_t off = 0;
    while (off < n) {
        ssize_t w = write(fd, p + off, n - off);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        off += (size_t)w;
    }
    return (ssize_t)off;
}

/* 20 lowercase hex chars from /dev/urandom into out (>=21 bytes). */
static int mint_token(char *out, size_t cap)
{
    if (cap < 21)
        return -1;
    unsigned char raw[10];
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0)
        return -1;
    size_t got = 0;
    while (got < sizeof raw) {
        ssize_t n = read(fd, raw + got, sizeof raw - got);
        if (n <= 0) {
            if (n < 0 && errno == EINTR)
                continue;
            close(fd);
            return -1;
        }
        got += (size_t)n;
    }
    close(fd);
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof raw; i++) {
        out[i * 2]     = hex[raw[i] >> 4];
        out[i * 2 + 1] = hex[raw[i] & 0xf];
    }
    out[20] = 0;
    return 0;
}

/* Reads the first line of a token file into out, trimming trailing whitespace.
 * Returns 0 on success, -1 if the file is missing or empty. */
static int read_token_file(const char *path, char *out, size_t cap)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    if (!fgets(out, (int)cap, f)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    size_t n = strlen(out);
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r' ||
                     out[n - 1] == ' ' || out[n - 1] == '\t'))
        out[--n] = 0;
    return n > 0 ? 0 : -1;
}

static int write_token_file(const char *path, const char *tok)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0)
        return -1;
    char line[160];
    int n = snprintf(line, sizeof line, "%s\n", tok);
    int ok = (n > 0 && write_all(fd, line, (size_t)n) == n);
    close(fd);
    return ok ? 0 : -1;
}

/* Serves one connected controller until it closes, errors, idles out, or the
 * relay asks to drop it. Releases any held keys on the way out. */
static void set_rcv_timeout(int fd, int sec)
{
    struct timeval tv;
    tv.tv_sec = sec > 0 ? sec : 0;       /* 0: no timeout */
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
}

static long now_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec;
}

/* auth_sec: a client that has not sent a good AUTH by then is dropped, so a
 * stranger sending blank lines cannot hold the one slot. */
static void serve_conn(int fd, hidrelay_t *r, int idle_sec, int auth_sec)
{
    hidrelay_reset(r);   /* re-lock for this client (keeps kbd, token, hold) */
    long auth_by = now_sec() + auth_sec;
    int authed = 0;
    set_rcv_timeout(fd, auth_sec > 0 ? auth_sec : idle_sec);

    const char *hello = "V1-HID ready. send: AUTH <token>\n";
    (void)write_all(fd, hello, strlen(hello));

    char buf[LINEBUF];
    size_t len = 0;
    for (;;) {
        if (len >= sizeof buf - 1) {
            /* a line longer than the buffer: drop what we have, keep the link */
            const char *m = "ERR line too long\n";
            (void)write_all(fd, m, strlen(m));
            len = 0;
        }
        ssize_t n = read(fd, buf + len, sizeof buf - 1 - len);
        if (n == 0)
            break;                       /* EOF: controller closed */
        if (n < 0) {
            if (errno == EINTR)
                continue;
            break;                       /* idle timeout (EAGAIN) or error */
        }
        len += (size_t)n;
        if (!authed && auth_sec > 0 && now_sec() >= auth_by && !hidrelay_is_authed(r))
            break;                       /* no AUTH in time: drop */

        size_t start = 0;
        int closing = 0;
        for (size_t i = 0; i < len; i++) {
            if (buf[i] == '\n') {
                buf[i] = 0;
                char reply[REPLYBUF];
                hidrelay_rc rc = hidrelay_line(r, buf + start, reply, sizeof reply);
                if (reply[0])
                    (void)write_all(fd, reply, strlen(reply));
                start = i + 1;
                if (rc == HIDRELAY_CLOSE) {
                    closing = 1;
                    break;
                }
            }
        }
        if (closing)
            break;
        if (!authed && hidrelay_is_authed(r)) {
            authed = 1;
            set_rcv_timeout(fd, idle_sec);
        } else if (!authed && auth_sec > 0 && now_sec() >= auth_by) {
            break;
        }
        if (start > 0) {
            memmove(buf, buf + start, len - start);
            len -= start;
        }
    }

    hidrelay_release(r);                 /* dead-man: nothing left held on the host */
}

int main(int argc, char **argv)
{
    int port = 8422;
    const char *bind_addr = "0.0.0.0";
    const char *dev = NULL;              /* NULL -> HIDKBD_DEFAULT_DEV */
    unsigned hold_ms = 24;
    int idle_sec = 120;
    int auth_sec = 10;
    const char *token_arg = NULL;
    const char *token_file = NULL;
    const char *uni_arg = NULL;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--port") && i + 1 < argc)            port = atoi(argv[++i]);
        else if (!strcmp(a, "--bind") && i + 1 < argc)       bind_addr = argv[++i];
        else if (!strcmp(a, "--dev") && i + 1 < argc)        dev = argv[++i];
        else if (!strcmp(a, "--hold-ms") && i + 1 < argc)    hold_ms = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--idle") && i + 1 < argc)       idle_sec = atoi(argv[++i]);
        else if (!strcmp(a, "--auth-sec") && i + 1 < argc)   auth_sec = atoi(argv[++i]);
        else if (!strcmp(a, "--token") && i + 1 < argc)      token_arg = argv[++i];
        else if (!strcmp(a, "--token-file") && i + 1 < argc) token_file = argv[++i];
        else if (!strcmp(a, "--uni") && i + 1 < argc)        uni_arg = argv[++i];
        else {
            fprintf(stderr,
                "usage: %s [--port N] [--bind ADDR] [--dev PATH] [--hold-ms N]\n"
                "          [--idle SEC] [--auth-sec SEC] [--token TOK | --token-file PATH] [--uni mac|linux]\n", argv[0]);
            return 1;
        }
    }

    /* Resolve the token. Priority: --token, then --token-file (read, or mint
     * and save if missing), else mint an ephemeral one. Always print it so the
     * owner can read it off the V1 and pair. */
    char token[160];
    token[0] = 0;
    if (token_arg) {
        snprintf(token, sizeof token, "%s", token_arg);
    } else if (token_file) {
        if (read_token_file(token_file, token, sizeof token) != 0) {
            if (mint_token(token, sizeof token) != 0) {
                fprintf(stderr, "hidserver: cannot mint a token (no /dev/urandom?)\n");
                return 2;
            }
            if (write_token_file(token_file, token) != 0)
                fprintf(stderr, "hidserver: warning: cannot write %s\n", token_file);
        }
    } else {
        if (mint_token(token, sizeof token) != 0) {
            fprintf(stderr, "hidserver: cannot mint a token (no /dev/urandom?)\n");
            return 2;
        }
    }
    if (!token[0]) {
        fprintf(stderr, "hidserver: empty token refused (it is the only gate)\n");
        return 2;
    }

    /* Open the gadget once. If it isn't there, say how to create it. */
    hidkbd_t *kbd = hidkbd_open(dev);
    if (!kbd) {
        fprintf(stderr, "hidserver: cannot open %s — bring the HID gadget up first "
                "(tools/device/v1-hid on)\n", dev ? dev : HIDKBD_DEFAULT_DEV);
        return 3;
    }

    signal(SIGPIPE, SIG_IGN);

    int ls = socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0) {
        perror("hidserver: socket");
        hidkbd_close(kbd);
        return 4;
    }
    int one = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((unsigned short)port);
    if (inet_pton(AF_INET, bind_addr, &sa.sin_addr) != 1) {
        fprintf(stderr, "hidserver: bad --bind address %s\n", bind_addr);
        close(ls);
        hidkbd_close(kbd);
        return 1;
    }
    if (bind(ls, (struct sockaddr *)&sa, sizeof sa) != 0) {
        perror("hidserver: bind");
        close(ls);
        hidkbd_close(kbd);
        return 4;
    }
    if (listen(ls, 1) != 0) {
        perror("hidserver: listen");
        close(ls);
        hidkbd_close(kbd);
        return 4;
    }

    hidctl_uni_t uni = HIDCTL_UNI_MAC;
    const char *uni_str = "mac";
    if (uni_arg) {
        if (!strcmp(uni_arg, "linux")) {
            uni = HIDCTL_UNI_LINUX;
            uni_str = "linux";
        } else if (strcmp(uni_arg, "mac") != 0) {
            fprintf(stderr, "hidserver: --uni wants mac or linux\n");
            close(ls);
            hidkbd_close(kbd);
            return 1;
        }
    }

    fprintf(stderr, "hidserver: listening on %s:%d  dev=%s  hold=%ums  idle=%ds  uni=%s\n",
            bind_addr, port, dev ? dev : HIDKBD_DEFAULT_DEV, hold_ms, idle_sec, uni_str);
    fprintf(stderr, "hidserver: token=%s\n", token);

    hidrelay_t relay;
    hidrelay_init(&relay, kbd, token, hold_ms * 1000u);
    hidrelay_set_uni(&relay, uni);

    for (;;) {
        struct sockaddr_in ca;
        socklen_t cl = sizeof ca;
        int fd = accept(ls, (struct sockaddr *)&ca, &cl);
        if (fd < 0) {
            if (errno == EINTR)
                continue;
            perror("hidserver: accept");
            break;
        }
        char ip[INET_ADDRSTRLEN] = "?";
        inet_ntop(AF_INET, &ca.sin_addr, ip, sizeof ip);
        fprintf(stderr, "hidserver: controller %s connected\n", ip);
        serve_conn(fd, &relay, idle_sec, auth_sec);
        close(fd);
        fprintf(stderr, "hidserver: controller %s gone (keys released)\n", ip);
    }

    close(ls);
    hidkbd_close(kbd);
    return 0;
}
