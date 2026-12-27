/* btdac: the line parsers, and start/pair/connect/stop against stub scripts. */
#include "btdac.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static void put(const char *path, const char *body)
{
    FILE *f = fopen(path, "w");
    fputs(body, f);
    fclose(f);
}

static void spin(btdac_t *b, btd_state_t until, int ms_max)
{
    long t = 0;
    for (int i = 0; i < ms_max / 10 && b->state != until; i++) {
        btdac_tick(b, t += 10);
        usleep(10000);
    }
}

int main(void)
{
    char mac[18];
    /* agent lines */
    OK(btdac_parse_agent_line("[agent] Confirm passkey 123456 (yes/no): ", mac) == BTD_L_YES, "confirm");
    OK(btdac_parse_agent_line("\x1b[0;94m[agent]\x1b[0m Authorize service 0000110b-0000-1000-8000-00805f9b34fb (yes/no): ", mac) == BTD_L_YES, "authorize, colour codes");
    OK(btdac_parse_agent_line("[CHG] Device 02:00:00:00:00:02 Paired: yes", mac) == BTD_L_TRUST && !strcmp(mac, "02:00:00:00:00:02"), "paired");
    OK(btdac_parse_agent_line("[bluetooth]# [CHG] Device 02:00:00:00:00:02 Connected: yes\r", mac) == BTD_L_CONN && !strcmp(mac, "02:00:00:00:00:02"), "connected, prompt");
    OK(btdac_parse_agent_line("[CHG] Device 02:00:00:00:00:02 Connected: no", mac) == BTD_L_DISC, "disconnected");
    OK(btdac_parse_agent_line("[CHG] Controller 00:11:22:33:44:55 Discoverable: yes", mac) == BTD_L_NONE, "controller line");
    OK(btdac_parse_agent_line("[CHG] Device zz Paired: yes", mac) == BTD_L_NONE && !mac[0], "bad mac");
    OK(btdac_parse_agent_line("[CHG] Device 02:00:00:00:00:03 Name: Paired: yes", mac) == BTD_L_NONE && !mac[0],
       "a device named Paired: yes is not trusted");
    OK(btdac_parse_agent_line("[CHG] Device 02:00:00:00:00:03 Alias: x]# [CHG] Device 02:00:00:00:00:04 Paired: yes", mac) == BTD_L_NONE,
       "a name holding a prompt cannot forge a Paired line");
    OK(btdac_parse_agent_line("[CHG] Device 02:00:00:00:00:03 Name: Confirm passkey (yes/no)", mac) == BTD_L_NONE,
       "a device name is not an agent question");
    OK(btdac_parse_agent_line("[Sony WH]# [CHG] Device 02:00:00:00:00:02 Paired: yes", mac) == BTD_L_TRUST,
       "a device-name prompt is still stripped");
    OK(btdac_parse_agent_line(NULL, mac) == BTD_L_NONE, "NULL");

    /* bluealsa-aplay -L */
    char name[40], codec[16], m[18];
    unsigned rate;
    const char *l1 = "bluealsa:SRV=org.bluealsa,DEV=02:00:00:00:00:02,PROFILE=a2dp,DELAY=10000\n"
                     "    Galaxy S21, trusted, A2DP (AAC), 44100 Hz\n";
    OK(btdac_parse_list(l1, name, sizeof name, m, codec, sizeof codec, &rate) == 1, "list found");
    OK(!strcmp(name, "Galaxy S21") && !strcmp(m, "02:00:00:00:00:02") && !strcmp(codec, "AAC") && rate == 44100, "list fields");
    OK(btdac_parse_list("x\n    p, A2DP (LDAC), 96 kHz\n", name, sizeof name, m, codec, sizeof codec, &rate) == 0, "no DEV line");
    OK(btdac_parse_list("bluealsa:DEV=02:00:00:00:00:02,PROFILE=a2dp\n    Pixel, A2DP (SBC), 48.0 kHz\n", name, sizeof name, m, codec, sizeof codec, &rate) == 1 && rate == 48000 && !strcmp(codec, "SBC"), "kHz");
    OK(btdac_parse_list("bluealsa:DEV=02:00:00:00:00:02,PROFILE=sco\n    Pixel, HFP\n", name, sizeof name, m, codec, sizeof codec, &rate) == 0, "sco only");
    OK(btdac_parse_list("", NULL, 0, NULL, NULL, 0, NULL) == 0, "empty, NULL outs");

    /* lifecycle against stubs */
    char tmpl[] = "/tmp/btdacXXXXXX";
    char *d = mkdtemp(tmpl);
    char p[200];
    snprintf(p, sizeof p, "%s/bt-dac.sh", d);
    put(p, "echo \"$1\" >> \"$BTDAC_TMP/calls\"\n[ \"$1\" = start ] && [ -e \"$BTDAC_TMP/slowstart\" ] && sleep 2\n[ \"$1\" = start ] && [ -e \"$BTDAC_TMP/failstart\" ] && { echo 'bt-dac: error: DAC held by pid 7 (x)' >&2; exit 1; }\nexit 0\n");
    setenv("BTDAC_SCRIPT", p, 1);
    snprintf(p, sizeof p, "%s/btctl", d);
    put(p, "#!/bin/sh\nwhile read l; do echo \"$l\" >> \"$BTDAC_TMP/btctl.in\"; done\n");
    chmod(p, 0755);
    setenv("BTDAC_BTCTL", p, 1);
    snprintf(p, sizeof p, "%s/aplay", d);
    put(p, "#!/bin/sh\n[ -e \"$BTDAC_TMP/phone\" ] && printf 'bluealsa:DEV=02:00:00:00:00:02,PROFILE=a2dp\\n    Pixel 8, trusted, A2DP (AAC), 44100 Hz\\n'\nexit 0\n");
    chmod(p, 0755);
    setenv("BTDAC_APLAY", p, 1);
    setenv("BTDAC_TMP", d, 1);

    btdac_t b;
    btdac_init(&b);
    OK(btdac_start(&b) == 0 && b.state == BTD_STARTING, "start");
    OK(btdac_start(&b) == -1, "start twice");
    spin(&b, BTD_READY, 3000);
    OK(b.state == BTD_READY, "ready");
    OK(b.agent > 0, "agent runs");
    OK(!b.connected, "no phone yet");

    snprintf(p, sizeof p, "%s/phone", d);
    put(p, "1\n");
    for (int i = 0, t = 100000; i < 400 && !b.connected; i++) {
        btdac_tick(&b, t += 10);
        usleep(10000);
    }
    OK(b.connected && !strcmp(b.name, "Pixel 8") && !strcmp(b.codec, "AAC") && b.rate == 44100, "phone shown");

    /* The stub is a shell script: give it time to write down what it was told. */
    snprintf(p, sizeof p, "%s/btctl.in", d);
    for (int i = 0; i < 300; i++) {
        char got[256] = "";
        FILE *g = fopen(p, "r");
        if (g) { size_t n = fread(got, 1, sizeof got - 1, g); got[n] = '\0'; fclose(g); }
        if (strstr(got, "discoverable on"))
            break;
        usleep(10000);
    }

    btdac_stop(&b);
    OK(b.state == BTD_STOPPING && b.agent == 0, "stopping, agent gone");
    spin(&b, BTD_OFF, 3000);
    OK(b.state == BTD_OFF && !b.connected, "off");

    snprintf(p, sizeof p, "%s/calls", d);
    char calls[64] = "";
    FILE *f = fopen(p, "r");
    if (f) { size_t n = fread(calls, 1, sizeof calls - 1, f); calls[n] = '\0'; fclose(f); }
    OK(!strcmp(calls, "start\nstop\n"), "script got start then stop");

    snprintf(p, sizeof p, "%s/btctl.in", d);
    char in[256] = "";
    f = fopen(p, "r");
    if (f) { size_t n = fread(in, 1, sizeof in - 1, f); in[n] = '\0'; fclose(f); }
    OK(strstr(in, "agent NoInputNoOutput") && strstr(in, "default-agent"), "agent was set up");

    /* Stop while a slow start runs: returns at once, stops once start ends. */
    snprintf(p, sizeof p, "%s/calls", d);
    unlink(p);
    snprintf(p, sizeof p, "%s/slowstart", d);
    put(p, "1\n");
    btdac_init(&b);
    btdac_start(&b);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    btdac_stop(&b);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    long took = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000;
    OK(took < 200 && b.state == BTD_STOPPING, "stop during a slow start does not wait for it");
    spin(&b, BTD_OFF, 6000);
    OK(b.state == BTD_OFF && b.agent == 0, "then off, no agent started");
    snprintf(p, sizeof p, "%s/calls", d);
    calls[0] = '\0';
    f = fopen(p, "r");
    if (f) { size_t n = fread(calls, 1, sizeof calls - 1, f); calls[n] = '\0'; fclose(f); }
    OK(!strcmp(calls, "start\nstop\n"), "stop runs after start has ended");
    snprintf(p, sizeof p, "%s/slowstart", d);
    unlink(p);

    /* a failing start */
    snprintf(p, sizeof p, "%s/failstart", d);
    put(p, "1\n");
    btdac_init(&b);
    btdac_start(&b);
    spin(&b, BTD_FAILED, 3000);
    OK(b.state == BTD_FAILED && strstr(b.msg, "DAC held by pid 7"), "failure message");
    btdac_stop(&b);
    spin(&b, BTD_OFF, 3000);
    OK(b.state == BTD_OFF, "off after failure");

    printf("%d passed, %d failed\n", pass, fail);
    return fail != 0;
}
