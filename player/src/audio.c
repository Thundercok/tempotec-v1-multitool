#include "audio.h"

#ifdef PLAYER_ALSA
#include <alsa/asoundlib.h>

static snd_pcm_t *pcm;
static unsigned cur_rate, cur_ch;

/* The device's ALSA names (docs/hardware.md: pcmC0D0p). "default" first. */
static const char *const names[] = {"default", "hw:0,0"};

int audio_open(unsigned rate, unsigned channels)
{
    if (pcm && rate == cur_rate && channels == cur_ch)
        return 0;
    audio_close();
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (snd_pcm_open(&pcm, names[i], SND_PCM_STREAM_PLAYBACK, 0) < 0) {
            pcm = NULL;
            continue;
        }
        /* 0.3 s of latency: enough to ride out the card's occasional stalls. */
        if (snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE,
                               SND_PCM_ACCESS_RW_INTERLEAVED, channels, rate,
                               1, 300000) == 0) {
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

#include <time.h>

static unsigned cur_rate;

int audio_open(unsigned rate, unsigned channels)
{
    (void)channels;
    cur_rate = rate;
    return 0;
}

int audio_write(const int16_t *buf, unsigned frames)
{
    (void)buf;
    /* Pace to real time so host tests behave like the device. */
    if (cur_rate) {
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = (long)((unsigned long long)frames * 1000000000ull / cur_rate);
        nanosleep(&ts, NULL);
    }
    return 0;
}

void audio_close(void) { cur_rate = 0; }

#endif
