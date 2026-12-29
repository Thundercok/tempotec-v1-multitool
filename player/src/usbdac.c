#include "usbdac.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static usbdac_info_t info;

static void set_state(usbdac_state_t st, const char *msg)
{
    pthread_mutex_lock(&mu);
    info.state = st;
    if (msg)
        snprintf(info.msg, sizeof info.msg, "%s", msg);
    pthread_mutex_unlock(&mu);
}

void usbdac_get_info(usbdac_info_t *out)
{
    if (!out)
        return;
    pthread_mutex_lock(&mu);
    *out = info;
    pthread_mutex_unlock(&mu);
}

int usbdac_active(void)
{
    pthread_mutex_lock(&mu);
    int a = info.state == USBDAC_STARTING || info.state == USBDAC_NO_CABLE ||
            info.state == USBDAC_WAITING || info.state == USBDAC_PLAYING ||
            info.state == USBDAC_STOPPING;
    pthread_mutex_unlock(&mu);
    return a;
}

#ifdef PLAYER_DEVICE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "audio.h"
#include "engine.h"
#include "rewind.h"
#include "proc.h"
#ifdef PLAYER_ALSA
#include <sched.h>
#endif

/* The names below are only changed by tests/test_usbdac.c. */
#ifndef UAC_DEV
#define UAC_DEV "/dev/uac_sa"
#endif
#ifndef UDC_CLASS
#define UDC_CLASS "/sys/class/udc"
#endif
#ifndef USBDAC_LOG
#define USBDAC_LOG "/tmp/v1-usbdac.log"
#endif
#define CHUNK_FRAMES 512            /* 4 KiB per read; tested 44.1..192 kHz */
#ifndef IDLE_SEC
#define IDLE_SEC 1.0                /* close DAC after 1 s without data */
#endif
#ifndef HUSH_SEC
#define HUSH_SEC 2.0                /* zeros for this long: the computer is silent */
#endif

static pthread_mutex_t wmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t worker;
static int worker_running;            /* to be joined: it may be over */
static volatile int stop_req;

int usbdac_cable(void)
{
    DIR *d = opendir(UDC_CLASS);
    if (!d)
        return 1;                   /* unknown: assume connected */
    struct dirent *e;
    int configured = 0;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.')
            continue;
        char path[280], st[32] = {0};
        snprintf(path, sizeof path, UDC_CLASS "/%s/state", e->d_name);
        FILE *f = fopen(path, "r");
        if (!f)
            continue;
        /* suspended: the computer sleeps, the cable is still in */
        if (fgets(st, sizeof st, f) &&
            (strncmp(st, "configured", 10) == 0 || strncmp(st, "suspended", 9) == 0))
            configured = 1;
        fclose(f);
        if (configured)
            break;
    }
    closedir(d);
    return configured;
}

static const char *script_path(void)
{
    const char *p = getenv("PLAYER_USBDAC");
    if (p && *p)
        return p;
    if (access("/usr/data/bin/v1-usbdac", X_OK) == 0)
        return "/usr/data/bin/v1-usbdac";
    return "/usr/bin/v1-usbdac";
}

/* The largest sample of each side, 0..32768. */
static void peaks(const int32_t *b, unsigned frames, int pk[2])
{
    uint32_t top[2] = {0, 0};
    for (unsigned i = 0; i < frames * 2; i++) {
        uint32_t v = b[i] < 0 ? 0u - (uint32_t)b[i] : (uint32_t)b[i];
        if (v > top[i & 1])
            top[i & 1] = v;
    }
    pk[0] = (int)(top[0] >> 16);
    pk[1] = (int)(top[1] >> 16);
}

/* What the script says goes to USBDAC_LOG, from its start each time. */
static int run_script(const char *cmd)
{
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        int in = open("/dev/null", O_RDONLY);
        if (in >= 0)
            dup2(in, STDIN_FILENO);
        int log = open(USBDAC_LOG, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (log >= 0) {
            dup2(log, STDOUT_FILENO);
            dup2(log, STDERR_FILENO);
        }
        proc_close_from3();
        execl("/bin/sh", "sh", script_path(), cmd, "--detached", (char *)NULL);
        _exit(127);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR)
            return -1;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -1;
}

/* The script's last line: why it gave up. */
static void script_reason(char *out, size_t cap)
{
    char line[128];
    snprintf(out, cap, "The USB port did not switch");
    FILE *f = fopen(USBDAC_LOG, "r");
    if (!f)
        return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0])
            snprintf(out, cap, "%.*s", (int)cap - 1, line);
    }
    fclose(f);
    if (out[0] >= 'a' && out[0] <= 'z')
        out[0] = (char)(out[0] - 32);
}

/* The engine writes the volume only while it plays, and here it does not: the
 * pump has to. Before the first sound too, or the DAC may still be at 0 dB.
 * 1 when the DAC took it; else the samples are turned down in soft_volume(). */
static int put_volume(int *vol)
{
    *vol = engine_volume();
    return audio_set_volume(*vol, VOL_MAX, 0, engine_balance());
}

static void soft_volume(int32_t *b, unsigned vals, int vol)
{
    double k = vol > 0;
    for (int i = vol; i < VOL_MAX; i++)
        k *= 0.70794578;                /* 3 dB, as the DAC's own steps */
    int64_t q = (int64_t)(k * (1 << 24) + 0.5);
    for (unsigned i = 0; i < vals; i++)
        b[i] = (int32_t)((b[i] * q) >> 24);
}

/* Ahead of the screen while sound goes out, as the engine's own thread; not
 * while the script runs, which would inherit it. */
static void rush(int on)
{
#ifdef PLAYER_ALSA
    struct sched_param sp = {.sched_priority = on ? 10 : 0};
    pthread_setschedparam(pthread_self(), on ? SCHED_FIFO : SCHED_OTHER, &sp);
#else
    (void)on;
#endif
}

static double now_sec(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static unsigned query_rate(int fd)
{
    unsigned u[3] = {0};
    return ioctl(fd, 1, u) == 0 ? u[1] : 0;
}

/* The DAC takes about half a second to open, and the kernel keeps less than that: what
 * waits by then is old, and more was lost behind it. Without this the song played its
 * first 0.16 s, jumped 0.45 s, and the full ring kept losing frames (seen on the V1,
 * docs/hardware.md). Bounded, should the computer send faster than we throw away. */
static void drop_old(int fd, int32_t *buf, size_t n)
{
    for (int i = 0; i < 400 && read(fd, buf, n) > 0; i++)
        ;
}

static void *pump_thread(void *arg)
{
    (void)arg;
    set_state(USBDAC_STARTING, "Binding USB audio");
    if (run_script("gadget-on") != 0) {
        char why[64];
        script_reason(why, sizeof why);
        set_state(USBDAC_FAILED, why);
        return NULL;
    }

    int fd = -1;
    for (int i = 0; i < 60 && fd < 0 && !stop_req; i++) {
        fd = open(UAC_DEV, O_RDWR);
        if (fd < 0)
            usleep(100000);
    }
    if (stop_req) {
        if (fd >= 0)
            close(fd);
        run_script("gadget-off");
        set_state(USBDAC_OFF, "");
        return NULL;
    }
    if (fd < 0) {
        char m[64];
        snprintf(m, sizeof m, "open %s: %s", UAC_DEV, strerror(errno));
        run_script("gadget-off");
        set_state(USBDAC_FAILED, m);
        return NULL;
    }

    static int32_t buf[CHUNK_FRAMES * 2];
    unsigned rate = query_rate(fd), open_rate = 0;
    double last_data = 0, last_sound = 0, next_poll = now_sec() + 1.0;

    int cable = usbdac_cable();
    pthread_mutex_lock(&mu);
    info.cable_ok = cable;
    info.rate = rate;
    info.bits = 0;
    info.ring_half = 0;
    info.level[0] = info.level[1] = info.silent = 0;
    info.frames = 0;
    info.underruns = 0;
    info.state = cable ? USBDAC_WAITING : USBDAC_NO_CABLE;
    snprintf(info.msg, sizeof info.msg, "%s",
             cable ? "Waiting for computer" : "No USB cable");
    pthread_mutex_unlock(&mu);

    int open_err = 0, vol;
    (void)rw_open(0);                      /* without the memory for it: no Rewind */
    rush(1);
    while (!stop_req) {
        ssize_t n = read(fd, buf, sizeof buf);
        double t = now_sec();
        if (n > 0) {
            last_data = t;
            unsigned r_now = rate ? rate : query_rate(fd);
            if (r_now && r_now != rate)
                rate = r_now;
            int hw = put_volume(&vol);
            if (open_rate != rate && rate > 0) {
                if (audio_open(rate, 2) != 0) {
                    open_err = 1;
                    open_rate = 0;
                    char m[64];
                    snprintf(m, sizeof m, "DAC refused %u Hz", rate);
                    set_state(USBDAC_WAITING, m);
                    usleep(50000);
                    continue;
                }
                open_err = 0;
                audio_stats_t s;
                audio_get_stats(&s);
                open_rate = rate;
                last_sound = now_sec();         /* it has HUSH_SEC to make itself heard */
                pthread_mutex_lock(&mu);
                info.cable_ok = 1;
                info.state = USBDAC_PLAYING;
                info.rate = rate;
                info.bits = s.bits;
                info.underruns = s.underruns;
                snprintf(info.msg, sizeof info.msg, "Playing");
                pthread_mutex_unlock(&mu);
                drop_old(fd, buf, sizeof buf);
                continue;
            }
            if (open_rate) {
                unsigned f = (unsigned)n / 8;
                int pk[2];
                peaks(buf, f, pk);
                if (pk[0] || pk[1])
                    last_sound = t;
                rw_feed(buf, f, rate);          /* as the computer sent it */
                if (!hw)
                    soft_volume(buf, f * 2, vol);
                if (audio_write32(buf, f) != 0) {
                    audio_close();          /* opened again with the next block */
                    open_rate = 0;
                    usleep(20000);
                    continue;
                }
                pthread_mutex_lock(&mu);
                info.frames += f;
                for (int i = 0; i < 2; i++)
                    info.level[i] = pk[i] > info.level[i] ? pk[i] : info.level[i] * 7 / 8;
                info.silent = t - last_sound > HUSH_SEC;
                pthread_mutex_unlock(&mu);
            }
        } else {
            if (n == 0) {
                usleep(2000);
            } else {
                unsigned r = query_rate(fd);
                if (r && r != rate) {
                    rate = r;
                    open_err = 0;
                    pthread_mutex_lock(&mu);
                    info.rate = rate;
                    pthread_mutex_unlock(&mu);
                }
                usleep(10000);
            }
            if (open_rate && t - last_data > IDLE_SEC) {
                audio_close();
                open_rate = 0;
                int c = usbdac_cable();
                pthread_mutex_lock(&mu);
                info.cable_ok = c;
                info.level[0] = info.level[1] = info.silent = 0;
                info.state = c ? USBDAC_WAITING : USBDAC_NO_CABLE;
                snprintf(info.msg, sizeof info.msg, "%s",
                         c ? "Waiting for computer" : "No USB cable");
                pthread_mutex_unlock(&mu);
            }
        }
        if (t >= next_poll) {
            int ready = 0;
            if (ioctl(fd, 0, &ready) != 0)
                ready = 0;
            int c = usbdac_cable();
            unsigned r = query_rate(fd);
            audio_stats_t s;
            audio_get_stats(&s);
            if (!c && open_rate) {
                audio_close();
                open_rate = 0;
                open_err = 0;
            }
            pthread_mutex_lock(&mu);
            info.cable_ok = c;
            info.ring_half = ready ? 1 : 0;
            info.underruns = s.underruns;
            if (r && r != rate) {
                rate = r;
                info.rate = r;
                open_err = 0;
            }
            if (!open_rate && !stop_req) {
                info.level[0] = info.level[1] = info.silent = 0;
                info.state = c ? USBDAC_WAITING : USBDAC_NO_CABLE;
                if (!open_err)
                    snprintf(info.msg, sizeof info.msg, "%s",
                             c ? "Waiting for computer" : "No USB cable");
            }
            pthread_mutex_unlock(&mu);
            next_poll = t + 1.0;
        }
    }

    set_state(USBDAC_STOPPING, "Restoring USB");
    if (open_rate)
        audio_close();
    close(fd);
    rush(0);
    rw_close();
    run_script("gadget-off");
    set_state(USBDAC_OFF, "");
    return NULL;
}

int usbdac_start(void)
{
    pthread_mutex_lock(&wmu);
    if (usbdac_active()) {
        pthread_mutex_unlock(&wmu);
        return 0;
    }
    if (worker_running) {
        pthread_join(worker, NULL);
        worker_running = 0;
    }
    stop_req = 0;
    set_state(USBDAC_STARTING, "Binding USB audio");
    if (pthread_create(&worker, NULL, pump_thread, NULL) != 0) {
        set_state(USBDAC_FAILED, "Cannot start USB DAC thread");
        pthread_mutex_unlock(&wmu);
        return -1;
    }
    worker_running = 1;
    pthread_mutex_unlock(&wmu);
    return 0;
}

void usbdac_stop(void)
{
    pthread_mutex_lock(&wmu);
    if (!usbdac_active()) {             /* it failed, or it is over: nothing runs */
        set_state(USBDAC_OFF, "");
        pthread_mutex_unlock(&wmu);
        return;
    }
    stop_req = 1;
    set_state(USBDAC_STOPPING, "Restoring USB");
    pthread_mutex_unlock(&wmu);
}

void usbdac_shutdown(void)
{
    pthread_mutex_lock(&wmu);
    if (worker_running) {
        stop_req = 1;
        pthread_join(worker, NULL);
        worker_running = 0;
    }
    pthread_mutex_unlock(&wmu);
    set_state(USBDAC_OFF, "");
}

#else /* host build: nothing plays; a test shows what it wants shown */

int usbdac_cable(void) { return 1; }

static int sim;

void usbdac_sim(const usbdac_info_t *i)
{
    pthread_mutex_lock(&mu);
    sim = i != NULL;
    if (i)
        info = *i;
    else
        memset(&info, 0, sizeof info);
    info.simulated = 1;
    pthread_mutex_unlock(&mu);
}

int usbdac_start(void)
{
    set_state(sim ? USBDAC_STARTING : USBDAC_FAILED, sim ? "" : "Only on the V1");
    return sim ? 0 : -1;
}

void usbdac_stop(void)
{
    set_state(USBDAC_OFF, "");
}

void usbdac_shutdown(void)
{
    set_state(USBDAC_OFF, "");
}

#endif
