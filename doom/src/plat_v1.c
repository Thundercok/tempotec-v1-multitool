/* The V1: /dev/fb0 (two pages of 240x320 RGB565), evdev keys and touch, ALSA, backlight. */
#include <alsa/asoundlib.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "mix.h"
#include "plat.h"
#include "touch.h"

#define LIGHT "/sys/class/backlight/backlight_pwm0/brightness"
#define N_IN 4
#define GIVE_UP_MS 3600000u            /* asleep this long: out, so the V1 can switch itself off */

static int in[N_IN] = {-1, -1, -1, -1}, fb = -1, light = -1;
static uint8_t *map;
static struct fb_var_screeninfo var;
static struct fb_fix_screeninfo fix;
static int pages, shown;
static uint32_t asleep;
static touch_t finger;

/* One thread sends the pictures: the panel takes 17 ms for one, and Doom goes on meanwhile. */
static pthread_t sender, player;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int todo = -1, stop, sending, sounding, quiet;
static unsigned breaks;

static uint32_t mono(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)((uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000);
}
uint32_t plat_ms(void) { return mono() - asleep; }
void plat_wait(uint32_t ms) { usleep(ms * 1000); }

static int light_get(void)
{
    int v = -1;
    FILE *f = fopen(LIGHT, "r");
    if (f) {
        if (fscanf(f, "%d", &v) != 1)
            v = -1;
        fclose(f);
    }
    return v;
}
static void light_set(int v)
{
    FILE *f = fopen(LIGHT, "w");
    if (f) {
        fprintf(f, "%d\n", v);
        fclose(f);
    }
}

static void pan(int page)
{
    struct fb_var_screeninfo v = var;
    v.yoffset = (unsigned)page * var.yres;
    ioctl(fb, FBIOPAN_DISPLAY, &v);
}

static void *send_pictures(void *a)
{
    (void)a;
    pthread_mutex_lock(&mu);
    for (;;) {
        while (todo < 0 && !stop)
            pthread_cond_wait(&cv, &mu);
        if (todo < 0)
            break;
        int p = todo;
        pthread_mutex_unlock(&mu);
        pan(p);
        pthread_mutex_lock(&mu);
        todo = -1;
        pthread_cond_broadcast(&cv);
    }
    pthread_mutex_unlock(&mu);
    return NULL;
}

int plat_open(void)
{
    const int grab = getenv("DOOM_NOGRAB") == NULL;   /* the tests press keys from outside */
    touch_init(&finger);
    /* The keys first: nothing pressed from here on reaches the player. */
    for (int i = 0; i < N_IN; i++) {
        char p[32];
        snprintf(p, sizeof p, "/dev/input/event%d", i);
        in[i] = open(p, O_RDONLY | O_NONBLOCK);
        if (in[i] >= 0 && grab)
            ioctl(in[i], EVIOCGRAB, 1);
    }
    fb = open("/dev/fb0", O_RDWR);
    if (fb < 0 || ioctl(fb, FBIOGET_VSCREENINFO, &var) != 0 || ioctl(fb, FBIOGET_FSCREENINFO, &fix) != 0 || var.xres != 240 ||
        var.yres != 320 || var.bits_per_pixel != 16 || var.red.offset != 11 || var.green.length != 6) {
        fprintf(stderr, "doom: not the screen it knows\n");
        return -1;
    }
    map = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0);
    if (map == MAP_FAILED) {
        map = NULL;
        return -1;
    }
    pages = var.yres_virtual >= 640 && fix.smem_len >= 640 * fix.line_length ? 2 : 1;
    light = light_get();
    sending = pthread_create(&sender, NULL, send_pictures, NULL) == 0;
    return sending ? 0 : -1;
}

/* The page that is not being sent: plat_show() waited for it. */
uint16_t *plat_page(int *stride)
{
    *stride = (int)fix.line_length / 2;
    return (uint16_t *)(map + (size_t)(pages == 2 ? shown ^ 1 : 0) * 320 * fix.line_length);
}

void plat_show(void)
{
    pthread_mutex_lock(&mu);
    while (todo >= 0)
        pthread_cond_wait(&cv, &mu);
    shown = pages == 2 ? shown ^ 1 : 0;
    todo = shown;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
}

/* ---- Sound ---- */

static void *play(void *a)
{
    static int16_t b[1024 * 2];
    snd_pcm_t *h = NULL;
    snd_pcm_uframes_t size, period = 0;
    (void)a;
    /* Never the volume: the player has set it, and full level is what the DAC has by itself. */
    for (unsigned us = 60000; !h && us <= 100000; us += 40000) {
        if (snd_pcm_open(&h, "hw:0,0", SND_PCM_STREAM_PLAYBACK, 0) < 0) {
            fprintf(stderr, "doom: no sound device\n");
            return NULL;
        }
        if (snd_pcm_set_params(h, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, MIX_RATE, 0, us) < 0 ||
            snd_pcm_get_params(h, &size, &period) < 0 || period * 1000 / MIX_RATE < 11) {
            snd_pcm_close(h);
            h = NULL;
        }
    }
    if (!h)
        return NULL;
    if (period > 1024)
        period = 1024;
    int bad = 0;
    while (!stop && bad < 8) {
        if (quiet) {
            snd_pcm_drop(h);
            while (quiet && !stop)
                usleep(50000);
            snd_pcm_prepare(h);
        }
        mix_render(b, (unsigned)period);
        snd_pcm_sframes_t n = snd_pcm_writei(h, b, period);
        if (n < 0) {
            breaks++;
            bad = snd_pcm_recover(h, (int)n, 1) < 0 ? bad + 1 : 0;
        }
    }
    snd_pcm_drop(h);
    snd_pcm_close(h);
    return NULL;
}

int plat_sound(void)
{
    sounding = pthread_create(&player, NULL, play, NULL) == 0;
    return sounding ? 0 : -1;
}

/* ---- Keys and the finger ---- */

static int key_of(int code)
{
    switch (code) {
    case KEY_PLAYPAUSE: return PK_PLAY;
    case KEY_NEXTSONG: return PK_NEXT;
    case KEY_PREVIOUSSONG: return PK_PREV;
    case KEY_VOLUMEUP: return PK_VOLUP;
    case KEY_VOLUMEDOWN: return PK_VOLDOWN;
    case KEY_POWER: return PK_POWER;
    default: return -1;
    }
}

void plat_input(pad_t *p, const pad_ctx_t *c)
{
    struct input_event e;
    for (int i = 0; i < N_IN; i++)
        while (in[i] >= 0 && read(in[i], &e, sizeof e) == (ssize_t)sizeof e) {
            int k = e.type == EV_KEY ? key_of(e.code) : -1;
            if (k >= 0 && e.value != 2)
                pad_button(p, (pad_key_t)k, e.value, plat_ms(), c);
            else if (k < 0 && touch_event(&finger, e.type, e.code, e.value))
                pad_touch(p, finger.down, finger.x, finger.y, plat_ms());
        }
}

void plat_sleep(void)
{
    uint32_t from = mono();
    int was = light_get(), up = 0;
    light_set(0);
    quiet = 1;
    while (!up && mono() - from < GIVE_UP_MS) {
        struct input_event e;
        struct pollfd f[N_IN];
        for (int i = 0; i < N_IN; i++)
            f[i] = (struct pollfd){in[i], POLLIN, 0};
        poll(f, N_IN, 60000);
        for (int i = 0; i < N_IN; i++)
            while (in[i] >= 0 && read(in[i], &e, sizeof e) == (ssize_t)sizeof e)
                up |= e.type == EV_KEY && e.code == KEY_POWER && e.value == 0;     /* on its way up */
    }
    touch_init(&finger);
    light_set(was);
    quiet = 0;
    asleep += mono() - from;
    if (!up)
        exit(0);
}

void plat_close(void)
{
    if (!map)
        return;
    stop = 1;
    quiet = 0;
    pthread_mutex_lock(&mu);
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    if (sending)
        pthread_join(sender, NULL);
    if (sounding)
        pthread_join(player, NULL);
    pan(0);
    if (light > 0)
        light_set(light);
    munmap(map, fix.smem_len);
    map = NULL;
    close(fb);
    for (int i = 0; i < N_IN; i++)
        if (in[i] >= 0)
            close(in[i]);
    if (sounding)
        fprintf(stderr, "doom: the sound broke off %u times\n", breaks);
}
