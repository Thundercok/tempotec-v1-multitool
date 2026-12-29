#include "passkey.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "gfx.h"
#include "safe_ui.h"
#include "settings.h"
#include "ui_parts.h"
#include "ui_theme.h"
#include "usbdac.h"
#include "usbkey.h"

#ifndef PK_DEV
#define PK_DEV "/dev/hidg0"
#endif
#define SAVE_MS 60000L

static long clock_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* ---- What a command wants from the page. One at a time. ---- */

enum { W_NONE, W_ASK, W_FIND, W_KNOWN, W_PICK, W_SAVE };
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t moved = PTHREAD_COND_INITIALIZER;
static struct {                        /* all under mu */
    int what, seen, done, rc;
    unsigned nr;                       /* a new one each time */
    int kind, max;
    char site[64], user[64];
    ks_pk_t *out;
    ks_pk_t one[KS_PK_MAX];            /* to pick from, or [0] to save */
    int n;
} w;
static int gone;                       /* the browser gave up, or the cable goes */

/* mu is held, w is filled in. Waits for the page. */
static int wait_page(int what, long ms)
{
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += ms / 1000;
    w.what = what;
    w.seen = w.done = 0;
    w.rc = -1;
    w.nr++;
    int asks = what == W_ASK || what == W_PICK, late = 0;
    while (!w.done && !late && !(asks && gone))
        late = pthread_cond_timedwait(&moved, &mu, &t) == ETIMEDOUT;
    int rc = w.done ? w.rc : what == W_ASK ? (late ? PK_TIMEOUT : PK_CANCEL) : what == W_FIND ? 0 : what == W_KNOWN ? 1 : -1;
    w.what = W_NONE;
    ks_wipe(w.one, sizeof w.one);
    w.out = NULL;
    return rc;
}

static int on_ask(int kind, const char *site, const char *user)
{
    pthread_mutex_lock(&mu);
    w.kind = kind;
    snprintf(w.site, sizeof w.site, "%s", site);
    snprintf(w.user, sizeof w.user, "%s", user);
    int rc = wait_page(W_ASK, PK_ASK_MS);
    pthread_mutex_unlock(&mu);
    return rc;
}

static int on_find(const char *site, ks_pk_t *out, int max)
{
    pthread_mutex_lock(&mu);
    snprintf(w.site, sizeof w.site, "%s", site);
    w.out = out;
    w.max = max;
    int rc = wait_page(W_FIND, 5000);
    pthread_mutex_unlock(&mu);
    return rc;
}

static int on_known(const uint8_t id[KS_PK_ID])
{
    pthread_mutex_lock(&mu);
    memcpy(w.one[0].id, id, KS_PK_ID);
    int rc = wait_page(W_KNOWN, 2000);
    pthread_mutex_unlock(&mu);
    return rc;
}

static int on_pick(const ks_pk_t *p, int n)
{
    pthread_mutex_lock(&mu);
    memcpy(w.one, p, (size_t)n * sizeof *p);
    w.n = n;
    int rc = wait_page(W_PICK, PK_ASK_MS);
    pthread_mutex_unlock(&mu);
    return rc;
}

static int on_save(const ks_pk_t *p)
{
    pthread_mutex_lock(&mu);
    w.one[0] = *p;
    int rc = wait_page(W_SAVE, SAVE_MS);
    pthread_mutex_unlock(&mu);
    return rc;
}

static void on_random(uint8_t *b, size_t n)
{
    int fd = open("/dev/urandom", O_RDONLY);
    while (n) {                        /* a key from anything less must never be made */
        ssize_t k = fd >= 0 ? read(fd, b, n) : -1;
        if (k > 0) {
            b += k, n -= (size_t)k;
        } else if (fd < 0) {
            usleep(10000);
            fd = open("/dev/urandom", O_RDONLY);
        }
    }
    close(fd);
}

static ctap_env_t env = {on_ask, on_find, on_pick, on_known, on_save, on_random, {0}};

/* This V1's own secret, made once. It opens nothing: it only marks the ids. */
static int own_secret(void)
{
    char p[320];
    static int have;
    if (have)
        return 0;
    settings_path(p, sizeof p, "passkey_id");
    int fd = open(p, O_RDONLY);
    if (fd >= 0)
        have = read(fd, env.device, 32) == 32, close(fd);
    if (have)
        return 0;
    on_random(env.device, 32);
    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0)
        return -1;
    have = write(fd, env.device, 32) == 32 && fsync(fd) == 0;
    if (close(fd) != 0)
        have = 0;
    return have ? 0 : -1;
}

/* ---- The command thread ---- */

static uint8_t cmd[CTAP_MSG], reply[CTAP_MSG];
static size_t n_cmd, n_reply;
static enum { C_IDLE, C_WORK, C_DONE } cstate;       /* under mu */

static void *command(void *arg)
{
    (void)arg;
    size_t n = ctap_command(&env, cmd, n_cmd, reply);
    pthread_mutex_lock(&mu);
    n_reply = n;
    cstate = C_DONE;
    pthread_cond_broadcast(&moved);
    pthread_mutex_unlock(&mu);
    return NULL;
}

static int begin(const uint8_t *b, size_t n)
{
    pthread_t t;
    pthread_mutex_lock(&mu);
    int ok = cstate == C_IDLE;
    if (ok) {
        memcpy(cmd, b, n);
        n_cmd = n;
        gone = 0;
        cstate = C_WORK;
        if (pthread_create(&t, NULL, command, NULL) == 0)
            pthread_detach(t);
        else
            ok = 0, cstate = C_IDLE;
    }
    pthread_mutex_unlock(&mu);
    return ok ? 0 : -1;
}

static void give_up(void)
{
    pthread_mutex_lock(&mu);
    gone = 1;
    pthread_cond_broadcast(&moved);
    pthread_mutex_unlock(&mu);
}

void passkey_sim(const uint8_t *b, size_t n) { (void)own_secret(); (void)begin(b, n); }

static int take(uint8_t *out, size_t *n)
{
    pthread_mutex_lock(&mu);
    int ok = cstate == C_DONE;
    if (ok) {
        memcpy(out, reply, n_reply);
        *n = n_reply;
        cstate = C_IDLE;
    }
    pthread_mutex_unlock(&mu);
    return ok;
}

int passkey_sim_answer(uint8_t *out, size_t *n) { return take(out, n); }

/* ---- The cable ---- */

static pthread_t server;
static int serving, dev = -1;
static volatile int stop;

static void hid_send(void *ctx, const uint8_t r[64])
{
    (void)ctx;
    for (int i = 0; i < 300 && !stop; i++) {         /* the last one may still wait for the computer */
        if (write(dev, r, 64) == 64 || errno != EAGAIN)
            return;
        usleep(1000);
    }
}

static chid_t hid;
static void hid_run(void *ctx, const uint8_t *m, size_t n)
{
    static const uint8_t other = 0x7f;               /* "something else went wrong" */
    (void)ctx;
    if (begin(m, n) != 0)
        chid_done(&hid, &other, 1);
}
static void hid_cancel(void *ctx) { (void)ctx; give_up(); }

static void *serve(void *arg)
{
    (void)arg;
    static uint8_t r[64], out[CTAP_MSG];
    size_t n;
    while (!stop) {
        struct pollfd p = {dev, POLLIN, 0};
        if (poll(&p, 1, 20) < 0 || (p.revents & (POLLERR | POLLHUP)))
            usleep(20000);
        for (int i = 0; i < 40 && read(dev, r, sizeof r) == (ssize_t)sizeof r; i++)
            chid_report(&hid, r, clock_ms());
        if (take(out, &n))
            chid_done(&hid, out, n);
        pthread_mutex_lock(&mu);
        int person = w.what == W_ASK || w.what == W_PICK;
        pthread_mutex_unlock(&mu);
        chid_tick(&hid, clock_ms(), person);
    }
    return NULL;
}

/* From usbkey's thread: the port is a key now, or will not be one any longer. */
static int serve_start(void)
{
    const char *d = getenv("PLAYER_HIDG");
    if (own_secret() != 0)
        return -1;
    dev = open(d && *d ? d : PK_DEV, O_RDWR | O_NONBLOCK);
    if (dev < 0)
        return -1;
    memset(&hid, 0, sizeof hid);
    hid.send = hid_send;
    hid.run = hid_run;
    hid.cancel = hid_cancel;
    chid_init(&hid);
    stop = 0;
    serving = pthread_create(&server, NULL, serve, NULL) == 0;
    if (!serving)
        close(dev), dev = -1;
    return serving ? 0 : -1;
}

static void serve_stop(void)
{
    uint8_t out[CTAP_MSG];
    size_t n;
    if (!serving)
        return;
    stop = 1;
    give_up();
    pthread_join(server, NULL);
    close(dev);
    dev = -1;
    serving = 0;
    for (int i = 0; i < 200; i++) {                  /* an answer nobody waits for any more */
        pthread_mutex_lock(&mu);
        int idle = cstate == C_IDLE;
        pthread_mutex_unlock(&mu);
        if (idle || take(out, &n))
            break;
        usleep(10000);
    }
}

/* ---- The page ---- */

static int cur, pick, saving;
static unsigned nr;                    /* the question on the page */
static int asked;                      /* one is there: W_ASK or W_PICK */
static int kind, pick_n;
static char site[64], user[64], say[80];
static ks_pk_t choice[KS_PK_MAX];
static long came, now;

int passkey_asked(void) { return asked; }
int passkey_count(void) { return safeui_pk_count(); }

const char *passkey_say(void)
{
    static char out[80];
    if (!say[0])
        return NULL;
    memcpy(out, say, sizeof out);
    say[0] = '\0';
    return out;
}

const char *passkey_cursor_name(void)
{
    const ks_pk_t *p = safeui_pk_get(cur);
    return asked ? site : p ? p->site : "";
}

static void knock(void)
{
    static const ks_entry_t none;
    if (safeui_open() || safeui_busy())
        return;
    if (safeui_exists())
        safeui_ask();
    else
        safeui_set(&none, 0);
}

void passkey_open(void)
{
    uk_hooks(serve_start, serve_stop);
    uk_want(UK_KEY);
    safeui_title("PASSKEY", "");
    cur = 0;
    knock();
}

static void answer(int rc)
{
    pthread_mutex_lock(&mu);
    if (w.nr == nr && w.what != W_NONE) {
        w.rc = rc;
        w.done = 1;
        pthread_cond_broadcast(&moved);
    }
    pthread_mutex_unlock(&mu);
    asked = 0;
    ks_wipe(choice, sizeof choice);
}

int passkey_action(action_t a, long at, int repeats)
{
    if (safeui_busy()) {
        if (!safeui_action(a, at, repeats))
            return 0;
        if (asked)
            answer(PK_NO);
        return 1;
    }
    if (asked == W_ASK) {
        if (a == ACT_BACK)
            answer(PK_NO);
        else if (a == ACT_PLAYPAUSE && !repeats && at - came >= PK_DEAF_MS)
            answer(PK_YES);
        return 0;
    }
    if (asked == W_PICK) {
        if (a == ACT_BACK)
            answer(-1);
        else if (a == ACT_NEXT || a == ACT_PREV)
            pick = (pick + (a == ACT_NEXT ? 1 : pick_n - 1)) % pick_n;
        else if (a == ACT_PLAYPAUSE && !repeats)
            answer(pick);
        return 0;
    }
    int n = safeui_pk_count();
    if (a == ACT_BACK)
        return 1;
    if (!safeui_open())
        knock();
    else if (n && (a == ACT_NEXT || a == ACT_PREV))
        cur = (cur + (a == ACT_NEXT ? 1 : n - 1)) % n;
    else if (a == ACT_PLAYPAUSE && uk_state() == UK_FAILED)
        uk_want(UK_KEY);
    return 0;
}

void passkey_remove(void)
{
    if (safeui_pk_remove(cur) != 0)
        snprintf(say, sizeof say, "Not now, try again");
    if (cur >= safeui_pk_count())
        cur = 0;
}

int passkey_tick(long now_ms, int page)
{
    static int open_was, count_was, link_was;
    static long looked;
    int d = 0;
    now = now_ms;
    pthread_mutex_lock(&mu);
    if (asked && (w.nr != nr || w.what != asked)) {  /* the browser gave up, or it took too long */
        asked = 0;
        ks_wipe(choice, sizeof choice);
        snprintf(say, sizeof say, "The computer no longer asks");
        d = 1;
    }
    if (w.what != W_NONE && !w.seen) {
        w.seen = 1;
        nr = w.nr;
        if (w.what == W_ASK) {
            asked = W_ASK;
            kind = w.kind;
            snprintf(site, sizeof site, "%s", w.site);
            snprintf(user, sizeof user, "%s", w.user);
            came = now_ms;
            d = 2;
        } else if (w.what == W_PICK) {
            asked = W_PICK;
            pick = 0;
            pick_n = w.n;
            memcpy(choice, w.one, sizeof choice);
            d = 2;
        } else if (w.what == W_FIND) {
            int n = 0;
            const ks_pk_t *p;
            for (int i = 0; (p = safeui_pk_get(i)) != NULL && n < w.max; i++)
                if (strcmp(p->site, w.site) == 0)
                    w.out[n++] = *p;
            w.rc = n;
            w.done = 1;
        } else if (w.what == W_KNOWN) {      /* locked: it may be, the knock will tell */
            const ks_pk_t *p;
            w.rc = !safeui_open();
            for (int i = 0; (p = safeui_pk_get(i)) != NULL; i++)
                w.rc |= memcmp(p->id, w.one[0].id, KS_PK_ID) == 0;
            w.done = 1;
        } else {
            saving = safeui_pk_add(&w.one[0]) == 0;
            w.done = !saving;          /* rc is -1 */
        }
        pthread_cond_broadcast(&moved);
    }
    if (saving && safeui_saved() != 1) {
        saving = 0;
        if (w.what == W_SAVE) {
            w.rc = safeui_saved();
            w.done = 1;
            pthread_cond_broadcast(&moved);
        }
        d = d ? d : 1;
    }
    pthread_mutex_unlock(&mu);
    /* Who asks to come in has to be let in by the knock first; a press is enough to say
     * "this is the key I mean". */
    if (asked == W_ASK && kind != PK_TOUCH && !safeui_open() && !safeui_busy()) {
        char v[80];
        snprintf(v, sizeof v, "%s asks", site);
        safeui_title("PASSKEY", v);
        knock();
        d = d ? d : 1;
    }
    if (page && (safeui_open() != open_was || safeui_pk_count() != count_was))
        d = d ? d : 1;
    open_was = safeui_open();
    count_was = safeui_pk_count();
    if (page && now_ms - looked >= 1000) {
        int l = usbdac_cable();
        looked = now_ms;
        d = d ? d : l != link_was;
        link_was = l;
    }
    return d;
}

/* The site's whole name over as many lines as it takes: its end is what counts. */
static int draw_name(int y, const char *s)
{
    char l[64];
    for (; *s; y += 20) {
        size_t n = strlen(s);
        do
            snprintf(l, sizeof l, "%.*s", (int)n, s);
        while (n > 1 && gfx_text_width(&font_g11, l) > 208 && n--);
        text_mid(&font_g11, (240 - gfx_text_width(&font_g11, l)) / 2, y, 20, l, C_FG, 0);
        s += n;
    }
    return y;
}

void passkey_draw(void)
{
    char v[16];
    if (safeui_busy()) {
        safeui_draw();
        return;
    }
    gfx_clear(C_BG);
    draw_header("PASSKEY");
    if (asked == W_ASK) {
        draw_info(kind == PK_TOUCH ? "THE COMPUTER ASKS" : kind == PK_CREATE ? "MAKE A PASSKEY FOR" : "LOG IN TO", C_ACCENT, "", 0);
        if (kind == PK_TOUCH) {
            draw_state(PART_TOP, PART_END, "key", C_ACCENT, "Use this key?", "");
        } else {
            draw_state(PART_TOP, PART_TOP + 124, "key", C_ACCENT, "", "");
            int y = draw_name(PART_TOP + 108, site);
            text_mid(&font_g9, (240 - (gfx_text_width(&font_g9, user) < 208 ? gfx_text_width(&font_g9, user) : 208)) / 2, y + 4, 16,
                     user, C_MUTED, 208);
        }
        draw_help("PLAY: YES · BACK: NO");
        return;
    }
    if (asked == W_PICK) {
        int vis = (PART_END - PART_TOP) / PART_ROW2, top = pick >= vis ? pick - vis + 1 : 0;
        snprintf(v, sizeof v, "%d / %d", pick + 1, pick_n);
        draw_info("WHICH ACCOUNT?", C_ACCENT, v, C_MUTED);
        for (int i = top; i < pick_n && i < top + vis; i++)
            draw_row2(PART_TOP + (i - top) * PART_ROW2, i == pick, choice[i].user[0] ? choice[i].user : "No name",
                      choice[i].shown, C_MUTED, "", 0);
        draw_scroll(PART_TOP, vis * PART_ROW2, top, vis, pick_n);
        draw_help("PLAY: THIS ONE · BACK: NO");
        return;
    }
    int n = safeui_pk_count();
    uk_state_t uk = uk_state();
    int link = uk == UK_READY && usbdac_cable();
    const char *st = uk == UK_FAILED ? "NO USB KEY" : uk != UK_READY ? "GETTING READY…"
                   : !link ? "WAITS FOR THE COMPUTER" : "READY";
    snprintf(v, sizeof v, "%d / %d", cur + 1, n);
    draw_info(st, link ? C_MUTED : C_GOLD, n ? v : "", C_MUTED);
    if (!safeui_open()) {
        draw_state(PART_TOP, PART_END, "lock", C_FG, "Locked", "Any key, then your knock");
        draw_help("");
        return;
    }
    if (!n) {
        draw_state(PART_TOP, PART_END, "key", C_FG, uk == UK_FAILED ? uk_why() : link ? "No passkeys yet" : "Plug it into the computer",
                   uk == UK_FAILED ? "Play tries again" : link ? "On the site: Security key" : "Then allow it there, if it asks");
        draw_help("HOLD PLAY: MORE");
        return;
    }
    int vis = (PART_END - PART_TOP) / PART_ROW2, top = cur >= vis ? cur - vis + 1 : 0;
    for (int i = top; i < n && i < top + vis; i++) {
        const ks_pk_t *p = safeui_pk_get(i);
        draw_row2(PART_TOP + (i - top) * PART_ROW2, i == cur, p->site, p->user[0] ? p->user : p->shown, C_MUTED, "", 0);
    }
    draw_scroll(PART_TOP, vis * PART_ROW2, top, vis, n);
    draw_help("HOLD PLAY: MORE");
}
