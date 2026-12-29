/* Scripts of one's own: what they say becomes lines, they end, fail, are stopped with
 * all they started, and are found by the name they give themselves. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/deck.h"

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static char got[DECK_COLS * 4 + 1];
static const char *at(int i)
{
    uint32_t l[DECK_COLS + 1];
    size_t n = 0;
    deck_line(i, l);
    for (int k = 0; l[k]; k++)
        got[n++] = l[k] < 128 ? (char)l[k] : l[k] == 0x111 ? 'D' : l[k] == 0x1ea1 ? 'A' : '?';
    got[n] = 0;
    return got;
}
#define FEED(s) deck_feed(s, (int)strlen(s))
static void put(const char *p, const char *b) { FILE *f = fopen(p, "w"); if (f) fputs(b, f), fclose(f); }
static deck_state_t until_over(int ms, int *code)
{
    for (; ms > 0 && deck_state(code, NULL) == DK_RUNNING; ms -= 10)
        usleep(10000);
    return deck_state(code, NULL);
}

int main(void)
{
    char dir[] = "/tmp/deckXXXXXX", p[64], b[200];
    int code = -1;
    if (!mkdtemp(dir) || chdir(dir) != 0)
        return 1;

    FEED("one\r\ntwo\r\n");
    OK(deck_lines() == 2 && strcmp(at(0), "one") == 0 && strcmp(at(1), "two") == 0, "lines");
    FEED("10%\r20%\r");
    OK(strcmp(at(2), "20%") == 0, "a line written over itself");
    FEED("\x1b[1;31mred\x1b[0m\x1b[K!\n");
    OK(strcmp(at(2), "red!") == 0, "colours are not letters");
    FEED("\xc4\x91\xe1");
    FEED("\xba\xa1t\n");
    OK(strcmp(at(3), "DAt") == 0, "Vietnamese, also cut in the middle of a letter");
    memset(b, 'x', 40), b[40] = 0;
    FEED(b);
    OK(strlen(at(4)) == DECK_COLS && strlen(at(5)) == 4, "a long line goes on in the next");
    FEED("\x1b[2J\x1b[Hfresh");
    OK(deck_lines() == 1 && strcmp(at(0), "fresh") == 0, "clears");
    for (int i = 0; i < 500; i++)
        snprintf(b, sizeof b, "\n%d", i), FEED(b);
    OK(deck_lines() == DECK_KEEP && strcmp(at(DECK_KEEP - 1), "499") == 0 && strcmp(at(0), "200") == 0, "the last 300 lines");

    put("b.sh", "# name: Second\n# about: Says hello\necho hello $DECK\nexit 0\n");
    put("a.sh", "echo oops >&2\nexit 3\n");
    put("long.sh", "# name: Zlong\nsleep 100 & echo $! > pid\ntrap '' TERM HUP\necho on\nsleep 100\n");
    put("bg.sh", "# name: Ybg\nsleep 60 &\necho done\n");
    put("notes.txt", "no\n"), put(".x.sh", "no\n");
    deck_script_t s[DECK_MAX];
    OK(deck_list(dir, s, DECK_MAX) == 4 && strcmp(s[0].name, "a") == 0 && strcmp(s[1].name, "Second") == 0 && strcmp(s[1].about, "Says hello") == 0,
       "found, by the names they give themselves");
    OK(deck_run(dir, "none.sh") == -1, "one that is not there");
    OK(deck_run(dir, "b.sh") == 0 && until_over(3000, &code) == DK_DONE && code == 0, "runs to its end");
    snprintf(b, sizeof b, "hello %s", dir);
    OK(strncmp(at(0), b, 20) == 0, "what it said");
    OK(deck_run(dir, "a.sh") == 0 && until_over(3000, &code) == DK_FAILED && code == 3 && strcmp(at(0), "oops") == 0, "a failure, with its number");
    OK(deck_run(dir, "bg.sh") == 0 && until_over(3000, &code) == DK_DONE && strcmp(at(0), "done") == 0, "what it left behind does not hold the page");

    OK(deck_run(dir, "long.sh") == 0, "one that never ends");
    for (int i = 0; i < 200 && strcmp(at(0), "on") != 0; i++)
        usleep(10000);
    OK(deck_run(dir, "b.sh") == -1, "one at a time");
    int pid = 0;
    FILE *f = fopen("pid", "r");
    if (f) {
        if (fscanf(f, "%d", &pid) != 1)
            pid = 0;
        fclose(f);
    }
    deck_stop();
    OK(until_over(5000, &code) == DK_STOPPED, "stopped, though it would not hear of it");
    usleep(100000);
    OK(pid > 0 && kill(pid, 0) != 0, "with what it had started");

    if (chdir("/") == 0) {
        snprintf(p, sizeof p, "rm -rf %s", dir);
        if (system(p) != 0)
            fail++;
    }
    printf("deck: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
