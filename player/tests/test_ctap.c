/* A passkey made and used by a made-up browser: the requests as Chrome sends them, the
 * answers taken apart and their signatures checked, and the reports they travel in. */
#include <stdio.h>
#include <string.h>

#include "../src/ctap.h"
#include "../src/p256.h"
#include "../src/toolbox.h"

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

/* ---- The V1's side, made up ---- */
static ks_pk_t kept[8];
static int n_kept, asked, kind, reply = PK_YES, full, picked = 1;
static char site[80], user[80];
static int ask(int k, const char *s, const char *u) { asked++; kind = k; snprintf(site, 80, "%s", s); snprintf(user, 80, "%s", u); return reply; }
static int find(const char *s, ks_pk_t *o, int max)
{
    int n = 0;
    for (int i = 0; i < n_kept && n < max; i++)
        if (strcmp(kept[i].site, s) == 0)
            o[n++] = kept[i];
    return n;
}
static int pick(const ks_pk_t *p, int n) { (void)p; return picked < n ? picked : -1; }
static int lost;
static int known(const uint8_t *id) { (void)id; return !lost; }
static int save(const ks_pk_t *p) { if (full) return -1; kept[n_kept++] = *p; return 0; }
static void rnd(uint8_t *b, size_t n) { static uint8_t s[32] = {9}; while (n) { v1_sha256(s, 32, s); size_t m = n < 32 ? n : 32; memcpy(b, s, m); b += m; n -= m; } }
static ctap_env_t env = {ask, find, pick, known, save, rnd, {1, 2, 3}};

/* ---- A request, byte by byte ---- */
static uint8_t q[1500], a[CTAP_MSG];
static size_t qn, an;
static void raw(const void *b, size_t n) { memcpy(q + qn, b, n); qn += n; }
static void str(const char *s) { size_t n = strlen(s); q[qn++] = n < 24 ? (uint8_t)(0x60 | n) : 0x78; if (n >= 24) q[qn++] = (uint8_t)n; raw(s, n); }
static void bin(const uint8_t *b, size_t n) { q[qn++] = n < 24 ? (uint8_t)(0x40 | n) : 0x58; if (n >= 24) q[qn++] = (uint8_t)n; raw(b, n); }
static const uint8_t *id_of; static int ids;
static uint8_t hash[32] = {7, 7, 7}, uid[3] = {0xaa, 0xbb, 0xcc};
static void list(void)
{
    q[qn++] = (uint8_t)(0x80 | (ids + 1));
    static const uint8_t other[16] = {5};            /* another key's, first */
    raw("\xa2", 1), str("id"), bin(other, 16), str("type"), str("public-key");
    for (int i = 0; i < ids; i++)
        raw("\xa2", 1), str("id"), bin(id_of + i * KS_PK_ID, KS_PK_ID), str("type"), str("public-key");
}
static void go(void) { an = ctap_command(&env, q, qn, a); }
static void make(const char *rp, const char *name, int alg)
{
    qn = 0;
    raw("\x01", 1), q[qn++] = (uint8_t)(0xa0 | (5 + (ids >= 0)));
    raw("\x01", 1), bin(hash, 32);
    raw("\x02\xa2", 2), str("id"), str(rp), str("name"), str("Some Site");
    raw("\x03\xa3", 2), str("id"), bin(uid, 3), str("name"), str(name), str("displayName"), str("An Tr\xe1\xba\xa7n");
    raw("\x04\x82\xa2", 3), str("alg"), raw(alg ? "\x26" : "\x28", 1), str("type"), str("public-key");
    raw("\xa2", 1), str("alg"), raw("\x39\x01\x00", 3), str("type"), str("public-key");
    if (ids >= 0)
        raw("\x05", 1), list();
    raw("\x07\xa2", 2), str("rk"), raw("\xf5", 1), str("uv"), raw("\xf5", 1);
    go();
}
static void login(const char *rp, int up)
{
    qn = 0;
    raw("\x02", 1), q[qn++] = (uint8_t)(0xa0 | (3 + (ids >= 0)));
    raw("\x01", 1), str(rp);
    raw("\x02", 1), bin(hash, 32);
    if (ids >= 0)
        raw("\x03", 1), list();
    raw("\x05\xa1", 2), str("up"), raw(up ? "\xf5" : "\xf4", 1);
    go();
}

/* The answer: where a text key's bytes are. Enough of a reader for what we sent. */
static const uint8_t *after(const char *key, size_t kn, size_t *n)
{
    for (size_t i = 1; i + kn < an; i++)
        if (memcmp(a + i, key, kn) == 0) {
            const uint8_t *p = a + i + kn;
            *n = p[0] == 0x58 ? p[1] : p[0] & 31;
            return p + (p[0] == 0x58 ? 2 : 1);
        }
    *n = 0;
    return a;
}
static void int32(const uint8_t *d, uint8_t o[32]) { size_t n = d[1]; const uint8_t *p = d + 2; if (n == 33) p++, n--; memset(o, 0, 32); memcpy(o + 32 - n, p, n); }
static int holds(const uint8_t *der, const uint8_t *ad, size_t adn, const uint8_t x[32], const uint8_t y[32])
{
    uint8_t m[400], h[32], r[32], s[32];
    memcpy(m, ad, adn), memcpy(m + adn, hash, 32);
    v1_sha256(m, adn + 32, h);
    int32(der + 2, r), int32(der + 4 + der[3], s);
    return p256_verify(x, y, h, r, s) == 0;
}

/* ---- Reports ---- */
static uint8_t sent[80][64], ran[CTAP_MSG];
static int n_sent, cancelled;
static size_t ran_n;
static void on_send(void *c, const uint8_t r[64]) { (void)c; if (n_sent < 80) memcpy(sent[n_sent++], r, 64); }
static void on_run(void *c, const uint8_t *m, size_t n) { (void)c; memcpy(ran, m, n); ran_n = n; }
static void on_cancel(void *c) { (void)c; cancelled++; }
static chid_t h = {on_send, on_run, on_cancel, NULL, 0, 0, 0, 0, 0, {0}, 0, 0, 0, 0};
static void report(uint32_t cid, int cmd, const uint8_t *b, size_t n, size_t total, long t)
{
    uint8_t r[64] = {(uint8_t)(cid >> 24), (uint8_t)(cid >> 16), (uint8_t)(cid >> 8), (uint8_t)cid, (uint8_t)cmd};
    if (cmd & 0x80)
        r[5] = (uint8_t)(total >> 8), r[6] = (uint8_t)total, memcpy(r + 7, b, n);
    else
        memcpy(r + 5, b, n);
    chid_report(&h, r, t);
}

int main(void)
{
    static uint8_t ad1[256], x[32], y[32], id[4 * KS_PK_ID];
    size_t n = 0, adn;
    q[0] = 4, qn = 1, go();
    OK(a[0] == 0 && an > 30 && after("FIDO_2_0", 8, &n) != a && a[an - 3] == 0x19, "says what it is");

    ids = -1;
    make("google.com", "an@example.com", 1);
    OK(a[0] == 0 && asked == 1 && kind == PK_CREATE && strcmp(site, "google.com") == 0 && strcmp(user, "an@example.com") == 0, "asks, with the site and the account");
    const uint8_t *ad = after("packed\x02", 7, &adn);
    memcpy(ad1, ad, adn);
    uint8_t rp[32];
    v1_sha256((const uint8_t *)"google.com", 10, rp);
    OK(adn == 164 && memcmp(ad1, rp, 32) == 0 && ad1[32] == 0x45 && ad1[54] == 32, "for this site, by a person who was verified");
    memcpy(id, ad1 + 55, KS_PK_ID);
    memcpy(x, ad1 + 97, 32), memcpy(y, ad1 + 132, 32);
    const uint8_t *der = after("csig", 4, &n);
    OK(n >= 68 && holds(der, ad1, adn, x, y), "signed by the new key");
    OK(n_kept == 1 && strcmp(kept[0].shown, "An Tr\xe1\xba\xa7n") == 0 && memcmp(kept[0].id, id, 32) == 0, "and kept");

    ids = -1;
    login("google.com", 1);
    ad = after("\x02", 1, &adn);
    OK(a[0] == 0 && kind == PK_LOGIN, "a login without a list: it knows who");
    ad = after("public-key\x02", 11, &adn);
    der = ad + adn + 3;
    OK(adn == 37 && ad[32] == 0x05 && holds(der, ad, adn, x, y), "signed by the same key");
    OK(after("\x04\xa3" "bid", 5, &n) != a && n == 3, "with the account in it");
    ids = 1, id_of = id;
    login("google.com", 1);
    OK(a[0] == 0, "with a list that has it");
    ids = 0;
    int before = asked;
    login("google.com", 1);
    OK(a[0] == 0x2e && asked == before, "a list without ours: no, and nobody is bothered");
    ids = 1;
    login("evil.com", 1);
    OK(a[0] == 0x2e && asked == before, "ours, asked for by another site: no");
    ids = -1;
    login("evil.com", 1);
    OK(a[0] == 0x2e, "another site without a list: nothing for it");
    ids = 1, before = asked;
    login("google.com", 0);
    ad = after("public-key\x02", 11, &adn);
    OK(a[0] == 0 && asked == before && ad[32] == 0 && !holds(ad + adn + 3, ad, adn, x, y), "the quiet \"do you know it?\": yes, but with no signature that is worth anything");
    lost = 1;
    login("google.com", 0);
    OK(a[0] == 0x2e, "not one that was removed");
    lost = 0;
    make("google.com", "an@example.com", 1);
    OK(a[0] == 0x19 && n_kept == 1, "a second one for the same account: it says it has one");

    ids = -1, uid[0] = 1;
    make("google.com", "two@example.com", 1);
    login("google.com", 1);
    OK(a[0] == 0 && after("two@example.com", 15, &n) != a, "two accounts: the one that was picked");
    picked = 9;
    login("google.com", 1);
    OK(a[0] == 0x27, "none picked: no");
    reply = PK_NO, make("x.org", "a", 1);
    OK(a[0] == 0x27 && n_kept == 2, "no is no");
    reply = PK_CANCEL, login("google.com", 1);
    OK(a[0] == 0x2d, "the browser gave up");
    reply = PK_TIMEOUT, login("google.com", 1);
    OK(a[0] == 0x2f, "nobody came");
    reply = PK_YES;
    make("x.org", "a", 0);
    OK(a[0] == 0x26, "a kind of key it does not have");
    make(".dummy", "dummy", 1);
    OK(a[0] == 0 && kind == PK_TOUCH && n_kept == 2, "Chrome's \"which one?\": a press, nothing kept");
    full = 1, make("y.org", "a", 1);
    OK(a[0] == 0x28, "no room: says so");
    full = 0;
    make("a-very-long-name-that-goes-on-and-on-and-on.accounts.google.com.evil.example.org", "a", 1);
    OK(a[0] == 0x2b && n_kept == 2, "a site too long to show whole is refused, not shown cut");
    q[0] = 7, qn = 1, go();
    OK(a[0] == 0x30, "nobody wipes it over the cable");

    /* Broken requests: every cut, and noise. It must end, and never in a yes. */
    ids = 1;
    make("cut.org", "a", 1);
    static uint8_t good[1500];
    size_t gn = qn;
    memcpy(good, q, gn);
    int odd = 0;
    n_kept = 2;
    for (size_t i = 0; i < gn; i++)
        memcpy(q, good, gn), qn = i, go(), odd += a[0] == 0;
    OK(!odd && n_kept == 2, "cut anywhere: refused");
    for (int i = 0; i < 20000; i++) {
        uint8_t z[4];
        rnd(z, 4);
        memcpy(q, good, gn), qn = gn;
        q[(z[0] << 8 | z[1]) % gn] = z[2], q[1 + z[3] % 40] ^= z[1];
        n_kept = 2, go();
    }
    OK(1, "20000 bent ones: still here");

    /* The reports */
    chid_init(&h);
    uint8_t nonce[8] = {1, 2, 3, 4, 5, 6, 7, 8}, m[200];
    for (int i = 0; i < 200; i++)
        m[i] = (uint8_t)i;
    report(0xffffffff, 0x86, nonce, 8, 8, 0);
    OK(n_sent == 1 && memcmp(sent[0] + 7, nonce, 8) == 0 && sent[0][18] == 1 && sent[0][23] == 0x0c, "a channel of its own, and what it can do");
    report(1, 0x90, m, 57, 200, 0), report(1, 0, m + 57, 59, 0, 10), report(1, 1, m + 116, 59, 0, 20), report(1, 2, m + 175, 25, 0, 30);
    OK(ran_n == 200 && memcmp(ran, m, 200) == 0, "four parts, one message");
    n_sent = 0;
    chid_tick(&h, 50, 1), chid_tick(&h, 140, 1), chid_tick(&h, 150, 1), chid_tick(&h, 260, 0);
    OK(n_sent == 2 && sent[0][4] == 0xbb && sent[0][7] == 2 && sent[1][7] == 1, "every 100 ms: still here, waiting for a person");
    report(0xffffffff, 0x86, nonce, 8, 8, 270), report(2, 0x90, m, 1, 1, 280);
    OK(sent[3][4] == 0xbf && sent[3][7] == 6 && sent[3][3] == 2, "another window meanwhile: busy");
    report(1, 0x91, m, 0, 0, 290);
    OK(cancelled == 1, "cancel gets through");
    n_sent = 0;
    chid_done(&h, m, 200);
    OK(n_sent == 4 && sent[0][5] == 0 && sent[0][6] == 200 && sent[1][4] == 0 && sent[3][4] == 2 && memcmp(sent[3] + 5, m + 175, 25) == 0, "a long answer in parts");
    n_sent = 0;
    report(1, 0x90, m, 57, 200, 300), report(1, 1, m, 59, 0, 310);
    OK(n_sent == 1 && sent[0][7] == 4, "a part missing");
    report(1, 0x90, m, 57, 200, 320), chid_tick(&h, 1000, 0);
    OK(n_sent == 2 && sent[1][7] == 5, "the rest never came");
    report(9, 0x90, m, 1, 1, 1000), report(1, 0x83, m, 5, 5, 1000), report(1, 0x90, m, 57, 5000, 1000);
    OK(sent[2][7] == 0x0b && sent[3][7] == 1 && sent[4][7] == 3, "a channel it never gave, an old command, too long");
    report(1, 0x81, m, 5, 5, 1100);
    OK(sent[5][4] == 0x81 && memcmp(sent[5] + 7, m, 5) == 0, "ping");

    static char t[KS_TEXT_MAX];
    static ks_pk_t back[8];
    int tn = ks_pk_format(kept, 2, t, sizeof t);
    ks_entry_t e[2];
    OK(tn > 0 && ks_pk_parse(t, back, 8) == 2 && memcmp(back, kept, 2 * sizeof *back) == 0 && ks_parse(t, 0, e, 0, 2) == 0, "in the safe's text and back, not taken for logins");
    printf("ctap: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
