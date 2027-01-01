#include "cast.h"
#include "remote.h"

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
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define RING_VALUES (1u << 17)          /* int16 values: about 1.5 s of 44.1 kHz stereo */
#define CHUNK_FRAMES 2048               /* sent per round, about 46 ms */
#define OUT_MAX (CHUNK_FRAMES * 4)
#define STALL_MS 10000                  /* a listener that takes nothing this long is dropped */

static const char PAGE[] =
    "<!doctype html><meta name=viewport content=\"width=device-width,initial-scale=1\">"
    "<title>V1</title><body style=\"font:16px sans-serif;text-align:center;margin:1.5em\">"
    "<h2 id=t>V1</h2><p id=m></p>"
    "<div id=c style=\"display:none\">"
    "<input id=p type=range min=0 max=0 value=0 style=\"width:90%\"><p id=e></p>"
    "<p><button onclick=\"g('prev')\">&#9198;</button> "
    "<button onclick=\"g('toggle')\">&#9199;</button> "
    "<button onclick=\"g('next')\">&#9197;</button></p>"
    "<p><button onclick=\"g('vol -')\">vol -</button> <span id=v></span> "
    "<button onclick=\"g('vol +')\">vol +</button></p></div>"
    "<audio id=a controls autoplay></audio><p id=s>connecting...</p>"
    "<script>var $=function(i){return document.getElementById(i)},a=$('a'),s=$('s'),"
    "k=new URLSearchParams(location.search).get('k'),st={},at=0,dr=0;"
    "function o(){a.src='/live?k='+encodeURIComponent(k)+'&t='+Date.now()}"
    "function r(){s.textContent='reconnecting...';"
    "setTimeout(function(){o();a.play()},700)}"
    "a.onerror=r;a.onended=r;a.onplaying=function(){s.textContent='playing'};o();"
    "function f(x){return Math.floor(x/60)+':'+('0'+x%60).slice(-2)}"
    "function u(){var d=st,n=+d.pos_ms||0;if(d.state=='playing')n+=Date.now()-at;"
    "var l=+d.len_ms||0;if(l&&n>l)n=l;$('e').textContent=f(n/1000|0)+(l?' / '+f(l/1000|0):'');"
    "if(!dr){$('p').max=l/1000|0;$('p').value=n/1000|0}}"
    "function h(x){var d={};x.split('\\n').forEach(function(l){var i=l.indexOf('=');"
    "if(i>0)d[l.slice(0,i)]=l.slice(i+1)});if(!d.state)return;st=d;at=Date.now();"
    "$('t').textContent=d.title||d.track.split('/').pop()||'V1';"
    "$('m').textContent=[d.artist,d.album].filter(Boolean).join(' - ');"
    "$('v').textContent=d.vol+'/'+d.vol_max;u()}"
    "function g(c){fetch('/api?k='+encodeURIComponent(k)+'&c='+encodeURIComponent(c))"
    ".then(function(x){return x.text()}).then(function(x){h(x)})}"
    "if(k){$('c').style.display='block';g('status');setInterval(function(){g('status')},3000);"
    "setInterval(u,500);$('p').onmousedown=$('p').ontouchstart=function(){dr=1};"
    "$('p').onchange=function(){dr=0;g('seek '+this.value)}}</script>";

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
    if (n == 4 && strncmp(p, "/api", 4) == 0)
        return CAST_REQ_API;
    return CAST_REQ_BAD;
}

static int hexv(int ch)
{
    return ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10
           : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
}

/* Value of "name=" in the query of a request line, percent-decoded. */
static int query_value(const char *line, const char *name, char *out, size_t cap)
{
    const char *q = strchr(line, '?');
    size_t nl = strlen(name);
    if (!q || !cap)
        return -1;
    for (q++; *q && *q != ' ' && *q != '\r' && *q != '\n';) {
        int hit = strncmp(q, name, nl) == 0 && q[nl] == '=';
        const char *v = hit ? q + nl + 1 : q;
        size_t at = 0;
        while (*v && *v != '&' && *v != ' ' && *v != '\r' && *v != '\n') {
            int ch = *v;
            if (ch == '+') {
                ch = ' ';
            } else if (ch == '%') {
                int a = hexv(v[1]), b = a < 0 ? -1 : hexv(v[2]);
                if (b < 0)
                    return -1;
                ch = a * 16 + b;
                v += 2;
            }
            if (hit) {
                if (at + 1 >= cap)
                    return -1;
                out[at++] = (char)ch;
            }
            v++;
        }
        if (hit) {
            out[at] = '\0';
            return 0;
        }
        q = *v == '&' ? v + 1 : v;
    }
    return -1;
}

int cast_parse_api(const char *line, char *key, size_t kcap, char *cmd, size_t ccap)
{
    return query_value(line, "k", key, kcap) == 0 && query_value(line, "c", cmd, ccap) == 0 ? 0 : -1;
}

int cast_cmd_allowed(const char *cmd)
{
    rc_cmd_t c;
    char err[RC_NAME_MAX];
    if (rc_parse(cmd, &c, err, sizeof err) != 0 || c.token[0] || strchr(cmd, '#'))
        return 0;
    switch (c.verb) {
    case RC_TOGGLE: case RC_PLAY: case RC_PAUSE: case RC_NEXT: case RC_PREV:
    case RC_VOL_UP: case RC_VOL_DOWN: case RC_VOL_SET: case RC_SEEK: case RC_STATUS:
        return 1;
    default:
        return 0;
    }
}

static char ctl_key[17];
static const char *ctl_fifo_path = RC_FIFO_PATH;
static const char *ctl_state_path = RC_STATE_PATH;

const char *cast_key(void)
{
    return ctl_key;
}

void cast_set_ctl_paths(const char *fifo, const char *state)
{
    ctl_fifo_path = fifo;
    ctl_state_path = state;
}

static void new_key(void)
{
    unsigned char rnd[8] = {0};
    int fd = open("/dev/urandom", O_RDONLY);
    ssize_t got = fd >= 0 ? read(fd, rnd, sizeof rnd) : -1;
    if (fd >= 0)
        close(fd);
    if (got != (ssize_t)sizeof rnd) {   /* no entropy device: still unguessable enough for a LAN */
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        srand((unsigned)(ts.tv_nsec ^ (unsigned)ts.tv_sec ^ (unsigned)getpid()));
        for (size_t i = 0; i < sizeof rnd; i++)
            rnd[i] = (unsigned char)(rand() >> 7);
    }
    for (size_t i = 0; i < sizeof rnd; i++)
        snprintf(ctl_key + 2 * i, 3, "%02x", rnd[i]);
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

int cast_link_iface(const char *iface, char *out, size_t cap)
{
    if (cast_url_iface(iface, out, cap) != 0)
        return -1;
    size_t n = strlen(out);
    int w = snprintf(out + n, cap - n, "?k=%s", ctl_key);
    return w > 0 && (size_t)w < cap - n ? 0 : -1;
}

int cast_url(char *out, size_t cap)
{
    return cast_link_iface(CAST_IFACE, out, cap);
}

/* ---- engine side ---- */

void cast_rate(unsigned rate) { last_rate = rate; }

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

/* 1 when the request line carries the key of the link (?k=KEY). */
static int key_ok(const char *line)
{
    char key[32];
    return ctl_key[0] && query_value(line, "k", key, sizeof key) == 0 && strcmp(key, ctl_key) == 0;
}

/* Browser command (the key was right): checks the command, hands the line to the
 * player like `player --ctl` does, and answers with the state text. */
static void handle_api(int fd, const char *line)
{
    char key[32], cmd[RC_LINE_MAX];
    if (cast_parse_api(line, key, sizeof key, cmd, sizeof cmd) != 0 || !cast_cmd_allowed(cmd)) {
        reply(fd, "400 Bad Request", "text/plain", "command not allowed\n");
        return;
    }
    FILE *tmp = tmpfile();
    if (!tmp) {
        reply(fd, "500 Error", "text/plain", "no temp file\n");
        return;
    }
    int rc = rc_client(ctl_fifo_path, ctl_state_path, cmd, 500, tmp);
    char body[8192];
    size_t n;
    rewind(tmp);
    n = fread(body, 1, sizeof body - 1, tmp);
    fclose(tmp);
    body[n] = '\0';
    reply(fd, rc == RC_EXIT_OK || rc == RC_EXIT_REFUSED ? "200 OK" : "503 Unavailable",
          "text/plain; charset=utf-8", body);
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
        poll(pf, (nfds_t)np, cfd >= 0 ? 20 : 500);      /* nobody listens: sleep until somebody comes */
        long long now = now_ns();

        if (pf[0].revents & POLLIN) {
            int fd = accept(lfd, NULL, NULL);
            if (fd >= 0) {
                char line[512];
                int got = read_request(fd, line, sizeof line) == 0;
                /* A TV asks what it is before it takes it. */
                int head = got && strncmp(line, "HEAD ", 5) == 0;
                if (head)
                    memmove(line, "GET", 3), memmove(line + 3, line + 4, strlen(line + 4) + 1);
                cast_req_t req = got ? cast_parse_request(line) : CAST_REQ_BAD;
                if (req != CAST_REQ_BAD && !key_ok(line)) {
                    reply(fd, "403 Forbidden", "text/plain", "bad key: open the whole link, with ?k=\n");
                    close(fd);
                } else if (req == CAST_REQ_PAGE) {
                    reply(fd, "200 OK", "text/html", PAGE);
                    close(fd);
                } else if (req == CAST_REQ_API) {
                    handle_api(fd, line);
                    close(fd);
                } else if (head) {
                    reply(fd, "200 OK", req == CAST_REQ_LIVE ? "audio/wav" : "text/html", "");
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
    new_key();
    lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0)
        return -1;
    fcntl(lfd, F_SETFD, FD_CLOEXEC);                        /* no child keeps the port */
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
