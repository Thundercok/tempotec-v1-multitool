/* Joined a network: ask for an address, once. Network gone: let go of it. */
#include "../src/netaddr.h"

#include <stdio.h>

int main(void)
{
    static const struct { int joined, has, asking; na_do_t want; const char *what; } t[] = {
        {0, 0, 0, NA_NOTHING, "no network"},
        {1, 0, 0, NA_ASK, "joined, no address: ask"},
        {1, 0, 1, NA_NOTHING, "already asking"},
        {1, 1, 1, NA_NOTHING, "has one, udhcpc keeps it"},
        {1, 1, 0, NA_NOTHING, "one set by hand is left alone"},
        {0, 1, 1, NA_DROP, "network gone: the old address goes"},
        {0, 0, 1, NA_DROP, "gone while asking: stop asking"}};
    int bad = 0;
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++)
        if (netaddr_step(t[i].joined, t[i].has, t[i].asking) != t[i].want) {
            printf("FAIL %s\n", t[i].what);
            bad++;
        }
    printf("netaddr: %d failed\n", bad);
    return bad != 0;
}
