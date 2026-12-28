#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "deck.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "proc.h"

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
/* under mu: the lines, a ring */
static uint32_t line[DECK_KEEP][DECK_COLS];
static int first, n_line = 1, col;
static int esc;                        /* 0 none, 1 after ESC, 2 in ESC [ */
static char arg[16];
static int n_arg;
static uint32_t cp;                    /* a UTF-8 letter half read */
static int more;
static unsigned version;
static deck_state_t state;
static int exit_code, stopping;
static pid_t child;
static time_t began, ended;

/* ---- The screen ---- */

static uint32_t *cur(void) { return line[(first + n_line - 1) % DECK_KEEP]; }

static void new_line(void)
{
    if (n_line < DECK_KEEP)
        n_line++;
    else
        first = (first + 1) % DECK_KEEP;
    memset(cur(), 0, sizeof line[0]);
    col = 0;
}

static void clear(void)
{
    memset(line, 0, sizeof line);
    first = col = esc = more = 0;
    n_line = 1;
    version++;
}

static void letter(uint32_t c)
{
    if (col == DECK_COLS)
        new_line();
    uint32_t *l = cur();
    for (int i = 0; i < col; i++)
        if (!l[i])
            l[i] = ' ';                /* no hole where the cursor jumped */
    l[col++] = c;
}

static void one(unsigned char c)
{
    if (esc == 1) {
        esc = c == '[' ? 2 : 0;
        n_arg = 0;
        return;
    }
    if (esc == 2) {
        if (c >= 0x40 && c <= 0x7e) {
            arg[n_arg] = '\0';
            if (c == 'K')
                for (int i = col; i < DECK_COLS; i++)
                    cur()[i] = 0;
            else if (c == 'J' && arg[0] == '2')
                clear();
            else if (c == 'H' && n_line > 1 && !arg[0])
                clear();               /* "home": a page that draws itself again */
            esc = 0;
        } else if (n_arg + 1 < (int)sizeof arg) {
            arg[n_arg++] = (char)c;
        }
        return;
    }
    if (more && (c & 0xc0) == 0x80) {
        cp = cp << 6 | (c & 0x3f);
        if (--more == 0)
            letter(cp);
        return;
    }
    more = 0;
    if (c == 0x1b)
        esc = 1;
    else if (c == '\n')
        new_line();
    else if (c == '\r')
        col = 0;
    else if (c == '\b')
        col -= col > 0;
    else if (c == '\t')
        do letter(' '); while (col % 4 && col < DECK_COLS);
    else if (c >= 0xf0)
        cp = c & 7, more = 3;
    else if (c >= 0xe0)
        cp = c & 15, more = 2;
    else if (c >= 0xc0)
        cp = c & 31, more = 1;
    else if (c >= 0x20 && c < 0x7f)
        letter(c);
}

void deck_feed(const char *b, int n)
{
    pthread_mutex_lock(&mu);
    for (int i = 0; i < n; i++)
        one((unsigned char)b[i]);
    version++;
    pthread_mutex_unlock(&mu);
}

void deck_clear(void)
{
    pthread_mutex_lock(&mu);
    clear();
    pthread_mutex_unlock(&mu);
}

int deck_lines(void)
{
    pthread_mutex_lock(&mu);
    int n = n_line - (cur()[0] == 0 && n_line > 1);     /* not the empty one after the last \n */
    pthread_mutex_unlock(&mu);
    return n;
}

void deck_line(int i, uint32_t out[DECK_COLS + 1])
{
    pthread_mutex_lock(&mu);
    memset(out, 0, (DECK_COLS + 1) * sizeof *out);
    if (i >= 0 && i < n_line)
        memcpy(out, line[(first + i) % DECK_KEEP], sizeof line[0]);
    pthread_mutex_unlock(&mu);
}

unsigned deck_version(void)
{
    pthread_mutex_lock(&mu);
    unsigned v = version;
    pthread_mutex_unlock(&mu);
    return v;
}

deck_state_t deck_state(int *code, unsigned *seconds)
{
    pthread_mutex_lock(&mu);
    deck_state_t s = state;
    if (code)
        *code = exit_code;
    if (seconds)
        *seconds = began ? (unsigned)((s == DK_RUNNING ? time(NULL) : ended) - began) : 0;
    pthread_mutex_unlock(&mu);
    return s;
}

/* ---- The scripts ---- */

static int by_name(const void *a, const void *b)
{
    return strcasecmp(((const deck_script_t *)a)->name, ((const deck_script_t *)b)->name);
}

static void said(const char *l, const char *what, char *out, size_t cap)
{
    size_t n = strlen(what);
    if (strncmp(l, what, n) != 0)
        return;
    l += n;
    while (*l == ' ')
        l++;
    snprintf(out, cap, "%.*s", (int)strcspn(l, "\r\n"), l);
}

int deck_list(const char *folder, deck_script_t *out, int max)
{
    int n = 0;
    DIR *d = opendir(folder);
    for (struct dirent *e; d && n < max && (e = readdir(d));) {
        size_t k = strlen(e->d_name);
        char p[700], l[160];
        if (e->d_name[0] == '.' || k < 4 || k >= sizeof out->file || strcmp(e->d_name + k - 3, ".sh") != 0)
            continue;
        deck_script_t *s = &out[n++];
        memset(s, 0, sizeof *s);
        snprintf(s->file, sizeof s->file, "%s", e->d_name);
        snprintf(s->name, sizeof s->name, "%.*s", (int)(k - 3 < 47 ? k - 3 : 47), e->d_name);
        snprintf(p, sizeof p, "%s/%s", folder, e->d_name);
        FILE *f = fopen(p, "r");
        for (int i = 0; f && i < 8 && fgets(l, sizeof l, f); i++) {
            said(l, "# name:", s->name, sizeof s->name);
            said(l, "# about:", s->about, sizeof s->about);
        }
        if (f)
            fclose(f);
    }
    if (d)
        closedir(d);
    qsort(out, (size_t)n, sizeof *out, by_name);
    return n;
}

/* ---- Running one ---- */

static int out_fd;

static void *reader(void *arg)
{
    char b[512];
    int st = 0;
    long asked = 0;
    pid_t pid = child;
    (void)arg;
    for (;;) {
        struct pollfd p = {out_fd, POLLIN, 0};
        int k = poll(&p, 1, 200);
        if (k > 0) {
            ssize_t r = read(out_fd, b, sizeof b);
            if (r > 0) {
                deck_feed(b, (int)r);
                continue;
            }
            if (r == 0 || errno != EINTR)
                break;                 /* EIO: the last one has let go of the terminal */
        }
        pthread_mutex_lock(&mu);
        int s = stopping;
        pthread_mutex_unlock(&mu);
        if (s && asked++ == 5)
            kill(-pid, SIGKILL);       /* a second after it was asked nicely */
        if (waitpid(pid, &st, WNOHANG | WNOWAIT) == pid && k == 0)
            break;                     /* gone; what it left running does not hold the page */
    }
    kill(-pid, SIGHUP);
    close(out_fd);
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
        ;
    pthread_mutex_lock(&mu);
    exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
    state = stopping ? DK_STOPPED : exit_code ? DK_FAILED : DK_DONE;
    child = 0;
    ended = time(NULL);
    version++;
    pthread_mutex_unlock(&mu);
    return NULL;
}

int deck_run(const char *folder, const char *file)
{
    char path[700];
    pthread_t t;
    snprintf(path, sizeof path, "%s/%s", folder, file);
    if (deck_state(NULL, NULL) == DK_RUNNING || access(path, R_OK) != 0)
        return -1;
    int m = posix_openpt(O_RDWR | O_NOCTTY);
    if (m < 0 || grantpt(m) != 0 || unlockpt(m) != 0) {
        if (m >= 0)
            close(m);
        return -1;
    }
    char tty[64];
    snprintf(tty, sizeof tty, "%s", ptsname(m));
    pid_t pid = fork();
    if (pid < 0) {
        close(m);
        return -1;
    }
    if (pid == 0) {
        setsid();
        int s = open(tty, O_RDWR);
        if (s < 0)
            _exit(126);
#ifdef TIOCSCTTY
        ioctl(s, TIOCSCTTY, 0);
#endif
        struct winsize w = {19, DECK_COLS, 0, 0};
        ioctl(s, TIOCSWINSZ, &w);
        dup2(s, 0);
        dup2(s, 1);
        dup2(s, 2);
        proc_close_from3();
        for (int i = 1; i < 32; i++)
            signal(i, SIG_DFL);
        if (nice(10) == -1) {}         /* the music first */
        int o = open("/proc/self/oom_score_adj", O_WRONLY);
        if (o >= 0) {
            if (write(o, "1000", 4) != 4) {}
            close(o);
        }
        if (chdir(folder) != 0)
            _exit(126);
        setenv("TERM", "vt100", 1);
        setenv("COLUMNS", "36", 1);
        setenv("LINES", "19", 1);
        setenv("DECK", folder, 1);
        execl("/bin/sh", "sh", path, (char *)NULL);
        _exit(127);
    }
    pthread_mutex_lock(&mu);
    clear();
    child = pid;
    out_fd = m;
    stopping = exit_code = 0;
    began = time(NULL);
    state = DK_RUNNING;
    pthread_mutex_unlock(&mu);
    fcntl(m, F_SETFD, FD_CLOEXEC);
    if (pthread_create(&t, NULL, reader, NULL) != 0) {
        kill(-pid, SIGKILL);
        waitpid(pid, NULL, 0);
        close(m);
        pthread_mutex_lock(&mu);
        state = DK_FAILED;
        child = 0;
        pthread_mutex_unlock(&mu);
        return -1;
    }
    pthread_detach(t);
    return 0;
}

void deck_stop(void)
{
    pthread_mutex_lock(&mu);
    if (child > 0 && !stopping) {
        stopping = 1;
        kill(-child, SIGTERM);
        kill(-child, SIGHUP);
    }
    pthread_mutex_unlock(&mu);
}
