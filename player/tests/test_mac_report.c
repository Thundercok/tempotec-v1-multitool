/* "Save posture report" on the Mac's control screen: onto the card or not at all. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "mac_ui.h"
#include "maclink.h"

static int fails;
static char dir[] = "/tmp/macreportXXXXXX", report[64], text[4096];
static const char *root;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    fails += !ok;
}

static const char *card(void) { return root; }

static const char *saved(void)
{
    FILE *f = fopen(report, "r");
    text[0] = '\0';
    if (f) {
        text[fread(text, 1, sizeof text - 1, f)] = '\0';
        fclose(f);
    }
    return text;
}

int main(void)
{
    check(mkdtemp(dir) != NULL, "a place for the card");
    snprintf(report, sizeof report, "%s/host_posture.txt", dir);
    maclink_dir(dir);
    check(maclink_open(1000) == 0, "the link opens");
    maclink_line("hello 1 5 MacBook Air", 1000);
    maclink_line("gate open", 1000);
    maclink_line("fact screen on", 1000);
    maclink_line("fact exposed 8", 1000);
    macui_open(1000);
    macui_card(card);
    macui_enter(1000);
    check(strcmp(macui_screen_name(), "mac:control") == 0, "the control screen, on its first row");
    macui_action(ACT_PLAYPAUSE, 1100);
    check(access(report, F_OK) != 0, "no card: nothing is written");
    root = dir;
    macui_action(ACT_PLAYPAUSE, 1200);
    check(strstr(saved(), "Host: MacBook Air\n") && strstr(text, "Screen share: on\n") && strstr(text, "Exposed TCP:  8\n"),
          "a card: the report is on it");
    maclink_close();
    unlink(report);
    rmdir(dir);
    return fails != 0;
}
