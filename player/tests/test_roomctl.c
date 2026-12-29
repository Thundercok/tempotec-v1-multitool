#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../src/roomctl.h"

static int g_pass = 0, g_fail = 0;

static void check(int cond, const char *msg)
{
    if (cond) {
        g_pass++;
    } else {
        g_fail++;
        printf("FAIL: %s\n", msg);
    }
}

/* Embedded fake UPnP MediaRenderer HTTP/SOAP server on 127.0.0.1 for live E2E test. */
typedef struct {
    int      listen_fd;
    uint16_t port;
    int      reqs_to_serve;
    char     last_uri[256];
    int      playing;
    int      volume;
    int      muted;
} fake_upnp_t;

static void *fake_upnp_thread(void *arg)
{
    fake_upnp_t *s = (fake_upnp_t *)arg;
    static const char desc_xml[] =
        "<?xml version=\"1.0\"?>"
        "<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
        "<device><friendlyName>Studio Soundbar</friendlyName>"
        "<serviceList>"
        "<service><serviceType>urn:schemas-upnp-org:service:AVTransport:1</serviceType>"
        "<controlURL>/upnp/control/avt</controlURL></service>"
        "<service><serviceType>urn:schemas-upnp-org:service:RenderingControl:1</serviceType>"
        "<controlURL>control/rc</controlURL></service>"
        "</serviceList></device></root>";

    for (int i = 0; i < s->reqs_to_serve; i++) {
        int cfd = accept(s->listen_fd, NULL, NULL);
        if (cfd < 0)
            break;
        char req[4096];
        ssize_t n = recv(cfd, req, sizeof req - 1, 0);
        if (n <= 0) {
            close(cfd);
            continue;
        }
        req[n] = '\0';

        char resp[2048];
        if (strncmp(req, "GET /desc/device.xml", 20) == 0) {
            snprintf(resp, sizeof resp,
                     "HTTP/1.1 200 OK\r\nContent-Type: text/xml\r\n"
                     "Content-Length: %zu\r\n\r\n%s",
                     strlen(desc_xml), desc_xml);
        } else if (strstr(req, "#SetAVTransportURI\"") != NULL) {
            const char *u1 = strstr(req, "<CurrentURI>");
            const char *u2 = u1 ? strstr(u1, "</CurrentURI>") : NULL;
            if (u1 && u2) {
                u1 += 12;
                size_t ul = (size_t)(u2 - u1);
                if (ul >= sizeof s->last_uri)
                    ul = sizeof s->last_uri - 1;
                memcpy(s->last_uri, u1, ul);
                s->last_uri[ul] = '\0';
            }
            snprintf(resp, sizeof resp,
                     "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n");
        } else if (strstr(req, "#Play\"") != NULL) {
            s->playing = 1;
            snprintf(resp, sizeof resp, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n");
        } else if (strstr(req, "#Pause\"") != NULL) {
            s->playing = 0;
            snprintf(resp, sizeof resp, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n");
        } else if (strstr(req, "#GetVolume\"") != NULL) {
            char body[256];
            snprintf(body, sizeof body,
                     "<s:Envelope><s:Body><u:GetVolumeResponse>"
                     "<CurrentVolume>%d</CurrentVolume>"
                     "</u:GetVolumeResponse></s:Body></s:Envelope>", s->volume);
            snprintf(resp, sizeof resp,
                     "HTTP/1.1 200 OK\r\nContent-Type: text/xml\r\n"
                     "Content-Length: %zu\r\n\r\n%s", strlen(body), body);
        } else if (strstr(req, "#SetVolume\"") != NULL) {
            const char *v1 = strstr(req, "<DesiredVolume>");
            if (v1)
                s->volume = atoi(v1 + 15);
            snprintf(resp, sizeof resp, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n");
        } else if (strstr(req, "#SetMute\"") != NULL) {
            const char *m1 = strstr(req, "<DesiredMute>");
            if (m1)
                s->muted = atoi(m1 + 13);
            snprintf(resp, sizeof resp, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n");
        } else {
            snprintf(resp, sizeof resp, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n");
        }
        (void)send(cfd, resp, strlen(resp), 0);
        close(cfd);
    }
    return NULL;
}

int main(void)
{
    /* 1. LAN IPv4 SSRF protection & SSDP LOCATION parser */
    check(room_is_lan_ipv4("192.168.1.25", 0) == 1, "RFC1918 192.168/16 accepted");
    check(room_is_lan_ipv4("10.0.4.9", 0) == 1, "RFC1918 10/8 accepted");
    check(room_is_lan_ipv4("8.8.8.8", 1) == 0, "public WAN IPv4 rejected");

    char host[32], path[128];
    uint16_t port = 0;
    const char *ssdp_ok =
        "HTTP/1.1 200 OK\r\n"
        "LOCATION: http://192.168.1.40:1400/xml/device_description.xml\r\n"
        "ST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n\r\n";
    check(room_parse_ssdp_location(ssdp_ok, 0, host, sizeof host, &port, path, sizeof path) == 0 &&
          strcmp(host, "192.168.1.40") == 0 && port == 1400 &&
          strcmp(path, "/xml/device_description.xml") == 0,
          "parses SSDP LOCATION header");

    const char *ssdp_wan =
        "HTTP/1.1 200 OK\r\nLOCATION: http://93.184.216.34:80/evil.xml\r\n\r\n";
    check(room_parse_ssdp_location(ssdp_wan, 0, host, sizeof host, &port, path, sizeof path) != 0,
          "blocks SSDP LOCATION pointing to public internet");

    /* 2. Live UPnP Audio-Throw + Volume + Mute + Pause against loopback SOAP server */
    fake_upnp_t srv;
    memset(&srv, 0, sizeof srv);
    srv.volume = 35;
    srv.reqs_to_serve = 7;
    srv.listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = 0;
    check(bind(srv.listen_fd, (struct sockaddr *)&sa, sizeof sa) == 0 &&
          listen(srv.listen_fd, 8) == 0, "loopback UPnP test server bound");
    socklen_t slen = sizeof sa;
    (void)getsockname(srv.listen_fd, (struct sockaddr *)&sa, &slen);
    srv.port = ntohs(sa.sin_port);

    pthread_t th;
    pthread_create(&th, NULL, fake_upnp_thread, &srv);

    room_renderer_t ren;
    check(room_probe_upnp_url("127.0.0.1", srv.port, "/desc/device.xml", 1, 1000, &ren) == 0,
          "fetches & parses UPnP device description XML");
    check(strcmp(ren.name, "Studio Soundbar") == 0 &&
          strcmp(ren.avt_path, "/upnp/control/avt") == 0 &&
          strcmp(ren.rc_path, "/desc/control/rc") == 0,
          "resolves both absolute and relative UPnP controlURLs");

    check(room_throw_audio(&ren, "http://192.168.1.99:8080/live?k=abc", "Track 1", 1000) == 0,
          "1-press Audio Throw sends SetAVTransportURI + Play");
    check(srv.playing == 1 && strcmp(srv.last_uri, "http://192.168.1.99:8080/live?k=abc") == 0,
          "speaker received V1 live WAV stream URL and entered Play state");

    check(room_get_volume(&ren, 1000) == 35 && ren.volume == 35,
          "reads Master volume (35%) via RenderingControl");
    check(room_set_volume(&ren, 60, 1000) == 0 && srv.volume == 60,
          "V1 volume step updates remote speaker to 60%");
    check(room_set_mute(&ren, 1, 1000) == 0 && srv.muted == 1,
          "mutes remote speaker");
    check(room_pause(&ren, 1000) == 0 && srv.playing == 0,
          "pauses remote speaker");

    pthread_join(th, NULL);
    close(srv.listen_fd);

    /* 3. Wake-on-LAN targets parser, magic packet wire format & UDP delivery */
    const char *targets_txt =
        "# Saved lab machines\n"
        "Main Rig | a1:b2:c3:d4:e5:f6 | 127.0.0.1\n"
        "Backup NAS\t00-11-22-33-44-55\t192.168.1.88\n";
    room_wol_target_t tgts[4];
    int nt = room_parse_targets(targets_txt, tgts, 4);
    check(nt == 2 && strcmp(tgts[0].name, "Main Rig") == 0 &&
          strcmp(tgts[1].mac_str, "00:11:22:33:44:55") == 0,
          "parses Wake-on-LAN targets list");

    int ufd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in usa;
    memset(&usa, 0, sizeof usa);
    usa.sin_family = AF_INET;
    usa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    usa.sin_port = 0;
    (void)bind(ufd, (struct sockaddr *)&usa, sizeof usa);
    slen = sizeof usa;
    (void)getsockname(ufd, (struct sockaddr *)&usa, &slen);
    uint16_t uport = ntohs(usa.sin_port);

    check(room_send_wol(tgts[0].mac, "127.0.0.1", uport) == 0,
          "transmits 102-byte UDP Wake-on-LAN packet");
    uint8_t rx[128];
    ssize_t rn = recv(ufd, rx, sizeof rx, 0);
    close(ufd);
    check(rn == ROOM_WOL_LEN && rx[0] == 0xff && rx[5] == 0xff &&
          rx[6] == 0xa1 && rx[11] == 0xf6 && rx[96] == 0xa1 && rx[101] == 0xf6,
          "magic packet verified on wire (6x FF + 16x target MAC)");

    printf("test_roomctl: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
