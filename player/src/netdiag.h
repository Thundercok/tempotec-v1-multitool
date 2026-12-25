#ifndef V1_NETDIAG_H
#define V1_NETDIAG_H

#include <stddef.h>
#include <stdint.h>

#define V1_NET_MAX_IFACES 8
#define V1_NET_MAX_ROUTES 12
#define V1_NET_MAX_ARP    16

typedef struct {
    char name[20];
    char ip[20];
    char mask[20];
    int  up;
    int  running;
    int  loopback;
} v1_net_iface_t;

typedef struct {
    char     iface[20];
    char     dest[20];
    char     gateway[20];
    char     mask[20];
    unsigned flags;
    int      metric;
    int      is_default;
} v1_net_route_t;

typedef struct {
    char     ip[20];
    char     mac[20];
    char     iface[20];
    char     state[12];
    unsigned flags;
} v1_net_arp_t;

typedef enum {
    V1_PROBE_IDLE = 0,
    V1_PROBE_OPEN = 1,
    V1_PROBE_REFUSED = 2,
    V1_PROBE_TIMEOUT = 3,
    V1_PROBE_UNREACH = 4,
    V1_PROBE_INVALID = 5
} v1_net_probe_status_t;

typedef struct {
    char                  host[64];
    char                  method[16]; /* "ICMP", "TCP-SYN", "TCP" */
    char                  detail[48];
    uint16_t              port;
    int                   is_ping;
    int                   reachable;
    v1_net_probe_status_t status;
    unsigned              rtt_us;
} v1_net_probe_t;

typedef struct {
    v1_net_iface_t ifaces[V1_NET_MAX_IFACES];
    int            n_ifaces;
    v1_net_route_t routes[V1_NET_MAX_ROUTES];
    int            n_routes;
    v1_net_arp_t   arp[V1_NET_MAX_ARP];
    int            n_arp;
    char           default_gw[20];
    char           primary_ip[20];     /* "" when only the machine itself answers */
    char           primary_iface[20];
    v1_net_probe_t last_probe;
} v1_netdiag_snapshot_t;

/* Strict host string check: IPv4 or clean ASCII hostname (no shell metachars). */
int v1_netdiag_valid_host(const char *host);

/* Pure parsers for Linux /proc/net/route and /proc/net/arp text. */
int v1_netdiag_parse_routes(const char *text, v1_net_route_t *out, int max_out,
                            char *default_gw_out, size_t gw_cap);
int v1_netdiag_parse_arp(const char *text, v1_net_arp_t *out, int max_out);

/* Live POSIX/Linux inspection (zero shell calls). */
int v1_netdiag_read_ifaces(v1_net_iface_t *out, int max_out);
/* Picks primary_ip and primary_iface from the interfaces read: the first one
 * that is up and leads off the machine, or "" when there is none. */
void v1_netdiag_pick_primary(v1_netdiag_snapshot_t *snap);
void v1_netdiag_refresh(v1_netdiag_snapshot_t *snap);

/* Non-blocking POSIX socket probes with strict timeout bounds (50..1500 ms). */
int v1_netdiag_tcp_probe(const char *host, uint16_t port, unsigned timeout_ms,
                         v1_net_probe_t *out);
int v1_netdiag_ping_probe(const char *host, unsigned timeout_ms,
                          v1_net_probe_t *out);

const char *v1_netdiag_probe_status_name(v1_net_probe_status_t st);

/* Export plain-text diagnostic report strictly to <card_root>/netdiag.txt. */
int v1_netdiag_export_card(const char *card_root, const v1_netdiag_snapshot_t *snap);

/* ---- ARP spoof hints (pure; reads only the ARP table already in snap) ---- */

#define V1_NET_MAX_ARP_HINTS V1_NET_MAX_ARP

typedef struct {
    char ip[20];     /* the IP whose MAC looks wrong */
    char mac[20];    /* the MAC it currently resolves to */
    int  is_gateway; /* 1 if ip == snap->default_gw */
} v1_net_arp_hint_t;

/* One MAC answering for more than one IP (classic ARP-spoof sign: an
 * attacker's NIC claims to be several hosts, often including the gateway).
 * Flags every IP that shares its MAC with at least one other IP in the
 * table. Returns the count written to out (capped at max_out). Pure: only
 * reads snap->arp/default_gw, no I/O. */
int v1_netdiag_arp_spoof_hints(const v1_netdiag_snapshot_t *snap,
                               v1_net_arp_hint_t *out, int max_out);

#endif
