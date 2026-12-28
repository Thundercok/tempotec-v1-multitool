#include "netaddr.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

#include "cast.h"

na_do_t netaddr_step(int joined, int has, int asking)
{
    if (joined)
        return has || asking ? NA_NOTHING : NA_ASK;
    return has || asking ? NA_DROP : NA_NOTHING;
}

int netaddr_get(char *out, unsigned cap)
{
    struct ifaddrs *l, *i;
    int rc = -1;
    if (cap)
        out[0] = '\0';
    if (getifaddrs(&l) != 0)
        return -1;
    for (i = l; i && rc != 0; i = i->ifa_next)
        if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && strcmp(i->ifa_name, CAST_IFACE) == 0 &&
            inet_ntop(AF_INET, &((struct sockaddr_in *)(void *)i->ifa_addr)->sin_addr, out, cap))
            rc = 0;
    freeifaddrs(l);
    return rc;
}

#ifdef PLAYER_DEVICE
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>

#include "proc.h"

#define PIDF "/tmp/udhcpc." CAST_IFACE ".pid"
#define LOOK_MS 3000

static int read_int(const char *path)
{
    int v = 0;
    FILE *f = fopen(path, "r");
    if (f) {
        if (fscanf(f, "%d", &v) != 1)
            v = 0;
        fclose(f);
    }
    return v;
}

void netaddr_tick(long now)
{
    static long at = -LOOK_MS, asked;
    char ip[INET_ADDRSTRLEN];
    if (now - at < LOOK_MS)
        return;
    at = now;
    int pid = read_int(PIDF), asking = pid > 1 && kill(pid, 0) == 0;
    /* udhcpc writes its number a moment after the start. */
    asking |= asked && now - asked < 2 * LOOK_MS;
    switch (netaddr_step(read_int("/sys/class/net/" CAST_IFACE "/carrier") == 1, netaddr_get(ip, sizeof ip) == 0, asking)) {
    case NA_ASK:
        asked = now;
        (void)proc_system("udhcpc -f -i " CAST_IFACE " -p " PIDF " >/dev/null 2>&1 </dev/null &");
        break;
    case NA_DROP:
        asked = 0;
        if (pid > 1)
            kill(pid, SIGTERM);
        (void)proc_system("ip addr flush dev " CAST_IFACE " >/dev/null 2>&1");
        break;
    default:
        break;
    }
}
#else
void netaddr_tick(long now) { (void)now; }
#endif
