#include "engine.h"

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "audio.h"
#include "crossfeed.h"
#include "dyneq.h"
#include "loudness.h"
#include "feed.h"
#include "library.h"
#include "pcm.h"
#include "tempo.h"
#include "cast.h"
#include "vis.h"

#define CHUNK 1024          /* frames per decode call */
#define TEMPO_OUT_MAX 2048  /* max synthesized frames per WSOLA chunk */
/* A skip or a stop fades out at most this long, so keys do not feel slow. */
#define FADE_OUT_SKIP_MS 300

enum { REQ_NONE, REQ_OPEN, REQ_HALT, REQ_SEEK };

static pthread_t thread;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;

/* Shared with the UI thread; all guarded by mu. */
static eng_state_t st = ENG_STOPPED;
static int req = REQ_NONE;
static int quit;
static int volume = 10;
static int finished;
static char pending[LIB_PATH];
static unsigned long long pending_ms;   /* REQ_OPEN: start there; REQ_SEEK: go there */
static unsigned long long pos_frames;
static unsigned long long length_frames;
static unsigned rate;
static int advanced;               /* 1 after the engine moved to the next track */
static int tone_mode;              /* PLAYER_TONE=1: test tone instead of files */
static int fade_ms;                /* fade length, 0: off */
static int bal_hd;                 /* balance, half-dB; above 0 the left is lowered */
static int tail;                   /* paused, but still fading out */
static int let_go;                 /* quiet for long: the output is closed until the next sound */
static int fade_cmd;               /* 1: fade in from here, -1: fade out */
static int fade_pub = FADE_ONE;    /* fade_gain as of the last chunk (tests) */
static unsigned long long tone_phase;
static eq_params_t eq_par;         /* asked for by the UI */
static unsigned eq_gen;            /* bumped by engine_set_eq */
static int eq_pub;                 /* eq_active() as of the last chunk (tests) */
static int xf_level;               /* crossfeed level asked for by the UI */
static int xf_pub;                 /* xf_active() as of the last chunk (tests) */
static int speed_pct = 100;        /* pitch-preserving speed: 75, 100, 125 */
static int dyneq_mode;            /* requested dynamic EQ strength */
static int loudness_mode;         /* requested volume compensation */
static int tempo_pub;              /* tempo_active() as of the last chunk */

static int rg_mode;                /* 0 off, 1 track, 2 album */
static struct { char mac[18]; unsigned rate, bits; } out_want;
static int out_new;                /* out_want is waiting for the thread */
static int out_bt;                 /* the music goes to headphones */
static int out_lost;               /* they stopped taking it */
static unsigned starved;  /* times the buffer ran dry in a track */
/* Owned by the engine thread only (cur is written with mu held). */
static feed_track_t cur;           /* the track coming out; rate 0: none */
static int fade_gain = FADE_ONE;   /* level now, Q16 */
static int fade_target = FADE_ONE;
static eq_t eq;                    /* filter state, designed for eq.rate */
static eq_params_t eq_cur;         /* the parameters eq was designed from */
static unsigned eq_seen;           /* eq_gen eq_cur came from */
static xf_t xf;                    /* crossfeed state */
static tempo_t tempo_st;           /* WSOLA pitch-locked time scaler */
static dyneq_t dyneq;              /* owned by the playback thread */
static loudness_t loudness;

/* The gain to play the track at, hundredths of a dB. Call with mu held. */
static int gain_now(void)
{
    if (rg_mode == 2 && cur.has_album)
        return cur.gain_album;
    if (rg_mode && cur.has_track)
        return cur.gain_track;
    return 0;
}

static int32_t buf[CHUNK * 2];
static int32_t tempo_buf[TEMPO_OUT_MAX * 2];
static int16_t s16_in[CHUNK * 2];
static int16_t s16_out[TEMPO_OUT_MAX * 2];

static void close_track(void)
{
    feed_close();
    pthread_mutex_lock(&mu);
    memset(&cur, 0, sizeof cur);
    pthread_mutex_unlock(&mu);
}

/* The next track begins: its first frame is the next one out. */
static void begin_next(const feed_track_t *t)
{
    pthread_mutex_lock(&mu);
    cur = *t;
    rate = cur.rate;
    length_frames = cur.length;
    pos_frames = 0;
    advanced = 1;
    pthread_mutex_unlock(&mu);
}

void fade_ramp(int32_t *buf, unsigned frames, int *gain, int target, int step)
{
    int g = *gain;
    if (g == target && g == FADE_ONE)
        return;
    if (step < 1)
        step = 1;
    for (unsigned i = 0; i < frames; i++) {
        if (g < target)
            g = g + step > target ? target : g + step;
        else if (g > target)
            g = g - step < target ? target : g - step;
        /* Squared: sounds even, where a straight ramp seems to drop at the end. */
        long long k = (long long)g * g >> 16;
        buf[i * 2] = (int32_t)(buf[i * 2] * k >> 16);
        buf[i * 2 + 1] = (int32_t)(buf[i * 2 + 1] * k >> 16);
    }
    *gain = g;
}

/* Q16 change per frame for a fade of `ms` at `r` Hz. */
static int fade_step(int ms, unsigned r)
{
    unsigned long long frames = (unsigned long long)ms * (r ? r : 44100) / 1000;
    return frames ? (int)(FADE_ONE / frames) + 1 : FADE_ONE;
}

/* Everything after volume and time-stretch, then out to the DAC. */
static int emit(int32_t *b, unsigned n, unsigned r, int fstep)
{
    if (dyneq_active(&dyneq) || loudness_active(&loudness)) {
        /* Keep EQ boosts above full scale until the dynamic filters have run.
         * Fixed-size scratch also covers the time stretcher's larger chunks. */
        float wide[256 * 2];
        for (unsigned at = 0; at < n;) {
            unsigned count = n - at < 256 ? n - at : 256;
            eq_process_wide(&eq, b + at * 2, wide, count);
            if (loudness_active(&loudness))
                loudness_process(&loudness, wide, count);
            if (dyneq_active(&dyneq))
                dyneq_process(&dyneq, wide, count);
            for (unsigned i = 0; i < count * 2; i++)
                b[at * 2 + i] = pcm_clip32((int64_t)(wide[i] * 2147483648.0f));
            at += count;
        }
    } else {
        eq_process(&eq, b, n);
    }
    xf_process(&xf, b, n);
    fade_ramp(b, n, &fade_gain, fade_target, fstep);
    let_go = 0;
    const int looked = vis_looked(), heard = cast_listening();
    if (looked || heard)
        for (unsigned i = 0; i < n * 2; i++)
            s16_out[i] = pcm_s16(b[i]);
    if (looked)
        vis_feed(s16_out, n, r);      /* the spectrum and meters; never waits */
    else
        vis_loud(b, n, r);
    if (heard)
        cast_feed(s16_out, n, r);
    else
        cast_rate(r);
    return audio_open_music(r, 2) != 0 || audio_write32(b, n) != 0 ? -1 : 0;
}

/* The headphones take nothing: wait there, with the track still open. */
static void output_lost(void)
{
    pthread_mutex_lock(&mu);
    if (st == ENG_PLAYING)
        st = ENG_PAUSED;
    tail = 0;
    fade_cmd = 0;
    fade_gain = fade_ms ? 0 : FADE_ONE;
    fade_target = FADE_ONE;
    out_lost = !out_new;               /* already told to go elsewhere: no news */
    pthread_mutex_unlock(&mu);
}

/* Quiet this long: let go of the output. On the jack that closes the sound
 * device, so the DACs need not stay up through a long pause; Play opens it again. */
#define BT_IDLE_S 10
#define JACK_IDLE_S 30
static int jack_idle_s = JACK_IDLE_S;

/* Sleeps until something is asked for. Call with mu held. */
static void wait_idle(void)
{
    if (!let_go && !out_new) {
        struct timespec t;
        clock_gettime(CLOCK_REALTIME, &t);
        t.tv_sec += out_bt ? BT_IDLE_S : jack_idle_s;
        if (pthread_cond_timedwait(&cv, &mu, &t) == ETIMEDOUT) {
            let_go = 1;
            pthread_mutex_unlock(&mu);
            audio_close_music();
            pthread_mutex_lock(&mu);
        }
    } else {
        pthread_cond_wait(&cv, &mu);
    }
}

/* The samples cannot go out, or the track is over: stop and tell the UI. */
static void stop_here(void)
{
    close_track();
    pthread_mutex_lock(&mu);
    st = ENG_STOPPED;
    tail = 0;
    finished = 1;
    pthread_mutex_unlock(&mu);
}

static void *run(void *arg)
{
    (void)arg;
#ifdef PLAYER_ALSA
    /* Ahead of the screen and the decoder: this thread mostly sleeps in the
     * DAC write, and must be on time when it wakes. Best effort. */
    struct sched_param sp = {.sched_priority = 10};
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
#endif
    int dry = 0;
    for (;;) {
        pthread_mutex_lock(&mu);
        while (!quit && req == REQ_NONE && st != ENG_PLAYING && !tail && !out_new) {
            audio_expect_gap();           /* silence from here on is no fault */
            wait_idle();
        }
        if (quit) {
            pthread_mutex_unlock(&mu);
            break;
        }
        if (out_new) {
            char mac[18];
            memcpy(mac, out_want.mac, sizeof mac);
            unsigned r = out_want.rate, bits = out_want.bits;
            out_new = 0;
            out_bt = mac[0] != 0;
            pthread_mutex_unlock(&mu);
            audio_close();
            audio_set_bt(mac, r, bits);
            continue;
        }

        /* A new track or a stop while sound is out: fade out first, and take
         * the request once it is silent. */
        int fading_req = (req == REQ_OPEN || req == REQ_HALT) && fade_ms &&
                         (cur.rate || tone_mode) && (st == ENG_PLAYING || tail) && fade_gain > 0;
        if (fading_req)
            fade_target = 0;

        if (!fading_req && req == REQ_HALT) {
            req = REQ_NONE;
            tail = 0;
            fade_cmd = 0;
            st = ENG_STOPPED;
            pos_frames = length_frames = 0;
            rate = 0;
            pthread_mutex_unlock(&mu);
            close_track();
            continue;
        }

        if (req == REQ_SEEK) {
            unsigned long long ms = pending_ms;
            req = REQ_NONE;
            unsigned r = rate;
            pthread_mutex_unlock(&mu);
            audio_expect_gap();
            long long at = cur.rate && r ? feed_seek(ms * r / 1000) : -1;
            eq_reset(&eq);                /* the old track's tail, not this */
            xf_reset(&xf);
            dyneq_reset(&dyneq);
            loudness_reset(&loudness);
            tempo_reset(&tempo_st);
            vis_clear();
            pthread_mutex_lock(&mu);
            if (at >= 0)
                pos_frames = (unsigned long long)at;
            pthread_mutex_unlock(&mu);
            continue;
        }

        if (!fading_req && req == REQ_OPEN) {
            char path[LIB_PATH];
            memcpy(path, pending, sizeof path);
            unsigned long long start_ms = pending_ms;
            req = REQ_NONE;
            pthread_mutex_unlock(&mu);

            audio_expect_gap();
            eq_reset(&eq);
            xf_reset(&xf);
            dyneq_reset(&dyneq);
            loudness_reset(&loudness);
            tempo_reset(&tempo_st);
            vis_clear();
            feed_track_t t;
            memset(&t, 0, sizeof t);
            int ok = tone_mode ? 1 : feed_open(path, start_ms, &t) == 0;

            pthread_mutex_lock(&mu);
            cur = t;
            tail = 0;
            fade_cmd = 0;
            fade_gain = fade_ms ? 0 : FADE_ONE;   /* fade in */
            fade_target = FADE_ONE;
            if (ok) {
                rate = tone_mode ? 44100 : cur.rate;
                length_frames = cur.length;
                pos_frames = cur.start;
                st = ENG_PLAYING;
            } else {
                st = ENG_STOPPED;
                finished = 1;
                /* No time from the last track: ui_track_finished() counts
                 * opens that failed at once by engine_elapsed_ms() < 500. */
                pos_frames = length_frames = 0;
            }
            pthread_mutex_unlock(&mu);
            continue;
        }

        /* Playing (or fading out), no request to take: decode and output one chunk. */
        int vol = volume;
        int gain = gain_now();
        int bal = bal_hd;
        int fstep = fade_step(fading_req && fade_ms > FADE_OUT_SKIP_MS ? FADE_OUT_SKIP_MS
                                                                      : fade_ms, rate);
        if (fade_cmd && fading_req) {
            fade_cmd = 0;               /* the request decides: silence */
        } else if (fade_cmd) {
            fade_target = fade_cmd > 0 ? FADE_ONE : 0;
            if (!fade_ms)
                fade_gain = fade_target;
            fade_cmd = 0;
        }
        int stopping = fading_req || (tail && st != ENG_PLAYING);
        int eq_new = eq_gen != eq_seen;
        if (eq_new) {
            eq_cur = eq_par;
            eq_seen = eq_gen;
        }
        int xf_want = xf_level;
        int dyn_want = dyneq_mode;
        int loud_want = loudness_mode;
        int speed_want = speed_pct;
        pthread_mutex_unlock(&mu);
        /* EQ: designed again on a change, or for a track at another rate. */
        unsigned eq_rate = tone_mode ? 44100 : cur.rate;
        if (eq_rate && (eq_new || eq_rate != eq.rate))
            eq_setup(&eq, &eq_cur, eq_rate);
        /* Crossfeed: a new level or rate; it fades over XF_RAMP_MS. */
        if (eq_rate)
            xf_set(&xf, xf_want, eq_rate);
        dyneq_set(&dyneq, dyn_want, eq_rate);
        /* Pitch-preserving WSOLA time-scaler (100% is a bit-exact bypass). */
        if (eq_rate)
            tempo_setup(&tempo_st, speed_want, eq_rate);
        /* DAC volume when available; samples stay untouched (full quality).
         * ReplayGain goes there too, in 0.5 dB steps. */
        int gain_hd = (gain >= 0 ? gain + 25 : gain - 25) / 50;
        int64_t kl = 1 << 24, kr = 1 << 24;     /* levels on the samples, Q24 */
        int hardware_volume = audio_set_volume(vol, VOL_MAX, gain_hd, bal);
        loudness_set(&loudness, loud_want, eq_rate, vol, VOL_MAX,
                     hardware_volume || audio_is_bt());
        if (!hardware_volume) {
            /* 0.5 dB steps by hand: powf needs a newer glibc than the V1's. */
            double soft = (double)vol / VOL_MAX, side = 1;
            if (audio_is_bt()) {        /* the DAC's steps: 3 dB, 0 is silence */
                soft = vol > 0;
                for (int k = vol; k < VOL_MAX; k++)
                    soft *= 0.70794578;
            }
            for (int k = gain_hd < 0 ? -gain_hd : gain_hd; k > 0; k--)
                soft *= gain_hd < 0 ? 0.94406088 : 1.05925373;
            for (int k = bal < 0 ? -bal : bal; k > 0; k--)
                side *= 0.94406088;
            kl = (int64_t)(soft * (bal > 0 ? side : 1) * (1 << 24) + 0.5);
            kr = (int64_t)(soft * (bal < 0 ? side : 1) * (1 << 24) + 0.5);
        }

        long n;
        if (tone_mode) {
            /* Test mode (PLAYER_TONE=1): a 440 Hz square wave, no file, no decoder. */
            for (n = 0; n < CHUNK; n++)
                buf[n * 2] = buf[n * 2 + 1] = ((tone_phase++ / 50) & 1) ? 8000 * 65536 : -8000 * 65536;
        } else {
            feed_track_t t;
            n = cur.rate ? feed_read(buf, CHUNK, !stopping, &t) : FEED_END;
            if (n == FEED_WAIT) {
                if (!dry) {               /* the card is slower than the music */
                    dry = 1;
                    pthread_mutex_lock(&mu);
                    starved++;
                    pthread_mutex_unlock(&mu);
                }
                continue;
            }
            if (n == FEED_NEXT) {
                begin_next(&t);           /* keeps playing, no gap */
                continue;
            }
            if (n == FEED_END && stopping) {
                /* The track ended inside the fade: it is silent already. */
                fade_gain = 0;
                pthread_mutex_lock(&mu);
                tail = 0;
                pthread_mutex_unlock(&mu);
                continue;
            }
            if (n == FEED_END) {
                stop_here();
                continue;
            }
        }
        dry = 0;

        if (kl != 1 << 24 || kr != 1 << 24) {
            for (long i = 0; i < n; i++) {
                buf[i * 2] = pcm_clip32(buf[i * 2] * kl >> 24);
                buf[i * 2 + 1] = pcm_clip32(buf[i * 2 + 1] * kr >> 24);
            }
        }

        int bad = 0;
        if (tone_mode || !tempo_active(&tempo_st)) {
            bad = emit(buf, (unsigned)n, eq_rate, fstep);
        } else {
            /* Time-stretching works on 16-bit samples. */
            for (long i = 0; i < n * 2; i++)
                s16_in[i] = pcm_s16(buf[i]);
            unsigned m = tempo_process(&tempo_st, s16_in, (unsigned)n, s16_out, TEMPO_OUT_MAX);
            while (m && !bad) {
                for (unsigned i = 0; i < m * 2; i++)
                    tempo_buf[i] = s16_out[i] * 65536;
                bad = emit(tempo_buf, m, eq_rate, fstep);
                m = tempo_drain(&tempo_st, s16_out, TEMPO_OUT_MAX);
            }
        }
        if (bad && audio_is_bt()) {
            output_lost();
            continue;
        }
        if (bad) {
            stop_here();
            continue;
        }

        pthread_mutex_lock(&mu);
        if (req != REQ_SEEK)              /* that already shows where it goes */
            pos_frames += (unsigned long long)n;
        if (fade_gain == 0 && fade_target == 0)
            tail = 0;
        fade_pub = fade_gain;
        eq_pub = eq_active(&eq);
        xf_pub = xf_active(&xf);
        tempo_pub = tempo_active(&tempo_st);
        pthread_mutex_unlock(&mu);
    }
    close_track();
    audio_close();
    return NULL;
}

int engine_start(int v)
{
    tone_mode = getenv("PLAYER_TONE") != NULL;
    audio_init();
    eq_init(&eq);
    xf_init(&xf);
    dyneq_init(&dyneq);
    loudness_init(&loudness);
    tempo_init(&tempo_st);
    vis_init();
    pthread_mutex_lock(&mu);
    volume = v < 0 ? 0 : (v > VOL_MAX ? VOL_MAX : v);
    speed_pct = 100;
    tempo_pub = 0;
    quit = 0;
    pthread_mutex_unlock(&mu);
    if (feed_start() != 0)
        return -1;
    return pthread_create(&thread, NULL, run, NULL) == 0 ? 0 : -1;
}

void engine_shutdown(void)
{
    pthread_mutex_lock(&mu);
    quit = 1;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
    pthread_join(thread, NULL);
    feed_stop();
}

void engine_set_idle(int seconds)
{
    pthread_mutex_lock(&mu);
    jack_idle_s = seconds;
    pthread_mutex_unlock(&mu);
}

int engine_play(const char *path)
{
    return engine_play_at(path, 0);
}

int engine_play_at(const char *path, unsigned long long ms)
{
    if (strlen(path) >= sizeof pending)
        return -1;
    pthread_mutex_lock(&mu);
    strcpy(pending, path);
    pending_ms = ms;
    req = REQ_OPEN;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
    return 0;
}

void engine_toggle_pause(void)
{
    pthread_mutex_lock(&mu);
    if (st == ENG_PLAYING) {
        st = ENG_PAUSED;
        if (fade_ms) {
            tail = 1;          /* keeps the sound going until it is silent */
            fade_cmd = -1;
        }
    } else if (st == ENG_PAUSED) {
        st = ENG_PLAYING;
        tail = 0;
        fade_cmd = 1;          /* from where the fade out got to */
    }
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
}

void engine_seek(unsigned long long ms)
{
    pthread_mutex_lock(&mu);
    if (st != ENG_STOPPED && req == REQ_NONE) {
        pending_ms = ms;
        req = REQ_SEEK;
        if (rate)
            pos_frames = ms * rate / 1000;   /* show the target at once */
        pthread_cond_signal(&cv);
    }
    pthread_mutex_unlock(&mu);
}

void engine_halt(void)
{
    pthread_mutex_lock(&mu);
    req = REQ_HALT;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
}

void engine_set_output(const char *mac, unsigned r, unsigned bits)
{
    pthread_mutex_lock(&mu);
    memset(out_want.mac, 0, sizeof out_want.mac);
    if (mac)
        strncpy(out_want.mac, mac, sizeof out_want.mac - 1);
    out_want.rate = r;
    out_want.bits = bits;
    if (!out_want.mac[0]) {
        if (st == ENG_PLAYING && (out_bt || out_new))
            st = ENG_PAUSED;
        tail = 0;
    }
    out_new = 1;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
}

int engine_output_lost(void)
{
    pthread_mutex_lock(&mu);
    int l = out_lost;
    out_lost = 0;
    pthread_mutex_unlock(&mu);
    return l;
}

eng_state_t engine_state(void)
{
    pthread_mutex_lock(&mu);
    eng_state_t s = st;
    pthread_mutex_unlock(&mu);
    return s;
}

int engine_read_error(void)
{
    return feed_read_error();
}

unsigned long long engine_elapsed_ms(void)
{
    pthread_mutex_lock(&mu);
    unsigned long long ms = rate ? pos_frames * 1000ull / rate : 0;
    pthread_mutex_unlock(&mu);
    return ms;
}

unsigned long long engine_length_ms(void)
{
    pthread_mutex_lock(&mu);
    unsigned long long ms = rate ? length_frames * 1000ull / rate : 0;
    pthread_mutex_unlock(&mu);
    return ms;
}

void engine_set_volume(int v)
{
    pthread_mutex_lock(&mu);
    volume = v < 0 ? 0 : (v > VOL_MAX ? VOL_MAX : v);
    pthread_mutex_unlock(&mu);
}

void engine_set_replaygain(int mode)
{
    pthread_mutex_lock(&mu);
    rg_mode = mode;
    pthread_mutex_unlock(&mu);
}

int engine_gain_cb(void)
{
    pthread_mutex_lock(&mu);
    int g = gain_now();
    pthread_mutex_unlock(&mu);
    return g;
}

int engine_volume(void)
{
    pthread_mutex_lock(&mu);
    int v = volume;
    pthread_mutex_unlock(&mu);
    return v;
}

unsigned engine_rate(void)
{
    pthread_mutex_lock(&mu);
    unsigned r = rate;
    pthread_mutex_unlock(&mu);
    return r;
}

void engine_set_next(const char *path)
{
    feed_set_next(path);
}

unsigned engine_starved(void)
{
    pthread_mutex_lock(&mu);
    unsigned n = starved;
    pthread_mutex_unlock(&mu);
    return n;
}

int engine_advanced(void)
{
    pthread_mutex_lock(&mu);
    int a = advanced;
    advanced = 0;
    pthread_mutex_unlock(&mu);
    return a;
}

int engine_finished(void)
{
    pthread_mutex_lock(&mu);
    int f = finished;
    finished = 0;
    pthread_mutex_unlock(&mu);
    return f;
}

void engine_set_fade(int ms)
{
    pthread_mutex_lock(&mu);
    fade_ms = ms < 0 ? 0 : ms;
    pthread_mutex_unlock(&mu);
}

void engine_set_balance(int hd)
{
    pthread_mutex_lock(&mu);
    bal_hd = hd < -BAL_MAX_HD ? -BAL_MAX_HD : hd > BAL_MAX_HD ? BAL_MAX_HD : hd;
    pthread_mutex_unlock(&mu);
}

int engine_balance(void)
{
    pthread_mutex_lock(&mu);
    int b = bal_hd;
    pthread_mutex_unlock(&mu);
    return b;
}

int engine_fade_level(void)
{
    pthread_mutex_lock(&mu);
    int g = fade_pub;
    pthread_mutex_unlock(&mu);
    return g;
}

int engine_fading_out(void)
{
    pthread_mutex_lock(&mu);
    int t = tail;
    pthread_mutex_unlock(&mu);
    return t;
}

void engine_set_eq(const eq_params_t *p)
{
    pthread_mutex_lock(&mu);
    eq_par = *p;
    eq_clamp(&eq_par);
    eq_gen++;
    pthread_mutex_unlock(&mu);
}

int engine_eq_active(void)
{
    pthread_mutex_lock(&mu);
    int a = eq_pub;
    pthread_mutex_unlock(&mu);
    return a;
}

void engine_set_crossfeed(int level)
{
    pthread_mutex_lock(&mu);
    xf_level = level < 0 ? 0 : level >= XF_LEVELS ? XF_LEVELS - 1 : level;
    pthread_mutex_unlock(&mu);
}

void engine_set_dyneq(int mode)
{
    pthread_mutex_lock(&mu);
    dyneq_mode = mode >= 0 && mode < DYNEQ_MODES ? mode : 0;
    pthread_mutex_unlock(&mu);
}

void engine_set_loudness(int mode)
{
    pthread_mutex_lock(&mu);
    loudness_mode = mode >= 0 && mode < LOUDNESS_MODES ? mode : 0;
    pthread_mutex_unlock(&mu);
}

int engine_xf_active(void)
{
    pthread_mutex_lock(&mu);
    int a = xf_pub;
    pthread_mutex_unlock(&mu);
    return a;
}

void engine_set_speed(int pct)
{
    int snapped = tempo_snap_preset(pct);
    pthread_mutex_lock(&mu);
    speed_pct = snapped;
    pthread_mutex_unlock(&mu);
}

int engine_speed(void)
{
    pthread_mutex_lock(&mu);
    int s = speed_pct;
    pthread_mutex_unlock(&mu);
    return s;
}

int engine_tempo_active(void)
{
    pthread_mutex_lock(&mu);
    int a = tempo_pub || (speed_pct != 100);
    pthread_mutex_unlock(&mu);
    return a;
}
