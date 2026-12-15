/*
 * tempo.c — Pitch-preserving WSOLA time-scale modification (pure C99).
 *
 * Uses 50% overlap-add with a linear/Hann-like crossfade and normalized
 * cross-correlation search around each analysis hop so periodic waveforms
 * stay phase-aligned across grain splices without changing fundamental pitch.
 */
#include "tempo.h"

#include <string.h>

static int clamp_pct(int pct)
{
    if (pct < TEMPO_MIN_PCT) return TEMPO_MIN_PCT;
    if (pct > TEMPO_MAX_PCT) return TEMPO_MAX_PCT;
    return pct;
}

static void pick_geometry(tempo_t *t, unsigned rate_hz)
{
    if (rate_hz == 0)
        rate_hz = 44100u;
    t->rate = rate_hz;
    /* Keep grain near ~20-23 ms for clean pitch lock across 22-96 kHz audio. */
    int win = (rate_hz >= 88200u) ? 1024 : (rate_hz <= 24000u ? 512 : 1024);
    if (win > TEMPO_WIN_MAX)
        win = TEMPO_WIN_MAX;
    t->win = win;
    t->ov = win / 2;
    t->tol = (t->ov / 4 > TEMPO_TOL_MAX) ? TEMPO_TOL_MAX : (t->ov / 4);
}

void tempo_init(tempo_t *t)
{
    if (!t) return;
    memset(t, 0, sizeof *t);
    t->speed_pct = 100;
    pick_geometry(t, 44100u);
}

void tempo_reset(tempo_t *t)
{
    if (!t) return;
    t->in_len = 0;
    t->out_head = 0;
    t->out_len = 0;
    t->has_tail = 0;
    t->pos_frac = 0.0;
}

void tempo_setup(tempo_t *t, int speed_pct, unsigned rate_hz)
{
    if (!t) return;
    int next_pct = clamp_pct(speed_pct);
    unsigned next_rate = rate_hz ? rate_hz : (t->rate ? t->rate : 44100u);
    int rate_changed = (next_rate != t->rate);
    int pct_changed = (next_pct != t->speed_pct);
    t->speed_pct = next_pct;
    if (rate_changed || pct_changed) {
        pick_geometry(t, next_rate);
        tempo_reset(t);
    }
}

int tempo_active(const tempo_t *t)
{
    return t && t->speed_pct != 100;
}

int tempo_snap_preset(int pct)
{
    if (pct <= 87) return 75;
    if (pct >= 113) return 125;
    return 100;
}

static void push_out_frame(tempo_t *t, int16_t l, int16_t r)
{
    if (t->out_len >= TEMPO_OUT_CAP)
        return;
    int idx = (t->out_head + t->out_len) % TEMPO_OUT_CAP;
    t->out_buf[idx * 2] = l;
    t->out_buf[idx * 2 + 1] = r;
    t->out_len++;
}

/* Search offset delta in [0 .. max_delta] where in_buf[delta .. delta+ov-1] best
 * correlates with t->tail[0 .. ov-1] (subsampled by 4 for fast MIPS execution). */
static int find_best_offset(const tempo_t *t, int max_delta)
{
    if (!t->has_tail || max_delta <= 0)
        return 0;
    int best_d = 0;
    int64_t best_score = 0;
    int have_best = 0;
    int ov = t->ov;

    for (int d = 0; d <= max_delta; d++) {
        int64_t corr = 0;
        int64_t energy = 1;
        for (int i = 0; i < ov; i += 4) {
            int32_t a = ((int32_t)t->tail[i * 2] + (int32_t)t->tail[i * 2 + 1]) >> 1;
            int32_t b = ((int32_t)t->in_buf[(d + i) * 2] + (int32_t)t->in_buf[(d + i) * 2 + 1]) >> 1;
            corr += (int64_t)a * (int64_t)b;
            energy += (int64_t)b * (int64_t)b;
        }
        /* Normalized similarity score avoiding sqrt and int64 overflow:
         * sign(corr) * (|corr| >> 14)^2 / ((energy >> 14) + 1) */
        int64_t es = (energy >> 14) + 1;
        int64_t score;
        if (corr < 0) {
            int64_t cs = (-corr) >> 14;
            score = -((cs * cs) / es);
        } else {
            int64_t cs = corr >> 14;
            score = (cs * cs) / es;
        }
        if (!have_best || score > best_score) {
            best_score = score;
            best_d = d;
            have_best = 1;
        }
    }
    return best_d;
}

static void synth_available(tempo_t *t)
{
    const int ov = t->ov;
    const int win = t->win;
    const int search = t->tol * 2;
    const int need = win + search;
    const double ha = (double)ov * (double)t->speed_pct / 100.0;

    while (t->in_len >= need && t->out_len + ov <= TEMPO_OUT_CAP) {
        int best = t->has_tail ? find_best_offset(t, search) : 0;

        if (!t->has_tail) {
            /* First grain: emit initial ov frames cleanly, save second half as tail. */
            for (int i = 0; i < ov; i++) {
                push_out_frame(t, t->in_buf[(best + i) * 2], t->in_buf[(best + i) * 2 + 1]);
            }
        } else {
            /* Crossfade previous natural tail with best-aligned new grain start. */
            for (int i = 0; i < ov; i++) {
                int32_t w_new = (i * 65536) / ov;
                int32_t w_old = 65536 - w_new;
                int32_t l = ((int32_t)t->tail[i * 2] * w_old +
                             (int32_t)t->in_buf[(best + i) * 2] * w_new) >> 16;
                int32_t r = ((int32_t)t->tail[i * 2 + 1] * w_old +
                             (int32_t)t->in_buf[(best + i) * 2 + 1] * w_new) >> 16;
                if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
                if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
                push_out_frame(t, (int16_t)l, (int16_t)r);
            }
        }

        /* Save natural continuation of the selected grain for the next splice. */
        memcpy(t->tail, &t->in_buf[(best + ov) * 2], (size_t)ov * 2u * sizeof(int16_t));
        t->has_tail = 1;

        /* Advance input FIFO by fractional analysis hop Ha. */
        t->pos_frac += ha;
        int step = (int)t->pos_frac;
        t->pos_frac -= (double)step;
        if (step < 1) step = 1;
        if (step > t->in_len) step = t->in_len;

        int rem = t->in_len - step;
        if (rem > 0) {
            memmove(t->in_buf, &t->in_buf[step * 2], (size_t)rem * 2u * sizeof(int16_t));
        }
        t->in_len = rem;
    }
}

unsigned tempo_drain(tempo_t *t, int16_t *out, unsigned max_out)
{
    if (!t || !out || max_out == 0 || t->out_len <= 0)
        return 0;
    unsigned take = (unsigned)t->out_len;
    if (take > max_out)
        take = max_out;
    for (unsigned i = 0; i < take; i++) {
        int idx = (t->out_head + (int)i) % TEMPO_OUT_CAP;
        out[i * 2] = t->out_buf[idx * 2];
        out[i * 2 + 1] = t->out_buf[idx * 2 + 1];
    }
    t->out_head = (t->out_head + (int)take) % TEMPO_OUT_CAP;
    t->out_len -= (int)take;
    return take;
}

unsigned tempo_process(tempo_t *t, const int16_t *in, unsigned in_frames,
                       int16_t *out, unsigned max_out)
{
    if (!t || !out || max_out == 0)
        return 0;

    /* Bit-exact bypass at 1.00x */
    if (t->speed_pct == 100) {
        if (!in || in_frames == 0) return 0;
        unsigned n = in_frames < max_out ? in_frames : max_out;
        memcpy(out, in, (size_t)n * 2u * sizeof(int16_t));
        return n;
    }

    unsigned written = 0;
    unsigned fed = 0;

    /* Drain any already-synthesized frames first */
    written += tempo_drain(t, out, max_out);

    while (fed < in_frames) {
        int space = TEMPO_IN_CAP - t->in_len;
        if (space <= 0) {
            synth_available(t);
            written += tempo_drain(t, out + written * 2u, max_out - written);
            space = TEMPO_IN_CAP - t->in_len;
            if (space <= 0)
                break;
        }
        unsigned chunk = in_frames - fed;
        if (chunk > (unsigned)space)
            chunk = (unsigned)space;
        memcpy(&t->in_buf[t->in_len * 2], &in[fed * 2u],
               (size_t)chunk * 2u * sizeof(int16_t));
        t->in_len += (int)chunk;
        fed += chunk;

        synth_available(t);
        if (written < max_out)
            written += tempo_drain(t, out + written * 2u, max_out - written);
    }

    return written;
}
