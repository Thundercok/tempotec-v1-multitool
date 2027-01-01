#include "audio.h"

#include <pthread.h>

#include "pcm.h"

/* One user at a time: a tool may close the output while the engine writes. */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

#ifdef PLAYER_ALSA
#include <alsa/asoundlib.h>
#include <stdlib.h>
#include <unistd.h>

#include "resample.h"

static snd_pcm_t *pcm;
static unsigned cur_rate, cur_ch;

/* Tried in this order. The V1's bus driver (soc_aic.ko, firmware v1.3) lists
 * S16_LE and S24_LE, not S32_LE. "hw" takes only what the driver really
 * supports, so there 24 bits are 24 bits; "default" would convert in silence.
 * The 16-bit rows are what the player used before. */
static const struct {
    const char *name;
    snd_pcm_format_t fmt;
} outs[] = {
    {"hw:0,0", SND_PCM_FORMAT_S24_LE},
    {"default", SND_PCM_FORMAT_S16_LE},
    {"hw:0,0", SND_PCM_FORMAT_S16_LE},
    {"bluealsa", SND_PCM_FORMAT_S24_LE},       /* chosen, never fallen back to */
    {"bluealsa", SND_PCM_FORMAT_S16_LE},
};
#define OUT_BT24 3
#define OUT_BT16 4
/* Where the music goes; mac "": the jack. */
static struct { char mac[18]; unsigned rate, bits; } bt;
static int bt_new;                  /* it changed: open again */
static int on_bt;                   /* pcm is the Bluetooth link */
static unsigned link_rate;          /* what it was opened at */
static rs_t rs;                     /* the music's rate to the link's */
static int out;                     /* the row in use */
static int no24;                    /* 24-bit opened but would not play */
static unsigned long long played;   /* frames written since the output opened */
static int gap_ok;                  /* the output may have run dry on purpose */
static audio_stats_t stats;
static uint32_t seed = 1;

/* DAC controls, as Rockbox's hibylinux_codec.c sets them (amixer -c0
 * contents on the V1, 2026-12-09). "Output Port Switch" boots at 0; Rockbox
 * sets 2 (headset) before playing, and notes that a HiBy R3 Pro II crashes on
 * playback without it. The V1 restarted during playback while it was 0.
 * "Left/Right Playback Volume" is attenuation in 0.5 dB steps (0 = 0 dB,
 * the boot value, full level). Writes reach the codec (register 0x090001/2
 * read back 0x78 after writing 120) but the ALSA readback is always 0. */
#define PORT_HEADSET 2
static snd_ctl_t *ctl;
static int hw_vol = -1;             /* last volume step written, -1 none */
static int hw_gain;                 /* the ReplayGain it was written with */
static int hw_bal;                  /* the balance it was written with */
static long hw_al = 255, hw_ar = 255; /* the attenuation written, for open_it() */

static int ctl_set(const char *name, long v)
{
    if (!ctl)
        return -1;
    snd_ctl_elem_id_t *id;
    snd_ctl_elem_value_t *val;
    snd_ctl_elem_id_alloca(&id);
    snd_ctl_elem_value_alloca(&val);
    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_id_set_name(id, name);
    snd_ctl_elem_value_set_id(val, id);
    snd_ctl_elem_value_set_integer(val, 0, v);   /* booleans take 0/1 here too */
    return snd_ctl_elem_write(ctl, val) < 0 ? -1 : 0;
}

void audio_init(void)
{
    if (!ctl && snd_ctl_open(&ctl, "hw:0", 0) < 0)
        ctl = NULL;
    ctl_set("DOP_EN", 0);
    ctl_set("Output Port Switch", PORT_HEADSET);
    ctl_set("Mute Output", 0);
    hw_vol = -1;
}

static long clamp_att(long a)
{
    return a < 0 ? 0 : a > 255 ? 255 : a;
}

int audio_is_bt(void)
{
    return bt.mac[0] != 0;
}

/* Step 0 mutes; steps 1..max go from -3*(max-1) dB up to 0 dB in 3 dB steps.
 * Balance turns the other side down: bal_hd > 0 lowers the left. */
void audio_volume_unknown(void) { hw_vol = -1; }

int audio_set_volume(int step, int max, int gain_hd, int bal_hd)
{
    if (!ctl || audio_is_bt())
        return 0;
    if (step == hw_vol && gain_hd == hw_gain && bal_hd == hw_bal)
        return 1;
    long att = step <= 0 ? 255 : (long)(max - step) * 6 - gain_hd;
    att = clamp_att(att);
    long al = clamp_att(att + (bal_hd > 0 ? bal_hd : 0));
    long ar = clamp_att(att + (bal_hd < 0 ? -bal_hd : 0));
    if (ctl_set("Left Playback Volume", al) != 0 || ctl_set("Right Playback Volume", ar) != 0)
        return 0;
    ctl_set("Mute Output", step <= 0);
    hw_al = al;
    hw_ar = ar;
    hw_vol = step;
    hw_gain = gain_hd;
    hw_bal = bal_hd;
    return 1;
}

static int music_has;                /* the last one to open it was the music, not a tool */

static void close_it(void)
{
    if (pcm) {
        /* Never wait on a radio link: it may be gone. */
        if (on_bt)
            snd_pcm_drop(pcm);
        else
            snd_pcm_drain(pcm);
        snd_pcm_close(pcm);
    }
    pcm = NULL;
    on_bt = 0;
    played = 0;
    cur_rate = cur_ch = 0;
}

#define BT_STALL_MS 3000            /* headphones that take nothing are gone */
#define BT_POLL_MS 8                /* between tries on a full link (200 ms deep) */

/* The BlueALSA plug-in, at the rate and size the link runs at. */
static int open_bt(unsigned rate)
{
    /* PLAYER_BT_PCM: another PCM, for tests. */
    const char *t = getenv("PLAYER_BT_PCM");
    char name[96];
    snprintf(name, sizeof name, "bluealsa:DEV=%s,PROFILE=a2dp", bt.mac);
    if (snd_pcm_open(&pcm, t && *t ? t : name, SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK) < 0) {
        pcm = NULL;
        return -1;
    }
    out = bt.bits > 16 ? OUT_BT24 : OUT_BT16;
    if (snd_pcm_set_params(pcm, outs[out].fmt, SND_PCM_ACCESS_RW_INTERLEAVED, 2, rate, 1,
                           200000) != 0) {
        snd_pcm_close(pcm);
        pcm = NULL;
        return -1;
    }
    on_bt = 1;
    link_rate = rate;
    gap_ok = 1;
    return 0;
}

static int open_it(unsigned rate, unsigned channels)
{
    ctl_set("Output Port Switch", PORT_HEADSET);   /* again, in case a reset cleared it */
    if (hw_vol >= 0) {   /* the same reset would leave the volume at 0 dB: write it again */
        ctl_set("Left Playback Volume", hw_al);
        ctl_set("Right Playback Volume", hw_ar);
        ctl_set("Mute Output", hw_vol <= 0);
    }
    for (unsigned i = 0; i < OUT_BT24; i++) {
        if (outs[i].fmt == SND_PCM_FORMAT_S24_LE && (no24 || getenv("PLAYER_16BIT")))
            continue;
        if (snd_pcm_open(&pcm, outs[i].name, SND_PCM_STREAM_PLAYBACK, 0) < 0) {
            pcm = NULL;
            continue;
        }
        /* 0.1 s of latency: pause and skip take effect quickly. A slow card
         * is feed.c's business, not this buffer's. */
        if (snd_pcm_set_params(pcm, outs[i].fmt, SND_PCM_ACCESS_RW_INTERLEAVED,
                               channels, rate, 1, 100000) == 0) {
            out = (int)i;
            cur_rate = rate;
            cur_ch = channels;
            gap_ok = 1;
            stats.bits = outs[i].fmt == SND_PCM_FORMAT_S24_LE ? 24 : 16;
            return 0;
        }
        snd_pcm_close(pcm);
        pcm = NULL;
    }
    stats.errors++;
    return -1;
}

void audio_set_bt(const char *mac, unsigned rate, unsigned bits)
{
    pthread_mutex_lock(&mu);
    snprintf(bt.mac, sizeof bt.mac, "%s", mac ? mac : "");
    bt.rate = rate ? rate : 44100;
    bt.bits = bits;
    bt_new = 1;
    pthread_mutex_unlock(&mu);
}

static int open_jack(unsigned rate, unsigned channels, int by_music)
{
    int rc = 0;
    pthread_mutex_lock(&mu);
    music_has = by_music;
    if (!pcm || on_bt || rate != cur_rate || channels != cur_ch) {
        close_it();
        rc = open_it(rate, channels);
    }
    pthread_mutex_unlock(&mu);
    return rc;
}

int audio_open_music(unsigned rate, unsigned channels)
{
    if (!audio_is_bt())
        return open_jack(rate, channels, 1);
    int rc = 0;
    pthread_mutex_lock(&mu);
    music_has = 1;
    if (!pcm || !on_bt || bt_new) {
        close_it();
        rc = channels == 2 ? open_bt(bt.rate) : -1;
        bt_new = 0;
    }
    if (rc == 0 && rate != cur_rate) { /* the link keeps its own rate */
        if (link_rate != bt.rate && rate != link_rate) {
            close_it();                /* it was opened for an odd rate */
            rc = open_bt(bt.rate);
        }
        if (rc == 0 && rate != link_rate && rs_setup(&rs, rate, link_rate) != 0) {
            close_it();                /* an odd rate: ALSA converts this one */
            rc = open_bt(rate);
        }
        cur_rate = rate;
        cur_ch = channels;
    }
    if (rc != 0) {
        stats.errors++;
        close_it();
    } else {
        stats.bits = bt.bits > 16 ? 24 : 16;
    }
    pthread_mutex_unlock(&mu);
    return rc;
}

int audio_open(unsigned rate, unsigned channels)
{
    return open_jack(rate, channels, 0);
}

/* Frames in the output's own format. */
static int write_raw(const char *b, unsigned frames)
{
    size_t fb = cur_ch * (outs[out].fmt == SND_PCM_FORMAT_S24_LE ? 4u : 2u);
    int stuck = 0, waited = 0;
    while (frames) {
        snd_pcm_sframes_t n = snd_pcm_writei(pcm, b, frames);
        if (n == -EAGAIN && on_bt) {            /* full: wait, but not for ever */
            if (waited >= BT_STALL_MS)
                return -1;
            /* Not snd_pcm_wait(): when the bluealsa service goes, it spins for
             * ever, above the screen's priority (seen on the V1, 2026-12-25). */
            usleep(BT_POLL_MS * 1000);
            waited += BT_POLL_MS;
            continue;
        }
        if (n > 0)
            played += (unsigned long long)n;
        if (n <= 0) {
            if (n == -EPIPE && !gap_ok)
                stats.underruns++;
            else if (n < 0 && n != -EPIPE)
                stats.errors++;
            /* Give up on an output that takes nothing: this runs above the
             * screen's priority and must not spin. */
            if (++stuck > 8 || (n < 0 && snd_pcm_recover(pcm, (int)n, 1) < 0))
                return -1;
            continue;
        }
        stuck = waited = 0;
        gap_ok = 0;
        b += (size_t)n * fb;
        frames -= (unsigned)n;
    }
    return 0;
}

#define BLOCK 1024                  /* values converted at a time */

static int write_it(const int32_t *b, const int16_t *b16, unsigned frames)
{
    static union { int32_t s24[BLOCK]; int16_t s16[BLOCK]; } o;
    while (frames) {
        unsigned n = frames < BLOCK / cur_ch ? frames : BLOCK / cur_ch;
        unsigned vals = n * cur_ch;
        const void *p = &o;
        if (outs[out].fmt == SND_PCM_FORMAT_S24_LE) {
            for (unsigned i = 0; i < vals; i++)
                o.s24[i] = b ? pcm_s24(b[i]) : b16[i] * 256;
        } else if (b) {
            pcm_to_s16(o.s16, b, vals, &seed);
        } else {
            p = b16;
        }
        if (write_raw(p, n) != 0)
            return -1;
        if (b)
            b += vals;
        else
            b16 += vals;
        frames -= n;
    }
    return 0;
}

/* Music at any rate, to a link that has its own. */
static int write_bt(const int32_t *b, unsigned frames)
{
    static int32_t conv[4096 * 2];
    if (cur_rate == link_rate)
        return write_it(b, NULL, frames);
    while (frames) {
        unsigned n = (unsigned)(4000ull * rs.M / rs.L);
        n = n < 1 ? 1 : n > frames ? frames : n;
        unsigned m = rs_process(&rs, b, n, conv);
        if (m && write_it(conv, NULL, m) != 0)
            return -1;
        b += n * 2;
        frames -= n;
    }
    return 0;
}

static int write_any(const int32_t *b, const int16_t *b16, unsigned frames)
{
    pthread_mutex_lock(&mu);
    if (on_bt) {
        int rc = pcm && b ? write_bt(b, frames) : -1;
        if (rc != 0) {
            stats.errors++;
            close_it();
        }
        pthread_mutex_unlock(&mu);
        return rc;
    }
    int rc = pcm ? write_it(b, b16, frames) : -1;
    if (rc != 0 && pcm && outs[out].fmt == SND_PCM_FORMAT_S24_LE && played == 0) {
        /* Accepted but never played: 16-bit from now on, and this block again.
         * After sound has played, a write error is the link's, not the format's. */
        unsigned r = cur_rate, ch = cur_ch;
        no24 = 1;
        snd_pcm_drop(pcm);
        close_it();
        if (open_it(r, ch) == 0)
            rc = write_it(b, b16, frames);
    }
    pthread_mutex_unlock(&mu);
    return rc;
}

int audio_write(const int16_t *buf, unsigned frames)
{
    return write_any(NULL, buf, frames);
}

int audio_write32(const int32_t *buf, unsigned frames)
{
    return write_any(buf, NULL, frames);
}

void audio_expect_gap(void)
{
    pthread_mutex_lock(&mu);
    gap_ok = 1;
    pthread_mutex_unlock(&mu);
}

void audio_get_stats(audio_stats_t *s)
{
    /* Not the lock: a write holds it for as long as the DAC takes. Whole
     * words, each right by itself. */
    *s = stats;
    s->rate = cur_rate;
}

void audio_close(void)
{
    pthread_mutex_lock(&mu);
    close_it();
    pthread_mutex_unlock(&mu);
}

void audio_close_music(void)
{
    pthread_mutex_lock(&mu);
    if (music_has)
        close_it();
    pthread_mutex_unlock(&mu);
}

#else /* host build */

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

volatile int audio_host_speed = 1;
static unsigned cur_rate;
static int peak, peak_ch[2];

static char bt_mac[18];
static int music_has;

int audio_open(unsigned rate, unsigned channels)
{
    (void)channels;
    __atomic_store_n(&music_has, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&cur_rate, rate, __ATOMIC_RELAXED);
    return 0;
}

/* PLAYER_BT_GONE set: the headphones take nothing (tests). */
int audio_open_music(unsigned rate, unsigned channels)
{
    int rc = bt_mac[0] && getenv("PLAYER_BT_GONE") ? -1 : audio_open(rate, channels);
    __atomic_store_n(&music_has, 1, __ATOMIC_RELAXED);
    return rc;
}

void audio_set_bt(const char *mac, unsigned rate, unsigned bits)
{
    (void)rate;
    (void)bits;
    snprintf(bt_mac, sizeof bt_mac, "%s", mac ? mac : "");
}

int audio_is_bt(void) { return bt_mac[0] != 0; }

static int host_write(const int32_t *b, const int16_t *b16, unsigned frames)
{
    int p = 0, pc[2] = {0, 0};
    for (unsigned i = 0; i < frames * 2; i++) {
        int v = b ? pcm_s16(b[i]) : b16[i];
        v = v < 0 ? -v : v;
        p = v > p ? v : p;
        pc[i & 1] = v > pc[i & 1] ? v : pc[i & 1];
    }
    pthread_mutex_lock(&mu);
    peak = p > peak ? p : peak;
    for (int c = 0; c < 2; c++)
        peak_ch[c] = pc[c] > peak_ch[c] ? pc[c] : peak_ch[c];
    pthread_mutex_unlock(&mu);
    /* Pace to real time so host tests behave like the device (cap single-call
     * burst sleep so valid tv_nsec is always passed and long one-shots stay responsive).
     * audio_host_speed: so many times faster, for a test that waits by the same measure. */
    if (cur_rate) {
        unsigned long long ns = (unsigned long long)frames * 1000000000ull / cur_rate / (unsigned)audio_host_speed;
        if (ns > 250000000ull)
            ns = 250000000ull;
        /* Until when, not how long: a sleep that runs over is made up for by the next,
         * or a busy computer plays slower than the test counts on. */
        static _Thread_local unsigned long long due;
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        unsigned long long now = (unsigned long long)ts.tv_sec * 1000000000ull + (unsigned long long)ts.tv_nsec;
        if (due + 200000000ull < now || due > now + 300000000ull)
            due = now;                      /* it was quiet in between */
        due += ns;
        if (due > now) {
            ts.tv_sec = (time_t)((due - now) / 1000000000ull);
            ts.tv_nsec = (long)((due - now) % 1000000000ull);
            nanosleep(&ts, NULL);
        }
    }
    return 0;
}

int audio_write(const int16_t *buf, unsigned frames) { return host_write(NULL, buf, frames); }
int audio_write32(const int32_t *buf, unsigned frames) { return host_write(buf, NULL, frames); }
void audio_expect_gap(void) {}

void audio_get_stats(audio_stats_t *s)
{
    audio_stats_t z = {0, 0, 32, __atomic_load_n(&cur_rate, __ATOMIC_RELAXED)};
    *s = z;
}

void audio_close(void) { __atomic_store_n(&cur_rate, 0, __ATOMIC_RELAXED); }

void audio_close_music(void)
{
    if (__atomic_load_n(&music_has, __ATOMIC_RELAXED))
        audio_close();
}

int audio_host_peak(void)
{
    pthread_mutex_lock(&mu);
    int p = peak;
    peak = 0;
    pthread_mutex_unlock(&mu);
    return p;
}

int audio_host_peak_ch(int ch)
{
    pthread_mutex_lock(&mu);
    int p = peak_ch[ch & 1];
    peak_ch[ch & 1] = 0;
    pthread_mutex_unlock(&mu);
    return p;
}

void audio_init(void) {}

void audio_volume_unknown(void) {}
int audio_set_volume(int step, int max, int gain_hd, int bal_hd)
{
    (void)step;
    (void)max;
    (void)gain_hd;
    (void)bal_hd;
    return 0;   /* host: the engine scales the samples */
}

#endif
