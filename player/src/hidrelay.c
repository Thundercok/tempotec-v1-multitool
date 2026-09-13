#include "hidrelay.h"

#include <stdio.h>
#include <string.h>

#ifdef PLAYER_DEVICE
#include <unistd.h>   /* usleep */
#endif

/* Hold after each report so the host registers the key. Real time only on the
 * device; on a host build the writer just records, so a sleep would only slow
 * the tests. */
static void relay_hold(unsigned us)
{
#ifdef PLAYER_DEVICE
    if (us)
        usleep(us);
#else
    (void)us;
#endif
}

/* hidctl sink: one 8-byte report -> the gadget (or the host log). Returns
 * non-zero on a write failure so hidctl_feed aborts the line and the caller
 * learns the gadget went away (host detached, node closed). */
static int relay_sink(void *ctx, const uint8_t rep[HIDCTL_REPORT_LEN])
{
    hidrelay_t *r = ctx;
    if (hidkbd_write_raw(r->kbd, rep) != 0)
        return 1;
    r->reports++;
    relay_hold(r->hold_us);
    return 0;
}

void hidrelay_init(hidrelay_t *r, hidkbd_t *kbd, const char *token, unsigned hold_us)
{
    memset(r, 0, sizeof *r);
    r->kbd = kbd;
    r->hold_us = hold_us;
    r->authed = 0;
    if (token) {
        strncpy(r->token, token, sizeof r->token - 1);
        r->token[sizeof r->token - 1] = 0;
    }
    hidctl_init(&r->ctl, relay_sink, r);
    hidctl_set_uni(&r->ctl, r->uni);   /* r->uni is HIDCTL_UNI_MAC (0) after memset */
}

int hidrelay_is_authed(const hidrelay_t *r) { return r ? r->authed : 0; }

void hidrelay_set_uni(hidrelay_t *r, hidctl_uni_t mode)
{
    r->uni = mode;
    hidctl_set_uni(&r->ctl, mode);
}

/* Length-and-bytes compare that doesn't short-circuit on the first mismatch,
 * so a wrong token leaks little through timing. Not a cryptographic MAC, but
 * adequate for a shared secret on a home network. */
static int token_eq(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    size_t n = la > lb ? la : lb;
    unsigned char d = (unsigned char)((la ^ lb) & 0xff);
    for (size_t i = 0; i < n; i++) {
        unsigned char ca = i < la ? (unsigned char)a[i] : 0;
        unsigned char cb = i < lb ? (unsigned char)b[i] : 0;
        d |= (unsigned char)(ca ^ cb);
    }
    return d == 0;
}

static void say(char *reply, size_t replen, const char *s)
{
    if (reply && replen)
        snprintf(reply, replen, "%s", s);
}

static int is_blank_or_comment(const char *p)
{
    return *p == 0 || *p == '\n' || *p == '\r' || *p == '#';
}

/* "AUTH" followed by a separator (space/tab/end)? */
static int is_auth_word(const char *p)
{
    return strncmp(p, "AUTH", 4) == 0 &&
           (p[4] == ' ' || p[4] == '\t' || p[4] == 0 || p[4] == '\n' || p[4] == '\r');
}

hidrelay_rc hidrelay_line(hidrelay_t *r, const char *line, char *reply, size_t replen)
{
    if (reply && replen)
        reply[0] = 0;
    if (!line)
        return HIDRELAY_OK;

    const char *p = line;
    while (*p == ' ' || *p == '\t')
        p++;

    if (!r->authed) {
        if (is_auth_word(p)) {
            const char *t = p + 4;
            while (*t == ' ' || *t == '\t')
                t++;
            char got[128];
            size_t gi = 0;
            while (t[gi] && t[gi] != '\n' && t[gi] != '\r' && gi < sizeof got - 1) {
                got[gi] = t[gi];
                gi++;
            }
            got[gi] = 0;
            if (gi > 0 && r->token[0] && token_eq(got, r->token)) {
                r->authed = 1;
                say(reply, replen, "OK auth\n");
                return HIDRELAY_OK;
            }
            say(reply, replen, "ERR auth\n");
            return HIDRELAY_CLOSE;   /* one attempt per connection; reconnect to retry */
        }
        /* A keepalive blank or comment before auth is harmless; don't drop it. */
        if (is_blank_or_comment(p))
            return HIDRELAY_OK;
        say(reply, replen, "ERR auth required\n");
        return HIDRELAY_CLOSE;
    }

    /* Authenticated. */
    if (is_blank_or_comment(p))
        return HIDRELAY_OK;
    if (is_auth_word(p)) {   /* a second AUTH is a no-op, not a command */
        say(reply, replen, "OK\n");
        return HIDRELAY_OK;
    }
    if (strncmp(p, "MODE", 4) == 0 && (p[4] == ' ' || p[4] == '\t')) {
        const char *m = p + 4;
        while (*m == ' ' || *m == '\t')
            m++;
        if (strncmp(m, "mac", 3) == 0) {
            hidrelay_set_uni(r, HIDCTL_UNI_MAC);
            say(reply, replen, "OK mode mac\n");
        } else if (strncmp(m, "linux", 5) == 0) {
            hidrelay_set_uni(r, HIDCTL_UNI_LINUX);
            say(reply, replen, "OK mode linux\n");
        } else {
            say(reply, replen, "ERR mode (want mac|linux)\n");
        }
        return HIDRELAY_OK;
    }

    int rc = hidctl_feed(&r->ctl, line);
    if (rc == 0) {
        say(reply, replen, "OK\n");
        return HIDRELAY_OK;
    }
    if (rc < 0) {
        char m[128];   /* room for "ERR " + hidctl's 96-byte err + "\n" */
        snprintf(m, sizeof m, "ERR %s\n", r->ctl.err[0] ? r->ctl.err : "parse");
        say(reply, replen, m);
        return HIDRELAY_OK;   /* keep the link so the controller can correct it */
    }
    /* rc > 0: the sink failed, i.e. a write to the gadget failed. */
    say(reply, replen, "ERR write\n");
    return HIDRELAY_CLOSE;
}

void hidrelay_release(hidrelay_t *r)
{
    uint8_t zero[HIDCTL_REPORT_LEN] = {0};
    (void)hidkbd_write_raw(r->kbd, zero);
}

void hidrelay_reset(hidrelay_t *r)
{
    r->authed = 0;
    hidctl_init(&r->ctl, relay_sink, r);   /* keeps kbd, token, hold_us */
    hidctl_set_uni(&r->ctl, r->uni);       /* keep the chosen Unicode method */
}
