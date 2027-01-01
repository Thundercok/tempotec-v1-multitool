/* Volume dependent tonal compensation. All gain changes are smoothed in
 * the playback thread; the user's volume remains the reference. */
#ifndef PLAYER_LOUDNESS_H
#define PLAYER_LOUDNESS_H

#define LOUDNESS_MODES 3       /* Off, Gentle, Standard */

typedef struct {
    unsigned rate;
    int mode, volume, max_volume, stepped;
    float low_a, high_a;
    float lp[2], hp_lp[2];
    float dry, low, high, want_dry, want_low, want_high;
    float start_dry, start_low, start_high, inv_ramp;
    unsigned ramp_left, ramp_frames;
} loudness_t;

void loudness_init(loudness_t *l);
/* Clear filter history after a seek or a new track. */
void loudness_reset(loudness_t *l);
/* `stepped` selects the DAC/Bluetooth 3 dB volume scale; otherwise volume
 * is the linear software scale. This estimates relative gain, not ear SPL. */
void loudness_set(loudness_t *l, int mode, unsigned rate, int volume,
                  int max_volume, int stepped);
int loudness_active(const loudness_t *l);
/* Interleaved stereo floats with headroom. */
void loudness_process(loudness_t *l, float *buf, unsigned frames);

#endif
