#include "roomctl.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

int room_is_lan_ipv4(const char *ipv4, int allow_loopback)
{
    if (!ipv4 || !ipv4[0])
        return 0;
    struct in_addr addr;
    if (inet_pton(AF_INET, ipv4, &addr) != 1)
        return 0;
    uint32_t h = ntohl(addr.s_addr);
    if ((h >> 24) == 10)
        return 1;
    if ((h >> 20) == ((172u << 4) | 1u))
        return 1;
    if ((h >> 16) == ((192u << 8) | 168u))
        return 1;
    if ((h >> 16) == ((169u << 8) | 254u))
        return 1;
    if (allow_loopback && (h >> 24) == 127)
        return 1;
    return 0;
}

int room_parse_ssdp_location(const char *pkt, int allow_loopback,
                             char *host, size_t hcap, uint16_t *port,
                             char *path, size_t pcap)
{
    if (!pkt || !host || !port || !path || hcap < 16 || pcap < 2)
        return -1;
    host[0] = '\0';
    path[0] = '\0';
    *port = 80;

    const char *p = pkt;
    while (*p) {
        const char *eol = strpbrk(p, "\r\n");
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        if (len > 9 && strncasecmp(p, "LOCATION:", 9) == 0) {
            const char *u = p + 9;
            const char *end = p + len;
            while (u < end && (*u == ' ' || *u == '\t'))
                u++;
            if ((size_t)(end - u) <= 7 || strncasecmp(u, "http://", 7) != 0)
                return -1;
            u += 7;
            const char *slash = memchr(u, '/', (size_t)(end - u));
            const char *hp_end = slash ? slash : end;
            const char *colon = memchr(u, ':', (size_t)(hp_end - u));
            size_t hlen = colon ? (size_t)(colon - u) : (size_t)(hp_end - u);
            if (hlen == 0 || hlen >= hcap)
                return -1;
            memcpy(host, u, hlen);
            host[hlen] = '\0';
            if (!room_is_lan_ipv4(host, allow_loopback))
                return -1;
            if (colon) {
                long pv = strtol(colon + 1, NULL, 10);
                if (pv <= 0 || pv > 65535)
                    return -1;
                *port = (uint16_t)pv;
            }
            if (slash) {
                size_t plen = (size_t)(end - slash);
                while (plen > 0 && (slash[plen - 1] == ' ' || slash[plen - 1] == '\t'))
                    plen--;
                if (plen >= pcap)
                    return -1;
                memcpy(path, slash, plen);
                path[plen] = '\0';
            } else {
                snprintf(path, pcap, "/");
            }
            return 0;
        }
        if (!eol)
            break;
        p = eol + 1;
        if (*p == '\n' && *(eol) == '\r')
            p++;
    }
    return -1;
}

/* Case-insensitive substring search within bounded range [hay, hay_end). */
static const char *find_ci(const char *hay, const char *hay_end, const char *needle)
{
    size_t nlen = strlen(needle);
    if (nlen == 0 || hay >= hay_end || (size_t)(hay_end - hay) < nlen)
        return NULL;
    for (const char *p = hay; p + nlen <= hay_end; p++) {
        if (strncasecmp(p, needle, nlen) == 0)
            return p;
    }
    return NULL;
}

/* Extract text inside <tag>...</tag> (ignoring optional namespace prefix). */
static int xml_tag_value(const char *start, const char *end, const char *tag,
                         char *out, size_t cap)
{
    if (!out || cap == 0)
        return -1;
    out[0] = '\0';
    char open_t[48], close_t[48];
    snprintf(open_t, sizeof open_t, "%s>", tag);
    snprintf(close_t, sizeof close_t, "%s>", tag);

    const char *p = start;
    while (p < end) {
        const char *lt = memchr(p, '<', (size_t)(end - p));
        if (!lt)
            break;
        if (lt + 1 < end && lt[1] != '/' && lt[1] != '!' && lt[1] != '?') {
            const char *gt = memchr(lt, '>', (size_t)(end - lt));
            if (!gt)
                break;
            /* Match `<tag>` or `<ns:tag>` */
            const char *name = lt + 1;
            const char *colon = memchr(name, ':', (size_t)(gt - name));
            const char *local = (colon && colon < gt) ? colon + 1 : name;
            size_t tlen = strlen(tag);
            if ((size_t)(gt - local) >= tlen &&
                strncasecmp(local, tag, tlen) == 0 &&
                (local[tlen] == '>' || isspace((unsigned char)local[tlen]))) {
                const char *val_start = gt + 1;
                /* Find closing `</...tag>` */
                const char *q = val_start;
                while (q < end) {
                    const char *clt = memchr(q, '<', (size_t)(end - q));
                    if (!clt)
                        return -1;
                    if (clt + 2 < end && clt[1] == '/') {
                        const char *cgt = memchr(clt, '>', (size_t)(end - clt));
                        if (!cgt)
                            return -1;
                        const char *cname = clt + 2;
                        const char *ccol = memchr(cname, ':', (size_t)(cgt - cname));
                        const char *cloc = (ccol && ccol < cgt) ? ccol + 1 : cname;
                        if ((size_t)(cgt - cloc) == tlen &&
                            strncasecmp(cloc, tag, tlen) == 0) {
                            /* Trim & decode minimal XML entities. */
                            while (val_start < clt && isspace((unsigned char)*val_start))
                                val_start++;
                            const char *val_end = clt;
                            while (val_end > val_start && isspace((unsigned char)val_end[-1]))
                                val_end--;
                            size_t j = 0;
                            for (const char *c = val_start; c < val_end && j + 1 < cap; c++) {
                                if (*c == '&') {
                                    if ((size_t)(val_end - c) >= 5 && strncmp(c, "&amp;", 5) == 0) {
                                        out[j++] = '&'; c += 4; continue;
                                    }
                                    if ((size_t)(val_end - c) >= 6 && strncmp(c, "&apos;", 6) == 0) {
                                        out[j++] = '\''; c += 5; continue;
                                    }
                                    if ((size_t)(val_end - c) >= 6 && strncmp(c, "&quot;", 6) == 0) {
                                        out[j++] = '"'; c += 5; continue;
                                    }
                                }
                                out[j++] = *c;
                            }
                            out[j] = '\0';
                            return 0;
                        }
                    }
                    q = clt + 1;
                }
            }
        }
        p = lt + 1;
    }
    return -1;
}

static void resolve_url_path(const char *base_path, const char *raw_ctrl,
                             char *out, size_t cap)
{
    if (!out || cap == 0)
        return;
    if (!raw_ctrl || !raw_ctrl[0]) {
        out[0] = '\0';
        return;
    }
    for (const unsigned char *c = (const unsigned char *)raw_ctrl; *c; c++)
        if (*c <= ' ' || *c == 0x7f) {       /* it goes into a request line */
            out[0] = '\0';
            return;
        }
    /* If full http://host:port/path was given, strip scheme+authority. */
    if (strncasecmp(raw_ctrl, "http://", 7) == 0) {
        const char *sl = strchr(raw_ctrl + 7, '/');
        snprintf(out, cap, "%s", sl ? sl : "/");
        return;
    }
    if (raw_ctrl[0] == '/') {
        snprintf(out, cap, "%.*s", (int)cap - 1, raw_ctrl);
        return;
    }
    const char *last_sl = base_path ? strrchr(base_path, '/') : NULL;
    if (last_sl && base_path) {
        int dir_len = (int)(last_sl - base_path + 1);
        snprintf(out, cap, "%.*s%.*s", dir_len, base_path,
                 (int)cap - dir_len - 2 > 0 ? (int)cap - dir_len - 2 : 0, raw_ctrl);
    } else {
        snprintf(out, cap, "/%.*s", (int)cap - 2, raw_ctrl);
    }
}

int room_parse_device_xml(const char *xml, const char *base_path,
                          room_renderer_t *out)
{
    if (!xml || !out)
        return -1;
    const char *end = xml + strlen(xml);
    char fname[48];
    if (xml_tag_value(xml, end, "friendlyName", fname, sizeof fname) == 0 && fname[0])
        snprintf(out->name, sizeof out->name, "%s", fname);
    else if (!out->name[0])
        snprintf(out->name, sizeof out->name, "UPnP Speaker");

    out->has_avt = 0;
    out->has_rc = 0;
    out->avt_path[0] = '\0';
    out->rc_path[0] = '\0';
    out->volume = -1;
    out->muted = -1;

    const char *p = xml;
    while (p < end) {
        const char *s_open = find_ci(p, end, "<service");
        if (!s_open)
            break;
        const char *s_close = find_ci(s_open, end, "</service>");
        if (!s_close)
            break;
        char stype[96], ctrl[128];
        if (xml_tag_value(s_open, s_close, "serviceType", stype, sizeof stype) == 0 &&
            xml_tag_value(s_open, s_close, "controlURL", ctrl, sizeof ctrl) == 0 &&
            ctrl[0]) {
            if (strstr(stype, ":AVTransport:") != NULL && !out->has_avt) {
                resolve_url_path(base_path, ctrl, out->avt_path, sizeof out->avt_path);
                out->has_avt = out->avt_path[0] != '\0';
            } else if (strstr(stype, ":RenderingControl:") != NULL && !out->has_rc) {
                resolve_url_path(base_path, ctrl, out->rc_path, sizeof out->rc_path);
                out->has_rc = out->rc_path[0] != '\0';
            }
        }
        p = s_close + 10;
    }
    return (out->has_avt || out->has_rc) ? 0 : -1;
}

static int tcp_connect_timeout(const char *host, uint16_t port, unsigned timeout_ms)
{
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    if (inet_pton(AF_INET, host, &sa.sin_addr) != 1)
        return -1;

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0)
        (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);

    int rc = connect(fd, (struct sockaddr *)&sa, sizeof sa);
    if (rc != 0) {
        if (errno != EINPROGRESS) {
            close(fd);
            return -1;
        }
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = POLLOUT;
        pfd.revents = 0;
        if (poll(&pfd, 1, (int)(timeout_ms > 0 ? timeout_ms : 1000)) <= 0) {
            close(fd);
            errno = ETIMEDOUT;
            return -1;
        }
        int err = 0;
        socklen_t elen = sizeof err;
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &elen) != 0 || err != 0) {
            close(fd);
            errno = err;
            return -1;
        }
    }
    return fd;
}

static int http_exchange(const char *host, uint16_t port, const char *req,
                         size_t req_len, unsigned timeout_ms,
                         char *resp, size_t resp_cap, int *http_code)
{
    if (!resp || resp_cap < 16)
        return -1;
    resp[0] = '\0';
    if (http_code)
        *http_code = 0;

    int fd = tcp_connect_timeout(host, port, timeout_ms);
    if (fd < 0)
        return -1;

    size_t sent = 0;
    while (sent < req_len) {
        struct pollfd pfd = { fd, POLLOUT, 0 };
        if (poll(&pfd, 1, (int)timeout_ms) <= 0) {
            close(fd);
            return -1;
        }
        ssize_t w = send(fd, req + sent, req_len - sent, MSG_NOSIGNAL);
        if (w <= 0) {
            close(fd);
            return -1;
        }
        sent += (size_t)w;
    }

    size_t got = 0;
    while (got + 1 < resp_cap) {
        struct pollfd pfd = { fd, POLLIN, 0 };
        if (poll(&pfd, 1, (int)timeout_ms) <= 0)
            break;
        ssize_t r = recv(fd, resp + got, resp_cap - 1 - got, 0);
        if (r <= 0)
            break;
        got += (size_t)r;
    }
    resp[got] = '\0';
    close(fd);

    if (got < 12 || strncmp(resp, "HTTP/1.", 7) != 0)
        return -1;
    int code = (int)strtol(resp + 9, NULL, 10);
    if (http_code)
        *http_code = code;
    return 0;
}

int room_probe_upnp_url(const char *host, uint16_t port, const char *path,
                        int allow_loopback, unsigned timeout_ms,
                        room_renderer_t *out)
{
    if (!host || !path || !out || !room_is_lan_ipv4(host, allow_loopback))
        return -1;
    memset(out, 0, sizeof *out);
    snprintf(out->host, sizeof out->host, "%.*s", (int)sizeof out->host - 1, host);
    out->port = port;

    char req[384];
    int n = snprintf(req, sizeof req,
                     "GET %s HTTP/1.1\r\nHost: %s:%u\r\nConnection: close\r\n\r\n",
                     path, host, (unsigned)port);
    if (n <= 0 || (size_t)n >= sizeof req)
        return -1;

    size_t cap = 32768;
    char *buf = (char *)malloc(cap);
    if (!buf)
        return -1;
    int code = 0;
    int rc = http_exchange(host, port, req, (size_t)n,
                           timeout_ms ? timeout_ms : 1500, buf, cap, &code);
    if (rc != 0 || code < 200 || code >= 300) {
        free(buf);
        return -1;
    }
    const char *body = strstr(buf, "\r\n\r\n");
    body = body ? body + 4 : buf;
    rc = room_parse_device_xml(body, path, out);
    free(buf);
    return rc;
}

int room_discover_upnp(room_renderer_t *out, int max_out, unsigned timeout_ms)
{
    if (!out || max_out <= 0)
        return 0;
    if (timeout_ms < 200)
        timeout_ms = 200;
    if (timeout_ms > 3000)
        timeout_ms = 3000;

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return 0;

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof dst);
    dst.sin_family = AF_INET;
    dst.sin_port = htons(1900);
    (void)inet_pton(AF_INET, "239.255.255.250", &dst.sin_addr);

    static const char msearch[] =
        "M-SEARCH * HTTP/1.1\r\n"
        "HOST: 239.255.255.250:1900\r\n"
        "MAN: \"ssdp:discover\"\r\n"
        "MX: 1\r\n"
        "ST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n\r\n";
    for (int i = 0; i < 3; i++)            /* Wi-Fi loses multicast easily */
        (void)sendto(fd, msearch, sizeof msearch - 1, 0,
                     (struct sockaddr *)&dst, sizeof dst);

    int count = 0;
    unsigned waited = 0;
    while (waited < timeout_ms && count < max_out) {
        struct pollfd pfd = { fd, POLLIN, 0 };
        if (poll(&pfd, 1, 100) <= 0) {
            waited += 100;
            continue;
        }
        char pkt[1500];
        ssize_t r = recv(fd, pkt, sizeof pkt - 1, 0);
        if (r <= 0)
            break;
        pkt[r] = '\0';
        char host[32], path[128];
        uint16_t port = 80;
        if (room_parse_ssdp_location(pkt, 0, host, sizeof host, &port,
                                     path, sizeof path) != 0)
            continue;
        int dup = 0;
        for (int i = 0; i < count; i++) {
            if (strcmp(out[i].host, host) == 0 && out[i].port == port) {
                dup = 1;
                break;
            }
        }
        if (dup)
            continue;
        if (room_probe_upnp_url(host, port, path, 0, 1200, &out[count]) == 0)
            count++;
    }
    close(fd);
    return count;
}

static void xml_escape(const char *src, char *dst, size_t cap)
{
    size_t j = 0;
    if (!dst || cap == 0)
        return;
    for (; src && *src && j + 7 < cap; src++) {
        switch (*src) {
        case '&':  memcpy(dst + j, "&amp;", 5);  j += 5; break;
        case '<':  memcpy(dst + j, "&lt;", 4);   j += 4; break;
        case '>':  memcpy(dst + j, "&gt;", 4);   j += 4; break;
        case '"':  memcpy(dst + j, "&quot;", 6); j += 6; break;
        case '\'': memcpy(dst + j, "&apos;", 6); j += 6; break;
        default:
            if ((unsigned char)*src >= 0x20)
                dst[j++] = *src;
            break;
        }
    }
    dst[j] = '\0';
}

static int soap_call(const room_renderer_t *r, const char *ctrl_path,
                     const char *service_urn, const char *action,
                     const char *inner_xml, unsigned timeout_ms,
                     char *resp_out, size_t resp_cap)
{
    if (!r || !ctrl_path || !ctrl_path[0])
        return -1;
    char body[2560];
    int blen = snprintf(body, sizeof body,
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
        "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
        "<s:Body><u:%s xmlns:u=\"%s\">%s</u:%s></s:Body></s:Envelope>",
        action, service_urn, inner_xml ? inner_xml : "", action);
    if (blen <= 0 || (size_t)blen >= sizeof body)
        return -1;

    char req[3072];
    int rlen = snprintf(req, sizeof req,
        "POST %s HTTP/1.1\r\n"
        "Host: %s:%u\r\n"
        "Content-Type: text/xml; charset=\"utf-8\"\r\n"
        "SOAPAction: \"%s#%s\"\r\n"
        "Content-Length: %d\r\n"
        "Connection: close\r\n\r\n%s",
        ctrl_path, r->host, (unsigned)r->port,
        service_urn, action, blen, body);
    if (rlen <= 0 || (size_t)rlen >= sizeof req)
        return -1;

    char local_buf[2048];
    char *dst = resp_out ? resp_out : local_buf;
    size_t dcap = resp_out ? resp_cap : sizeof local_buf;
    int code = 0;
    if (http_exchange(r->host, r->port, req, (size_t)rlen,
                      timeout_ms ? timeout_ms : 1500, dst, dcap, &code) != 0)
        return -1;
    return (code >= 200 && code < 300) ? 0 : -1;
}

#define URN_AVT "urn:schemas-upnp-org:service:AVTransport:1"
#define URN_RC  "urn:schemas-upnp-org:service:RenderingControl:1"

int room_throw_audio(const room_renderer_t *r, const char *stream_url,
                     const char *title, unsigned timeout_ms)
{
    if (!r || !r->has_avt || !stream_url || strncasecmp(stream_url, "http://", 7) != 0)
        return -1;
    /* Escaped twice inside: room for the longest link, or a TV gets half an answer. */
    char esc_url[256], esc_title[96], didl[800], esc_didl[1600], args[2048];
    xml_escape(stream_url, esc_url, sizeof esc_url);
    xml_escape(title && title[0] ? title : "TempoTec V1 Live", esc_title, sizeof esc_title);

    /* Minimal DIDL-Lite audioItem metadata expected by strict DLNA TVs/speakers. */
    snprintf(didl, sizeof didl,
             "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" "
             "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
             "xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\">"
             "<item id=\"0\" parentID=\"-1\" restricted=\"1\">"
             "<dc:title>%s</dc:title>"
             "<upnp:class>object.item.audioItem.musicTrack</upnp:class>"
             "<res protocolInfo=\"http-get:*:audio/wav:*\">%s</res>"
             "</item></DIDL-Lite>",
             esc_title, esc_url);
    xml_escape(didl, esc_didl, sizeof esc_didl);

    snprintf(args, sizeof args,
             "<InstanceID>0</InstanceID>"
             "<CurrentURI>%s</CurrentURI>"
             "<CurrentURIMetaData>%s</CurrentURIMetaData>",
             esc_url, esc_didl);

    if (soap_call(r, r->avt_path, URN_AVT, "SetAVTransportURI", args,
                  timeout_ms, NULL, 0) != 0)
        return -1;
    return room_play(r, timeout_ms);
}

int room_play(const room_renderer_t *r, unsigned timeout_ms)
{
    if (!r || !r->has_avt)
        return -1;
    return soap_call(r, r->avt_path, URN_AVT, "Play",
                     "<InstanceID>0</InstanceID><Speed>1</Speed>",
                     timeout_ms, NULL, 0);
}

int room_pause(const room_renderer_t *r, unsigned timeout_ms)
{
    if (!r || !r->has_avt)
        return -1;
    return soap_call(r, r->avt_path, URN_AVT, "Pause",
                     "<InstanceID>0</InstanceID>",
                     timeout_ms, NULL, 0);
}

int room_stop(const room_renderer_t *r, unsigned timeout_ms)
{
    if (!r || !r->has_avt)
        return -1;
    return soap_call(r, r->avt_path, URN_AVT, "Stop",
                     "<InstanceID>0</InstanceID>",
                     timeout_ms, NULL, 0);
}

int room_get_volume(room_renderer_t *r, unsigned timeout_ms)
{
    if (!r || !r->has_rc)
        return -1;
    char resp[2048], val[16];
    if (soap_call(r, r->rc_path, URN_RC, "GetVolume",
                  "<InstanceID>0</InstanceID><Channel>Master</Channel>",
                  timeout_ms, resp, sizeof resp) != 0)
        return -1;
    if (xml_tag_value(resp, resp + strlen(resp), "CurrentVolume", val, sizeof val) != 0)
        return -1;
    int v = (int)strtol(val, NULL, 10);
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    r->volume = v;
    return v;
}

int room_set_volume(room_renderer_t *r, int vol_0_100, unsigned timeout_ms)
{
    if (!r || !r->has_rc)
        return -1;
    if (vol_0_100 < 0) vol_0_100 = 0;
    if (vol_0_100 > 100) vol_0_100 = 100;
    char args[160];
    snprintf(args, sizeof args,
             "<InstanceID>0</InstanceID><Channel>Master</Channel>"
             "<DesiredVolume>%d</DesiredVolume>", vol_0_100);
    if (soap_call(r, r->rc_path, URN_RC, "SetVolume", args,
                  timeout_ms, NULL, 0) != 0)
        return -1;
    r->volume = vol_0_100;
    return 0;
}

int room_set_mute(room_renderer_t *r, int mute_on, unsigned timeout_ms)
{
    if (!r || !r->has_rc)
        return -1;
    int m = mute_on ? 1 : 0;
    char args[160];
    snprintf(args, sizeof args,
             "<InstanceID>0</InstanceID><Channel>Master</Channel>"
             "<DesiredMute>%d</DesiredMute>", m);
    if (soap_call(r, r->rc_path, URN_RC, "SetMute", args,
                  timeout_ms, NULL, 0) != 0)
        return -1;
    r->muted = m;
    return 0;
}

/* ---- Wake-on-LAN ---- */

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int room_parse_mac(const char *s, uint8_t out[6])
{
    if (!s || !out)
        return -1;
    for (int i = 0; i < 6; i++) {
        int hi = hex_val(s[0]);
        int lo = hex_val(s[1]);
        if (hi < 0 || lo < 0)
            return -1;
        out[i] = (uint8_t)((hi << 4) | lo);
        s += 2;
        if (i < 5) {
            if (*s != ':' && *s != '-')
                return -1;
            s++;
        }
    }
    return (*s == '\0' || isspace((unsigned char)*s)) ? 0 : -1;
}

void room_build_wol_packet(const uint8_t mac[6], uint8_t out[ROOM_WOL_LEN])
{
    memset(out, 0xff, 6);
    for (int i = 0; i < 16; i++)
        memcpy(out + 6 + i * 6, mac, 6);
}

int room_send_wol(const uint8_t mac[6], const char *bcast_ip, uint16_t port)
{
    if (!mac)
        return -1;
    uint8_t pkt[ROOM_WOL_LEN];
    room_build_wol_packet(mac, pkt);

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -1;
    int yes = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof dst);
    dst.sin_family = AF_INET;
    dst.sin_port = htons(port ? port : 9);
    const char *ip = (bcast_ip && bcast_ip[0]) ? bcast_ip : "255.255.255.255";
    if (inet_pton(AF_INET, ip, &dst.sin_addr) != 1) {
        close(fd);
        return -1;
    }
    ssize_t w = sendto(fd, pkt, sizeof pkt, 0,
                       (struct sockaddr *)&dst, sizeof dst);
    close(fd);
    return w == ROOM_WOL_LEN ? 0 : -1;
}

static void trim_inplace(char *s)
{
    char *p = s;
    while (*p && isspace((unsigned char)*p))
        p++;
    if (p != s)
        memmove(s, p, strlen(p) + 1);
    size_t l = strlen(s);
    while (l > 0 && isspace((unsigned char)s[l - 1]))
        s[--l] = '\0';
}

int room_parse_targets(const char *text, room_wol_target_t *out, int max_out)
{
    if (!text || !out || max_out <= 0)
        return 0;
    int n = 0;
    const char *p = text;
    while (*p && n < max_out) {
        const char *eol = strpbrk(p, "\r\n");
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        char line[192];
        size_t clen = len < sizeof line - 1 ? len : sizeof line - 1;
        memcpy(line, p, clen);
        line[clen] = '\0';
        trim_inplace(line);

        if (line[0] && line[0] != '#') {
            /* Split by '|', '\t', or ',' */
            char *sep1 = strpbrk(line, "|\t,");
            if (sep1) {
                *sep1 = '\0';
                char *f1 = line;
                char *f2 = sep1 + 1;
                char *sep2 = strpbrk(f2, "|\t,");
                char *f3 = NULL;
                if (sep2) {
                    *sep2 = '\0';
                    f3 = sep2 + 1;
                }
                trim_inplace(f1);
                trim_inplace(f2);
                if (f3)
                    trim_inplace(f3);

                uint8_t mac[6];
                if (f1[0] && room_parse_mac(f2, mac) == 0) {
                    room_wol_target_t *t = &out[n++];
                    memset(t, 0, sizeof *t);
                    snprintf(t->name, sizeof t->name, "%.*s", (int)sizeof t->name - 1, f1);
                    memcpy(t->mac, mac, 6);
                    snprintf(t->mac_str, sizeof t->mac_str,
                             "%02X:%02X:%02X:%02X:%02X:%02X",
                             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
                    if (f3 && room_is_lan_ipv4(f3, 1))
                        snprintf(t->ip, sizeof t->ip, "%.*s", (int)sizeof t->ip - 1, f3);
                    t->awake = -1;
                }
            }
        }
        if (!eol)
            break;
        p = eol + 1;
    }
    return n;
}

int room_load_targets_file(const char *path, room_wol_target_t *out, int max_out)
{
    if (!path || !out || max_out <= 0)
        return 0;
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return 0;
    char buf[4096];
    size_t rd = fread(buf, 1, sizeof buf - 1, fp);
    fclose(fp);
    buf[rd] = '\0';
    return room_parse_targets(buf, out, max_out);
}

int room_check_target_awake(room_wol_target_t *t, uint16_t probe_port,
                            unsigned timeout_ms)
{
    if (!t || !t->ip[0])
        return -1;
    const uint16_t ports[3] = {
        probe_port ? probe_port : 22,
        445,
        80
    };
    int count = probe_port ? 1 : 3;
    for (int i = 0; i < count; i++) {
        int fd = tcp_connect_timeout(t->ip, ports[i], timeout_ms ? timeout_ms : 250);
        if (fd >= 0 || errno == ECONNREFUSED) {     /* a "no" is an answer too */
            if (fd >= 0)
                close(fd);
            t->awake = 1;
            return 1;
        }
    }
    t->awake = 0;
    return 0;
}
