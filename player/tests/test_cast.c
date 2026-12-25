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
#include "remote.h"

#include <pthread.h>
#include <stdlib.h>

#ifdef __APPLE__
#define LOOP "lo0"
#else
#define LOOP "lo"
#endif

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

/* A stand-in player: answers each FIFO line by writing the state file. */
static const char *fifo_p = "/tmp/test_cast.fifo", *state_p = "/tmp/test_cast.state";
static volatile int fake_stop;
static char last_line[RC_LINE_MAX + 1];

static void on_line(const char *line, int overflow, void *ctx)
{
    (void)ctx;
    rc_cmd_t c;
    char err[RC_NAME_MAX];
    rc_state_t st;
    char text[8192];
    memset(&st, 0, sizeof st);
    if (overflow || rc_parse(line, &c, err, sizeof err) != 0)
        return;
    snprintf(last_line, sizeof last_line, "%s", line);
    snprintf(st.token, sizeof st.token, "%s", c.token);
    st.ok = 1;
    st.state = "playing";
    st.vol = 7;
    st.vol_max = 20;
    snprintf(st.title, sizeof st.title, "Song");
    if (rc_format_state(&st, text, sizeof text) > 0)
        rc_write_state(state_p, text);
}

static void *fake_player(void *arg)
{
    int fd = *(int *)arg;
    rc_reader_t r;
    rc_reader_init(&r);
    while (!fake_stop) {
        struct pollfd pf = {fd, POLLIN, 0};
        if (poll(&pf, 1, 20) > 0)
            rc_server_poll(fd, &r, on_line, NULL);
    }
    return NULL;
}

static size_t get(unsigned short port, const char *req, unsigned char *buf, size_t cap)
{
    int fd = dial(port);
    send(fd, req, strlen(req), 0);
    size_t n = slurp(fd, buf, cap - 1, 800);
    buf[n] = 0;
    close(fd);
    return n;
}

int main(void)
{
    char k[32], c[64];
    CHECK(cast_parse_request("GET /api?k=ab&c=next HTTP/1.1") == CAST_REQ_API, "GET /api is the api");
    CHECK(cast_parse_api("GET /api?k=ab12&c=vol%20%2B HTTP/1.1", k, sizeof k, c, sizeof c) == 0 &&
          !strcmp(k, "ab12") && !strcmp(c, "vol +"), "api query decoded");
    CHECK(cast_parse_api("GET /api?c=seek+30&k=zz HTTP/1.1", k, sizeof k, c, sizeof c) == 0 &&
          !strcmp(c, "seek 30"), "api query order and + as space");
    CHECK(cast_parse_api("GET /api?k=ab HTTP/1.1", k, sizeof k, c, sizeof c) != 0, "missing c refused");
    CHECK(cast_parse_api("GET /api?k=ab&c=%zz HTTP/1.1", k, sizeof k, c, sizeof c) != 0, "bad escape refused");
    CHECK(cast_cmd_allowed("next") && cast_cmd_allowed("vol +") && cast_cmd_allowed("seek 30") &&
          cast_cmd_allowed("status"), "playback commands allowed");
    CHECK(!cast_cmd_allowed("screen off") && !cast_cmd_allowed("cast off") && !cast_cmd_allowed("eq 3") &&
          !cast_cmd_allowed("rescan") && !cast_cmd_allowed("next #123") && !cast_cmd_allowed("bogus"), "other commands refused");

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

    /* The page and the stream want the key from the link. */
    int fd;
    const char *rq;
    char req[256], live[256];
    unsigned char big[8192];
    size_t n = get(port, "GET / HTTP/1.1\r\nHost: x\r\n\r\n", big, sizeof big);
    CHECK(strstr((char *)big, "403") && !strstr((char *)big, "<audio"), "page without a key gets 403");
    get(port, "GET /?k=0123456789abcdef HTTP/1.1\r\n\r\n", big, sizeof big);
    CHECK(strstr((char *)big, "403") != NULL, "page with a wrong key gets 403");
    get(port, "GET /?k= HTTP/1.1\r\n\r\n", big, sizeof big);
    CHECK(strstr((char *)big, "403") != NULL, "page with an empty key gets 403");
    get(port, "GET /live HTTP/1.1\r\n\r\n", big, sizeof big);
    CHECK(strstr((char *)big, "403") && !strstr((char *)big, "RIFF") && !cast_listening(),
          "/live without a key gets 403, no sound");
    snprintf(req, sizeof req, "GET /live?k=%.15s HTTP/1.1\r\n\r\n", cast_key());
    get(port, req, big, sizeof big);
    CHECK(strstr((char *)big, "403") && !cast_listening(), "/live with a cut key gets 403");
    snprintf(req, sizeof req, "GET /?k=%s HTTP/1.1\r\nHost: x\r\n\r\n", cast_key());
    n = get(port, req, big, sizeof big);
    CHECK(n > 0 && strstr((char *)big, "200 OK") && strstr((char *)big, "<audio"), "page served with the key");
    CHECK(strstr((char *)big, "/live?k=") && !strstr((char *)big, "src=/live"), "the page passes its key on to /live");
    snprintf(live, sizeof live, "GET /live?k=%s&t=1 HTTP/1.1\r\n\r\n", cast_key());

    /* Control: key, allow-list, and a stand-in player on a FIFO. */
    int ffd = rc_server_open(fifo_p);
    CHECK(ffd >= 0, "test FIFO opens");
    cast_set_ctl_paths(fifo_p, state_p);
    pthread_t pt;
    pthread_create(&pt, NULL, fake_player, &ffd);
    const char *key = cast_key();
    CHECK(strlen(key) == 16, "key is 16 hex digits");
    n = get(port, "GET /api?k=wrong&c=next HTTP/1.1\r\n\r\n", big, sizeof big);
    CHECK(strstr((char *)big, "403") != NULL, "wrong key gets 403");
    snprintf(req, sizeof req, "GET /api?k=%s&c=screen%%20off HTTP/1.1\r\n\r\n", key);
    n = get(port, req, big, sizeof big);
    CHECK(strstr((char *)big, "400") != NULL, "screen off refused with 400");
    last_line[0] = 0;
    snprintf(req, sizeof req, "GET /api?k=%s&c=vol%%20%%2B HTTP/1.1\r\n\r\n", key);
    n = get(port, req, big, sizeof big);
    CHECK(strstr((char *)big, "200 OK") && strstr((char *)big, "state=playing") && strstr((char *)big, "title=Song"),
          "vol + answered with the state");
    CHECK(strncmp(last_line, "vol + #", 7) == 0, "player got the line");
    fake_stop = 1;
    pthread_join(pt, NULL);
    n = get(port, req, big, sizeof big);
    CHECK(strstr((char *)big, "503") != NULL, "no answer from the player gives 503");
    rc_server_close(ffd, fifo_p);
    unlink(state_p);
    (void)n;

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
    rq = live;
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

    char url[96];
    CHECK(cast_url_iface("no-such-iface", url, sizeof url) == -1, "no address: url fails");
    char ip[64];
    CHECK(cast_link_iface(LOOP, url, sizeof url) == 0 && cast_url_iface(LOOP, ip, sizeof ip) == 0 &&
              strncmp(url, ip, strlen(ip)) == 0 && strncmp(url + strlen(ip), "?k=", 3) == 0 &&
              strcmp(url + strlen(ip) + 3, cast_key()) == 0,
          "the link shown to the owner has the key");

    printf(fails ? "FAILED (%d)\n" : "cast: all checks OK\n", fails);
    return fails ? 1 : 0;
}
