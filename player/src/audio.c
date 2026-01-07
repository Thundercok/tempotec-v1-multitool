#include "audio.h"

#ifdef PLAYER_ALSA
#include <alsa/asoundlib.h>

static snd_pcm_t *pcm;
static unsigned cur_rate, cur_ch;

/* The device's ALSA names (docs/hardware.md: pcmC0D0p). "default" first. */
static const char *const names[] = {"default", "hw:0,0"};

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

/* Step 0 mutes; steps 1..max go from -3*(max-1) dB up to 0 dB in 3 dB steps.
 * Balance turns the other side down: bal_hd > 0 lowers the left. */
int audio_set_volume(int step, int max, int gain_hd, int bal_hd)
{
    if (!ctl)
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
    hw_vol = step;
    hw_gain = gain_hd;
    hw_bal = bal_hd;
    return 1;
}

int audio_open(unsigned rate, unsigned channels)
{
    if (pcm && rate == cur_rate && channels == cur_ch)
        return 0;
    audio_close();
    ctl_set("Output Port Switch", PORT_HEADSET);   /* again, in case a reset cleared it */
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (snd_pcm_open(&pcm, names[i], SND_PCM_STREAM_PLAYBACK, 0) < 0) {
            pcm = NULL;
            continue;
        }
        /* 0.1 s of latency: pause and skip take effect quickly. Shorter than
         * before, so a slow SD read may stutter; test on the V1. */
        if (snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE,
                               SND_PCM_ACCESS_RW_INTERLEAVED, channels, rate,
                               1, 100000) == 0) {
            cur_rate = rate;
            cur_ch = channels;
            return 0;
        }
        snd_pcm_close(pcm);
        pcm = NULL;
    }
    return -1;
}

int audio_write(const int16_t *buf, unsigned frames)
{
    if (!pcm)
        return -1;
    while (frames) {
        snd_pcm_sframes_t n = snd_pcm_writei(pcm, buf, frames);
        if (n < 0) {
            n = snd_pcm_recover(pcm, (int)n, 1);
            if (n < 0)
                return -1;
            continue;
        }
        buf += (size_t)n * cur_ch;
        frames -= (unsigned)n;
    }
    return 0;
}

void audio_close(void)
{
    if (pcm) {
        snd_pcm_drain(pcm);
        snd_pcm_close(pcm);
    }
    pcm = NULL;
    cur_rate = cur_ch = 0;
}

#else /* host build */

#include <pthread.h>
#include <time.h>

static unsigned cur_rate;
static pthread_mutex_t peak_mu = PTHREAD_MUTEX_INITIALIZER;
static int peak, peak_ch[2];

int audio_open(unsigned rate, unsigned channels)
{
    (void)channels;
    cur_rate = rate;
    return 0;
}

int audio_write(const int16_t *buf, unsigned frames)
{
    int p = 0, pc[2] = {0, 0};
    for (unsigned i = 0; i < frames * 2; i++) {
        int v = buf[i] < 0 ? -buf[i] : buf[i];
        p = v > p ? v : p;
        pc[i & 1] = v > pc[i & 1] ? v : pc[i & 1];
    }
    pthread_mutex_lock(&peak_mu);
    peak = p > peak ? p : peak;
    for (int c = 0; c < 2; c++)
        peak_ch[c] = pc[c] > peak_ch[c] ? pc[c] : peak_ch[c];
    pthread_mutex_unlock(&peak_mu);
    /* Pace to real time so host tests behave like the device (cap single-call
     * burst sleep so valid tv_nsec is always passed and long one-shots stay responsive). */
    if (cur_rate) {
        unsigned long long ns = (unsigned long long)frames * 1000000000ull / cur_rate;
        if (ns > 250000000ull)
            ns = 250000000ull;
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = (long)ns;
        nanosleep(&ts, NULL);
    }
    return 0;
}

void audio_close(void) { cur_rate = 0; }

int audio_host_peak(void)
{
    pthread_mutex_lock(&peak_mu);
    int p = peak;
    peak = 0;
    pthread_mutex_unlock(&peak_mu);
    return p;
}

int audio_host_peak_ch(int ch)
{
    pthread_mutex_lock(&peak_mu);
    int p = peak_ch[ch & 1];
    peak_ch[ch & 1] = 0;
    pthread_mutex_unlock(&peak_mu);
    return p;
}

void audio_init(void) {}

int audio_set_volume(int step, int max, int gain_hd, int bal_hd)
{
    (void)step;
    (void)max;
    (void)gain_hd;
    (void)bal_hd;
    return 0;   /* host: the engine scales the samples */
}

#endif
