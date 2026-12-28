/* The V1's own address on the Wi-Fi. wpa_supplicant only joins a network; this asks
 * it for an address (busybox udhcpc, which then keeps the lease), and lets go of it
 * when the network is gone. Without it nothing on the V1 is on the network: not the
 * listen link, Throw to TV, Wake a PC or a script. */
#ifndef PLAYER_NETADDR_H
#define PLAYER_NETADDR_H

typedef enum { NA_NOTHING, NA_ASK, NA_DROP } na_do_t;
/* What to do: joined (the link is up), has (an address), asking (udhcpc runs). */
na_do_t netaddr_step(int joined, int has, int asking);
void netaddr_tick(long now_ms);        /* call often; looks every 3 s */
int netaddr_get(char *out, unsigned cap);        /* "192.168.1.5"; -1: none */

#endif
