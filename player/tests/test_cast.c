/* Host test for the Wi-Fi listen link: request parsing, the WAV header, and a
 * real loopback listener fed with a known ramp. */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "cast.h"

static int fails;
#define CHECK(c, msg) do { if (c) printf("PASS %s\n", msg); else { printf("FAIL %s\n", msg); fails++; } } while (0)

static int dial(unsigned short port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &sa.sin_addr);
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Reads until `want` bytes or `ms` of silence. */
static size_t slurp(int fd, unsigned char *buf, size_t want, int ms)
{
    size_t at = 0;
    while (at < want) {
        struct pollfd pf = {fd, POLLIN, 0};
        if (poll(&pf, 1, ms) <= 0)
            break;
        ssize_t r = recv(fd, buf + at, want - at, 0);
        if (r <= 0)
            break;
        at += (size_t)r;
    }
    return at;
}

int main(void)
{
    CHECK(cast_parse_request("GET / HTTP/1.1") == CAST_REQ_PAGE, "GET / is the page");
    CHECK(cast_parse_request("GET /live HTTP/1.1") == CAST_REQ_LIVE, "GET /live is the stream");
    CHECK(cast_parse_request("GET /live?123 HTTP/1.1") == CAST_REQ_LIVE, "query string ignored");
    CHECK(cast_parse_request("GET /etc/passwd HTTP/1.1") == CAST_REQ_BAD, "other paths refused");
    CHECK(cast_parse_request("POST /live HTTP/1.1") == CAST_REQ_BAD, "POST refused");
    CHECK(cast_parse_request("GET /livex HTTP/1.1") == CAST_REQ_BAD, "/livex refused");

    uint8_t h[44];
    cast_wav_header(h, 48000);
    CHECK(memcmp(h, "RIFF", 4) == 0 && memcmp(h + 8, "WAVEfmt ", 8) == 0 && memcmp(h + 36, "data", 4) == 0,
          "WAV header tags");
    CHECK(h[24] == 0x80 && h[25] == 0xBB && h[22] == 2 && h[34] == 16, "WAV header 48000 Hz stereo 16-bit");

    CHECK(!cast_enabled() && !cast_listening(), "off at start");
    cast_feed((const int16_t[]){1, 2}, 1, 44100);    /* no listener: ignored, no crash */

    cast_set_port(0);
    CHECK(cast_set_enabled(1) == 0 && cast_enabled(), "enable binds a port");
    unsigned short port = cast_port();

    /* The page. */
    int fd = dial(port);
    const char *rq = "GET / HTTP/1.1\r\nHost: x\r\n\r\n";
    send(fd, rq, strlen(rq), 0);
    unsigned char big[4096];
    size_t n = slurp(fd, big, sizeof big - 1, 400);
    big[n] = 0;
    CHECK(n > 0 && strstr((char *)big, "200 OK") && strstr((char *)big, "<audio"), "page served");
    close(fd);

    /* Unknown path. */
    fd = dial(port);
    rq = "GET /nope HTTP/1.1\r\n\r\n";
    send(fd, rq, strlen(rq), 0);
    n = slurp(fd, big, sizeof big - 1, 400);
    big[n] = 0;
    CHECK(strstr((char *)big, "404") != NULL, "404 for unknown path");
    close(fd);

    /* The stream: header, then silence, then our ramp. */
    int s = dial(port);
    rq = "GET /live HTTP/1.1\r\n\r\n";
    send(s, rq, strlen(rq), 0);
    unsigned char hd[512];
    size_t got = 0;
    for (int i = 0; i < 50 && !cast_listening(); i++)
        usleep(20000);
    CHECK(cast_listening(), "listening once /live is requested");

    int second = dial(port);
    send(second, rq, strlen(rq), 0);
    n = slurp(second, big, sizeof big - 1, 400);
    big[n] = 0;
    CHECK(strstr((char *)big, "503") != NULL, "second listener gets 503");
    close(second);

    int16_t ramp[2000];
    for (int i = 0; i < 2000; i++)
        ramp[i] = (int16_t)(i + 1000);
    usleep(200000);
    cast_feed(ramp, 1000, 44100);

    /* Read everything for a moment; find the ramp in the byte stream. */
    static unsigned char all[1 << 20];
    size_t total = slurp(s, all, sizeof all, 300);
    size_t more;
    while ((more = slurp(s, all + total, sizeof all - total, 100)) > 0)
        total += more;
    (void)hd; (void)got;
    CHECK(total > 44 && memcmp(all, "HTTP/1.1 200 OK", 15) == 0, "stream starts with HTTP 200");
    unsigned char *body = (unsigned char *)strstr((char *)all, "\r\n\r\n");
    CHECK(body && memcmp(body + 4, "RIFF", 4) == 0, "WAV header follows the HTTP header");
    int found = 0;
    for (size_t i = 0; body && i + 4000 <= total - (size_t)(body - all); i++) {
        if (memcmp(body + 48 + i, ramp, 4000) == 0) {
            found = 1;
            break;
        }
    }
    CHECK(found, "fed samples arrive intact and in order");

    /* A different rate ends the stream. */
    cast_feed(ramp, 100, 48000);
    usleep(150000);
    CHECK(!cast_listening(), "new sample rate closes the stream");
    close(s);

    cast_set_enabled(0);
    CHECK(!cast_enabled(), "disable stops the server");
    CHECK(dial(port) < 0, "port closed after disable");

    char url[64];
    CHECK(cast_url_iface("no-such-iface", url, sizeof url) == -1, "no address: url fails");

    printf(fails ? "FAILED (%d)\n" : "cast: all checks OK\n", fails);
    return fails ? 1 : 0;
}
