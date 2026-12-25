#include "netdiag.h"

#include <arpa/inet.h>
#include <assert.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void test_host_validation(void)
{
    assert(v1_netdiag_valid_host("127.0.0.1") == 1);
    assert(v1_netdiag_valid_host("192.168.1.1") == 1);
    assert(v1_netdiag_valid_host("dns.google") == 1);
    assert(v1_netdiag_valid_host("router-1.local") == 1);
    /* Reject shell metachars, paths, spaces, leading dashes */
    assert(v1_netdiag_valid_host("") == 0);
    assert(v1_netdiag_valid_host("127.0.0.1; id") == 0);
    assert(v1_netdiag_valid_host("$(whoami)") == 0);
    assert(v1_netdiag_valid_host("-c 1 1.1.1.1") == 0);
    assert(v1_netdiag_valid_host("1.1.1.1/24") == 0);
    assert(v1_netdiag_valid_host("bad host") == 0);
}

static void test_route_parser(void)
{
    const char *sample =
        "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\tMTU\tWindow\tIRTT\n"
        "wlan0\t00000000\t0101A8C0\t0003\t0\t0\t600\t00000000\t0\t0\t0\n"
        "wlan0\t0001A8C0\t00000000\t0001\t0\t0\t600\t00FFFFFF\t0\t0\t0\n"
        "usb0\t0002A8C0\t00000000\t0000\t0\t0\t100\t00FFFFFF\t0\t0\t0\n";

    v1_net_route_t routes[8];
    char gw[20] = "";
    int n = v1_netdiag_parse_routes(sample, routes, 8, gw, sizeof gw);
    assert(n == 2); /* third row has RTF_UP=0 so skipped */
    assert(strcmp(gw, "192.168.1.1") == 0);
    assert(strcmp(routes[0].iface, "wlan0") == 0);
    assert(strcmp(routes[0].dest, "0.0.0.0") == 0);
    assert(strcmp(routes[0].gateway, "192.168.1.1") == 0);
    assert(routes[0].is_default == 1);
    assert(routes[0].metric == 600);
    assert(strcmp(routes[1].dest, "192.168.1.0") == 0);
    assert(strcmp(routes[1].mask, "255.255.255.0") == 0);
    assert(routes[1].is_default == 0);
}

static void test_arp_parser(void)
{
    const char *sample =
        "IP address       HW type     Flags       HW address            Mask     Device\n"
        "192.168.1.1      0x1         0x2         aa:bb:cc:dd:ee:ff     *        wlan0\n"
        "192.168.1.42     0x1         0x0         00:00:00:00:00:00     *        wlan0\n"
        "10.0.0.1         0x1         0x6         11:22:33:44:55:66     *        usb0\n";

    v1_net_arp_t arp[8];
    int n = v1_netdiag_parse_arp(sample, arp, 8);
    assert(n == 3);
    assert(strcmp(arp[0].ip, "192.168.1.1") == 0);
    assert(strcmp(arp[0].mac, "aa:bb:cc:dd:ee:ff") == 0);
    assert(strcmp(arp[0].state, "REACH") == 0);
    assert(strcmp(arp[0].iface, "wlan0") == 0);
    assert(strcmp(arp[1].state, "INCOMP") == 0);
    assert(strcmp(arp[2].state, "PERM") == 0);
}

static void test_arp_spoof_hints(void)
{
    /* Two IPs sharing a MAC (one of them the default gateway): a spoof hint
     * for each, gateway flagged. */
    v1_netdiag_snapshot_t snap;
    memset(&snap, 0, sizeof snap);
    strcpy(snap.default_gw, "192.168.1.1");
    strcpy(snap.arp[0].ip, "192.168.1.1");
    strcpy(snap.arp[0].mac, "aa:aa:aa:aa:aa:aa");
    strcpy(snap.arp[1].ip, "192.168.1.50");
    strcpy(snap.arp[1].mac, "aa:aa:aa:aa:aa:aa");
    strcpy(snap.arp[2].ip, "192.168.1.60");
    strcpy(snap.arp[2].mac, "bb:bb:bb:bb:bb:bb");
    snap.n_arp = 3;

    v1_net_arp_hint_t hints[V1_NET_MAX_ARP_HINTS];
    int n = v1_netdiag_arp_spoof_hints(&snap, hints, V1_NET_MAX_ARP_HINTS);
    assert(n == 2);
    int saw_gw = 0;
    for (int i = 0; i < n; i++) {
        if (strcmp(hints[i].ip, "192.168.1.1") == 0) {
            assert(hints[i].is_gateway == 1);
            saw_gw = 1;
        } else {
            assert(strcmp(hints[i].ip, "192.168.1.50") == 0);
            assert(hints[i].is_gateway == 0);
        }
    }
    assert(saw_gw == 1);

    /* No duplicates, no hints. */
    memset(&snap, 0, sizeof snap);
    strcpy(snap.arp[0].ip, "192.168.1.1");
    strcpy(snap.arp[0].mac, "aa:aa:aa:aa:aa:aa");
    strcpy(snap.arp[1].ip, "192.168.1.2");
    strcpy(snap.arp[1].mac, "bb:bb:bb:bb:bb:bb");
    snap.n_arp = 2;
    assert(v1_netdiag_arp_spoof_hints(&snap, hints, V1_NET_MAX_ARP_HINTS) == 0);

    /* Incomplete rows (all-zero MAC) never count as a shared MAC. */
    memset(&snap, 0, sizeof snap);
    strcpy(snap.arp[0].ip, "192.168.1.1");
    strcpy(snap.arp[0].mac, "00:00:00:00:00:00");
    strcpy(snap.arp[1].ip, "192.168.1.2");
    strcpy(snap.arp[1].mac, "00:00:00:00:00:00");
    snap.n_arp = 2;
    assert(v1_netdiag_arp_spoof_hints(&snap, hints, V1_NET_MAX_ARP_HINTS) == 0);
}

static void test_live_tcp_and_export(void)
{
    /* Bind a local ephemeral TCP listener to verify OPEN and REFUSED states deterministically */
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    assert(srv >= 0);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = 0;
    assert(bind(srv, (struct sockaddr *)&sa, sizeof sa) == 0);
    assert(listen(srv, 4) == 0);
    socklen_t slen = sizeof sa;
    assert(getsockname(srv, (struct sockaddr *)&sa, &slen) == 0);
    uint16_t open_port = ntohs(sa.sin_port);

    v1_net_probe_t p;
    assert(v1_netdiag_tcp_probe("127.0.0.1", open_port, 400, &p) == 0);
    assert(p.status == V1_PROBE_OPEN);
    assert(p.reachable == 1);
    assert(p.rtt_us > 0);
    close(srv);

    /* Closed port on loopback should return REFUSED immediately */
    assert(v1_netdiag_tcp_probe("127.0.0.1", open_port, 400, &p) == 0);
    assert(p.status == V1_PROBE_REFUSED);
    assert(p.reachable == 1);

    /* Ping loopback should report reachable */
    assert(v1_netdiag_ping_probe("127.0.0.1", 400, &p) == 0);
    assert(p.is_ping == 1);
    assert(p.reachable == 1);

    /* Refresh snapshot and export to /tmp */
    v1_netdiag_snapshot_t snap;
    memset(&snap, 0, sizeof snap);
    v1_netdiag_refresh(&snap);
    snap.last_probe = p;
    assert(snap.n_ifaces >= 1); /* at least loopback */
    assert(v1_netdiag_export_card("/tmp", &snap) == 0);
    FILE *f = fopen("/tmp/netdiag.txt", "r");
    assert(f != NULL);
    char buf[256] = "";
    assert(fread(buf, 1, sizeof buf - 1, f) > 20);
    fclose(f);
    assert(strstr(buf, "Pocket Net Diagnostics") != NULL);
    unlink("/tmp/netdiag.txt");
}

/* With Wi-Fi off only the loopback is left: that is no address to show. */
static void test_primary(void)
{
    v1_netdiag_snapshot_t s;
    memset(&s, 0, sizeof s);
    s.n_ifaces = 1;
    snprintf(s.ifaces[0].name, sizeof s.ifaces[0].name, "lo");
    snprintf(s.ifaces[0].ip, sizeof s.ifaces[0].ip, "127.0.0.1");
    s.ifaces[0].up = s.ifaces[0].loopback = 1;
    v1_netdiag_pick_primary(&s);
    assert(s.primary_ip[0] == '\0' && s.primary_iface[0] == '\0');

    s.n_ifaces = 2;
    snprintf(s.ifaces[1].name, sizeof s.ifaces[1].name, "wlan0");
    snprintf(s.ifaces[1].ip, sizeof s.ifaces[1].ip, "192.168.2.7");
    v1_netdiag_pick_primary(&s);             /* there, but down */
    assert(s.primary_ip[0] == '\0');
    s.ifaces[1].up = 1;
    v1_netdiag_pick_primary(&s);
    assert(strcmp(s.primary_ip, "192.168.2.7") == 0 && strcmp(s.primary_iface, "wlan0") == 0);
}

int main(void)
{
    test_primary();
    test_host_validation();
    test_route_parser();
    test_arp_parser();
    test_arp_spoof_hints();
    test_live_tcp_and_export();
    puts("test_netdiag: OK");
    return 0;
}
