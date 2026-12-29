#include "safe_ui.h"

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "gfx.h"
#include "settings.h"
#include "ui_parts.h"
#include "ui_theme.h"

static enum { S_NONE, S_ASK, S_NEW, S_AGAIN, S_BARE } what;     /* S_BARE: "no lock at all?" */
#define NO_KNOCK "0"                   /* sealed with this instead: no key gives it */
static int bare = -1;                  /* 1: no lock; -1: not read yet */
static int by_itself;                  /* the opening that runs was not asked for by a knock */
static ks_entry_t login[KS_MAX], fresh[KS_MAX];
static int n_login, n_fresh, is_open;
static ks_pk_t pk[KS_PK_MAX], pk_was[KS_PK_MAX];     /* passkeys; as before a change that is being written */
static int n_pk, n_pk_was, pk_saved;
static const char *title = "2FA VAULT";
static char why[80];
static char knock[KS_MAX_KNOCK * 2 + 1], first[KS_MAX_KNOCK * 2 + 1], held[KS_MAX_KNOCK * 2 + 1];
static int presses;
static long last_at;
static char say[80], note[64];
static long now;

/* The slow part (KS_ITER rounds) has a thread of its own. */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int job;                        /* 0 none, 1 opening, 2 sealing, 3 done */
static int job_kind, job_rc;           /* 1 open, 2 seal, 4 seal after a change to the passkeys */
static char job_knock[KS_MAX_KNOCK * 2 + 1];
static char text[KS_TEXT_MAX];
static uint8_t file[KS_TEXT_MAX + KS_OVER];
static size_t n_file;
static int n_text;

static void path_of(char *p, unsigned cap) { settings_path(p, cap, "safe"); }

int safeui_exists(void)
{
    char p[320];
    path_of(p, sizeof p);
    return access(p, F_OK) == 0;
}

int safeui_open(void) { return is_open; }
int safeui_bare(void)
{
    if (bare < 0)
        bare = settings_load_int("safe_bare", 0) == 1;
    return bare;
}
static void set_bare(int on)
{
    if (safeui_bare() != on)
        settings_save_int("safe_bare", bare = on);
}
int safeui_count(void) { return is_open ? n_login : 0; }
const ks_entry_t *safeui_get(int i) { return is_open && i >= 0 && i < n_login ? &login[i] : NULL; }

int safeui_pk_count(void) { return is_open ? n_pk : 0; }
const ks_pk_t *safeui_pk_get(int i) { return is_open && i >= 0 && i < n_pk ? &pk[i] : NULL; }
int safeui_saved(void) { return pk_saved; }
void safeui_title(const char *t, const char *w) { title = t; snprintf(why, sizeof why, "%s", w); }

/* All that the safe holds, as the text that is sealed. 0, or -1: too much. */
static int to_text(void)
{
    int a = ks_format(login, n_login, text, sizeof text);
    int b = a < 0 ? -1 : ks_pk_format(pk, n_pk, text + a, sizeof text - (size_t)a);
    n_text = b < 0 ? -1 : a + b;
    return n_text < 0 ? -1 : 0;
}

static void forget_knock(void)
{
    ks_wipe(knock, sizeof knock);
    presses = 0;
    last_at = 0;
}

void safeui_lock(void)
{
    ks_wipe(login, sizeof login);
    ks_wipe(pk, sizeof pk);
    ks_wipe(pk_was, sizeof pk_was);
    ks_wipe(fresh, sizeof fresh);
    ks_wipe(held, sizeof held);
    ks_wipe(first, sizeof first);
    forget_knock();
    n_login = n_pk = is_open = 0;
    what = S_NONE;
}

static int put_file(const uint8_t *b, size_t n)
{
    char p[320], t[330];
    path_of(p, sizeof p);
    snprintf(t, sizeof t, "%s.new", p);
    int fd = open(t, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0)
        return -1;
    int rc = write(fd, b, n) == (ssize_t)n && fsync(fd) == 0 ? 0 : -1;
    if (close(fd) != 0 || (rc == 0 && rename(t, p) != 0))
        rc = -1;
    if (rc != 0)
        unlink(t);
    return rc;
}

static void *work(void *arg)
{
    (void)arg;
    int rc = -1;
    if (job_kind == 1) {
        char p[320];
        path_of(p, sizeof p);
        FILE *f = fopen(p, "rb");
        n_file = f ? fread(file, 1, sizeof file, f) : 0;
        if (f)
            fclose(f);
        rc = ks_open(file, n_file, job_knock, text, sizeof text);
    } else {
        uint8_t rnd[28];
        int fd = open("/dev/urandom", O_RDONLY);
        if (fd >= 0 && read(fd, rnd, sizeof rnd) == (ssize_t)sizeof rnd) {
            n_file = ks_seal(text, (size_t)n_text, job_knock, KS_ITER, rnd, file);
            rc = put_file(file, n_file);
        }
        if (fd >= 0)
            close(fd);
    }
    ks_wipe(job_knock, sizeof job_knock);
    pthread_mutex_lock(&mu);
    job_rc = rc;
    job = 3;
    pthread_mutex_unlock(&mu);
    return NULL;
}

static int job_now(void)
{
    pthread_mutex_lock(&mu);
    int j = job;
    pthread_mutex_unlock(&mu);
    return j;
}

static void run(int kind, const char *k)
{
    pthread_t t;
    snprintf(job_knock, sizeof job_knock, "%s", k);
    job_kind = kind;
    job = kind;
    if (pthread_create(&t, NULL, work, NULL) == 0) {
        pthread_detach(t);
        return;
    }
    job = 0;
    snprintf(say, sizeof say, "Not now, try again");
}

/* ---- Wrong knocks: how many, and until when to wait. Both survive a restart. ---- */

static long wait_left(void)
{
    int wrong = settings_load_int("safe_wrong", 0);
    long until = (long)settings_load_int("safe_at", 0) + (long)ks_wait_s(wrong), t = (long)time(NULL);
    long left = until - t;
    return left <= 0 ? 0 : left > (long)ks_wait_s(wrong) ? (long)ks_wait_s(wrong) : left;
}

static void count_wrong(int reset)
{
    settings_save_int("safe_wrong", reset ? 0 : settings_load_int("safe_wrong", 0) + 1);
    settings_save_int("safe_at", (int)time(NULL));
}

/* ---- The page ---- */

int safeui_busy(void) { return what != S_NONE; }

void safeui_ask(void)
{
    what = S_ASK;
    note[0] = '\0';
    forget_knock();
    if (safeui_bare() && job_now() == 0) {
        by_itself = 1;
        snprintf(held, sizeof held, NO_KNOCK);
        run(1, NO_KNOCK);
    }
}

void safeui_set(const ks_entry_t *e, int n)
{
    if (n >= 0) {
        n_fresh = n > KS_MAX ? KS_MAX : n;
        memcpy(fresh, e, (size_t)n_fresh * sizeof *e);
    } else {
        n_fresh = n_login;
        memcpy(fresh, login, sizeof fresh);
    }
    note[0] = '\0';
    forget_knock();
    what = S_NEW;
}

int safeui_add(const ks_entry_t *e, int n)
{
    int full = 0;
    if (!is_open || job_now() != 0)
        return -1;
    for (int i = 0; i < n; i++) {
        int k = 0;
        while (k < n_login && strcmp(login[k].name, e[i].name) != 0)
            k++;
        if (k == KS_MAX) {
            full = 1;
            continue;
        }
        login[k] = e[i];
        n_login += k == n_login;
    }
    if (to_text() != 0)
        return -1;
    run(2, held);
    return full ? -1 : 0;
}

static int pk_write(void)
{
    if (to_text() != 0) {
        memcpy(pk, pk_was, sizeof pk);
        n_pk = n_pk_was;
        return -1;
    }
    pk_saved = 1;
    run(4, held);
    return 0;
}

int safeui_pk_add(const ks_pk_t *p)
{
    int k = 0;
    if (!is_open || what != S_NONE || job_now() != 0)
        return -1;
    /* one account of a site has one passkey here: a new one takes the old one's place */
    while (k < n_pk && (strcmp(pk[k].site, p->site) != 0 || pk[k].uid_n != p->uid_n ||
                        memcmp(pk[k].uid, p->uid, (size_t)p->uid_n) != 0))
        k++;
    if (k == KS_PK_MAX)
        return -1;
    memcpy(pk_was, pk, sizeof pk_was);
    n_pk_was = n_pk;
    pk[k] = *p;
    n_pk += k == n_pk;
    return pk_write();
}

int safeui_pk_remove(int i)
{
    if (!is_open || what != S_NONE || i < 0 || i >= n_pk || job_now() != 0)
        return -1;
    memcpy(pk_was, pk, sizeof pk_was);
    n_pk_was = n_pk--;
    memmove(&pk[i], &pk[i + 1], (size_t)(n_pk - i) * sizeof *pk);
    ks_wipe(&pk[n_pk], sizeof pk[n_pk]);
    return pk_write();
}

static void done(void)
{
    if (what == S_ASK) {
        if (presses < KS_MIN_KNOCK) {
            snprintf(note, sizeof note, "At least %d presses", KS_MIN_KNOCK);
        } else {
            snprintf(held, sizeof held, "%s", knock);
            run(1, knock);
        }
    } else if (what == S_NEW) {
        if (!presses) {
            what = S_BARE;             /* asked once more, in words */
            note[0] = '\0';
        } else if (presses < KS_MIN_KNOCK) {
            snprintf(note, sizeof note, "At least %d presses", KS_MIN_KNOCK);
        } else {
            snprintf(first, sizeof first, "%s", knock);
            what = S_AGAIN;
            note[0] = '\0';
        }
    } else if (strcmp(first, knock) != 0) {
        what = S_NEW;
        snprintf(note, sizeof note, "Not the same. From the start");
    } else {
        memcpy(login, fresh, sizeof login);
        n_login = n_fresh;
        snprintf(held, sizeof held, "%s", knock);
        if (to_text() == 0)
            run(2, knock);
    }
    forget_knock();
}

int safeui_action(action_t a, long at, int repeats)
{
    static const struct { action_t a; char c; } key[] = {
        {ACT_NEXT, '>'}, {ACT_PREV, '<'}, {ACT_VOL_UP, '+'}, {ACT_VOL_DOWN, '-'}, {ACT_PLAYPAUSE, 'P'}};
    if (job_now() != 0)
        return 0;
    if (what == S_BARE && (a == ACT_BACK || a == ACT_POWER)) {
        what = S_NEW;
        return 0;
    }
    if (a == ACT_BACK || a == ACT_POWER) {
        if (presses) {
            forget_knock();
            return 0;
        }
        if (what != S_ASK && is_open) {      /* a new knock was not wanted after all */
            what = S_NONE;
            return 0;
        }
        what = S_NONE;
        return 1;
    }
    if (what == S_ASK && wait_left() > 0)
        return 0;
    if (what == S_BARE) {
        if (a == ACT_PLAYPAUSE && !repeats) {
            memcpy(login, fresh, sizeof login);
            n_login = n_fresh;
            snprintf(held, sizeof held, NO_KNOCK);
            what = S_AGAIN;            /* as after the second knock */
            set_bare(1);               /* first: a safe without a lock must never ask for one */
            if (to_text() == 0)
                run(2, NO_KNOCK);
        }
        return 0;
    }
    if (a == ACT_PLAY_HOLD) {
        done();
        return 0;
    }
    for (unsigned i = 0; i < sizeof key / sizeof key[0] && !repeats && presses < KS_MAX_KNOCK; i++)
        if (key[i].a == a) {
            size_t n = strlen(knock);
            if (presses && at - last_at >= SAFE_PAUSE_MS)
                knock[n++] = ' ';
            knock[n++] = key[i].c;
            knock[n] = '\0';
            presses++;
            last_at = at;
            note[0] = '\0';
        }
    return 0;
}

int safeui_tick(long now_ms, long last_key)
{
    static long drawn, paused;
    int changed = 0;
    now = now_ms;
    if (job_now() == 3) {
        int kind = job_kind, rc = job_rc;
        pthread_mutex_lock(&mu);
        job = 0;
        pthread_mutex_unlock(&mu);
        changed = 1;
        if (kind == 4) {
            pk_saved = rc == 0 ? 0 : -1;
            if (rc != 0 && is_open) {
                memcpy(pk, pk_was, sizeof pk);
                n_pk = n_pk_was;
            }
            ks_wipe(pk_was, sizeof pk_was);
            snprintf(say, sizeof say, rc == 0 ? "Written to the safe" : "The safe could not be written");
        } else if (kind == 2) {
            is_open |= what == S_AGAIN;      /* locked meanwhile: it stays so */
            what = S_NONE;
            if (rc == 0 && strcmp(held, NO_KNOCK) != 0)
                set_bare(0);
            snprintf(say, sizeof say, rc != 0 ? "The safe could not be written" : safeui_bare() ? "Kept, without a lock" : "Locked away in the safe");
        } else if (rc >= 0 && what == S_ASK) {
            if (!by_itself)
                count_wrong(1);
            n_login = ks_parse(text, 0, login, 0, KS_MAX);
            n_pk = ks_pk_parse(text, pk, KS_PK_MAX);
            is_open = 1;
            what = S_NONE;
        } else if (rc < 0 && by_itself) {
            bare = 0;                        /* it has a knock after all */
            ks_wipe(held, sizeof held);
        } else if (rc < 0) {
            count_wrong(0);
            ks_wipe(held, sizeof held);
            snprintf(note, sizeof note, "That is not the knock");
        }
        by_itself = 0;
        ks_wipe(text, sizeof text);
        ks_wipe(first, sizeof first);
        ks_wipe(fresh, sizeof fresh);
    }
    if (is_open && !safeui_bare() && job_now() == 0 && now - last_key >= SAFE_IDLE_MS) {
        safeui_lock();
        changed = 1;
    }
    if (what == S_ASK && now - drawn >= 1000 && wait_left() > 0)
        drawn = now, changed = 1;
    if (presses && last_at != paused && now - last_at >= SAFE_PAUSE_MS)
        paused = last_at, changed = 1;       /* the pause shows */
    return changed;
}

const char *safeui_say(void)
{
    static char out[80];
    if (!say[0])
        return NULL;
    memcpy(out, say, sizeof out);
    say[0] = '\0';
    return out;
}

/* The knock so far as dots, a gap where a pause was: how many, never which. */
static void draw_dots(int y)
{
    int w = 0, n = 0;
    for (const char *p = knock; *p; p++)
        w += *p == ' ' ? 12 : 12, n += *p != ' ';
    int open_gap = n && now - last_at >= SAFE_PAUSE_MS;
    int x = (240 - w - (open_gap ? 12 : 0)) / 2;
    for (const char *p = knock; *p; p++, x += 12)
        if (*p != ' ')
            gfx_rect(x + 2, y, 8, 8, C_ACCENT);
    if (open_gap || !n)
        gfx_rect(n ? x + 2 : 240 / 2 - 4, y + 6, 8, 2, C_DIM);
}

void safeui_draw(void)
{
    char v[64];
    int j = job_now();
    long left = what == S_ASK ? wait_left() : 0;
    gfx_clear(C_BG);
    draw_header(title);
    draw_info(what == S_ASK ? "LOCKED" : what == S_NEW ? "YOUR KNOCK" : what == S_BARE ? "YOU CAN SET ONE LATER" : "ONCE MORE, THE SAME", C_DIM, "", 0);
    if (left > 0) {
        snprintf(v, sizeof v, left >= 60 ? "Try again in %ld min" : "Try again in %ld s", left >= 60 ? (left + 59) / 60 : left);
        draw_state(PART_TOP, PART_END, "lock", C_ACCENT, v, "Too many wrong knocks");
        draw_help("");
        return;
    }
    if (what == S_BARE && !j) {
        draw_state(PART_TOP, PART_END, "lock", C_ACCENT, "No lock at all?", "Who has the V1 can log in");
        draw_help("PLAY: YES, NO LOCK");
        return;
    }
    const char *t = j ? (j == 1 ? "Opening…" : "Locking it away…") : note[0] ? note
                  : what == S_ASK ? "Knock to open" : what == S_NEW ? "Knock on any keys" : "Now the same again";
    const char *h = j ? "" : what == S_NEW ? "Pauses count. Six presses or more"
                  : what == S_ASK && why[0] ? why : "The same keys, the same pauses";
    draw_state(PART_TOP, PART_END - 56, "lock", j || note[0] ? C_ACCENT : C_FG, t, h);
    if (!j)
        draw_dots(PART_END - 44);
    draw_help(j ? "" : presses ? "HOLD PLAY: DONE · BACK: CLEAR" : what == S_NEW ? "HOLD PLAY NOW: NO LOCK" : "HOLD PLAY WHEN DONE");
}
