#include "engine.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "crossfeed.h"
#include "decode.h"
#include "library.h"
#include "tags.h"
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
static char next_path[LIB_PATH];   /* track to play after this one */
static int next_set;
static int advanced;               /* 1 after the engine moved to next_path */
static int tone_mode;              /* PLAYER_TONE=1: test tone instead of files */
static int fade_ms;                /* fade length, 0: off */
static int bal_hd;                 /* balance, half-dB; above 0 the left is lowered */
static int tail;                   /* paused, but still fading out */
static int fade_cmd;               /* 1: fade in from here, -1: fade out */
static int fade_pub = FADE_ONE;    /* fade_gain as of the last chunk (tests) */
static unsigned long long tone_phase;
static eq_params_t eq_par;         /* asked for by the UI */
static unsigned eq_gen;            /* bumped by engine_set_eq */
static int eq_pub;                 /* eq_active() as of the last chunk (tests) */
static int xf_level;               /* crossfeed level asked for by the UI */
static int xf_pub;                 /* xf_active() as of the last chunk (tests) */
static int speed_pct = 100;        /* pitch-preserving speed: 75, 100, 125 */
static int tempo_pub;              /* tempo_active() as of the last chunk */

/* Owned by the engine thread only. The next track is opened ahead of time so
 * the switch at the end of a track does not wait for the file. */
static int rg_mode;                /* 0 off, 1 track, 2 album */
typedef struct { int track, album, has_track, has_album; } rg_t;
static rg_t cur_rg, next_rg;       /* ReplayGain tags of the track and the next */
static int fade_gain = FADE_ONE;   /* level now, Q16 */
static int fade_target = FADE_ONE;
static eq_t eq;                    /* filter state, designed for eq.rate */
static eq_params_t eq_cur;         /* the parameters eq was designed from */
static unsigned eq_seen;           /* eq_gen eq_cur came from */
static xf_t xf;                    /* crossfeed state */
static tempo_t tempo_st;           /* WSOLA pitch-locked time scaler */

static rg_t rg_of(const char *path)
{
    tags_t t;
    rg_t r = {0, 0, 0, 0};
    if (tags_read(path, &t) >= 0) {
        r.track = t.rg_track;
        r.album = t.rg_album;
        r.has_track = t.has_rg_track;
        r.has_album = t.has_rg_album;
    }
    return r;
}

/* The gain to play the track at, hundredths of a dB. Call with mu held. */
static int gain_now(void)
{
    if (rg_mode == 2 && cur_rg.has_album)
        return cur_rg.album;
    if (rg_mode && cur_rg.has_track)
        return cur_rg.track;
    return 0;
}

static dec_t *dec;
static dec_t *next_dec;
static char next_dec_path[LIB_PATH];
static int16_t in_buf[CHUNK * 2];
static int16_t out_buf[CHUNK * 2];
static int16_t tempo_out[TEMPO_OUT_MAX * 2];

static void close_dec(void)
{
    if (dec)
        dec_close(dec);
    dec = NULL;
}

/* Keeps next_dec open on the track engine_set_next() asked for. */
static void preopen_next(void)
{
    char path[LIB_PATH];
    pthread_mutex_lock(&mu);
    int want = next_set;
    if (want)
        memcpy(path, next_path, sizeof path);
    pthread_mutex_unlock(&mu);

    if (!want) {
        if (next_dec)
            dec_close(next_dec);
        next_dec = NULL;
        next_dec_path[0] = '\0';
        return;
    }
    if (strcmp(next_dec_path, path) == 0)
        return;                       /* already open, or it failed before */
    if (next_dec)
        dec_close(next_dec);
    next_dec = NULL;
    if (dec_open(&next_dec, path) != 0)
        next_dec = NULL;
    else
        next_rg = rg_of(path);
    memcpy(next_dec_path, path, sizeof next_dec_path);
}

/* Drops the preopened track when playback stops. */
static void preopen_next_stop(void)
{
    if (next_dec)
        dec_close(next_dec);
    next_dec = NULL;
    next_dec_path[0] = '\0';
}

/* At the end of a track: switch to the preopened one. 0 if there is none. */
static int advance_to_next(void)
{
    if (!next_dec)
        return 0;
    close_dec();
    dec = next_dec;
    next_dec = NULL;
    next_dec_path[0] = '\0';
    pthread_mutex_lock(&mu);
    cur_rg = next_rg;
    rate = dec_rate(dec);
    length_frames = dec_length_frames(dec);
    pos_frames = 0;
    advanced = 1;
    pthread_mutex_unlock(&mu);
    return 1;
}

void fade_ramp(int16_t *buf, unsigned frames, int *gain, int target, int step)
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
        buf[i * 2] = (int16_t)(buf[i * 2] * k >> 16);
        buf[i * 2 + 1] = (int16_t)(buf[i * 2 + 1] * k >> 16);
    }
    *gain = g;
}

/* Q16 change per frame for a fade of `ms` at `r` Hz. */
static int fade_step(int ms, unsigned r)
{
    unsigned long long frames = (unsigned long long)ms * (r ? r : 44100) / 1000;
    return frames ? (int)(FADE_ONE / frames) + 1 : FADE_ONE;
}

static void *run(void *arg)
{
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&mu);
        while (!quit && req == REQ_NONE && st != ENG_PLAYING && !tail)
            pthread_cond_wait(&cv, &mu);
        if (quit) {
            pthread_mutex_unlock(&mu);
            break;
        }

        /* A new track or a stop while sound is out: fade out first, and take
         * the request once it is silent. */
        int fading_req = (req == REQ_OPEN || req == REQ_HALT) && fade_ms &&
                         (dec || tone_mode) && (st == ENG_PLAYING || tail) && fade_gain > 0;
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
            close_dec();
            preopen_next_stop();
            continue;
        }

        if (req == REQ_SEEK) {
            unsigned long long ms = pending_ms;
            req = REQ_NONE;
            unsigned r = rate;
            pthread_mutex_unlock(&mu);
            unsigned long long at = (unsigned long long)-1;
            if (dec && r)
                at = dec_seek(dec, ms * r / 1000);
            eq_reset(&eq);                /* the old track's tail, not this */
            xf_reset(&xf);
            tempo_reset(&tempo_st);
            vis_clear();
            pthread_mutex_lock(&mu);
            if (at != (unsigned long long)-1)
                pos_frames = at;
            pthread_mutex_unlock(&mu);
            continue;
        }

        if (!fading_req && req == REQ_OPEN) {
            char path[LIB_PATH];
            memcpy(path, pending, sizeof path);
            unsigned long long start_ms = pending_ms;
            req = REQ_NONE;
            pthread_mutex_unlock(&mu);

            close_dec();
            eq_reset(&eq);
            xf_reset(&xf);
            tempo_reset(&tempo_st);
            vis_clear();
            int ok = tone_mode ? 1 : dec_open(&dec, path) == 0;
            rg_t rg = {0, 0, 0, 0};
            if (ok && !tone_mode)
                rg = rg_of(path);
            unsigned long long start = 0;
            if (ok && !tone_mode && start_ms) {
                unsigned long long at = dec_seek(dec, start_ms * dec_rate(dec) / 1000);
                if (at != (unsigned long long)-1)
                    start = at;
            }

            pthread_mutex_lock(&mu);
            cur_rg = rg;
            tail = 0;
            fade_cmd = 0;
            fade_gain = fade_ms ? 0 : FADE_ONE;   /* fade in */
            fade_target = FADE_ONE;
            if (ok) {
                rate = tone_mode ? 44100 : dec_rate(dec);
                length_frames = tone_mode ? 0 : dec_length_frames(dec);
                pos_frames = start;
                st = ENG_PLAYING;
            } else {
                st = ENG_STOPPED;
                finished = 1;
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
        int speed_want = speed_pct;
        pthread_mutex_unlock(&mu);
        /* EQ: designed again on a change, or for a track at another rate. */
        unsigned eq_rate = tone_mode ? 44100 : dec ? dec_rate(dec) : 0;
        if (eq_rate && (eq_new || eq_rate != eq.rate))
            eq_setup(&eq, &eq_cur, eq_rate);
        /* Crossfeed: a new level or rate; it fades over XF_RAMP_MS. */
        if (eq_rate)
            xf_set(&xf, xf_want, eq_rate);
        /* Pitch-preserving WSOLA time-scaler (100% is a bit-exact bypass). */
        if (eq_rate)
            tempo_setup(&tempo_st, speed_want, eq_rate);
        /* DAC volume when available; samples stay untouched (full quality).
         * ReplayGain goes there too, in 0.5 dB steps. */
        int gain_hd = (gain >= 0 ? gain + 25 : gain - 25) / 50;
        float soft = 1.0f, soft_l = 1.0f, soft_r = 1.0f;
        if (audio_set_volume(vol, VOL_MAX, gain_hd, bal)) {
            vol = VOL_MAX;
        } else {
            /* 0.5 dB steps by hand: powf needs a newer glibc than the V1's. */
            for (int k = gain_hd < 0 ? -gain_hd : gain_hd; k > 0; k--)
                soft *= gain_hd < 0 ? 0.94406088f : 1.05925373f;
            for (int k = bal < 0 ? -bal : bal; k > 0; k--) {
                if (bal > 0)
                    soft_l *= 0.94406088f;
                else
                    soft_r *= 0.94406088f;
            }
        }

        if (tone_mode) {
            /* Test mode (PLAYER_TONE=1): a 440 Hz square wave, no file, no decoder. */
            for (int i = 0; i < CHUNK; i++) {
                int v = ((tone_phase++ / 50) & 1) ? 8000 : -8000;
                out_buf[i * 2] = (int16_t)(v * vol / VOL_MAX);
                out_buf[i * 2 + 1] = out_buf[i * 2];
            }
            eq_process(&eq, out_buf, CHUNK);
            xf_process(&xf, out_buf, CHUNK);
            fade_ramp(out_buf, CHUNK, &fade_gain, fade_target, fstep);
            vis_feed(out_buf, CHUNK, 44100);
            cast_feed(out_buf, CHUNK, 44100);
            if (audio_open(44100, 2) != 0 || audio_write(out_buf, CHUNK) != 0) {
                pthread_mutex_lock(&mu);
                st = ENG_STOPPED;
                finished = 1;
                pthread_mutex_unlock(&mu);
                continue;
            }
            pthread_mutex_lock(&mu);
            pos_frames += CHUNK;
            if (fade_gain == 0 && fade_target == 0)
                tail = 0;
            fade_pub = fade_gain;
            eq_pub = eq_active(&eq);
            xf_pub = xf_active(&xf);
            tempo_pub = tempo_active(&tempo_st);
            pthread_mutex_unlock(&mu);
            continue;
        }

        if (!dec) {
            pthread_mutex_lock(&mu);
            st = ENG_STOPPED;
            finished = 1;
            pthread_mutex_unlock(&mu);
            continue;
        }

        preopen_next();
        long n = dec_read(dec, in_buf, CHUNK);
        if (n <= 0 && stopping) {
            /* The track ended inside the fade: it is silent already. */
            fade_gain = 0;
            pthread_mutex_lock(&mu);
            tail = 0;
            pthread_mutex_unlock(&mu);
            continue;
        }
        if (n <= 0) {
            if (advance_to_next())
                continue;             /* keeps playing, no gap */
            close_dec();
            pthread_mutex_lock(&mu);
            st = ENG_STOPPED;
            finished = 1;
            pthread_mutex_unlock(&mu);
            continue;
        }

        /* Mono is played on both sides; volume is a linear step count. */
        unsigned ch = dec_channels(dec);
        if (soft == 1.0f && soft_l == 1.0f && soft_r == 1.0f) {
            for (long i = 0; i < n; i++) {
                int l = in_buf[i * ch];
                int r = ch == 2 ? in_buf[i * 2 + 1] : l;
                out_buf[i * 2] = (int16_t)(l * vol / VOL_MAX);
                out_buf[i * 2 + 1] = (int16_t)(r * vol / VOL_MAX);
            }
        } else {
            /* No DAC volume: ReplayGain on the samples, clipped. */
            float kl = soft * soft_l * vol / VOL_MAX, kr = soft * soft_r * vol / VOL_MAX;
            for (long i = 0; i < n; i++) {
                float l = in_buf[i * ch] * kl;
                float r = (ch == 2 ? in_buf[i * 2 + 1] : in_buf[i * ch]) * kr;
                out_buf[i * 2] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
                out_buf[i * 2 + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
            }
        }

        /* Pitch-preserving WSOLA time-scaling (bypassed bit-exact at 100%).
         * EQ runs after volume, balance, and tempo, before the fade. */
        if (!tempo_active(&tempo_st)) {
            eq_process(&eq, out_buf, (unsigned)n);
            xf_process(&xf, out_buf, (unsigned)n);
            fade_ramp(out_buf, (unsigned)n, &fade_gain, fade_target, fstep);
            vis_feed(out_buf, (unsigned)n, dec_rate(dec));   /* the spectrum and meters; never waits */
            cast_feed(out_buf, (unsigned)n, dec_rate(dec));
            if (audio_open(dec_rate(dec), 2) != 0 || audio_write(out_buf, (unsigned)n) != 0) {
                close_dec();
                pthread_mutex_lock(&mu);
                st = ENG_STOPPED;
                finished = 1;
                pthread_mutex_unlock(&mu);
                continue;
            }
        } else {
            int write_err = 0;
            unsigned out_n = tempo_process(&tempo_st, out_buf, (unsigned)n,
                                           tempo_out, TEMPO_OUT_MAX);
            if (out_n > 0) {
                eq_process(&eq, tempo_out, out_n);
                xf_process(&xf, tempo_out, out_n);
                fade_ramp(tempo_out, out_n, &fade_gain, fade_target, fstep);
                vis_feed(tempo_out, out_n, dec_rate(dec));
                cast_feed(tempo_out, out_n, dec_rate(dec));
                if (audio_open(dec_rate(dec), 2) != 0 || audio_write(tempo_out, out_n) != 0)
                    write_err = 1;
            }
            while (!write_err) {
                unsigned more = tempo_drain(&tempo_st, tempo_out, TEMPO_OUT_MAX);
                if (more == 0)
                    break;
                eq_process(&eq, tempo_out, more);
                xf_process(&xf, tempo_out, more);
                fade_ramp(tempo_out, more, &fade_gain, fade_target, fstep);
                vis_feed(tempo_out, more, dec_rate(dec));
                cast_feed(tempo_out, more, dec_rate(dec));
                if (audio_open(dec_rate(dec), 2) != 0 || audio_write(tempo_out, more) != 0)
                    write_err = 1;
            }
            if (write_err) {
                close_dec();
                pthread_mutex_lock(&mu);
                st = ENG_STOPPED;
                finished = 1;
                pthread_mutex_unlock(&mu);
                continue;
            }
        }

        pthread_mutex_lock(&mu);
        pos_frames += (unsigned long long)n;
        if (fade_gain == 0 && fade_target == 0)
            tail = 0;
        fade_pub = fade_gain;
        eq_pub = eq_active(&eq);
        xf_pub = xf_active(&xf);
        tempo_pub = tempo_active(&tempo_st);
        pthread_mutex_unlock(&mu);
    }
    close_dec();
    preopen_next_stop();
    audio_close();
    return NULL;
}

int engine_start(int v)
{
    tone_mode = getenv("PLAYER_TONE") != NULL;
    audio_init();
    eq_init(&eq);
    xf_init(&xf);
    tempo_init(&tempo_st);
    vis_init();
    pthread_mutex_lock(&mu);
    volume = v < 0 ? 0 : (v > VOL_MAX ? VOL_MAX : v);
    speed_pct = 100;
    tempo_pub = 0;
    quit = 0;
    pthread_mutex_unlock(&mu);
    return pthread_create(&thread, NULL, run, NULL) == 0 ? 0 : -1;
}

void engine_shutdown(void)
{
    pthread_mutex_lock(&mu);
    quit = 1;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
    pthread_join(thread, NULL);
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

eng_state_t engine_state(void)
{
    pthread_mutex_lock(&mu);
    eng_state_t s = st;
    pthread_mutex_unlock(&mu);
    return s;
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
    pthread_mutex_lock(&mu);
    next_set = path != NULL && strlen(path) < sizeof next_path;
    if (next_set)
        strcpy(next_path, path);
    pthread_mutex_unlock(&mu);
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
