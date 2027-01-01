/* The USB DAC pump (src/usbdac.c) as the V1 runs it, with a made-up /dev/uac_sa,
 * DAC and v1-usbdac script: volume before the first sound, rate changes, a
 * silent computer, a pulled cable, a DAC that will not play, start and stop. */
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fake_ioctl(int fd, unsigned long req, void *arg);
static ssize_t fake_read(int fd, void *buf, size_t n);

#define PLAYER_DEVICE
#define UAC_DEV "uac_sa"
#define UDC_CLASS "udc"
#define USBDAC_LOG "log"
#define IDLE_SEC 0.15
#define ioctl(fd, req, arg) fake_ioctl(fd, req, arg)
#define read(fd, buf, n) fake_read(fd, buf, n)
#define HUSH_SEC 0.3
#include "../src/usbdac.c"
#undef ioctl
#undef read

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static volatile int streaming, hush, host_rate = 44100, vol = 8, dac_refuses, dac_breaks, no_mixer;
static volatile int backlog, wait_backlog, first_sample;       /* blocks that came while the DAC opened */
static volatile int opened_rate, opens, closes, writes, vol_at_open = -1, hw_vol = -1, last_sample;

int engine_volume(void) { return vol; }
int engine_balance(void) { return 0; }
int audio_set_volume(int step, int max, int g, int b)
{
    (void)max; (void)g; (void)b;
    if (no_mixer)
        return 0;
    hw_vol = step;
    return 1;
}
int audio_open(unsigned r, unsigned ch)
{
    (void)ch;
    if (dac_refuses)
        return -1;
    vol_at_open = hw_vol;
    backlog = wait_backlog;
    first_sample = 0;
    opened_rate = (int)r;
    opens++;
    return 0;
}
void audio_close(void) { if (opened_rate) closes++; opened_rate = 0; }
int audio_write32(const int32_t *b, unsigned n)
{
    usleep(1000);
    if (dac_breaks || !opened_rate)
        return -1;
    if (!first_sample)
        first_sample = b[0];
    last_sample = b[0];
    writes += (int)n;
    return 0;
}
void audio_get_stats(audio_stats_t *s) { memset(s, 0, sizeof *s); s->bits = 24; }

static int fake_ioctl(int fd, unsigned long req, void *arg)
{
    (void)fd;
    if (req == 1) {
        unsigned *u = arg;
        u[0] = 1, u[1] = (unsigned)host_rate, u[2] = 32;
    } else {
        *(int *)arg = 1;
    }
    return 0;
}
/* As the kernel: -1 once when the rate changed, 0 when nothing waits. */
static ssize_t fake_read(int fd, void *buf, size_t n)
{
    static int told = 44100;
    (void)fd;
    if (host_rate != told) {
        told = host_rate;
        return -1;
    }
    if (!streaming)
        return 0;
    int old = backlog > 0;
    if (old && --backlog == 0)
        backlog = -1;
    else if (backlog < 0)
        return backlog = 0;                   /* all of it read: nothing waits for a moment */
    for (size_t i = 0; i < n / 4; i++)
        ((int32_t *)buf)[i] = hush ? 0 : old ? 1 << 20 : 1 << (i & 1 ? 26 : 28);   /* right: 12 dB less */
    return (ssize_t)n;
}

static void put(const char *p, const char *body)
{
    FILE *f = fopen(p, "w");
    if (f) {
        fputs(body, f);
        fclose(f);
    }
}
static usbdac_info_t now_is(void) { usbdac_info_t i; usbdac_get_info(&i); return i; }
static int until(usbdac_state_t st, int ms)
{
    for (; ms > 0 && now_is().state != st; ms -= 5)
        usleep(5000);
    return now_is().state == st;
}
#define WAIT(c, ms) do { for (int w_ = ms; w_ > 0 && !(c); w_ -= 5) usleep(5000); } while (0)
static int said(const char *what)
{
    char b[256] = "";
    FILE *f = fopen("calls", "r");
    size_t n = f ? fread(b, 1, sizeof b - 1, f) : 0;
    b[n] = 0;
    if (f)
        fclose(f);
    return strstr(b, what) != NULL;
}

int main(void)
{
    char dir[] = "/tmp/usbdacXXXXXX";
    if (!mkdtemp(dir) || chdir(dir) != 0)
        return 1;
    mkdir("udc", 0755);
    mkdir("udc/x", 0755);
    put("udc/x/state", "configured\n");
    put("uac_sa", "");
    put("tool", "echo \"$1\" >> calls\n[ -e refuse ] && { echo first; echo 'no way in'; exit 1; }\nexit 0\n");
    setenv("PLAYER_USBDAC", "./tool", 1);

    OK(!usbdac_active(), "off at first");
    OK(usbdac_start() == 0 && usbdac_active(), "start");
    OK(until(USBDAC_WAITING, 2000), "waits for the computer");
    OK(opens == 0, "the DAC is left alone until sound comes");
    wait_backlog = 14;
    streaming = 1;
    OK(until(USBDAC_PLAYING, 1000), "plays");
    WAIT(first_sample, 500);
    OK(first_sample == 1 << 28, "what came while the DAC opened is thrown away, not played late");
    wait_backlog = 0;
    OK(vol_at_open == 8, "the volume is set before the DAC opens, never full level");
    OK(opened_rate == 44100 && now_is().rate == 44100 && now_is().bits == 24, "at the computer's rate");
    WAIT(now_is().level[0] > 0, 500);
    OK(now_is().level[0] == 1 << 12 && now_is().level[1] == 1 << 10 && now_is().frames > 0,
       "a level for each side, and frames count");
    int steady = 1;
    for (int i = 0; i < 40; i++, usleep(1000))
        steady &= now_is().level[0] == 1 << 12;
    OK(steady, "an even sound has an even level");
    OK(!now_is().silent, "sound is not silence");
    hush = 1;
    WAIT(now_is().silent, 1500);
    OK(now_is().silent && now_is().state == USBDAC_PLAYING && now_is().level[0] < 1 << 6,
       "a stream of nothing is told apart from sound");
    hush = 0;
    WAIT(!now_is().silent, 500);
    OK(!now_is().silent, "and the sound that comes back too");
    vol = 11;
    WAIT(hw_vol == 11, 500);
    OK(hw_vol == 11, "a volume key while it plays reaches the DAC");
    host_rate = 96000;
    WAIT(opened_rate == 96000, 1500);
    OK(opened_rate == 96000, "follows a new rate");

    WAIT(rw_seconds() >= 1, 3000);
    OK(rw_seconds() >= 1, "Rewind keeps what the computer plays");
    no_mixer = 1;
    vol = 0;
    WAIT(last_sample == 0, 500);
    OK(last_sample == 0, "no volume control: the samples go silent at step 0");
    vol = 19;
    WAIT(last_sample != 0, 500);
    OK(last_sample > (1 << 27) && last_sample < (1 << 28), "and one step down is a little quieter");
    no_mixer = 0;

    dac_breaks = 1;
    WAIT(opened_rate == 0, 500);
    dac_breaks = 0;
    int w = writes;
    WAIT(writes > w, 1000);
    OK(writes > w, "a DAC that stopped is opened again");

    streaming = 0;
    OK(until(USBDAC_WAITING, 1500) && opened_rate == 0, "a silent computer: the DAC is closed");
    put("udc/x/state", "not attached\n");
    OK(until(USBDAC_NO_CABLE, 2500), "no cable");
    put("udc/x/state", "suspended\n");
    OK(until(USBDAC_WAITING, 2500), "a sleeping computer is not a missing cable");
    dac_refuses = 1;
    streaming = 1;
    WAIT(strstr(now_is().msg, "refused"), 1000);
    OK(strstr(now_is().msg, "DAC refused 96000 Hz") != NULL, "says what the DAC refused");
    dac_refuses = 0;
    OK(until(USBDAC_PLAYING, 1000), "and goes on when it can");

    int c = closes;
    usbdac_stop();
    OK(now_is().state == USBDAC_STOPPING || now_is().state == USBDAC_OFF, "stop does not wait");
    OK(until(USBDAC_OFF, 2000) && closes == c + 1 && said("gadget-off"), "off, DAC and USB given back");

    /* Something else may have the DAC by now: a stop with no sound leaves it. */
    streaming = 0;
    OK(usbdac_start() == 0 && until(USBDAC_WAITING, 2000), "starts again");
    opened_rate = 1;
    usbdac_stop();
    OK(until(USBDAC_OFF, 2000) && opened_rate == 1, "a stop with no sound does not close the DAC");
    opened_rate = 0;

    put("refuse", "");
    usbdac_start();
    OK(until(USBDAC_FAILED, 2000) && strcmp(now_is().msg, "No way in") == 0, "a script that gives up: its last line");
    usbdac_stop();
    OK(now_is().state == USBDAC_OFF, "Stop after a failure is Off, not Stopping for ever");
    unlink("refuse");
    OK(usbdac_start() == 0 && until(USBDAC_WAITING, 2000), "and it can start after that");
    usbdac_shutdown();
    OK(!usbdac_active(), "shutdown waits for the end");

    if (chdir("/") == 0) {
        char cmd[64];
        snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
        if (system(cmd) != 0)
            fail++;
    }
    printf("usbdac: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
