/* The safe against published test vectors, and the logins: read, typed, kept. */
#include <stdio.h>
#include <string.h>

#include "../src/keysafe.h"

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static int hex_is(const uint8_t *b, size_t n, const char *hex)
{
    char h[3];
    for (size_t i = 0; i < n; i++) {
        snprintf(h, sizeof h, "%02x", b[i]);
        if (memcmp(h, hex + 2 * i, 2) != 0)
            return 0;
    }
    return 1;
}

static char typed[256];
static int stop_after = -1;
static int emit(void *ctx, const ducky_event_t *ev)
{
    hid_report_t r;
    size_t n = strlen(typed);
    (void)ctx;
    if (stop_after >= 0 && (int)n >= stop_after)
        return 7;
    char c = '?';
    if (ev->kind == DUCKY_EV_DELAY)
        c = '~';
    else if (ducky_key_report("TAB", &r) == 0 && memcmp(&r, &ev->rep, sizeof r) == 0)
        c = '>';
    else if (ducky_key_report("ENTER", &r) == 0 && memcmp(&r, &ev->rep, sizeof r) == 0)
        c = '$';
    else
        for (int i = 0x20; i < 0x7f; i++)
            if (ducky_char_report((unsigned char)i, &r) == 0 && memcmp(&r, &ev->rep, sizeof r) == 0)
                c = (char)i;
    typed[n] = c;
    typed[n + 1] = 0;
    return 0;
}
static const char *type(const ks_entry_t *e, int step, int code)
{
    typed[0] = 0;
    return ks_type(e, step, code, emit, NULL) == 0 ? typed : "(refused)";
}

int main(void)
{
    uint8_t out[64], key[32], nonce[12] = {0, 0, 0, 0, 0, 0, 0, 0x4a};
    /* RFC 4231, case 2 */
    ks_hmac((const uint8_t *)"Jefe", 4, (const uint8_t *)"what do ya want for nothing?", 28, NULL, 0, out);
    OK(hex_is(out, 32, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"), "HMAC-SHA256");
    /* RFC 7914, section 11 */
    ks_pbkdf2("passwd", (const uint8_t *)"salt", 4, 1, out, 64);
    OK(hex_is(out, 64, "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc"
                       "49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783"), "PBKDF2");
    uint8_t salt[16];                  /* 12000 rounds, as Python's hashlib has it */
    for (int i = 0; i < 16; i++)
        salt[i] = (uint8_t)i;
    ks_pbkdf2("N> +P-", salt, 16, 12000, out, 64);
    OK(hex_is(out, 64, "d5cefdb9d4dac151537abdf6fee4718dcd53fb448202f8f8f34f3930de06fbb0"
                       "6a000411bc4d3188a5be0bf8ab025efe4174a60b66cabd8d6061e7fc4683f888"), "PBKDF2, many rounds");
    /* RFC 8439, 2.4.2 */
    for (int i = 0; i < 32; i++)
        key[i] = (uint8_t)i;
    char sun[] = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.";
    ks_chacha20(key, 1, nonce, (uint8_t *)sun, 114);
    OK(hex_is((uint8_t *)sun, 32, "6e2e359a2568f98041ba0728dd0d6981e97e7aec1d4360c20a27afccfd9fae0b") &&
       hex_is((uint8_t *)sun + 112, 2, "874d"), "ChaCha20");

    static ks_entry_t e[KS_MAX];
    int n = ks_parse("# my logins\n"
                     "Lab | an | s3|cret! | JBSWY3DPEHPK3PXP | ssh an@lab{enter};{pass}{enter};{wait}{code}{enter}\n"
                     "Mail\tme@example.com\tp w\tJBSWY3DPEHPK3PXP\n"
                     "Door |  | 1234\r\n"
                     "\n   \njust a line\n"
                     "Site | bob | pw |", 0, e, 0, KS_MAX);
    OK(n == 4, "four logins, the rest is not one");
    OK(strcmp(e[0].pass, "s3|cret!") == 0, "a | inside a password stays");
    OK(ks_steps(&e[0]) == 3 && strcmp(type(&e[0], 0, 5), "ssh an@lab$") == 0, "step 1: the command");
    OK(strcmp(type(&e[0], 1, 5), "s3|cret!$") == 0, "step 2: the password");
    OK(strcmp(type(&e[0], 2, 42), "~000042$") == 0 && ks_needs_code(&e[0], 2) && !ks_needs_code(&e[0], 1), "step 3: the code, six digits");
    OK(ks_steps(&e[1]) == 2 && strcmp(type(&e[1], 0, 5), "me@example.com>p w$") == 0 && strcmp(type(&e[1], 1, 123456), "123456$") == 0, "no steps given: a web page's order");
    OK(ks_steps(&e[2]) == 1 && strcmp(type(&e[2], 0, -1), "1234$") == 0, "a password alone");
    OK(strcmp(type(&e[1], 1, -1), "(refused)") == 0, "no clock, no code: nothing typed");
    char w[40];
    ks_step_name(&e[1], 0, w, sizeof w);
    OK(strcmp(w, "User and password") == 0, "a step has a name");
    ks_step_name(&e[0], 0, w, sizeof w);
    OK(strcmp(w, "ssh an@lab") == 0, "a command is its own");

    ks_entry_t bad = e[2];
    snprintf(bad.pass, sizeof bad.pass, "abc\xc4\x91");
    OK(strcmp(type(&bad, 0, 0), "(refused)") == 0 && !typed[0], "a letter without a key: not even half of it");
    snprintf(bad.steps, sizeof bad.steps, "x{nope}");
    OK(strcmp(type(&bad, 0, 0), "(refused)") == 0 && !typed[0], "nor an unknown {word}");
    typed[0] = 0;
    stop_after = 3;
    OK(ks_type(&e[1], 0, 0, emit, NULL) != 0 && strlen(typed) == 3, "the cable goes: it stops");
    stop_after = -1;
    OK(ks_parse("GitHub | JBSWY3DPEHPK3PXP | GitHub\n", 1, e, 4, KS_MAX) == 1 && strcmp(type(&e[4], 0, 7), "000007") == 0,
       "vault.txt: the code alone, no Enter");

    static char text[KS_TEXT_MAX], back[KS_TEXT_MAX];
    static uint8_t safe[KS_TEXT_MAX + KS_OVER];
    uint8_t rnd[28];
    for (int i = 0; i < 28; i++)
        rnd[i] = (uint8_t)(i * 7);
    int tn = ks_format(e, 5, text, sizeof text);
    size_t sn = ks_seal(text, (size_t)tn, "N> +P-", 10, rnd, safe);
    OK(tn > 0 && sn == (size_t)tn + KS_OVER && !memchr(safe + 8, 'L', 0), "sealed");
    int leak = 0;
    for (size_t i = 0; i + 8 < sn; i++)
        leak |= memcmp(safe + i, "s3|cret!", 8) == 0;
    OK(!leak, "no password in it to read");
    OK(ks_open(safe, sn, "N> +P-", back, sizeof back) == tn && strcmp(text, back) == 0, "opened by its knock");
    static ks_entry_t e2[KS_MAX];
    OK(ks_parse(back, 0, e2, 0, KS_MAX) == 5 && memcmp(e, e2, 5 * sizeof *e) == 0, "every login as it was");
    OK(ks_open(safe, sn, "N>+P-", back, sizeof back) == -1, "the same keys without the pause: no");
    safe[60] ^= 1;
    OK(ks_open(safe, sn, "N> +P-", back, sizeof back) == -1, "one bit changed: no");
    safe[60] ^= 1;
    OK(ks_open(safe, 40, "N> +P-", back, sizeof back) == -1 && ks_open(safe, sn, "N> +P-", back, 10) == -1, "cut short, or no room: no");
    OK(ks_wait_s(3) == 0 && ks_wait_s(4) == 30 && ks_wait_s(6) == 120 && ks_wait_s(50) == 3600, "wrong knocks cost more and more time");
    printf("keysafe: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
