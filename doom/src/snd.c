/* Doom's sound module on mix.c. Its music needs a synthesizer and is left out. */
#include <stdio.h>
#include <string.h>

#include "i_sound.h"
#include "i_system.h"
#include "mix.h"
#include "plat.h"
#include "w_wad.h"
#include "z_zone.h"

int use_libsamplerate = 0;             /* i_sdlsound.c had these; m_config.c names them */
float libsamplerate_scale = 0.65f;

static boolean prefix;
static snddevice_t dev[] = {SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER, SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32};

static boolean init(boolean use_prefix)
{
    prefix = use_prefix;
    return plat_sound() == 0;
}
static void nothing(void) {}
static int lump(sfxinfo_t *s)
{
    char n[12];
    if (s->link)
        s = s->link;
    snprintf(n, sizeof n, "%s%s", prefix ? "ds" : "", s->name);
    return W_GetNumForName(n);
}
static int start(sfxinfo_t *s, int ch, int vol, int sep)
{
    const uint8_t *pcm;
    unsigned n, rate;
    int l = s->lumpnum;
    /* PU_STATIC: the sound thread reads it while Doom may move the others about. */
    if (l < 0 || mix_lump(W_CacheLumpNum(l, PU_STATIC), (size_t)W_LumpLength((unsigned)l), &pcm, &n, &rate) != 0)
        return -1;
    mix_start(ch, pcm, n, rate, vol, sep);
    return ch;
}
static boolean playing(int ch) { return mix_playing(ch); }
static void cache(sfxinfo_t *s, int n) { (void)s; (void)n; }

sound_module_t DG_sound_module = {dev, 6, init, nothing, lump, nothing, mix_params, start, mix_stop, playing, cache};

static boolean minit(void) { return true; }
static void mvol(int v) { (void)v; }
static void *mreg(void *d, int n) { (void)n; return d; }
static void munreg(void *h) { (void)h; }
static void mplay(void *h, boolean l) { (void)h; (void)l; }
static boolean mon(void) { return false; }
music_module_t DG_music_module = {dev, 6, minit, nothing, mvol, nothing, nothing, mreg, munreg, mplay, nothing, mon, nothing};
