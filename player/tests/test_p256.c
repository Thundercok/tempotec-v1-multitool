/* P-256 against RFC 6979's own numbers, and against itself on many keys. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/p256.h"
#include "../src/toolbox.h"

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static void hex(const char *h, uint8_t *b) { for (int i = 0; i < 32; i++) { unsigned v; sscanf(h + 2 * i, "%2x", &v); b[i] = (uint8_t)v; } }
static int is(const uint8_t *b, const char *h) { uint8_t w[32]; hex(h, w); return memcmp(b, w, 32) == 0; }

int main(int argc, char **argv)
{
    uint8_t k[32], x[32], y[32], h[32], r[32], s[32], d[72];
    if (argc == 3) {                   /* key and hash in hex: x y r s, to be checked by another program */
        hex(argv[1], k), hex(argv[2], h);
        if (p256_public(k, x, y) != 0)
            return 1;
        p256_sign(k, h, r, s);
        const uint8_t *const o[] = {x, y, r, s};
        for (int i = 0; i < 4; i++, puts(""))
            for (int j = 0; j < 32; j++)
                printf("%02x", o[i][j]);
        return 0;
    }
    hex("C9AFA9D845BA75166B5C215767B1D6934E50C3DB36E89B127B8A622B120F6721", k);
    OK(p256_public(k, x, y) == 0 && is(x, "60FED4BA255A9D31C961EB74C6356D68C049B8923B61FA6CE669622E60F29FB6") &&
       is(y, "7903FE1008B8BC99A41AE9E95628BC64F2F1B20C2D7E9F5177A3C294D4462299"), "the public key");
    v1_sha256((const uint8_t *)"sample", 6, h);
    p256_sign(k, h, r, s);
    OK(is(r, "EFD48B2AACB6A8FD1140DD9CD45E81D69D2C877B56AAF991C34D0EA84EAF3716") &&
       is(s, "F7CB1C942D657C41D436C7A1B6E29F65F3E900DBB9AFF4064DC4AB2F843ACDA8"), "\"sample\"");
    v1_sha256((const uint8_t *)"test", 4, h);
    p256_sign(k, h, r, s);
    OK(is(r, "F1ABB023518351CD71D881567B1EA663ED3EFCF6C5132B354F28D3B0B7D38367") &&
       is(s, "019F4113742A2B14BD25926B49C649155F267E60D3814B4C0CC84250E46F0083"), "\"test\"");
    OK(p256_verify(x, y, h, r, s) == 0, "verified");
    OK(p256_der(r, s, d) == 71 && d[0] == 0x30 && d[1] == 69 && d[3] == 33 && d[4] == 0 && d[38] == 32 && d[39] == 1, "DER: a 0 before a high bit");
    int bad = 0, taken = 0;
    for (int i = 0; i < 40; i++) {
        uint8_t in[4] = {(uint8_t)i, 1, 2, 3};
        v1_sha256(in, 4, k);
        v1_sha256(k, 32, h);
        bad += p256_public(k, x, y) != 0;
        p256_sign(k, h, r, s);
        bad += p256_verify(x, y, h, r, s) != 0;
        h[i % 32] ^= 1;
        taken += p256_verify(x, y, h, r, s) == 0;
    }
    OK(!bad, "40 keys: every signature holds");
    OK(!taken, "none holds for another message");
    memset(k, 0, 32);
    OK(p256_public(k, x, y) != 0, "0 is no key");
    memset(k, 0xff, 32);
    OK(p256_public(k, x, y) != 0, "nor one beyond the order");
    memset(k, 0, 32), k[31] = 1;
    OK(p256_public(k, x, y) == 0 && is(x, "6B17D1F2E12C4247F8BCE6E563A440F277037D812DEB33A0F4A13945D898C296"), "1: the base point");
    printf("p256: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
