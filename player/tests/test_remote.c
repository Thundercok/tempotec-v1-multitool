/* Remote control protocol (remote.c): parser, line reader, state format,
 * and the FIFO client against a stand-in player in a child process. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "remote.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

static void parse_ok(const char *line, rc_verb_t verb, int arg, const char *token)
{
    rc_cmd_t c;
    char err[64], what[160];
    int r = rc_parse(line, &c, err, sizeof err);
    snprintf(what, sizeof what, "parse \"%s\"", line);
    check(r == 0 && c.verb == verb && c.arg == arg && strcmp(c.token, token) == 0, what);
}

static void parse_bad(const char *line, const char *token)
{
    rc_cmd_t c;
    char err[64], what[160];
    int r = rc_parse(line, &c, err, sizeof err);
    snprintf(what, sizeof what, "reject \"%s\" (%s)", line, err);
    check(r == -1 && err[0] && strcmp(c.token, token) == 0, what);
}

/* ---- line reader ---- */
static char got[8][RC_LINE_MAX + 1];
static int ngot, nover;

static void collect(const char *line, int overflow, void *ctx)
{
    (void)ctx;
    if (overflow) {
        nover++;
        return;
    }
    if (ngot < 8)
        snprintf(got[ngot++], sizeof got[0], "%s", line);
}

/* ---- stand-in player: answers each line like main.c does ---- */
static const char *g_state;

static void fake_line(const char *line, int overflow, void *ctx)
{
    (void)ctx;
    rc_cmd_t c;
    rc_state_t st;
    char err[RC_NAME_MAX] = "";
    memset(&c, 0, sizeof c);
    memset(&st, 0, sizeof st);
    int ok = !overflow && rc_parse(line, &c, err, sizeof err) == 0;
    if (ok && c.verb == RC_PAUSE) {
        ok = 0;
        snprintf(err, sizeof err, "nothing loaded");
    }
    snprintf(st.token, sizeof st.token, "%s", c.token);
    st.ok = ok;
    snprintf(st.err, sizeof st.err, "%s", ok ? "" : err);
    st.state = "playing";
    st.vol = 7;
    st.vol_max = 20;
    snprintf(st.track, sizeof st.track, "/card/a.flac");
    st.eq_count = 1;
    st.eq_listed = 1;
    snprintf(st.eq_list[0], sizeof st.eq_list[0], "HD 600");
    static char text[8192];
    if (rc_format_state(&st, text, sizeof text) >= 0)
        rc_write_state(g_state, text);
}

/* mode 0: answer; mode 1: hold the FIFO but never answer. Runs until killed. */
static pid_t start_fake(const char *fifo, const char *state, int mode)
{
    int ready[2];
    if (pipe(ready) != 0)
        return -1;
    pid_t pid = fork();
    if (pid == 0) {
        close(ready[0]);
        g_state = state;
        int fd = rc_server_open(fifo);
        char b = fd >= 0 ? 'y' : 'n';
        if (write(ready[1], &b, 1) != 1)
            _exit(1);
        close(ready[1]);
        if (fd < 0)
            _exit(1);
        rc_reader_t r;
        rc_reader_init(&r);
        for (;;) {
            fd_set s;
            FD_ZERO(&s);
            FD_SET(fd, &s);
            if (select(fd + 1, &s, NULL, NULL, NULL) > 0 && mode == 0)
                rc_server_poll(fd, &r, fake_line, NULL);
            else if (mode == 1)
                pause();
        }
    }
    close(ready[1]);
    char b = 0;
    if (read(ready[0], &b, 1) != 1 || b != 'y') {
        close(ready[0]);
        return -1;
    }
    close(ready[0]);
    return pid;
}

static void stop_fake(pid_t pid)
{
    if (pid > 0) {
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
    }
}

static int run_client(const char *fifo, const char *state, const char *cmd, int timeout,
                      char *out, size_t cap)
{
    FILE *f = tmpfile();
    int rc = rc_client(fifo, state, cmd, timeout, f);
    rewind(f);
    size_t n = fread(out, 1, cap - 1, f);
    out[n] = '\0';
    fclose(f);
    return rc;
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);

    /* Parser */
    parse_ok("toggle", RC_TOGGLE, 0, "");
    parse_ok("play", RC_PLAY, 0, "");
    parse_ok("pause\r", RC_PAUSE, 0, "");
    parse_ok("next #12345", RC_NEXT, 0, "12345");
    parse_ok("prev  ", RC_PREV, 0, "");
    parse_ok("vol +", RC_VOL_UP, 0, "");
    parse_ok("vol -", RC_VOL_DOWN, 0, "");
    parse_ok("vol 14 #1", RC_VOL_SET, 14, "1");
    parse_ok("eq off", RC_EQ_OFF, 0, "");
    parse_ok("eq 3", RC_EQ_SET, 3, "");
    parse_ok("xf medium", RC_XF_SET, 2, "");
    parse_ok("xf 3", RC_XF_SET, 3, "");
    parse_ok("rg album", RC_RG_SET, 2, "");
    parse_ok("screen toggle", RC_SCREEN_TOGGLE, 0, "");
    parse_ok("now", RC_SHOW_NOW, 0, "");
    parse_ok("status #999999999999", RC_STATUS, 0, "999999999999");
    parse_ok("seek 0", RC_SEEK, 0, "");
    parse_ok("seek 9999 #5", RC_SEEK, 9999, "5");
    parse_ok("art", RC_ART, 0, "");
    parse_ok("rescan", RC_RESCAN, 0, "");
    parse_ok("rescan #7", RC_RESCAN, 0, "7");
    parse_ok("reread", RC_REREAD, 0, "");
    parse_ok("reread #3", RC_REREAD, 0, "3");
    parse_ok("cast on", RC_CAST_ON, 0, "");
    parse_ok("cast off", RC_CAST_OFF, 0, "");
    parse_ok("cast toggle", RC_CAST_TOGGLE, 0, "");
    parse_bad("seek", "");
    parse_bad("seek 10000", "");
    parse_bad("seek -3", "");
    parse_bad("cast", "");
    parse_bad("cast maybe", "");
    parse_bad("seek 1:30 #8", "8");
    parse_bad("art now", "");
    parse_bad("rescan now", "");
    parse_bad("reread now", "");
    parse_bad("", "");
    parse_bad("   ", "");
    parse_bad("jump", "");
    parse_bad("next now", "");
    parse_bad("vol", "");
    parse_bad("vol up", "");
    parse_bad("vol 99999", "");
    parse_bad("xf 4", "");
    parse_bad("rg loud #42", "42");
    parse_bad("eq -1", "");
    parse_bad("next #", "");
    parse_bad("next #12a", "");
    parse_bad("next#12", "");
    parse_bad("next #1234567890123", "");
    parse_bad("screen on off", "");
    parse_bad("NEXT", "");
    parse_bad("ne\txt", "");
    parse_bad("n\xc3\xa9xt", "");

    /* Reader: split, a line split across reads, overflow dropped whole */
    rc_reader_t r;
    rc_reader_init(&r);
    rc_reader_feed(&r, "next\nvol ", 9, collect, NULL);
    rc_reader_feed(&r, "+\n", 2, collect, NULL);
    char big[RC_LINE_MAX * 2 + 2];
    memset(big, 'a', sizeof big - 2);
    big[sizeof big - 2] = '\n';
    big[sizeof big - 1] = '\0';
    rc_reader_feed(&r, big, strlen(big), collect, NULL);
    rc_reader_feed(&r, "status\n", 7, collect, NULL);
    check(ngot == 3 && strcmp(got[0], "next") == 0 && strcmp(got[1], "vol +") == 0 &&
              strcmp(got[2], "status") == 0 && nover == 1,
          "reader splits lines, joins partial reads, drops an overlong line");
    ngot = nover = 0;
    rc_reader_feed(&r, "next\0 rm -rf / #12\nstatus\n", 26, collect, NULL);
    check(ngot == 1 && strcmp(got[0], "status") == 0 && nover == 1,
          "a line with a NUL byte is dropped whole, not cut at the NUL");
    {
        char dir[] = "/tmp/rc_nofollow.XXXXXX";
        check(mkdtemp(dir) != NULL, "temp dir");
        char target[256], path[256], tmp[300];
        snprintf(target, sizeof target, "%s/victim", dir);
        snprintf(path, sizeof path, "%s/state", dir);
        snprintf(tmp, sizeof tmp, "%s.tmp", path);
        FILE *v = fopen(target, "w");
        fputs("keep", v);
        fclose(v);
        check(symlink(target, tmp) == 0, "plant a symlink at the .tmp name");
        check(rc_write_bytes(path, "x", 1) != 0, "a symlink at the .tmp name is not followed");
        char back[8] = "";
        v = fopen(target, "r");
        fgets(back, sizeof back, v);
        fclose(v);
        check(strcmp(back, "keep") == 0, "the symlink's target is untouched");
        unlink(tmp);
        unlink(target);
        unlink(path);
        rmdir(dir);
    }

    /* State format */
    rc_state_t st;
    memset(&st, 0, sizeof st);
    snprintf(st.token, sizeof st.token, "77");
    st.ok = 1;
    st.state = "paused";
    st.vol = 9;
    st.vol_max = 18;
    snprintf(st.track, sizeof st.track, "/card/x\ny.flac");
    st.eq_count = 40;
    st.eq_listed = 40;   /* more than the list holds: clamped */
    for (int i = 0; i < RC_EQ_LIST_MAX; i++)
        snprintf(st.eq_list[i], sizeof st.eq_list[i], "P%d", i);
    char text[8192];
    int n = rc_format_state(&st, text, sizeof text);
    check(n > 0 && strstr(text, "req=77\nok=1\nerr=\nstate=paused\nvol=9\nvol_max=18\n") == text,
          "state starts with req, ok, err, state, vol");
    check(strstr(text, "track=/card/x?y.flac\n") != NULL, "control bytes in a path become '?'");
    check(strstr(text, "eq.count=40\n") && strstr(text, "eq.31=P31\n") && !strstr(text, "eq.32="),
          "eq list clamped to RC_EQ_LIST_MAX");
    check(strstr(text, "usb=off\n") != NULL, "usb defaults to off");
    st.pos_ms = 61234;
    st.len_ms = 245000;
    st.rate = 96000;
    snprintf(st.title, sizeof st.title, "Ti\xe1\xba\xbfng = Bi\x1f" "c");   /* '=' kept, control byte not */
    snprintf(st.artist, sizeof st.artist, "S\xc6\xa1n T\xc3\xb9ng");
    snprintf(st.codec, sizeof st.codec, "FLAC");
    st.cue = 1;
    st.qn = 3;
    snprintf(st.cast, sizeof st.cast, "http://10.0.0.5:8080/");
    n = rc_format_state(&st, text, sizeof text);
    check(n > 0 && strstr(text, "pos_ms=61234\nlen_ms=245000\nrate=96000\n") != NULL,
          "position, length and rate in the state");
    check(strstr(text, "title=Ti\xe1\xba\xbfng = Bi?c\n") && strstr(text, "artist=S\xc6\xa1n T\xc3\xb9ng\n") &&
              strstr(text, "album=\n"),
          "tags: UTF-8 and '=' kept, control bytes become '?', empty album listed");
    check(strstr(text, "codec=FLAC\ncue=1\nqn=3\n") != NULL, "codec, cue and queue length in the state");
    check(strstr(text, "cast=http://10.0.0.5:8080/\n") != NULL, "cast link in the state");
    char tiny[32];
    check(rc_format_state(&st, tiny, sizeof tiny) == -1, "format reports a buffer too small");

    /* Client against a stand-in player */
    char dir[] = "/tmp/test_remote_XXXXXX";
    if (!mkdtemp(dir)) {
        printf("FAIL mkdtemp\n");
        return 1;
    }
    char fifo[256], state[256], out[8192];
    snprintf(fifo, sizeof fifo, "%s/v1ctl", dir);
    snprintf(state, sizeof state, "%s/v1ctl.state", dir);

    int rc = run_client(fifo, state, "next", 300, out, sizeof out);
    check(rc == RC_EXIT_NOT_RUNNING && strncmp(out, "err player not running", 22) == 0,
          "client: no FIFO -> not running");

    mkfifo(fifo, 0600);   /* stale FIFO from a player that crashed */
    rc = run_client(fifo, state, "next", 300, out, sizeof out);
    check(rc == RC_EXIT_NOT_RUNNING, "client: stale FIFO with no reader -> not running, no hang");
    check(rc_server_running(fifo) == 0, "running: stale FIFO with no reader -> no player");
    check(rc_server_running("/nonexistent/v1ctl") == 0, "running: no FIFO -> no player");

    rc = run_client(fifo, state, "jump", 300, out, sizeof out);
    check(rc == RC_EXIT_USAGE && strncmp(out, "err unknown command", 19) == 0,
          "client: bad command rejected before sending");
    rc = run_client(fifo, state, "next #5", 300, out, sizeof out);
    check(rc == RC_EXIT_USAGE, "client: caller may not set the token");
    rc = run_client(fifo, state, "jump", 300, out, sizeof out);
    check(strstr(out, "player --ctl help") != NULL, "client: an unknown command points to help");
    rc = run_client(fifo, state, "help", 300, out, sizeof out);
    check(rc == RC_EXIT_OK && strstr(out, "status") && strstr(out, "vol + | - | N") &&
              strstr(out, "cast on|off|toggle") && strstr(out, "seek S"),
          "client: help lists the commands, no player needed");

    rc_cmd_t c;
    char e[RC_NAME_MAX];
    check(rc_parse("place Quán cà phê #12", &c, e, sizeof e) == 0 && c.verb == RC_PLACE &&
              strcmp(c.text, "Quán cà phê") == 0 && strcmp(c.token, "12") == 0,
          "place takes the rest of the line, UTF-8 and spaces");
    check(rc_parse("note seat #4 is best #12", &c, e, sizeof e) == 0 && c.verb == RC_NOTE &&
              strcmp(c.text, "seat #4 is best") == 0, "a note may hold a '#'");
    check(rc_parse("note", &c, e, sizeof e) != 0 && strcmp(e, "missing argument") == 0, "an empty note");
    check(rc_parse("note a\tb", &c, e, sizeof e) != 0, "a control byte in a note");
    check(rc_parse("snap", &c, e, sizeof e) == 0 && c.verb == RC_SNAP, "snap");
    check(rc_parse("export x", &c, e, sizeof e) != 0, "export takes no path");

    pid_t p = start_fake(fifo, state, 0);
    check(p > 0, "stand-in player opens the FIFO (replacing the stale one)");
    check(rc_server_running(fifo) == 1, "running: a player holds the FIFO -> a second one must not start");
    rc = run_client(fifo, state, "status", 2000, out, sizeof out);
    check(rc == RC_EXIT_OK, "running: the check leaves the player answering");
    rc = run_client(fifo, state, "next", 2000, out, sizeof out);
    check(rc == RC_EXIT_OK && strncmp(out, "ok\nreq=", 7) == 0 && strstr(out, "\nstate=playing\n") &&
              strstr(out, "\neq.0=HD 600\n"),
          "client: next -> ok and the state file");
    char first_req[32] = "";
    sscanf(out, "ok\nreq=%31[0-9]", first_req);
    rc = run_client(fifo, state, "status", 2000, out, sizeof out);
    char second_req[32] = "";
    sscanf(out, "ok\nreq=%31[0-9]", second_req);
    check(rc == RC_EXIT_OK && first_req[0] && second_req[0] && strcmp(first_req, second_req) != 0,
          "client: each call waits for its own token");
    rc = run_client(fifo, state, "pause", 2000, out, sizeof out);
    check(rc == RC_EXIT_REFUSED && strncmp(out, "err nothing loaded\n", 19) == 0,
          "client: refusal -> exit 4 with the player's reason");
    int okc = 0;
    for (int i = 0; i < 20; i++)
        okc += run_client(fifo, state, "vol +", 2000, out, sizeof out) == RC_EXIT_OK;
    check(run_client(fifo, state, "note seat #4", 2000, out, sizeof out) == RC_EXIT_OK,
          "client: a note with '#4' in it is sent");
    check(okc == 20, "client: 20 commands in a row all answered");
    stop_fake(p);

    p = start_fake(fifo, state, 1);
    rc = run_client(fifo, state, "next", 200, out, sizeof out);
    check(rc == RC_EXIT_TIMEOUT && strncmp(out, "err timeout", 11) == 0,
          "client: player holds the FIFO but never answers -> timeout");
    stop_fake(p);

    unlink(fifo);
    unlink(state);
    rmdir(dir);

    if (fails) {
        printf("remote: %d check(s) FAILED\n", fails);
        return 1;
    }
    printf("remote: all checks OK.\n");
    return 0;
}
