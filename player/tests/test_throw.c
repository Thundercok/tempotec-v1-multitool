/* Throw to TV and Wake a PC, end to end on this machine: a made-up TV that takes
 * the link, fetches the V1's sound over HTTP as a real one does, changes its
 * volume, hangs up, and is told to stop. No real TV was heard with this. */
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "../src/cast.h"
#include "../src/room_ui.h"
#include "../src/settings.h"

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static int lfd, tv_vol = 35;
static volatile int plays, stops, fetched, hang_up, refuse, no_fetch, head_ok;
static char uri[256];
static volatile int whole;

static int dial(const char *url, char *path, size_t cap)
{
    char host[32];
    int port, fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    if (sscanf(url, "http://%31[^:]:%d", host, &port) != 2)
        return -1;
    snprintf(path, cap, "%s", strchr(url + 7, '/'));
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    inet_pton(AF_INET, host, &a.sin_addr);
    return connect(fd, (struct sockaddr *)&a, sizeof a) == 0 ? fd : -1;
}

/* The TV's player: asks what it is, then takes the stream until told not to. */
static void *listen_in(void *arg)
{
    char path[200], req[300], b[2048];
    (void)arg;
    int fd = dial(uri, path, sizeof path);
    if (fd < 0)
        return NULL;
    snprintf(req, sizeof req, "HEAD %s HTTP/1.1\r\n\r\n", path);
    send(fd, req, strlen(req), 0);
    ssize_t n = recv(fd, b, sizeof b - 1, 0);
    b[n > 0 ? n : 0] = 0;
    head_ok = strstr(b, "200 OK") && strstr(b, "audio/wav");
    close(fd);
    fd = dial(uri, path, sizeof path);
    snprintf(req, sizeof req, "GET %s HTTP/1.1\r\n\r\n", path);
    send(fd, req, strlen(req), 0);
    while (!hang_up && (n = recv(fd, b, sizeof b, 0)) > 0)
        fetched += (int)n;
    close(fd);
    return NULL;
}

static void *tv(void *arg)
{
    static const char desc[] = "<root><device><friendlyName>Test &amp; TV</friendlyName><serviceList>"
        "<service><serviceType>urn:schemas-upnp-org:service:AVTransport:1</serviceType><controlURL>/avt</controlURL></service>"
        "<service><serviceType>urn:schemas-upnp-org:service:RenderingControl:1</serviceType><controlURL>/rc</controlURL></service>"
        "</serviceList></device></root>";
    (void)arg;
    for (;;) {
        int fd = accept(lfd, NULL, NULL);
        char q[4096], body[1024] = "", r[1400];
        ssize_t n = recv(fd, q, sizeof q - 1, 0);
        q[n > 0 ? n : 0] = 0;
        const char *st = "200 OK";
        if (strncmp(q, "GET /desc", 9) == 0) {
            snprintf(body, sizeof body, "%s", desc);
        } else if (strstr(q, "#SetAVTransportURI\"")) {
            const char *u = strstr(q, "<CurrentURI>");
            if (refuse)
                st = "500 Error";
            whole = strstr(q, "&lt;/DIDL-Lite&gt;</CurrentURIMetaData>") && strstr(q, "</s:Envelope>");
            if (!refuse && u)
                snprintf(uri, sizeof uri, "%.*s", (int)strcspn(u + 12, "<"), u + 12);
        } else if (strstr(q, "#Play\"")) {
            pthread_t t;
            plays++;
            hang_up = 0;
            if (!no_fetch && pthread_create(&t, NULL, listen_in, NULL) == 0)
                pthread_detach(t);
        } else if (strstr(q, "#Stop\"")) {
            stops++;
            hang_up = 1;
        } else if (strstr(q, "#GetVolume\"")) {
            snprintf(body, sizeof body, "<x><CurrentVolume>%d</CurrentVolume></x>", tv_vol);
        } else if (strstr(q, "#SetVolume\"")) {
            tv_vol = atoi(strstr(q, "<DesiredVolume>") + 15);
        }
        snprintf(r, sizeof r, "HTTP/1.1 %s\r\nContent-Length: %zu\r\n\r\n%s", st, strlen(body), body);
        send(fd, r, strlen(r), 0);
        close(fd);
    }
    return NULL;
}

/* The page's clock runs 20 times faster than ours, so its waits do not take a minute. */
static long clk;
static int run_until(volatile int *v, int want, int ms, int playing)
{
    static int16_t sound[2 * 441];
    for (; ms > 0 && *v < want; ms -= 10) {
        roomui_tick(clk += 200, playing);
        if (playing)
            cast_feed(sound, 441, 44100);
        usleep(10000);
    }
    return *v >= want;
}
static void idle(int ms, int playing) { volatile int no = 0; run_until(&no, 1, ms, playing); }

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    char dir[] = "/tmp/throwXXXXXX", p[64], lo[IF_NAMESIZE] = "lo";
    if (!mkdtemp(dir))
        return 1;
    settings_set_dir(dir);
    struct ifaddrs *l;
    if (getifaddrs(&l) == 0) {
        for (struct ifaddrs *i = l; i; i = i->ifa_next)
            if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_LOOPBACK))
                snprintf(lo, sizeof lo, "%s", i->ifa_name);
        freeifaddrs(l);
    }
    struct sockaddr_in a;
    socklen_t al = sizeof a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    lfd = socket(AF_INET, SOCK_STREAM, 0);
    pthread_t th;
    if (bind(lfd, (struct sockaddr *)&a, sizeof a) != 0 || listen(lfd, 8) != 0 ||
        getsockname(lfd, (struct sockaddr *)&a, &al) != 0 || pthread_create(&th, NULL, tv, NULL) != 0)
        return 1;
    roomui_test("127.0.0.1", ntohs(a.sin_port), "/desc", lo);
    cast_set_port(0);

    throwui_open(0);
    idle(300, 0);
    OK(strcmp(roomui_cursor_name(0), "Test & TV") == 0, "the TV is found, by its name");
    throwui_action(ACT_PLAYPAUSE, clk);
    OK(throwui_on() && cast_enabled(), "Play: the V1 serves its sound");
    OK(run_until(&fetched, 40000, 3000, 1), "the TV fetches it");
    OK(plays == 1 && head_ok && strstr(uri, "/live?k="), "the link has its key, and answers a HEAD");
    OK(whole, "what it is told about the sound arrives whole");
    OK(strcmp(throwui_state(), "Test & TV") == 0, "the list says where");
    OK(throwui_volume(1), "the TV has a volume");
    throwui_volume(1);
    idle(300, 1);
    OK(tv_vol == 45, "two presses, two steps");

    hang_up = 1;                       /* a song at another rate ends the stream */
    OK(run_until(&plays, 2, 3000, 1) && throwui_on(), "a stream that ended is thrown again");
    fetched = 0;
    OK(run_until(&fetched, 20000, 3000, 1), "and heard again");
    hang_up = 1;
    idle(300, 0);
    OK(throwui_on() && plays == 2, "a pause is left alone");
    OK(run_until(&plays, 3, 3000, 1), "Play after it: the sound is back");

    throwui_action(ACT_PLAYPAUSE, clk);
    OK(!throwui_on() && !cast_enabled(), "Play on it stops, and the link is off again");
    OK(run_until(&stops, 1, 2000, 0), "the TV is told");
    idle(200, 0);

    no_fetch = 1;
    plays = 0;
    throwui_action(ACT_PLAYPAUSE, clk);
    idle(4000, 1);
    const char *s = roomui_say();
    OK(!throwui_on() && plays == 4 && s && strstr(s, "stopped listening"), "a TV that never listens: three more tries, then it says so");
    no_fetch = 0;
    refuse = 1;
    throwui_action(ACT_PLAYPAUSE, clk);
    idle(300, 1);
    OK(!throwui_on() && !cast_enabled(), "a TV that refuses: off, link off");
    (void)roomui_say();

    /* Wake a PC: this machine is "awake" when anything answers, a refusal too. */
    snprintf(p, sizeof p, "%s/wake.txt", dir);
    FILE *f = fopen(p, "w");
    if (!f)
        return 1;
    fputs("Me | aa:bb:cc:00:11:22 | 127.0.0.1\nbad line\nNo address | aa:bb:cc:00:11:33\n", f);
    fclose(f);
    roomui_set_card(dir);
    wakeui_open(clk);
    OK(strcmp(roomui_cursor_name(1), "Me") == 0, "the card's list is read");
    idle(300, 0);
    wakeui_action(ACT_PLAYPAUSE, clk);
    OK(roomui_busy(), "Play: sending");
    idle(500, 0);
    OK(!roomui_busy(), "it answered, so it is over");
    wakeui_action(ACT_PLAY_HOLD, clk);
    wakeui_action(ACT_PLAYPAUSE, clk);
    OK(strcmp(roomui_cursor_name(1), "Me") == 0, "one from the card is not forgotten here");
    OK(wakeui_action(ACT_BACK, clk) == 1, "Back leaves");

    unlink(p);
    rmdir(dir);
    printf("throw: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
