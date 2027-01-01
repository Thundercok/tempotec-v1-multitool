/* Finds a Mac on the home Wi-Fi by its .local name (docs/music-sync.md).
 *
 *   v1-find NAME          print the IPv4 address, or exit 1
 *   v1-find --parse FILE  read a saved mDNS reply (host tests)
 *
 * BusyBox has no mDNS client. This asks 224.0.0.251:5353 for an A record
 * and reads the first IPv4 answer. The V1 already has an address when the
 * sync runs; this does not join Wi-Fi.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define MDNS_PORT 5353
#define MDNS_GROUP "224.0.0.251"
#define MAX_NAME 253
#define MAX_PACKET 1500

#ifndef V1_FIND_PARSE_ONLY
static int put_name(unsigned char *out, size_t cap, size_t *n, const char *name)
{
    const char *p = name;
    while (*p) {
        const char *dot = strchr(p, '.');
        size_t lab = dot ? (size_t)(dot - p) : strlen(p);
        if (lab == 0 || lab > 63 || *n + 1 + lab >= cap)
            return -1;
        out[(*n)++] = (unsigned char)lab;
        memcpy(out + *n, p, lab);
        *n += lab;
        p += lab;
        if (*p == '.')
            p++;
    }
    if (*n + 1 >= cap)
        return -1;
    out[(*n)++] = 0;
    return 0;
}
#endif

static int skip_name(const unsigned char *pkt, size_t len, size_t *off)
{
    size_t i = *off;
    int hops = 0;
    while (i < len) {
        unsigned char lab = pkt[i];
        if (lab == 0) {
            *off = i + 1;
            return 0;
        }
        if ((lab & 0xc0) == 0xc0) {
            if (i + 1 >= len)
                return -1;
            *off = i + 2;
            return 0;
        }
        if (lab > 63 || i + 1 + lab > len || ++hops > 32)
            return -1;
        i += 1 + lab;
    }
    return -1;
}

/* First A record in a DNS/mDNS reply. 0 on success. */
int v1_find_parse(const unsigned char *pkt, size_t len, char *ip, size_t cap)
{
    unsigned qd, an, i;
    size_t off;

    if (len < 12 || cap < 16)
        return -1;
    qd = ((unsigned)pkt[4] << 8) | pkt[5];
    an = ((unsigned)pkt[6] << 8) | pkt[7];
    off = 12;
    for (i = 0; i < qd; i++) {
        if (skip_name(pkt, len, &off) != 0 || off + 4 > len)
            return -1;
        off += 4;
    }
    for (i = 0; i < an; i++) {
        unsigned type, rdlen;
        if (skip_name(pkt, len, &off) != 0 || off + 10 > len)
            return -1;
        type = ((unsigned)pkt[off] << 8) | pkt[off + 1];
        rdlen = ((unsigned)pkt[off + 8] << 8) | pkt[off + 9];
        off += 10;
        if (off + rdlen > len)
            return -1;
        if (type == 1 && rdlen == 4) {
            snprintf(ip, cap, "%u.%u.%u.%u", pkt[off], pkt[off + 1], pkt[off + 2], pkt[off + 3]);
            return 0;
        }
        off += rdlen;
    }
    return -1;
}

#ifndef V1_FIND_PARSE_ONLY
static int looks_like_ipv4(const char *s)
{
    unsigned a, b, c, d;
    char extra;
    return sscanf(s, "%u.%u.%u.%u%c", &a, &b, &c, &d, &extra) == 4 &&
           a < 256 && b < 256 && c < 256 && d < 256;
}

static int query(const char *name, char *ip, size_t cap)
{
    unsigned char pkt[MAX_PACKET], reply[MAX_PACKET];
    size_t n = 12;
    int fd, tries;
    struct sockaddr_in dst, from;
    socklen_t fromlen;
    struct timeval tv;
    ssize_t got;

    memset(pkt, 0, sizeof pkt);
    pkt[5] = 1;                         /* one question */
    if (put_name(pkt, sizeof pkt, &n, name) != 0)
        return -1;
    if (n + 4 > sizeof pkt)
        return -1;
    pkt[n++] = 0;
    pkt[n++] = 1;                       /* A */
    pkt[n++] = 0x80;                    /* unicast reply, please */
    pkt[n++] = 1;

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -1;
    tv.tv_sec = 1;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

    memset(&dst, 0, sizeof dst);
    dst.sin_family = AF_INET;
    dst.sin_port = htons(MDNS_PORT);
    inet_pton(AF_INET, MDNS_GROUP, &dst.sin_addr);

    for (tries = 0; tries < 3; tries++) {
        if (sendto(fd, pkt, n, 0, (struct sockaddr *)&dst, sizeof dst) < 0)
            continue;
        fromlen = sizeof from;
        got = recvfrom(fd, reply, sizeof reply, 0, (struct sockaddr *)&from, &fromlen);
        if (got > 0 && v1_find_parse(reply, (size_t)got, ip, cap) == 0) {
            close(fd);
            return 0;
        }
    }
    close(fd);
    return -1;
}
#endif

#ifndef V1_FIND_PARSE_ONLY
int main(int argc, char **argv)
{
    char name[MAX_NAME + 8], ip[16];
    FILE *f;
    unsigned char buf[MAX_PACKET];
    size_t n;

    if (argc == 3 && strcmp(argv[1], "--parse") == 0) {
        f = fopen(argv[2], "rb");
        if (!f)
            return 1;
        n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        if (v1_find_parse(buf, n, ip, sizeof ip) != 0)
            return 1;
        puts(ip);
        return 0;
    }
    if (argc != 2 || !argv[1][0] || strlen(argv[1]) > MAX_NAME)
        return 2;
    if (looks_like_ipv4(argv[1])) {
        puts(argv[1]);
        return 0;
    }
    snprintf(name, sizeof name, "%s", argv[1]);
    if (!strchr(name, '.')) {
        size_t len = strlen(name);
        if (len + 6 >= sizeof name)
            return 2;
        memcpy(name + len, ".local", 7);
    }
    if (query(name, ip, sizeof ip) != 0)
        return 1;
    puts(ip);
    return 0;
}
#endif
