/* The line to the Mac: real FIFOs, this test is the Mac. */
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "maclink.h"

static int fails, in_fd, out_fd;
static char dir[] = "/tmp/maclinkXXXXXX", said[4096];

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    fails += !ok;
}

static void mac(const char *s) { check(write(in_fd, s, strlen(s)) == (ssize_t)strlen(s), "the Mac can write"); }

static const char *v1(void)
{
    ssize_t n = read(out_fd, said, sizeof said - 1);
    said[n > 0 ? n : 0] = '\0';
    return said;
}

int main(void)
{
    const maclink_t *m = maclink();
    char p[64], big[600];
    long t = 1000;
    signal(SIGPIPE, SIG_IGN);
    check(mkdtemp(dir) != NULL, "a place for the FIFOs");
    maclink_dir(dir);
    check(maclink_open(t) == 0 && maclink_open(t) == 0, "opens, also twice");
    maclink_tick(t);
    check(maclink_send("do x") != 0, "nobody listens: said so");
    snprintf(p, sizeof p, "%s/v1mac.out", dir);
    out_fd = open(p, O_RDONLY | O_NONBLOCK);
    snprintf(p, sizeof p, "%s/v1mac.in", dir);
    in_fd = open(p, O_WRONLY | O_NONBLOCK);
    maclink_tick(t += 600);
    check(strcmp(v1(), "hi 1\n") == 0, "says hi when the Mac listens, and nothing older");
    mac("alive\nfact app Safari\n");
    maclink_tick(t += 100);
    check(!m->up && !m->fact[ML_APP][0], "nothing counts before hello");
    maclink_tick(t += 2000);
    check(strcmp(v1(), "alive\n") == 0, "alive every 2 s");
    mac("alive\n");
    maclink_tick(t += 100);
    check(strcmp(v1(), "hi 1\n") == 0, "a Mac without hello is asked again");
    mac("hello 2 5 MacBook Air\nhello 1 0 MacBook Air\nhello 1 4294967296 X\nhello 1 7\n");
    maclink_tick(t += 100);
    check(!m->up, "a wrong hello is none");
    mac("hello 1 4294967295 MacBook Air\r\nfact cpu 12\r\nfact app Vis");
    check(maclink_tick(t += 100) == 1 && m->up && m->seed == 4294967295u && strcmp(m->model, "MacBook Air") == 0,
          "hello, with a terminal's line ends");
    mac("ual Studio Code\nfact nonsense 1\nwhat is this\n\n");
    maclink_tick(t += 100);
    check(strcmp(m->fact[ML_APP], "Visual Studio Code") == 0 && maclink_int(ML_CPU, -1) == 12 &&
          maclink_int(ML_MEM, -1) == -1 && maclink_int(ML_APP, -7) == -7, "a line in two halves; facts as numbers");
    memset(big, 'x', sizeof big);
    memcpy(big, "fact os ", 8);
    big[sizeof big - 2] = '\n';
    big[sizeof big - 1] = '\0';
    mac(big);
    mac("fact chip Apple M3\n");
    maclink_tick(t += 100);
    check(!m->fact[ML_OS][0] && strcmp(m->fact[ML_CHIP], "Apple M3") == 0, "a line too long is dropped whole");
    mac("nodes 4\nnode port 5000 ControlCenter\nnode port 7000 x\nnode app 0 Notes\n");
    maclink_tick(t += 100);
    check(m->nnode == 0, "half a list does not count");
    mac("node app 0 aaaaaaaaaaaaaaaaaaaaaaế\nnode app 0 more\nnodes 99\n");
    maclink_tick(t += 100);
    check(m->nnode == 4 && m->node[0].port == 5000 && !m->node[2].port && strlen(m->node[3].name) == 22,
          "four nodes; a long name ends at a whole letter");
    mac("acts 3\nact vol level Volume\nact mute flip Mute\nact out pick Sound output\nval vol 40\nval mute 1\nval none 3\n"
        "opts out 2\nopt out 0 Speakers\nopt out 1 Headphones\nval out 1\n");
    maclink_tick(t += 100);
    check(m->nact == 3 && m->act[0].val == 40 && m->act[1].kind == ML_FLIP && m->act[2].nopt == 2 &&
          strcmp(m->act[2].opt[1], "Headphones") == 0, "what it can do, and where that stands");
    mac("acts 2\nact lock tap Lock the screen\nact out pick Sound output\n");
    maclink_tick(t += 100);
    check(m->nact == 2 && m->act[0].val == -1 && m->act[1].nopt == 2 && m->act[1].val == 1, "a new list keeps what is known");
    strcpy(big, "acts 60\n");
    write(in_fd, big, strlen(big));
    for (int i = 0; i < 60; i++) {
        snprintf(big, sizeof big, "act a%d tap Thing %d\n", i, i);
        write(in_fd, big, strlen(big));
    }
    write(in_fd, "opts a1 40\n", 11);
    for (int i = 0; i < 40; i++) {
        snprintf(big, sizeof big, "opt a1 %d Choice %d\n", i, i);
        write(in_fd, big, strlen(big));
    }
    maclink_tick(t += 100);
    check(m->nact == ML_ACTS && m->act[1].nopt == ML_OPTS, "too many: the first ones");
    mac("gate wait 3\n");
    maclink_tick(t += 100);
    check(m->gate == ML_WAIT, "after a loss: wait");
    mac("alive\n");
    maclink_tick(t += 3000);
    check(m->gate == ML_SHUT, "then try again");
    mac("gate open\ndid lock ok\nshow on\n");
    maclink_tick(t += 100);
    check(m->gate == ML_OPEN && m->show && m->dids == 1 && !m->why[0], "open; it did it; the show is on");
    mac("did lock no The screen is locked already\n");
    maclink_tick(t += 100);
    check(m->dids == 2 && strcmp(m->why, "The screen is locked already") == 0, "or why not");
    v1();
    check(maclink_send("do %s %d", "vol", 45) == 0 && strcmp(v1(), "do vol 45\n") == 0, "a command");
    memset(big, 'y', 300);
    big[300] = '\0';
    check(maclink_send("%s", big) != 0 && !*v1(), "never a line too long");
    check(maclink_tick(t += 6000) == 1 && !m->up && !m->show && m->gate == ML_SHUT, "6 s of silence: it is gone, and shut");
    mac("hello 1 9 MacBook Air\n");
    maclink_tick(t += 100);
    check(m->up && m->nact == 0, "hello again: from the start");
    close(out_fd);
    maclink_tick(t += 100);
    check(maclink_send("alive") != 0, "the reader is gone");
    out_fd = open(strcat(strcpy(p, dir), "/v1mac.out"), O_RDONLY | O_NONBLOCK);
    maclink_tick(t += 600);
    check(strstr(v1(), "hi 1\n") != NULL, "a new reader: hi again");
    srand(4);
    for (int i = 0; i < 200000; i++) {
        static const char *const w[] = { "hello", "1", "fact", "node", "nodes", "4", "acts", "act", "opts", "opt", "a", "val",
                                         "gate", "wait", "did", "no", "show", "on", "0", "-3", "99999999999999999999", "" };
        big[0] = '\0';
        for (int k = rand() % 6; k >= 0; k--)
            strcat(strcat(big, w[rand() % 22]), rand() % 9 ? " " : "  ");
        maclink_line(big, t);
    }
    check(m->nnode <= BREACH_NODES && m->nact <= ML_ACTS, "any words in any order do no harm");
    maclink_close();
    snprintf(p, sizeof p, "%s/v1mac.in", dir);
    check(access(p, F_OK) != 0 && !m->up && !m->model[0], "closes: no FIFO, nothing kept");
    maclink_close();
    rmdir(dir);
    if (!fails)
        puts("maclink: all checks OK");
    return fails != 0;
}
