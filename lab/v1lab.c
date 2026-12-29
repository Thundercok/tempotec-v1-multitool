#include "v1lab.h"

#include <alsa/asoundlib.h>
#include <fcntl.h>
#include <linux/input.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

static int in[4] = {-1, -1, -1, -1}, down[128], hit[128], fx, fy, finger, cx = -1, cy = -1, got, frame;
static double t0, last, dt;
static struct { double hz, at, gain, fall; } tone[8];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int sounding;

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

void lab_begin(void)
{
    char p[32];
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (gfx_open_device("/dev/fb0") != 0) {
        printf("no screen\n");
        exit(1);
    }
    for (int i = 0; i < 4; i++) {
        snprintf(p, sizeof p, "/dev/input/event%d", i);
        in[i] = open(p, O_RDONLY | O_NONBLOCK);
    }
    srand((unsigned)time(NULL));
    t0 = last = now();
}

static char key_of(int c)
{
    return c == KEY_PLAYPAUSE ? 'P' : c == KEY_NEXTSONG ? '>' : c == KEY_PREVIOUSSONG ? '<' : c == KEY_VOLUMEUP ? '+' : c == KEY_VOLUMEDOWN ? '-' : 0;
}

int lab_frame(void)
{
    struct input_event e;
    gfx_present();
    memset(hit, 0, sizeof hit);
    for (int i = 0; i < 4; i++)
        while (in[i] >= 0 && read(in[i], &e, sizeof e) == (ssize_t)sizeof e) {
            char k = e.type == EV_KEY ? key_of(e.code) : 0;
            if (k) {
                down[(int)k] = e.value != 0;
                hit[(int)k] |= e.value == 1;
            } else if (e.type == EV_ABS && e.code == ABS_MT_POSITION_X) {
                cx = e.value;
            } else if (e.type == EV_ABS && e.code == ABS_MT_POSITION_Y) {
                cy = e.value;
            } else if (e.type == EV_SYN && e.code == SYN_MT_REPORT) {
                frame = 1;
                if (cx > 0 || cy > 0)          /* 0,0 is a ghost */
                    got = 1, fx = cx, fy = cy;
                cx = cy = -1;
            } else if (e.type == EV_SYN && e.code == SYN_REPORT && frame) {
                finger = got;
                got = frame = 0;
            }
        }
    double t = now();
    if (t - last < 0.016) {
        usleep((useconds_t)((0.016 - (t - last)) * 1e6));
        t = now();
    }
    dt = t - last;
    last = t;
    return 1;
}

double lab_time(void) { return now() - t0; }
double lab_dt(void) { return dt; }
int lab_pressed(char k) { return hit[k & 127]; }
int lab_down(char k) { return down[k & 127]; }
double lab_random(void) { return rand() / (RAND_MAX + 1.0); }
int lab_touch(int *x, int *y)
{
    if (finger)
        *x = fx, *y = fy;
    return finger;
}

static void *play(void *a)
{
    snd_pcm_t *h;
    static int16_t b[512 * 2];
    (void)a;
    /* The volume is the player's: it is set before the program starts. */
    if (snd_pcm_open(&h, "hw:0,0", SND_PCM_STREAM_PLAYBACK, 0) < 0 ||
        snd_pcm_set_params(h, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, 44100, 0, 60000) < 0) {
        printf("no sound\n");
        return NULL;
    }
    for (;;) {
        pthread_mutex_lock(&mu);
        for (int i = 0; i < 512; i++) {
            double v = 0;
            for (int k = 0; k < 8; k++)
                if (tone[k].gain > 0.0005) {
                    v += sin(tone[k].at) * tone[k].gain;
                    tone[k].at += tone[k].hz * 2 * M_PI / 44100;
                    tone[k].gain *= tone[k].fall;
                }
            v = v > 1 ? 1 : v < -1 ? -1 : v;
            b[i * 2] = b[i * 2 + 1] = (int16_t)(v * 20000);
        }
        pthread_mutex_unlock(&mu);
        snd_pcm_sframes_t n = snd_pcm_writei(h, b, 512);
        if (n < 0 && snd_pcm_recover(h, (int)n, 1) < 0)
            return NULL;
    }
}

void lab_tone(double hz, double seconds, double loud)
{
    pthread_t t;
    int q = 0;
    pthread_mutex_lock(&mu);
    for (int k = 1; k < 8; k++)
        if (tone[k].gain < tone[q].gain)
            q = k;
    tone[q].hz = hz;
    tone[q].at = 0;
    tone[q].gain = loud < 0 ? 0 : loud > 1 ? 1 : loud;
    tone[q].fall = exp(-5.0 / ((seconds < 0.01 ? 0.01 : seconds) * 44100));
    pthread_mutex_unlock(&mu);
    if (!sounding++ && pthread_create(&t, NULL, play, NULL) == 0)
        pthread_detach(t);
}
