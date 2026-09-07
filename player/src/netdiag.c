#include "netdiag.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static uint64_t monotonic_us(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
}

static void fmt_proc_le_ipv4(unsigned long v, char out[20])
{
    snprintf(out, 20, "%lu.%lu.%lu.%lu",
             v & 0xFFUL, (v >> 8) & 0xFFUL,
             (v >> 16) & 0xFFUL, (v >> 24) & 0xFFUL);
}

int v1_netdiag_valid_host(const char *host)
{
    if (!host || !host[0])
        return 0;
    size_t len = strlen(host);
    if (len > 63u)
        return 0;
    if (host[0] == '-' || host[0] == '.' || host[len - 1] == '.')
        return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)host[i];
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                 (c >= '0' && c <= '9') || c == '.' || c == '-';
        if (!ok)
            return 0;
    }
    return 1;
}

const char *v1_netdiag_probe_status_name(v1_net_probe_status_t st)
{
    switch (st) {
    case V1_PROBE_OPEN:    return "OPEN";
    case V1_PROBE_REFUSED: return "REFUSED";
    case V1_PROBE_TIMEOUT: return "TIMEOUT";
    case V1_PROBE_UNREACH: return "UNREACH";
    case V1_PROBE_INVALID: return "INVALID";
    default:               return "IDLE";
    }
}

int v1_netdiag_parse_routes(const char *text, v1_net_route_t *out, int max_out,
                            char *default_gw_out, size_t gw_cap)
{
    if (default_gw_out && gw_cap > 0)
        default_gw_out[0] = '\0';
    if (!text || !out || max_out <= 0)
        return 0;

    int count = 0;
    const char *p = text;
    int line_no = 0;
    while (*p && count < max_out) {
        char line[256];
        size_t len = 0;
        while (*p && *p != '\n' && len + 1 < sizeof line)
            line[len++] = *p++;
        while (*p && *p != '\n')
            p++;
        if (*p == '\n')
            p++;
        line[len] = '\0';
        line_no++;
        if (line_no == 1 && strstr(line, "Iface"))
            continue;

        char iface[32];
        unsigned long dest_h = 0, gw_h = 0, mask_h = 0;
        unsigned flags = 0;
        int refcnt = 0, use = 0, metric = 0;
        int parsed = sscanf(line, "%31s %lx %lx %x %d %d %d %lx",
                            iface, &dest_h, &gw_h, &flags,
                            &refcnt, &use, &metric, &mask_h);
        if (parsed < 8)
            continue;
        if ((flags & 0x1u) == 0) /* RTF_UP */
            continue;

        v1_net_route_t *r = &out[count];
        memset(r, 0, sizeof *r);
        snprintf(r->iface, sizeof r->iface, "%.19s", iface);
        fmt_proc_le_ipv4(dest_h, r->dest);
        fmt_proc_le_ipv4(gw_h, r->gateway);
        fmt_proc_le_ipv4(mask_h, r->mask);
        r->flags = flags;
        r->metric = metric;
        r->is_default = (dest_h == 0UL && (flags & 0x2u) != 0) ? 1 : 0;
        if (r->is_default && default_gw_out && gw_cap > 0 && !default_gw_out[0])
            snprintf(default_gw_out, gw_cap, "%s", r->gateway);
        count++;
    }
    return count;
}

int v1_netdiag_parse_arp(const char *text, v1_net_arp_t *out, int max_out)
{
    if (!text || !out || max_out <= 0)
        return 0;

    int count = 0;
    const char *p = text;
    int line_no = 0;
    while (*p && count < max_out) {
        char line[256];
        size_t len = 0;
        while (*p && *p != '\n' && len + 1 < sizeof line)
            line[len++] = *p++;
        while (*p && *p != '\n')
            p++;
        if (*p == '\n')
            p++;
        line[len] = '\0';
        line_no++;
        if (line_no == 1 && strstr(line, "IP address"))
            continue;

        char ip[32], hw_type[16], flags_s[16], mac[32], mask[32], dev[32];
        int parsed = sscanf(line, "%31s %15s %15s %31s %31s %31s",
                            ip, hw_type, flags_s, mac, mask, dev);
        if (parsed < 6)
            continue;

        unsigned flags = (unsigned)strtoul(flags_s, NULL, 0);
        v1_net_arp_t *a = &out[count];
        memset(a, 0, sizeof *a);
        snprintf(a->ip, sizeof a->ip, "%.19s", ip);
        snprintf(a->mac, sizeof a->mac, "%.19s", mac);
        snprintf(a->iface, sizeof a->iface, "%.19s", dev);
        a->flags = flags;
        if (flags & 0x4u)
            snprintf(a->state, sizeof a->state, "PERM");
        else if (flags & 0x2u)
            snprintf(a->state, sizeof a->state, "REACH");
        else
            snprintf(a->state, sizeof a->state, "INCOMP");
        count++;
    }
    return count;
}

int v1_netdiag_read_ifaces(v1_net_iface_t *out, int max_out)
{
    if (!out || max_out <= 0)
        return 0;
    struct ifaddrs *ifap = NULL;
    if (getifaddrs(&ifap) != 0 || !ifap)
        return 0;

    int count = 0;
    for (struct ifaddrs *ifa = ifap; ifa && count < max_out; ifa = ifa->ifa_next) {
        if (!ifa->ifa_name || !ifa->ifa_addr)
            continue;
        if (ifa->ifa_addr->sa_family != AF_INET)
            continue;

        const struct sockaddr_in *sin = (const struct sockaddr_in *)ifa->ifa_addr;
        char ip_buf[INET_ADDRSTRLEN] = "";
        if (!inet_ntop(AF_INET, &sin->sin_addr, ip_buf, sizeof ip_buf))
            continue;

        char mask_buf[INET_ADDRSTRLEN] = "255.255.255.0";
        if (ifa->ifa_netmask && ifa->ifa_netmask->sa_family == AF_INET) {
            const struct sockaddr_in *sm = (const struct sockaddr_in *)ifa->ifa_netmask;
            (void)inet_ntop(AF_INET, &sm->sin_addr, mask_buf, sizeof mask_buf);
        }

        v1_net_iface_t *dst = &out[count];
        memset(dst, 0, sizeof *dst);
        snprintf(dst->name, sizeof dst->name, "%s", ifa->ifa_name);
        snprintf(dst->ip, sizeof dst->ip, "%s", ip_buf);
        snprintf(dst->mask, sizeof dst->mask, "%s", mask_buf);
        dst->up = (ifa->ifa_flags & IFF_UP) ? 1 : 0;
        dst->running = (ifa->ifa_flags & IFF_RUNNING) ? 1 : 0;
        dst->loopback = (ifa->ifa_flags & IFF_LOOPBACK) ? 1 : 0;
        count++;
    }
    freeifaddrs(ifap);
    return count;
}

static size_t read_proc_file(const char *path, char *buf, size_t cap)
{
    if (!path || !buf || cap < 2)
        return 0;
    buf[0] = '\0';
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    size_t rd = fread(buf, 1, cap - 1, f);
    buf[rd] = '\0';
    fclose(f);
    return rd;
}

void v1_netdiag_refresh(v1_netdiag_snapshot_t *snap)
{
    if (!snap)
        return;
    v1_net_probe_t prev_probe = snap->last_probe;
    memset(snap, 0, sizeof *snap);
    snap->last_probe = prev_probe;

    snap->n_ifaces = v1_netdiag_read_ifaces(snap->ifaces, V1_NET_MAX_IFACES);
    for (int i = 0; i < snap->n_ifaces; i++) {
        if (!snap->ifaces[i].loopback && snap->ifaces[i].up) {
            snprintf(snap->primary_ip, sizeof snap->primary_ip, "%s", snap->ifaces[i].ip);
            snprintf(snap->primary_iface, sizeof snap->primary_iface, "%s", snap->ifaces[i].name);
            break;
        }
    }
    if (!snap->primary_ip[0] && snap->n_ifaces > 0) {
        snprintf(snap->primary_ip, sizeof snap->primary_ip, "%.19s", snap->ifaces[0].ip);
        snprintf(snap->primary_iface, sizeof snap->primary_iface, "%.19s", snap->ifaces[0].name);
    }

    char proc_buf[8192];
    if (read_proc_file("/proc/net/route", proc_buf, sizeof proc_buf) > 0) {
        snap->n_routes = v1_netdiag_parse_routes(proc_buf, snap->routes, V1_NET_MAX_ROUTES,
                                                 snap->default_gw, sizeof snap->default_gw);
    }
    if (read_proc_file("/proc/net/arp", proc_buf, sizeof proc_buf) > 0) {
        snap->n_arp = v1_netdiag_parse_arp(proc_buf, snap->arp, V1_NET_MAX_ARP);
    }
}

static int resolve_ipv4(const char *host, struct in_addr *out_addr)
{
    if (!host || !out_addr)
        return -1;
    if (inet_pton(AF_INET, host, out_addr) == 1)
        return 0;

    struct addrinfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = NULL;
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res)
        return -1;
    const struct sockaddr_in *sin = (const struct sockaddr_in *)res->ai_addr;
    *out_addr = sin->sin_addr;
    freeaddrinfo(res);
    return 0;
}

int v1_netdiag_tcp_probe(const char *host, uint16_t port, unsigned timeout_ms,
                         v1_net_probe_t *out)
{
    if (!out)
        return -1;
    memset(out, 0, sizeof *out);
    snprintf(out->method, sizeof out->method, "TCP");
    out->port = port;
    out->is_ping = 0;

    if (!v1_netdiag_valid_host(host) || port == 0) {
        out->status = V1_PROBE_INVALID;
        snprintf(out->detail, sizeof out->detail, "Invalid target or port");
        return -1;
    }
    snprintf(out->host, sizeof out->host, "%s", host);

    if (timeout_ms < 50u) timeout_ms = 50u;
    if (timeout_ms > 1500u) timeout_ms = 1500u;

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    if (resolve_ipv4(host, &sa.sin_addr) != 0) {
        out->status = V1_PROBE_UNREACH;
        snprintf(out->detail, sizeof out->detail, "DNS / addr lookup failed");
        return -1;
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        out->status = V1_PROBE_UNREACH;
        snprintf(out->detail, sizeof out->detail, "Socket error");
        return -1;
    }

    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0)
        (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    uint64_t t0 = monotonic_us();
    int rc = connect(fd, (const struct sockaddr *)&sa, sizeof sa);
    int err = (rc == 0) ? 0 : errno;

    if (rc < 0 && err == EINPROGRESS) {
        fd_set wfds;
        FD_ZERO(&wfds);
        FD_SET(fd, &wfds);
        struct timeval tv;
        tv.tv_sec = (long)(timeout_ms / 1000u);
        tv.tv_usec = (long)((timeout_ms % 1000u) * 1000u);
        int sel = select(fd + 1, NULL, &wfds, NULL, &tv);
        if (sel == 0) {
            err = ETIMEDOUT;
        } else if (sel < 0) {
            err = errno;
        } else {
            int so_err = 0;
            socklen_t slen = sizeof so_err;
            if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &slen) == 0)
                err = so_err;
            else
                err = errno;
        }
    }

    uint64_t dt = monotonic_us() - t0;
    if (dt == 0) dt = 100;
    out->rtt_us = (dt > 9999999ULL) ? 9999999u : (unsigned)dt;
    close(fd);

    if (err == 0) {
        out->status = V1_PROBE_OPEN;
        out->reachable = 1;
        snprintf(out->detail, sizeof out->detail, "Port %u open (%.1f ms)",
                 (unsigned)port, (double)out->rtt_us / 1000.0);
        return 0;
    }
    if (err == ECONNREFUSED) {
        out->status = V1_PROBE_REFUSED;
        out->reachable = 1;
        snprintf(out->detail, sizeof out->detail, "RST refused (%.1f ms)",
                 (double)out->rtt_us / 1000.0);
        return 0;
    }
    if (err == ETIMEDOUT) {
        out->status = V1_PROBE_TIMEOUT;
        out->reachable = 0;
        snprintf(out->detail, sizeof out->detail, "Timed out (%u ms)", timeout_ms);
        return 0;
    }
    out->status = V1_PROBE_UNREACH;
    out->reachable = 0;
    snprintf(out->detail, sizeof out->detail, "Unreachable (errno %d)", err);
    return 0;
}

static uint16_t icmp_checksum(const uint8_t *buf, size_t len)
{
    uint32_t sum = 0;
    for (size_t i = 0; i + 1 < len; i += 2)
        sum += ((uint32_t)buf[i] << 8) | (uint32_t)buf[i + 1];
    if (len & 1u)
        sum += (uint32_t)buf[len - 1] << 8;
    while (sum >> 16)
        sum = (sum & 0xFFFFu) + (sum >> 16);
    return (uint16_t)(~sum);
}

int v1_netdiag_ping_probe(const char *host, unsigned timeout_ms,
                          v1_net_probe_t *out)
{
    if (!out)
        return -1;
    memset(out, 0, sizeof *out);
    out->is_ping = 1;
    if (!v1_netdiag_valid_host(host)) {
        out->status = V1_PROBE_INVALID;
        snprintf(out->method, sizeof out->method, "ICMP");
        snprintf(out->detail, sizeof out->detail, "Invalid target host");
        return -1;
    }
    if (timeout_ms < 50u) timeout_ms = 50u;
    if (timeout_ms > 1500u) timeout_ms = 1500u;

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    if (resolve_ipv4(host, &sa.sin_addr) != 0) {
        snprintf(out->host, sizeof out->host, "%s", host);
        snprintf(out->method, sizeof out->method, "ICMP");
        out->status = V1_PROBE_UNREACH;
        snprintf(out->detail, sizeof out->detail, "DNS / addr lookup failed");
        return -1;
    }

    /* Try unprivileged DGRAM ICMP echo first (Linux net.ipv4.ping_group_range) */
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_ICMP);
    if (fd >= 0) {
        uint8_t pkt[24];
        memset(pkt, 0, sizeof pkt);
        pkt[0] = 8; /* ICMP Echo Request */
        pkt[1] = 0;
        pkt[4] = 0x56; /* 'V' */
        pkt[5] = 0x31; /* '1' */
        pkt[6] = 0x00;
        pkt[7] = 0x01;
        memcpy(pkt + 8, "V1NETDIAG", 9);
        uint16_t cs = icmp_checksum(pkt, sizeof pkt);
        pkt[2] = (uint8_t)(cs >> 8);
        pkt[3] = (uint8_t)(cs & 0xFFu);

        uint64_t t0 = monotonic_us();
        ssize_t sent = sendto(fd, pkt, sizeof pkt, 0,
                              (const struct sockaddr *)&sa, sizeof sa);
        if (sent == (ssize_t)sizeof pkt) {
            fd_set rfds;
            FD_ZERO(&rfds);
            FD_SET(fd, &rfds);
            struct timeval tv;
            tv.tv_sec = (long)(timeout_ms / 1000u);
            tv.tv_usec = (long)((timeout_ms % 1000u) * 1000u);
            int sel = select(fd + 1, &rfds, NULL, NULL, &tv);
            uint64_t dt = monotonic_us() - t0;
            if (dt == 0) dt = 100;
            if (sel > 0) {
                uint8_t rbuf[64];
                ssize_t rd = recv(fd, rbuf, sizeof rbuf, 0);
                close(fd);
                snprintf(out->host, sizeof out->host, "%s", host);
                snprintf(out->method, sizeof out->method, "ICMP");
                out->rtt_us = (unsigned)(dt > 9999999ULL ? 9999999ULL : dt);
                if (rd >= 8) {
                    out->status = V1_PROBE_OPEN;
                    out->reachable = 1;
                    snprintf(out->detail, sizeof out->detail, "ICMP reply %.1f ms",
                             (double)out->rtt_us / 1000.0);
                    return 0;
                }
            } else {
                close(fd);
                snprintf(out->host, sizeof out->host, "%s", host);
                snprintf(out->method, sizeof out->method, "ICMP");
                out->rtt_us = (unsigned)(dt > 9999999ULL ? 9999999ULL : dt);
                out->status = V1_PROBE_TIMEOUT;
                out->reachable = 0;
                snprintf(out->detail, sizeof out->detail, "ICMP timeout (%u ms)", timeout_ms);
                return 0;
            }
        } else {
            close(fd);
        }
    }

    /* Fallback: real TCP-SYN RTT probe (handles non-root Linux containers cleanly) */
    uint16_t probe_port = (strcmp(host, "127.0.0.1") == 0 || strcmp(host, "localhost") == 0)
        ? 3000u : 443u;
    int rc = v1_netdiag_tcp_probe(host, probe_port, timeout_ms, out);
    out->is_ping = 1;
    snprintf(out->method, sizeof out->method, "TCP-SYN");
    if (out->reachable) {
        snprintf(out->detail, sizeof out->detail, "Alive via :%u (%.1f ms)",
                 (unsigned)probe_port, (double)out->rtt_us / 1000.0);
    }
    return rc;
}

int v1_netdiag_export_card(const char *card_root, const v1_netdiag_snapshot_t *snap)
{
    if (!card_root || !card_root[0] || !snap)
        return -1;
    if (strstr(card_root, "..") != NULL)
        return -1;
    char path[512];
    int n = snprintf(path, sizeof path, "%s/netdiag.txt", card_root);
    if (n <= 0 || (size_t)n >= sizeof path)
        return -1;

    FILE *f = fopen(path, "w");
    if (!f)
        return -1;

    fprintf(f, "# TempoTec V1 Pocket Net Diagnostics Snapshot\n");
    fprintf(f, "primary_iface=%s\nprimary_ip=%s\ndefault_gw=%s\n\n",
            snap->primary_iface[0] ? snap->primary_iface : "none",
            snap->primary_ip[0] ? snap->primary_ip : "0.0.0.0",
            snap->default_gw[0] ? snap->default_gw : "none");

    fprintf(f, "[interfaces] (%d)\n", snap->n_ifaces);
    for (int i = 0; i < snap->n_ifaces; i++) {
        const v1_net_iface_t *inf = &snap->ifaces[i];
        fprintf(f, "  %-10s %-15s mask %-15s %s%s\n",
                inf->name, inf->ip, inf->mask,
                inf->up ? "UP" : "DOWN",
                inf->loopback ? " LOOPBACK" : "");
    }

    fprintf(f, "\n[routes] (%d)\n", snap->n_routes);
    for (int i = 0; i < snap->n_routes; i++) {
        const v1_net_route_t *r = &snap->routes[i];
        fprintf(f, "  %-10s dst %-15s gw %-15s mask %-15s metric %d%s\n",
                r->iface, r->dest, r->gateway, r->mask, r->metric,
                r->is_default ? " [DEFAULT]" : "");
    }

    fprintf(f, "\n[arp] (%d)\n", snap->n_arp);
    for (int i = 0; i < snap->n_arp; i++) {
        const v1_net_arp_t *a = &snap->arp[i];
        fprintf(f, "  %-15s %-17s %-8s %s\n", a->ip, a->mac, a->iface, a->state);
    }

    if (snap->last_probe.status != V1_PROBE_IDLE) {
        fprintf(f, "\n[last_probe]\n  target=%s port=%u method=%s status=%s rtt_ms=%.2f detail=%s\n",
                snap->last_probe.host, (unsigned)snap->last_probe.port,
                snap->last_probe.method,
                v1_netdiag_probe_status_name(snap->last_probe.status),
                (double)snap->last_probe.rtt_us / 1000.0,
                snap->last_probe.detail);
    }

    int err = ferror(f);
    if (fclose(f) != 0 || err)
        return -1;
    return 0;
}

static int mac_is_real(const char *mac)
{
    if (!mac || !mac[0])
        return 0;
    for (const char *p = mac; *p; p++)
        if (*p != '0' && *p != ':')
            return 1;
    return 0;
}

int v1_netdiag_arp_spoof_hints(const v1_netdiag_snapshot_t *snap,
                               v1_net_arp_hint_t *out, int max_out)
{
    if (!snap || !out || max_out <= 0)
        return 0;

    int count = 0;
    for (int i = 0; i < snap->n_arp && count < max_out; i++) {
        const v1_net_arp_t *a = &snap->arp[i];
        if (!mac_is_real(a->mac))
            continue;
        int shared = 0;
        for (int j = 0; j < snap->n_arp; j++) {
            if (j == i)
                continue;
            const v1_net_arp_t *b = &snap->arp[j];
            if (mac_is_real(b->mac) && strcasecmp(a->mac, b->mac) == 0 &&
                strcmp(a->ip, b->ip) != 0) {
                shared = 1;
                break;
            }
        }
        if (!shared)
            continue;
        /* Already recorded this ip (duplicate ARP rows for the same ip)? */
        int seen = 0;
        for (int k = 0; k < count; k++)
            if (strcmp(out[k].ip, a->ip) == 0) { seen = 1; break; }
        if (seen)
            continue;
        v1_net_arp_hint_t *h = &out[count];
        snprintf(h->ip, sizeof h->ip, "%.19s", a->ip);
        snprintf(h->mac, sizeof h->mac, "%.19s", a->mac);
        h->is_gateway = snap->default_gw[0] && strcmp(a->ip, snap->default_gw) == 0;
        count++;
    }
    return count;
}
