/* Host test for link/: parser, builder, stream, and a fake board on a
 * socketpair. Prints "ok name" or "FAIL name" and exits non-zero on failure. */
#include "../link.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int failures;

static void check(const char *name, int cond)
{
    printf("%s %s\n", cond ? "ok  " : "FAIL", name);
    if (!cond) failures++;
}

static int parse(link_msg *m, const char *s)
{
    return link_msg_parse(m, s, strlen(s));
}

static void test_parse(void)
{
    link_msg m;
    check("parse_request", parse(&m, "{\"id\":7,\"cmd\":\"ping\"}") == 0 &&
          link_msg_int(&m, "id", -1) == 7 &&
          !strcmp(link_msg_get(&m, "cmd"), "ping"));
    check("parse_spaces", parse(&m, " { \"a\" : 1 , \"b\" : \"x\" } ") == 0 &&
          link_msg_int(&m, "a", 0) == 1 && !strcmp(link_msg_get(&m, "b"), "x"));
    check("parse_empty_object", parse(&m, "{}") == 0 && m.n == 0);
    check("parse_negative", parse(&m, "{\"n\":-42}") == 0 &&
          link_msg_int(&m, "n", 0) == -42);
    check("parse_bool", parse(&m, "{\"ok\":true,\"x\":false}") == 0 &&
          link_msg_int(&m, "ok", 0) == 1 && link_msg_int(&m, "x", 1) == 0);
    check("parse_escapes", parse(&m, "{\"s\":\"a\\\"b\\\\c\\nd\"}") == 0 &&
          !strcmp(link_msg_get(&m, "s"), "a\"b\\c\nd"));
    check("parse_missing_key_default", parse(&m, "{\"a\":1}") == 0 &&
          link_msg_get(&m, "zz") == NULL && link_msg_int(&m, "zz", 9) == 9);
    check("parse_number_before_brace", parse(&m, "{\"a\":5}") == 0 &&
          link_msg_int(&m, "a", 0) == 5);
    check("parse_number_space_brace", parse(&m, "{\"a\":5 }") == 0 &&
          link_msg_int(&m, "a", 0) == 5);
    check("parse_number_space_comma", parse(&m, "{\"a\":5 ,\"b\":6}") == 0 &&
          link_msg_int(&m, "b", 0) == 6);
}

static void test_reject(void)
{
    link_msg m;
    check("reject_text", parse(&m, "hello") == -1);
    check("reject_array", parse(&m, "[1,2]") == -1);
    check("reject_nested", parse(&m, "{\"a\":{\"b\":1}}") == -1);
    check("reject_float", parse(&m, "{\"a\":1.5}") == -1);
    check("reject_null", parse(&m, "{\"a\":null}") == -1);
    check("reject_unclosed", parse(&m, "{\"a\":1") == -1);
    check("reject_unclosed_string", parse(&m, "{\"a\":\"x}") == -1);
    check("reject_trailing", parse(&m, "{\"a\":1} x") == -1);
    check("reject_missing_colon", parse(&m, "{\"a\" 1}") == -1);
    check("reject_bad_escape", parse(&m, "{\"a\":\"\\t\"}") == -1);
    check("reject_trailing_comma", parse(&m, "{\"a\":1,}") == -1);
    check("reject_long_key", parse(&m, "{\"abcdefghijklmnop\":1}") == -1);
    check("accept_max_key", parse(&m, "{\"abcdefghijklmno\":1}") == 0);
}

static void test_limits(void)
{
    link_msg m;
    char line[600], val[300];
    int i;

    memset(val, 'v', 256);
    val[256] = 0;
    snprintf(line, sizeof line, "{\"a\":\"%s\"}", val);
    check("reject_value_256", parse(&m, line) == -1);
    val[255] = 0;
    snprintf(line, sizeof line, "{\"a\":\"%s\"}", val);
    check("accept_value_255", parse(&m, line) == 0);

    strcpy(line, "{");
    for (i = 0; i < 17; i++)
        snprintf(line + strlen(line), sizeof line - strlen(line),
                 "%s\"k%d\":1", i ? "," : "", i);
    strcat(line, "}");
    check("reject_17_fields", parse(&m, line) == -1);

    strcpy(line, "{");
    for (i = 0; i < 16; i++)
        snprintf(line + strlen(line), sizeof line - strlen(line),
                 "%s\"k%d\":1", i ? "," : "", i);
    strcat(line, "}");
    check("accept_16_fields", parse(&m, line) == 0 && m.n == 16);

    check("reject_embedded_nul", link_msg_parse(&m, "{\"a\":\0 1}", 9) == -1);
}

static void test_build(void)
{
    char out[LINK_LINE_MAX + 8];
    link_build b;
    link_msg m;
    int n;

    link_build_begin(&b, out, sizeof out);
    link_build_int(&b, "id", 12);
    link_build_str(&b, "cmd", "hello");
    link_build_bool(&b, "x", 1);
    n = link_build_end(&b);
    check("build_text", n > 0 &&
          !strcmp(out, "{\"id\":12,\"cmd\":\"hello\",\"x\":true}\n"));

    link_build_begin(&b, out, sizeof out);
    link_build_int(&b, "n", -7);
    link_build_str(&b, "s", "a\"b\\c\nd\te");
    n = link_build_end(&b);
    check("build_roundtrip", n > 0 && link_msg_parse(&m, out, (size_t)n - 1) == 0 &&
          link_msg_int(&m, "n", 0) == -7 &&
          !strcmp(link_msg_get(&m, "s"), "a\"b\\c\nd e"));

    link_build_begin(&b, out, 16);
    link_build_str(&b, "key", "a value too long for the buffer");
    check("build_overflow_small_buffer", link_build_end(&b) == -1);

    {
        char big[400], lg[LINK_LINE_MAX + 8];
        memset(big, 'z', 255); big[255] = 0;
        link_build_begin(&b, lg, sizeof lg);
        link_build_str(&b, "a", big);
        link_build_str(&b, "b", big);
        check("build_over_511", link_build_end(&b) == -1);
    }
    link_build_begin(&b, out, sizeof out);
    link_build_str(&b, "k", "v");
    link_build_str(&b, "this_key_is_too_long", "v");
    check("build_long_key", link_build_end(&b) == -1);
    link_build_begin(&b, out, sizeof out);
    link_build_int(&b, "min", -9223372036854775807L - 1);
    n = link_build_end(&b);
    check("build_long_min", n > 0 && strstr(out, "-9223372036854775808") != NULL);
}

static int pair(int fds[2])
{
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds)) return -1;
    fcntl(fds[0], F_SETFL, O_NONBLOCK);
    fcntl(fds[1], F_SETFL, O_NONBLOCK);
    return 0;
}

static void push(int fd, const char *s)
{
    if (write(fd, s, strlen(s)) < 0) failures++;
}

static void test_stream(void)
{
    int fds[2];
    link_t l;
    link_msg m;
    char big[1200];

    pair(fds);
    link_init(&l, fds[0]);
    check("poll_none_yet", link_poll(&l, &m) == 0);

    push(fds[1], "{\"ev\":\"rf");
    check("poll_partial", link_poll(&l, &m) == 0);
    push(fds[1], "id\",\"uid\":\"04a1\"}\n");
    check("poll_split_line", link_poll(&l, &m) == 1 &&
          !strcmp(link_msg_get(&m, "ev"), "rfid") &&
          !strcmp(link_msg_get(&m, "uid"), "04a1"));

    push(fds[1], "{\"a\":1}\n{\"a\":2}\r\n\n{\"a\":3}\n");
    check("poll_three_lines_1", link_poll(&l, &m) == 1 && link_msg_int(&m, "a", 0) == 1);
    check("poll_three_lines_2", link_poll(&l, &m) == 1 && link_msg_int(&m, "a", 0) == 2);
    check("poll_three_lines_3", link_poll(&l, &m) == 1 && link_msg_int(&m, "a", 0) == 3);
    check("poll_then_empty", link_poll(&l, &m) == 0 && l.dropped == 0);

    push(fds[1], "garbage\n{\"a\":4}\n");
    check("poll_skips_garbage", link_poll(&l, &m) == 1 &&
          link_msg_int(&m, "a", 0) == 4 && l.dropped == 1);

    memset(big, 'x', 800);
    big[800] = '\n';
    big[801] = 0;
    push(fds[1], big);
    push(fds[1], "{\"a\":5}\n");
    check("poll_overlong_then_good", link_poll(&l, &m) == 1 &&
          link_msg_int(&m, "a", 0) == 5 && l.dropped == 2);

    /* an overlong line that arrives in pieces, with no newline for a while */
    memset(big, 'y', 1100);
    big[1100] = 0;
    push(fds[1], big);
    check("poll_overlong_no_newline", link_poll(&l, &m) == 0);
    push(fds[1], big);
    check("poll_overlong_still_going", link_poll(&l, &m) == 0);
    push(fds[1], "tail\n{\"a\":6}\n");
    check("poll_resync_after_overlong", link_poll(&l, &m) == 1 &&
          link_msg_int(&m, "a", 0) == 6 && l.dropped == 3);

    /* a full-length (511 byte) line sent with CRLF, split between \r and \n */
    {
        unsigned long d0 = l.dropped;
        char v[249];
        memset(v, 'z', 248);
        v[248] = 0;
        int n = snprintf(big, sizeof big, "{\"a\":\"%s\",\"b\":\"%s\"}\r", v, v);
        push(fds[1], big);
        check("poll_max_crlf_split_waits", n == LINK_LINE_MAX + 1 && link_poll(&l, &m) == 0);
        push(fds[1], "\n");
        check("poll_max_crlf_split_kept", link_poll(&l, &m) == 1 && link_msg_get(&m, "b") &&
              strlen(link_msg_get(&m, "b")) == 248 && l.dropped == d0);
        big[n - 1] = ' ';                       /* 512 bytes, no \r: too long */
        push(fds[1], big);
        push(fds[1], "\n{\"a\":7}\n");
        check("poll_512_without_cr_dropped", link_poll(&l, &m) == 1 &&
              link_msg_int(&m, "a", 0) == 7 && l.dropped == d0 + 1);
    }

    close(fds[1]);
    check("poll_closed", link_poll(&l, &m) == -1);
    close(fds[0]);
}

/* ---- fake board: answers hello, ping, reset, anything else "unknown" ---- */

static void board_step(int fd)
{
    static link_t b;
    link_msg m;
    char out[LINK_LINE_MAX + 8];
    link_build o;
    const char *cmd;
    long id;
    int n;

    if (b.fd != fd) link_init(&b, fd);
    while (link_poll(&b, &m) == 1) {
        id = link_msg_int(&m, "id", 0);
        cmd = link_msg_get(&m, "cmd");
        if (!id || !cmd) continue;
        link_build_begin(&o, out, sizeof out);
        link_build_int(&o, "id", id);
        if (!strcmp(cmd, "hello")) {
            link_build_bool(&o, "ok", 1);
            link_build_int(&o, "v", 1);
            link_build_str(&o, "fw", "fake-0.1");
            link_build_str(&o, "caps", "subghz,nfc,rfid,ir");
        } else if (!strcmp(cmd, "ping") || !strcmp(cmd, "reset")) {
            link_build_bool(&o, "ok", 1);
        } else if (!strcmp(cmd, "rfid.read")) {
            link_build_bool(&o, "ok", 1);
            n = link_build_end(&o);
            write(fd, out, (size_t)n);
            link_build_begin(&o, out, sizeof out);
            link_build_str(&o, "ev", "rfid");
            link_build_str(&o, "uid", "04a1b2c3");
        } else {
            link_build_bool(&o, "ok", 0);
            link_build_str(&o, "err", "unknown");
        }
        n = link_build_end(&o);
        write(fd, out, (size_t)n);
    }
}

static int ask(link_t *host, int board_fd, link_msg *reply, long id,
               const char *cmd)
{
    char out[LINK_LINE_MAX + 8];
    link_build b;
    int n;

    link_build_begin(&b, out, sizeof out);
    link_build_int(&b, "id", id);
    link_build_str(&b, "cmd", cmd);
    n = link_build_end(&b);
    link_write(host, out, (size_t)n);
    board_step(board_fd);
    return link_poll(host, reply);
}

static void test_fake_board(void)
{
    int fds[2];
    link_t host;
    link_msg m;

    pair(fds);
    link_init(&host, fds[0]);

    check("board_hello", ask(&host, fds[1], &m, 1, "hello") == 1 &&
          link_msg_int(&m, "id", 0) == 1 && link_msg_int(&m, "ok", 0) == 1 &&
          !strcmp(link_msg_get(&m, "caps"), "subghz,nfc,rfid,ir"));
    check("board_ping", ask(&host, fds[1], &m, 2, "ping") == 1 &&
          link_msg_int(&m, "ok", 0) == 1);
    check("board_unknown_cmd", ask(&host, fds[1], &m, 3, "fly") == 1 &&
          link_msg_int(&m, "ok", 1) == 0 && !strcmp(link_msg_get(&m, "err"), "unknown"));
    check("board_reply_then_event", ask(&host, fds[1], &m, 4, "rfid.read") == 1 &&
          link_msg_int(&m, "id", 0) == 4 && link_poll(&host, &m) == 1 &&
          !strcmp(link_msg_get(&m, "ev"), "rfid") &&
          !strcmp(link_msg_get(&m, "uid"), "04a1b2c3"));
    close(fds[0]);
    close(fds[1]);
}

int main(void)
{
    test_parse();
    test_reject();
    test_limits();
    test_build();
    test_stream();
    test_fake_board();
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
