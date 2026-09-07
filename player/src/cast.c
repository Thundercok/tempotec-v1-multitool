#include "cast.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define RING_VALUES (1u << 17)          /* int16 values: about 1.5 s of 44.1 kHz stereo */
#define CHUNK_FRAMES 2048               /* sent per round, about 46 ms */
#define OUT_MAX (CHUNK_FRAMES * 4)
#define STALL_MS 10000                  /* a listener that takes nothing this long is dropped */

static const char PAGE[] =
    "<!doctype html><meta name=viewport content=\"width=device-width,initial-scale=1\">"
    "<title>V1</title><body style=\"font:16px sans-serif;text-align:center;margin-top:3em\">"
    "<h2>V1 live</h2><audio id=a src=/live controls autoplay></audio><p id=s>connecting...</p>"
    "<script>var a=document.getElementById('a'),s=document.getElementById('s');"
    "function r(){s.textContent='reconnecting...';"
    "setTimeout(function(){a.src='/live?'+Date.now();a.play()},700)}"
    "a.onerror=r;a.onended=r;a.onplaying=function(){s.textContent='playing'}</script>";

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int16_t ring[RING_VALUES];
static size_t ring_r, ring_n;           /* read index, values held */
static volatile int listening;
static volatile unsigned last_rate;     /* rate of the latest cast_feed, 0 before any */

static pthread_t thread;
static int running;
static volatile int stop_flag;
static int lfd = -1;
static unsigned short port = CAST_PORT;

/* ---- pure parts ---- */

cast_req_t cast_parse_request(const char *line)
{
    if (strncmp(line, "GET ", 4) != 0)
        return CAST_REQ_BAD;
    const char *p = line + 4;
    size_t n = 0;
    while (p[n] && p[n] != ' ' && p[n] != '?' && p[n] != '\r' && p[n] != '\n')
        n++;
    if (n == 1 && p[0] == '/')
        return CAST_REQ_PAGE;
    if (n == 5 && strncmp(p, "/live", 5) == 0)
        return CAST_REQ_LIVE;
    return CAST_REQ_BAD;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

void cast_wav_header(uint8_t out[44], unsigned rate)
{
    memcpy(out, "RIFF", 4);
    put32(out + 4, 0xFFFFFFFFu);        /* endless */
    memcpy(out + 8, "WAVEfmt ", 8);
    put32(out + 16, 16);
    out[20] = 1;                        /* PCM */
    out[21] = 0;
    out[22] = 2;                        /* stereo */
    out[23] = 0;
    put32(out + 24, rate);
    put32(out + 28, rate * 4);
    out[32] = 4;
    out[33] = 0;
    out[34] = 16;
    out[35] = 0;
    memcpy(out + 36, "data", 4);
    put32(out + 40, 0xFFFFFFFFu);
}

int cast_url_iface(const char *iface, char *out, size_t cap)
{
    struct ifaddrs *list, *a;
    if (getifaddrs(&list) != 0)
        return -1;
    int rc = -1;
    for (a = list; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || strcmp(a->ifa_name, iface) != 0)
            continue;
        char ip[INET_ADDRSTRLEN];
        struct sockaddr_in *sin = (struct sockaddr_in *)a->ifa_addr;
        if (!inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof ip))
            continue;
        int n = snprintf(out, cap, "http://%s:%u/", ip, (unsigned)port);
        rc = n > 0 && (size_t)n < cap ? 0 : -1;
        break;
    }
    freeifaddrs(list);
    return rc;
}

int cast_url(char *out, size_t cap)
{
    return cast_url_iface(CAST_IFACE, out, cap);
}

/* ---- engine side ---- */

void cast_feed(const int16_t *buf, unsigned frames, unsigned rate)
{
    last_rate = rate;
    if (!listening)
        return;
    size_t n = (size_t)frames * 2;
    if (n > RING_VALUES) {              /* keep the newest part */
        buf += n - RING_VALUES;
        n = RING_VALUES;
    }
    pthread_mutex_lock(&mu);
    if (ring_n + n > RING_VALUES) {     /* slow listener: drop the oldest audio */
        size_t drop = ring_n + n - RING_VALUES;
        ring_r = (ring_r + drop) % RING_VALUES;
        ring_n -= drop;
    }
    size_t w = (ring_r + ring_n) % RING_VALUES;
    size_t first = RING_VALUES - w < n ? RING_VALUES - w : n;
    memcpy(ring + w, buf, first * sizeof(int16_t));
    memcpy(ring, buf + first, (n - first) * sizeof(int16_t));
    ring_n += n;
    pthread_mutex_unlock(&mu);
}

/* Takes up to `max` values out of the ring. */
static size_t ring_take(int16_t *dst, size_t max)
{
    pthread_mutex_lock(&mu);
    size_t n = ring_n < max ? ring_n : max;
    size_t first = RING_VALUES - ring_r < n ? RING_VALUES - ring_r : n;
    memcpy(dst, ring + ring_r, first * sizeof(int16_t));
    memcpy(dst + first, ring, (n - first) * sizeof(int16_t));
    ring_r = (ring_r + n) % RING_VALUES;
    ring_n -= n;
    pthread_mutex_unlock(&mu);
    return n;
}

static void ring_clear(void)
{
    pthread_mutex_lock(&mu);
    ring_r = ring_n = 0;
    pthread_mutex_unlock(&mu);
}

/* ---- server thread ---- */

static long long now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static void send_all_small(int fd, const void *data, size_t n)
{
    const char *p = data;
    long long end = now_ns() + 300000000LL;
    while (n > 0 && now_ns() < end) {
        ssize_t w = send(fd, p, n, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (w > 0) {
            p += w;
            n -= (size_t)w;
        } else if (w < 0 && errno != EAGAIN && errno != EINTR) {
            return;
        } else {
            struct pollfd pf = {fd, POLLOUT, 0};
            poll(&pf, 1, 20);
        }
    }
}

static void reply(int fd, const char *status, const char *type, const char *body)
{
    char head[192];
    int n = snprintf(head, sizeof head,
                     "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                     "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
                     status, type, strlen(body));
    send_all_small(fd, head, (size_t)n);
    send_all_small(fd, body, strlen(body));
}

/* Reads the request line, waiting at most 200 ms. */
static int read_request(int fd, char *line, size_t cap)
{
    size_t at = 0;
    long long end = now_ns() + 200000000LL;
    while (at + 1 < cap) {
        long long left = (end - now_ns()) / 1000000LL;
        if (left <= 0)
            return -1;
        struct pollfd pf = {fd, POLLIN, 0};
        if (poll(&pf, 1, (int)left) <= 0)
            return -1;
        ssize_t r = recv(fd, line + at, cap - 1 - at, 0);
        if (r <= 0)
            return -1;
        at += (size_t)r;
        line[at] = '\0';
        if (strchr(line, '\n'))
            return 0;
    }
    return -1;
}

static void *serve(void *arg)
{
    (void)arg;
    int cfd = -1;
    unsigned stream_rate = 44100;
    uint8_t out[OUT_MAX];
    size_t out_len = 0, out_pos = 0;
    long long last = now_ns(), stuck_since = 0;
    int16_t pcm[CHUNK_FRAMES * 2];

    while (!stop_flag) {
        struct pollfd pf[2];
        int np = 0;
        pf[np].fd = lfd;
        pf[np].events = POLLIN;
        np++;
        if (cfd >= 0) {
            pf[np].fd = cfd;
            pf[np].events = POLLIN;
            np++;
        }
        poll(pf, (nfds_t)np, 20);
        long long now = now_ns();

        if (pf[0].revents & POLLIN) {
            int fd = accept(lfd, NULL, NULL);
            if (fd >= 0) {
                char line[512];
                cast_req_t req = read_request(fd, line, sizeof line) == 0 ? cast_parse_request(line)
                                                                          : CAST_REQ_BAD;
                if (req == CAST_REQ_PAGE) {
                    reply(fd, "200 OK", "text/html", PAGE);
                    close(fd);
                } else if (req == CAST_REQ_LIVE && cfd >= 0) {
                    reply(fd, "503 Busy", "text/plain", "one listener at a time\n");
                    close(fd);
                } else if (req == CAST_REQ_LIVE) {
                    stream_rate = last_rate ? last_rate : 44100;
                    uint8_t hdr[44];
                    cast_wav_header(hdr, stream_rate);
                    static const char head[] =
                        "HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\nCache-Control: no-store\r\n"
                        "Connection: close\r\n\r\n";
                    memcpy(out, head, sizeof head - 1);
                    memcpy(out + sizeof head - 1, hdr, sizeof hdr);
                    out_len = sizeof head - 1 + sizeof hdr;
                    out_pos = 0;
                    ring_clear();
                    cfd = fd;
                    fcntl(cfd, F_SETFL, fcntl(cfd, F_GETFL, 0) | O_NONBLOCK);
                    listening = 1;
                    stuck_since = 0;
                    last = now;
                } else {
                    reply(fd, "404 Not Found", "text/plain", "not found\n");
                    close(fd);
                }
            }
        }

        if (cfd >= 0) {
            int drop = 0;
            if (np > 1 && (pf[1].revents & (POLLIN | POLLHUP | POLLERR))) {
                char junk[256];
                ssize_t r = recv(cfd, junk, sizeof junk, MSG_DONTWAIT);
                if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR))
                    drop = 1;
            }
            /* A track with another sample rate: the WAV header is fixed, so end
             * the stream and let the page reconnect. */
            if (last_rate && last_rate != stream_rate)
                drop = 1;

            if (!drop && out_pos == out_len) {
                size_t got = ring_take(pcm, CHUNK_FRAMES * 2);
                if (got == 0) {
                    /* Nothing playing: silence at the stream's pace. */
                    long long frames = (now - last) * stream_rate / 1000000000LL;
                    if (frames > (long long)stream_rate / 10)
                        frames = stream_rate / 10;
                    if (frames > CHUNK_FRAMES)
                        frames = CHUNK_FRAMES;
                    if (frames >= 1) {
                        memset(out, 0, (size_t)frames * 4);
                        out_len = (size_t)frames * 4;
                        out_pos = 0;
                    }
                } else {
                    memcpy(out, pcm, got * sizeof(int16_t));    /* little-endian host */
                    out_len = got * sizeof(int16_t);
                    out_pos = 0;
                }
                last = now;
            }
            if (!drop && out_pos < out_len) {
                ssize_t w = send(cfd, out + out_pos, out_len - out_pos, MSG_NOSIGNAL | MSG_DONTWAIT);
                if (w > 0) {
                    out_pos += (size_t)w;
                    stuck_since = 0;
                } else if (w < 0 && errno != EAGAIN && errno != EINTR) {
                    drop = 1;
                } else if (!stuck_since) {
                    stuck_since = now;
                } else if ((now - stuck_since) / 1000000LL > STALL_MS) {
                    drop = 1;
                }
            }
            if (drop) {
                listening = 0;
                close(cfd);
                cfd = -1;
                out_len = out_pos = 0;
                ring_clear();
            }
        }
    }
    listening = 0;
    if (cfd >= 0)
        close(cfd);
    return NULL;
}

/* ---- control ---- */

void cast_set_port(unsigned short p)
{
    if (!running)
        port = p;
}

unsigned short cast_port(void)
{
    return port;
}

int cast_enabled(void)
{
    return running;
}

int cast_listening(void)
{
    return listening;
}

int cast_set_enabled(int on)
{
    if (!on) {
        if (running) {
            stop_flag = 1;
            pthread_join(thread, NULL);
            running = 0;
            close(lfd);
            lfd = -1;
        }
        return 0;
    }
    if (running)
        return 0;
    lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0)
        return -1;
    int one = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port = htons(port);
    socklen_t sl = sizeof sa;
    if (bind(lfd, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(lfd, 4) != 0 ||
        getsockname(lfd, (struct sockaddr *)&sa, &sl) != 0) {
        close(lfd);
        lfd = -1;
        return -1;
    }
    port = ntohs(sa.sin_port);
    fcntl(lfd, F_SETFL, fcntl(lfd, F_GETFL, 0) | O_NONBLOCK);
    stop_flag = 0;
    if (pthread_create(&thread, NULL, serve, NULL) != 0) {
        close(lfd);
        lfd = -1;
        return -1;
    }
    running = 1;
    return 0;
}
