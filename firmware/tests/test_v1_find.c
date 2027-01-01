/* Host check of v1-find's reply parser. The live mDNS ask is not run here. */
#include <stdio.h>
#include <string.h>

int v1_find_parse(const unsigned char *pkt, size_t len, char *ip, size_t cap);

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    fails += !ok;
}

int main(void)
{
    /* Header: 0 questions, 1 answer. Name pointer to offset 12, A 192.168.1.20 */
    unsigned char pkt[] = {
        0x00, 0x00, 0x84, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00,
        0x03, 'M', 'a', 'c', 0x05, 'l', 'o', 'c', 'a', 'l', 0x00,
        0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x78,
        0x00, 0x04, 192, 168, 1, 20
    };
    unsigned char empty[] = {
        0x00, 0x00, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00
    };
    char ip[16];

    check(v1_find_parse(pkt, sizeof pkt, ip, sizeof ip) == 0 &&
              strcmp(ip, "192.168.1.20") == 0,
          "A record read from a short reply");
    check(v1_find_parse(empty, sizeof empty, ip, sizeof ip) != 0,
          "a reply with no answer is refused");
    check(v1_find_parse(pkt, 10, ip, sizeof ip) != 0, "a short packet is refused");
    printf("%s: %d failed\n", fails ? "FAIL" : "OK", fails);
    return fails ? 1 : 0;
}
