#include "usbkey.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "keysafe.h"                   /* ks_wipe: what is typed may be a password */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
/* under mu */
static uk_state_t state;
static int want, have, sent;           /* UK_KEYBOARD or UK_KEY, 0 none */
static int (*key_start)(void);
static void (*key_stop)(void);
static char why[96];
static ducky_event_t ev[UK_EVENTS];
static int n_ev;

static long left_at = -1;              /* the page was left; -1: it is open, or long gone */

uk_state_t uk_state(void)
{
    pthread_mutex_lock(&mu);
    uk_state_t s = state == UK_READY && want && have != want ? UK_STARTING : state;
    pthread_mutex_unlock(&mu);
    return s;
}

void uk_hooks(int (*start)(void), void (*stop)(void))
{
    pthread_mutex_lock(&mu);
    key_start = start;
    key_stop = stop;
    pthread_mutex_unlock(&mu);
}

const char *uk_why(void)
{
    static char out[96];
    pthread_mutex_lock(&mu);
    memcpy(out, why, sizeof out);
    pthread_mutex_unlock(&mu);
    return out;
}

void uk_clear(void)
{
    pthread_mutex_lock(&mu);
    if (state != UK_TYPING) {
        ks_wipe(ev, sizeof ev);
        n_ev = 0;
    }
    pthread_mutex_unlock(&mu);
}

int uk_add(void *ctx, const ducky_event_t *e)
{
    (void)ctx;
    int rc = -1;
    pthread_mutex_lock(&mu);
    if (state != UK_TYPING && n_ev < UK_EVENTS) {
        ev[n_ev++] = *e;
        rc = 0;
    }
    pthread_mutex_unlock(&mu);
    return rc;
}

int uk_sent(void) { return sent; }

#ifdef PLAYER_DEVICE
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "hidkbd.h"
#include "proc.h"

#ifndef UK_LOG
#define UK_LOG "/tmp/v1-hid.log"
#endif
#define GAP_US 15000
static int worker;                     /* under mu */

static const char *tool(void)
{
    const char *p = getenv("PLAYER_HID");
    if (p && *p)
        return p;
    return access("/usr/data/bin/v1-hid", X_OK) == 0 ? "/usr/data/bin/v1-hid" : "/usr/bin/v1-hid";
}

static int script(const char *what)
{
    char c[256];
    snprintf(c, sizeof c, "sh '%s' %s --detached >" UK_LOG " 2>&1 </dev/null", tool(), what);
    int st = proc_system(c);
    if (st != -1 && WIFEXITED(st) && WEXITSTATUS(st) == 0)
        return 0;
    char l[96] = "", last[96] = "The USB port did not switch";
    FILE *f = fopen(UK_LOG, "r");
    while (f && fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = '\0';
        if (l[0])
            memcpy(last, l, sizeof last);
    }
    if (f)
        fclose(f);
    pthread_mutex_lock(&mu);
    memcpy(why, last, sizeof why);
    pthread_mutex_unlock(&mu);
    return -1;
}

static int type_all(void)
{
    hidkbd_t *k = hidkbd_open(getenv("PLAYER_HIDG"));
    int rc = k ? 0 : -1;
    for (int i = 0; rc == 0 && i < n_ev; i++) {      /* ours alone while UK_TYPING */
        if (ev[i].kind == DUCKY_EV_DELAY) {
            usleep(ev[i].ms * 1000);
            continue;
        }
        rc = hidkbd_press(k, &ev[i].rep);
        usleep(GAP_US);
    }
    if (k)
        hidkbd_close(k);
    return rc;
}

/* Until what is wanted and what is there agree. */
static void *work(void *arg)
{
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&mu);
        uk_state_t s = state;
        int w = want, was = have;
        int (*start)(void) = key_start;
        void (*halt)(void) = key_stop;
        if (s == UK_TYPING) {
            /* go on below */
        } else if (w && (s == UK_OFF || (s == UK_READY && have != w))) {
            state = s = UK_STARTING;
        } else if (!w && s == UK_READY) {
            state = s = UK_STOPPING;
        } else {
            worker = 0;
            pthread_mutex_unlock(&mu);
            return NULL;
        }
        pthread_mutex_unlock(&mu);
        if (s != UK_TYPING && was == UK_KEY && halt)
            halt();                    /* the port is let go of before it changes */
        int rc = s == UK_TYPING ? type_all() : script(s != UK_STARTING ? "off" : w == UK_KEY ? "key" : "on");
        int bad = rc == 0 && s == UK_STARTING && w == UK_KEY && start && start() != 0;
        pthread_mutex_lock(&mu);
        if (s == UK_TYPING) {
            sent += rc == 0 ? n_ev : 0;
            if (rc != 0)
                snprintf(why, sizeof why, "The computer did not take the keys");
            ks_wipe(ev, sizeof ev);
            n_ev = 0;
            state = rc == 0 ? UK_READY : UK_FAILED;
        } else if (s == UK_STARTING) {
            have = rc == 0 && !bad ? w : 0;
            if (bad)
                snprintf(why, sizeof why, "The key does not answer");
            state = have ? UK_READY : UK_FAILED;
        } else {
            have = 0;
            state = UK_OFF;
        }
        pthread_mutex_unlock(&mu);
    }
}

/* Under mu. */
static void kick(void)
{
    pthread_t t;
    if (!worker && pthread_create(&t, NULL, work, NULL) == 0) {
        pthread_detach(t);
        worker = 1;
    }
}
#else
static void kick(void)
{
    if (state == UK_TYPING) {
        sent += n_ev;
        ks_wipe(ev, sizeof ev);
        n_ev = 0;
        state = UK_READY;
    }
    have = want;
    if (state != UK_FAILED)
        state = want ? UK_READY : UK_OFF;
}

void uk_sim(uk_state_t s)
{
    pthread_mutex_lock(&mu);
    state = s;
    snprintf(why, sizeof why, "the USB controller did not bind");
    pthread_mutex_unlock(&mu);
}
#endif

static void set_want(int kind)
{
    pthread_mutex_lock(&mu);
    want = kind;
    if (state == UK_FAILED)
        state = UK_OFF;                /* tried again, or let go of */
    kick();
    pthread_mutex_unlock(&mu);
}

void uk_want(int kind)
{
    if (kind) {
        left_at = -1;
        set_want(kind);
    } else if (left_at < 0) {
        left_at = 0;                   /* uk_tick() gives it the time */
    }
}

void uk_drop(void)
{
    left_at = -1;
    set_want(0);
}

int uk_send(void)
{
    pthread_mutex_lock(&mu);
    int ok = state == UK_READY && have == UK_KEYBOARD && want == have && n_ev > 0;
    if (ok) {
        state = UK_TYPING;
        kick();
    }
    pthread_mutex_unlock(&mu);
    return ok ? 0 : -1;
}

int uk_tick(long now)
{
    static uk_state_t was;
    if (left_at == 0)
        left_at = now ? now : 1;
    if (left_at > 0 && now - left_at >= UK_LINGER_MS) {
        left_at = -1;
        set_want(0);
    }
    uk_state_t s = uk_state();
    int changed = s != was;
    was = s;
    return changed;
}
