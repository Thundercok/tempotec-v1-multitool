export type RepeatMode = 'off' | 'all' | 'one';
export type EqPresetId = 'flat' | 'vshape' | 'vocal' | 'bass';
export type MsebPresetId = 'off' | 'warm' | 'crisp' | 'vocal';
export type CrossfeedMode = 'off' | 'subtle' | 'bauer';
export type DacFilterId = 'fast' | 'nos' | 'dre';
export type GainMode = 'low' | 'high';
export type ReplayGainMode = 'off' | 'track' | 'album';
export type OutputMode = 'po35' | 'lineout' | 'usbdac';
export type UsbMode = 'adb' | 'msc' | 'dac' | 'hid';
export type HidPayloadId = 'lock_pc' | 'media_deck' | 'terminal' | 'ducky_info';
export type LedBeaconMode = 'auto' | 'sos' | 'strobe' | 'stealth';
export type ToneGenMode = 'off' | 'sine1k' | 'lr_check' | 'pink' | 'sweep';
export type PlaybackSpeed = 0.75 | 1 | 1.25 | 1.5;
export type SleepTimerMin = 0 | 15 | 30 | 60;

export type V1FeatureCategory = 'playback' | 'audio' | 'ui' | 'toolbox' | 'hardware';

export type V1FeatureId =
  | 'shuffle_fy'
  | 'repeat_modes'
  | 'play_queue'
  | 'favorites'
  | 'bookmarks'
  | 'ab_loop_speed'
  | 'gapless_resume'
  | 'eq_q15'
  | 'mseb_q15'
  | 'crossfeed_q15'
  | 'cs43131_filters'
  | 'replaygain'
  | 'usb_dac_output'
  | 'crossfade'
  | 'reload_scanline_ui'
  | 'spectrum_fft'
  | 'dirty_rect_fb'
  | 'main_menu'
  | 'quick_menu'
  | 'quick_drawer'
  | 'pocket_lock'
  | 'sleep_timer'
  | 'marquee_utf8'
  | 'palette_switcher'
  | 'usb_msc_hdd'
  | 'usb_hid_macro'
  | 'led_beacon_tool'
  | 'tone_gen_q15'
  | 'sys_monitor'
  | 'hw_async_blank'
  | 'hw_power_hold'
  | 'hw_touch_mta'
  | 'hw_tick_thread'
  | 'hw_sgm_led';

export interface V1FeatureSpec {
  id: V1FeatureId;
  category: V1FeatureCategory;
  name: string;
  shortTag: string;
  ramBytes: number;
  cpuImpact: string;
  locked?: boolean;
  defaultEnabled: boolean;
  summary: string;
  cContract: string;
}

export interface FeatureRamBudget {
  framebufferSingleBytes: number;
  framebufferDoubleBytes: number;
  dirTableBytes: number;
  featureOverheadBytes: number;
  albumArtBytes: number;
  totalUiAndFeatureBytes: number;
  audioBufferTotalBytes: number;
  audioBufferRemainingBytes: number;
  estimatedPlayCpuPct: number;
  estimatedIdleCpuPct: number;
  safeFor64Mb: boolean;
}

export interface SpecProfilePreset {
  id: 'reload' | 'audiophile' | 'baseline';
  label: string;
  summary: string;
  themeId: 'reload' | 'velvet' | 'mono';
  features: V1FeatureId[];
}

export interface FeatureParityAuditRow {
  capability: string;
  v1LightC: string;
  stockHiby: string;
  musixRockbox: string;
  ramCost: string;
}

export const EQ_PRESETS: Record<
  EqPresetId,
  { label: string; short: string; gainsDb: [number, number, number, number, number] }
> = {
  flat: { label: 'Flat', short: 'FLAT', gainsDb: [0, 0, 0, 0, 0] },
  vshape: { label: 'V-Shape', short: 'V-SHP', gainsDb: [3, 1, -2, 2, 3] },
  vocal: { label: 'Vocal', short: 'VOCAL', gainsDb: [-1, 1, 3, 2, 0] },
  bass: { label: 'Sub Bass', short: 'BASS', gainsDb: [4, 2, 0, 0, 1] },
};

export const MSEB_PRESETS: Record<
  MsebPresetId,
  { label: string; short: string; note: string }
> = {
  off: { label: 'Bypass', short: 'OFF', note: 'Bit-perfect' },
  warm: { label: 'Warm Analog', short: 'WARM', note: '+2dB 120Hz · -1dB 8k' },
  crisp: { label: 'Air & Crisp', short: 'CRISP', note: '+2.5dB 10kHz shelf' },
  vocal: { label: 'Forward Vox', short: 'VOX+', note: '+2.5dB 1.8kHz bell' },
};

export const CROSSFEED_MODES: Record<
  CrossfeedMode,
  { label: string; short: string; detail: string }
> = {
  off: { label: 'Off', short: 'OFF', detail: 'Discrete L/R stereo' },
  subtle: { label: 'Subtle', short: 'MEIER', detail: '700Hz -6dB cross' },
  bauer: { label: 'Bauer', short: 'BAUER', detail: '650Hz -4.5dB natural' },
};

export const DAC_FILTERS: Record<
  DacFilterId,
  { label: string; short: string; alsaControl: string }
> = {
  fast: { label: 'Fast Roll-Off', short: 'FAST', alsaControl: 'Digital Filter=Fast' },
  nos: { label: 'Non-Oversampling', short: 'NOS', alsaControl: 'NOS_EN=1' },
  dre: { label: 'Dynamic Range Ext', short: 'DRE', alsaControl: 'DRE_EN=1' },
};

export const OUTPUT_MODES: Record<
  OutputMode,
  { label: string; short: string; detail: string }
> = {
  po35: { label: '3.5 mm Phone', short: '3.5MM', detail: 'Variable vol · CS43131' },
  lineout: { label: 'Line Out (0 dB)', short: 'LO 0dB', detail: 'Fixed 2 Vrms out' },
  usbdac: { label: 'USB-C DAC', short: 'USBDAC', detail: 'UAC2 gadget mode' },
};

export const USB_MODES: Record<
  UsbMode,
  { label: string; short: string; gadget: string; detail: string }
> = {
  adb: {
    label: 'USB ADB',
    short: 'ADB',
    gadget: 'g_ffs (adb)',
    detail: 'Shell & file push',
  },
  msc: {
    label: 'USB Hard Drive',
    short: 'USB HDD',
    gadget: 'g_mass_storage',
    detail: 'Mount microSD as drive',
  },
  dac: {
    label: 'USB-C DAC',
    short: 'UAC2',
    gadget: 'g_audio (UAC2)',
    detail: '384kHz/32b external DAC',
  },
  hid: {
    label: 'USB HID Keyer',
    short: 'USB HID',
    gadget: 'g_hid (/dev/hidg0)',
    detail: 'BadUSB / macro keyboard',
  },
};

export const HID_PAYLOADS: Record<
  HidPayloadId,
  { label: string; short: string; keys: string; desc: string }
> = {
  lock_pc: {
    label: 'Lock Workstation',
    short: 'LOCK PC',
    keys: 'GUI+L / CTRL+CMD+Q',
    desc: 'Instant host screen lock',
  },
  media_deck: {
    label: 'Media Transport',
    short: 'MEDIA',
    keys: 'PLAY / VOL / MUTE',
    desc: 'USB-C hardware media keys',
  },
  terminal: {
    label: 'Quick Terminal',
    short: 'TERM',
    keys: 'GUI+R -> terminal',
    desc: 'Launch host shell macro',
  },
  ducky_info: {
    label: 'SysInfo Ducky',
    short: 'DUCKY',
    keys: 'SCRIPT /sd/hid/01.txt',
    desc: 'Run SD DuckyScript macro',
  },
};

export const LED_BEACON_MODES: Record<
  LedBeaconMode,
  { label: string; short: string; pattern: string }
> = {
  auto: { label: 'Player Status', short: 'AUTO', pattern: 'P01 (8>6>4>0)' },
  sos: { label: 'SOS Morse', short: 'SOS', pattern: '... --- ...' },
  strobe: { label: 'Signal Strobe', short: 'STROBE', pattern: '12 Hz Red/Green' },
  stealth: { label: 'Stealth Dark', short: 'STEALTH', pattern: 'LED Off (chg only)' },
};

export const TONE_GEN_MODES: Record<
  ToneGenMode,
  { label: string; short: string; detail: string }
> = {
  off: { label: 'Off', short: 'OFF', detail: 'Normal playback' },
  sine1k: { label: '1 kHz Sine', short: '1KHZ', detail: '0 dBFS Q15 ref tone' },
  lr_check: { label: 'L/R Phase', short: 'L/R CHK', detail: 'IEM polarity & channel' },
  pink: { label: 'Pink Noise', short: 'PINK', detail: 'IEM burn-in / seal test' },
  sweep: { label: '20–20k Sweep', short: 'SWEEP', detail: 'Log freq response sweep' },
};

/** Detects Vietnamese-specific Latin Extended diacritics (so whole Vietnamese strings render in 1 unified pixel font without lỗi font). */
const VIETNAMESE_CHAR_RE =
  /[\u0102\u0103\u0110\u0111\u0128\u0129\u0168\u0169\u01A0\u01A1\u01AF\u01B0\u1EA0-\u1EF9]/;

export function hasVietnameseDiacritics(text: string): boolean {
  return VIETNAMESE_CHAR_RE.test(text);
}

/** Clamps a track bookmark timestamp safely inside [0, durationSec - 1]. */
export function clampBookmarkSec(sec: number, durationSec: number): number {
  if (durationSec <= 1) return 0;
  return Math.max(0, Math.min(Math.floor(durationSec - 1), Math.floor(sec)));
}

/** Emits the exact Linux 4.4.94 gadget config command for V1 USB-C mode switching. */
export function formatUsbGadgetCommand(mode: UsbMode, writeProtect: boolean): string {
  if (mode === 'msc') {
    return `modprobe g_mass_storage file=/dev/mmcblk0p1 ro=${writeProtect ? 1 : 0} removable=1 stall=0`;
  }
  if (mode === 'hid') {
    return `modprobe g_hid # exposes /dev/hidg0 (8-byte boot keyboard report)`;
  }
  if (mode === 'dac') {
    return `modprobe g_audio c_srate=48000,96000,192000,384000 c_ssize=4`;
  }
  return `adbd --usb-ffs # default V1 debug / file push`;
}

/** Honest side-by-side feature & efficiency audit vs Stock HiByOS & Sonix/Musix/Rockbox */
export const FEATURE_PARITY_AUDIT: FeatureParityAuditRow[] = [
  {
    capability: 'Runtime Footprint',
    v1LightC: '~22.5 KB structs · 3 threads · 0 bitmaps',
    stockHiby: '14.1 MB RSS · 31 threads',
    musixRockbox: '~1.2–4 MB RAM · bitmap skins',
    ramCost: '22.5 KB',
  },
  {
    capability: 'KR / JP / VN Pixel Font',
    v1LightC: 'Galmuri11 + VT323 VN (zero lỗi font)',
    stockHiby: 'Heavy FreeType TTF rasterizer',
    musixRockbox: 'Mixed fonts · broken VN accents',
    ramCost: '0.5 KB',
  },
  {
    capability: 'Audio DSP (EQ + MSEB + XFeed)',
    v1LightC: '5-Band Q15 EQ · MSEB · Crossfeed · RG',
    stockHiby: '10-Band EQ · MSEB · ReplayGain',
    musixRockbox: 'Parametric EQ · Crossfeed · RG',
    ramCost: '1.4 KB',
  },
  {
    capability: 'CS43131 Hardware Controls',
    v1LightC: 'Fast / NOS / DRE · Gain L/H · L/R Bal',
    stockHiby: 'Filter + Gain + Balance',
    musixRockbox: 'Basic volume only',
    ramCost: '128 B',
  },
  {
    capability: 'Playback & Bookmarks',
    v1LightC: 'FY Shuffle · Queue · A–B · Speed · BMK',
    stockHiby: 'Shuffle · Repeat · Queue · Resume',
    musixRockbox: 'Shuffle · Queue · Pitch · Bookmarks',
    ramCost: '8.5 KB',
  },
  {
    capability: 'Quick Usage & Touch Lock',
    v1LightC: 'Swipe Quick Bar + CST8xx Lock (0x01F)',
    stockHiby: 'Key lock · pull-down menu',
    musixRockbox: 'Softlock · menu-nested settings',
    ramCost: '208 B',
  },
  {
    capability: 'USB-C Hard Drive & DAC',
    v1LightC: 'USB HDD (g_mass_storage RO/RW) · UAC2 · ADB',
    stockHiby: 'MTP / USB DAC',
    musixRockbox: 'ADB / MSC reboot required',
    ramCost: '320 B',
  },
  {
    capability: 'Flipper-Adjacent Toolbox',
    v1LightC: 'g_hid USB Macros · LED Beacon · Tone Gen · SysMon',
    stockHiby: 'None',
    musixRockbox: 'None (separate plugins)',
    ramCost: '1.2 KB',
  },
  {
    capability: 'Screen Wake Audio Safety',
    v1LightC: '0 ALSA underruns (async bl_thread)',
    stockHiby: 'Kernel-coupled proprietary',
    musixRockbox: '4/4 underruns without Patch 0005',
    ramCost: '4 KB',
  },
];

export const V1_FEATURE_CATALOG: V1FeatureSpec[] = [
  // Playback & Queue
  {
    id: 'shuffle_fy',
    category: 'playback',
    name: 'Fisher-Yates Shuffle',
    shortTag: 'SHF',
    ramBytes: 8000,
    cpuImpact: '0.0% steady',
    defaultEnabled: true,
    summary: 'In-place uint16_t permutation table for 4,000 tracks; pins current track to slot 0 so toggling never glitches audio.',
    cContract: 'static uint16_t s_play_order[4000]; void v1_shuffle_fy(uint16_t *order, uint16_t n, uint16_t cur, uint32_t seed);',
  },
  {
    id: 'repeat_modes',
    category: 'playback',
    name: 'Repeat Modes (Off / All / One)',
    shortTag: 'RPT',
    ramBytes: 4,
    cpuImpact: '0.0%',
    defaultEnabled: true,
    summary: 'Zero-allocation three-state repeat state machine integrated with queue wrap and single-track seamless loop.',
    cContract: 'enum v1_repeat_mode { V1_RPT_OFF = 0, V1_RPT_ALL = 1, V1_RPT_ONE = 2 };',
  },
  {
    id: 'play_queue',
    category: 'playback',
    name: 'Live Up-Next Queue (Zero-Copy View)',
    shortTag: 'QUE',
    ramBytes: 256,
    cpuImpact: '0.0%',
    defaultEnabled: true,
    summary: 'Reads directly from s_play_order[] without duplicating track arrays; instant jump-to-slot and Next-Up footer.',
    cContract: 'void v1_render_queue(const v1_player_state_t *st, int scroll_px); /* views s_play_order */',
  },
  {
    id: 'favorites',
    category: 'playback',
    name: 'Starred Favorites Bitset (favorites.m3u8)',
    shortTag: 'FAV',
    ramBytes: 512,
    cpuImpact: '0.0% (O(1) bit)',
    defaultEnabled: true,
    summary: '512-byte bitset tracks 4,096 starred files in RAM; flushes append-only UTF-8 lines to /usr/data/mnt/sd_0/favorites.m3u8.',
    cContract: 'static uint8_t s_fav_bits[512]; /* 4,096 tracks in 512 bytes */',
  },
  {
    id: 'bookmarks',
    category: 'playback',
    name: 'Timestamp Bookmarks (Sonix / Audiobook)',
    shortTag: 'BMK',
    ramBytes: 256,
    cpuImpact: '0.0%',
    defaultEnabled: true,
    summary: '32-slot ring table saving track hash + millisecond mark for instant jump-back on mixes, albums, and podcasts.',
    cContract: 'struct v1_bookmark { uint32_t path_hash; uint32_t pos_ms; }; static struct v1_bookmark s_bmk[32];',
  },
  {
    id: 'ab_loop_speed',
    category: 'playback',
    name: 'A–B Loop & Playback Speed (0.75×–1.5×)',
    shortTag: 'A-B',
    ramBytes: 32,
    cpuImpact: '0.0% / +0.4% speed',
    defaultEnabled: true,
    summary: 'Sample-accurate A–B segment looping with timeline markers + integer linear-interp playback speed for study/podcasts.',
    cContract: 'struct v1_ab_speed { uint32_t a_ms, b_ms; uint16_t speed_q8; bool active; };',
  },
  {
    id: 'gapless_resume',
    category: 'playback',
    name: 'Gapless + Clean SIGTERM Resume',
    shortTag: 'GAP',
    ramBytes: 128,
    cpuImpact: '0.1%',
    defaultEnabled: true,
    summary: 'Zero-silence FLAC/MP3 frame chaining and clean SIGTERM state checkpoint (track, ms, shuffle seed, EQ, volume).',
    cContract: 'struct v1_resume_state { uint32_t path_hash, pos_ms, seed; uint8_t rpt, vol, eq; };',
  },

  // Audio & CS43131 DSP
  {
    id: 'eq_q15',
    category: 'audio',
    name: '5-Band Fixed-Point Q15 EQ',
    shortTag: 'EQ5',
    ramBytes: 640,
    cpuImpact: '+1.0% play CPU',
    defaultEnabled: true,
    summary: 'Integer biquad cascade (60 / 230 / 910 / 3600 / 12000 Hz) with zero floating-point ops for MIPS32r2.',
    cContract: 'void v1_biquad_q15_block(int32_t *pcm_lr, size_t frames, const v1_eq_q15_t *eq);',
  },
  {
    id: 'mseb_q15',
    category: 'audio',
    name: 'Lite Q15 MSEB Sound Shaper',
    shortTag: 'MSEB',
    ramBytes: 384,
    cpuImpact: '+0.4% when active',
    defaultEnabled: true,
    summary: 'HiBy-grade Warm / Crisp / Vocal tonal shaping fused into two Q15 shelving biquads (zero extra latency, 0% when Off).',
    cContract: 'void v1_mseb_q15_apply(int32_t *pcm_lr, size_t frames, enum v1_mseb_mode m);',
  },
  {
    id: 'crossfeed_q15',
    category: 'audio',
    name: 'Q15 Headphone Crossfeed (Meier / Bauer)',
    shortTag: 'XFD',
    ramBytes: 192,
    cpuImpact: '+0.2% when active',
    defaultEnabled: true,
    summary: 'Single-pole Q15 low-pass L↔R acoustic blend eliminating IEM stereo fatigue with zero extra buffer latency.',
    cContract: 'void v1_crossfeed_q15_block(int32_t *pcm_lr, size_t frames, enum v1_xfeed_mode m);',
  },
  {
    id: 'cs43131_filters',
    category: 'audio',
    name: 'CS43131 Filter, Gain (L/H) & L/R Balance',
    shortTag: 'DAC',
    ramBytes: 128,
    cpuImpact: '0.0% (I2C/ALSA)',
    defaultEnabled: true,
    summary: 'Direct ALSA mixer writes for dual CS43131 Digital Filter, NOS_EN, DRE_EN, Low/High Gain, and L/R channel trim.',
    cContract: 'int v1_dac_apply(enum v1_dac_filter f, bool high_gain, int8_t bal_db);',
  },
  {
    id: 'replaygain',
    category: 'audio',
    name: 'ReplayGain (Off / Track / Album)',
    shortTag: 'RG',
    ramBytes: 128,
    cpuImpact: '+0.1% play CPU',
    defaultEnabled: true,
    summary: 'Reads Vorbis/ID3 ReplayGain tags and applies a single Q15 linear scaler with peak guard before PCM output.',
    cContract: 'int32_t v1_rg_q15_scale_from_db(int16_t gain_centidb);',
  },
  {
    id: 'usb_dac_output',
    category: 'audio',
    name: 'Output Switch (3.5 mm PO / Line Out / USB DAC)',
    shortTag: 'OUT',
    ramBytes: 64,
    cpuImpact: '0.0%',
    defaultEnabled: true,
    summary: 'One-tap switching between variable 3.5 mm Phone Out, fixed 0 dB Line Out, and UAC2 USB-C DAC gadget script.',
    cContract: 'int v1_set_output_mode(enum v1_out_mode m); /* PO / fixed 0dB LO / UAC2 */',
  },
  {
    id: 'crossfade',
    category: 'audio',
    name: 'Short 2 s Linear Crossfade',
    shortTag: 'XF2S',
    ramBytes: 8192,
    cpuImpact: '+0.3% on skip',
    defaultEnabled: false,
    summary: 'Compact 8 KB Q15 ramp buffer for smooth manual skips without ALSA underruns (optional).',
    cContract: 'void v1_crossfade_mix(int16_t *dst, const int16_t *a, const int16_t *b, uint16_t t_q15);',
  },

  // Ultra-Light UI & Visualizer
  {
    id: 'dirty_rect_fb',
    category: 'ui',
    name: 'Dirty-Rect Partial ST7789 Redraw',
    shortTag: 'DIRTY',
    ramBytes: 64,
    cpuImpact: '-65% bus traffic',
    defaultEnabled: true,
    summary: 'Tracks changed Y-bands (spectrum cavity, progress rail, clock) and skips untouched scanlines so idle CPU stays near 1.5%.',
    cContract: 'void v1_fb_mark_dirty(int y0, int y1); void v1_fb_flush_dirty(int fb_fd);',
  },
  {
    id: 'reload_scanline_ui',
    category: 'ui',
    name: 'Zero-Bitmap Diagonal Graphic UI',
    shortTag: 'GEO',
    ramBytes: 0,
    cpuImpact: '0.0% (scanlines)',
    defaultEnabled: true,
    summary: 'Sharp cobalt/gold stepped diagonal wedges & hairline hardware grids drawn purely via integer scanline fills (0 bitmaps).',
    cContract: 'static inline void fb_fill_slanted_rect(uint16_t *fb, int x, int y, int w, int h, int dx, uint16_t col);',
  },
  {
    id: 'spectrum_fft',
    category: 'ui',
    name: '20-Band Q15 Spectrum + Pure Direct Off',
    shortTag: 'FFT',
    ramBytes: 1024,
    cpuImpact: '+0.4% (0% Pure Off)',
    defaultEnabled: true,
    summary: '64-pt fixed-point PCM spectrum (Bars / RTA / Scope / VFD), live CST8xx frequency/dB inspector, Signal Path flip, and Pure Direct Off.',
    cContract: 'void v1_spectrum_q15_step(const int16_t *pcm_lr, uint8_t bands[20], uint8_t peaks[20]);',
  },
  {
    id: 'main_menu',
    category: 'ui',
    name: 'Hardware Hub (Hero + Quick Toolbox Access)',
    shortTag: 'MENU',
    ramBytes: 256,
    cpuImpact: '0.0%',
    defaultEnabled: true,
    summary: 'One-tap access to Library, Queue, Favorites, Audio DSP, Playback, Toolbox, and System below a live Now Playing strip.',
    cContract: 'void v1_render_main_menu(const v1_player_state_t *st, int focused_tile);',
  },
  {
    id: 'quick_menu',
    category: 'ui',
    name: '2×3 Hardware Switch Sheets (Audio / Play / Sys / Tools)',
    shortTag: 'SW6',
    ramBytes: 256,
    cpuImpact: '0.0%',
    defaultEnabled: true,
    summary: 'Thumb-proof 2×3 switch matrices covering every HiBy, Sonix, and Toolbox setting with zero buried nested dialogs.',
    cContract: 'void v1_render_switch_grid(enum v1_sheet sheet, const v1_player_state_t *st, int focused);',
  },
  {
    id: 'quick_drawer',
    category: 'ui',
    name: '1-Thumb Quick Control Drawer (Swipe-Down)',
    shortTag: 'QBAR',
    ramBytes: 192,
    cpuImpact: '0.0%',
    defaultEnabled: true,
    summary: 'Instant overlay from any screen for Touch Lock, USB Hard Drive, Gain L/H, EQ, Crossfeed, LED Stealth, and Screen Blank.',
    cContract: 'void v1_render_quick_drawer(const v1_player_state_t *st, bool open);',
  },
  {
    id: 'pocket_lock',
    category: 'ui',
    name: 'Pocket Touch Lock + Unlock Guard (0x01F Live)',
    shortTag: 'LOCK',
    ramBytes: 16,
    cpuImpact: '0.0%',
    defaultEnabled: true,
    summary: 'Locks CST8xx touchscreen against pocket presses while keeping all 5 side keys live; requires deliberate unlock bar tap or double Power.',
    cContract: 'bool v1_touch_locked; /* dropped in touch_mta_event() before UI dispatch */',
  },
  {
    id: 'sleep_timer',
    category: 'ui',
    name: 'Sleep Timer (15 / 30 / 60 min)',
    shortTag: 'SLP',
    ramBytes: 16,
    cpuImpact: '0.0%',
    defaultEnabled: true,
    summary: 'Tick-driven countdown that pauses audio, checkpoints resume state, and triggers clean sys_poweroff().',
    cContract: 'uint32_t sleep_expire_tick; /* checked inside 10 Hz status poll */',
  },
  {
    id: 'marquee_utf8',
    category: 'ui',
    name: 'Unified Pixel Font (KR / JP / VN Zero Lỗi Font)',
    shortTag: 'UTF8',
    ramBytes: 512,
    cpuImpact: '0.1%',
    defaultEnabled: true,
    summary: 'Crisp pixel bitmap typography with dedicated Vietnamese diacritic coverage (zero mixed-font lỗi font) + calm 2 s marquee dwell.',
    cContract: 'void glyph_draw_pixel_scroll(uint16_t *fb, int x, int y, int max_w, int scroll_px, uint16_t fg, uint16_t bg, const char *utf8);',
  },
  {
    id: 'palette_switcher',
    category: 'ui',
    name: 'Runtime Palette Switch (Cobalt / Gold / Mono)',
    shortTag: 'PAL',
    ramBytes: 96,
    cpuImpact: '0.0%',
    defaultEnabled: true,
    summary: 'Instant 12-word RGB565 LUT swap between Midnight Cobalt, Signal Gold, and Pure Mono.',
    cContract: 'typedef struct { uint16_t bg, surface, fg, muted, accent, sec, sel_bg, sel_fg; } v1_palette565_t;',
  },

  // Flipper-Zero-Adjacent Pocket Toolbox (Real X1600 Linux USB-C & Hardware Utilities)
  {
    id: 'usb_msc_hdd',
    category: 'toolbox',
    name: 'USB-C Hard Drive Mode (g_mass_storage + RO/RW)',
    shortTag: 'HDD',
    ramBytes: 256,
    cpuImpact: '0.0% (kernel DMA)',
    defaultEnabled: true,
    summary: 'Turns TempoTec V1 + microSD into a plug-and-play USB-C external hard drive with hardware write-protect toggle and safe unmount.',
    cContract: 'int v1_usb_set_mode(enum v1_usb_mode m, bool ro); /* g_mass_storage / uac2 / g_hid / adb */',
  },
  {
    id: 'usb_hid_macro',
    category: 'toolbox',
    name: 'USB-C HID Macro Keyer (Flipper-Style g_hid)',
    shortTag: 'HID',
    ramBytes: 512,
    cpuImpact: '0.0% idle',
    defaultEnabled: true,
    summary: 'Exposes /dev/hidg0 boot keyboard over USB-C to fire 1-tap macros or SD DuckyScript payloads (Lock PC, Media Deck, Terminal).',
    cContract: 'int v1_hid_send_payload(enum v1_hid_payload id); /* writes 8-byte HID reports to /dev/hidg0 */',
  },
  {
    id: 'led_beacon_tool',
    category: 'toolbox',
    name: 'SGM31324 LED Beacon / Morse / Stealth Controller',
    shortTag: 'LEDX',
    ramBytes: 64,
    cpuImpact: '0.0%',
    defaultEnabled: true,
    summary: 'Drives the real bottom-left SGM31324 RGB LED slit for Auto player status, SOS Morse beacon, 12 Hz Strobe, or Stealth Dark.',
    cContract: 'int v1_led_set_beacon(enum v1_led_beacon m); /* writes /sys/class/leds/sgm31324-leds/led_pattern */',
  },
  {
    id: 'tone_gen_q15',
    category: 'toolbox',
    name: 'Q15 IEM Tone & Polarity Generator',
    shortTag: 'TONE',
    ramBytes: 384,
    cpuImpact: '+0.3% active',
    defaultEnabled: true,
    summary: 'Integer LUT sine (1 kHz), L/R polarity check, pink noise burn-in, and 20–20 kHz log sweep for testing IEMs & DACs.',
    cContract: 'void v1_tonegen_q15_fill(int32_t *pcm_lr, size_t frames, enum v1_tone_mode m);',
  },
  {
    id: 'sys_monitor',
    category: 'toolbox',
    name: 'X1600 Hardware & I2C CS43131 Live Monitor',
    shortTag: 'SMON',
    ramBytes: 256,
    cpuImpact: '0.1% (1 Hz poll)',
    defaultEnabled: true,
    summary: 'Inspects MIPS 1008 MHz load, 64 MB LPDDR2 free, ALSA xrun counter (0), CS43131 I2C 0x30/0x33 lock, battery mV, and SD free GB.',
    cContract: 'void v1_render_sys_monitor(const v1_hw_telemetry_t *hw);',
  },

  // Hardware & Power Invariants (Locked)
  {
    id: 'hw_async_blank',
    category: 'hardware',
    name: 'Async ST7789 Unblank + Atomic Guard',
    shortTag: 'P05/06',
    ramBytes: 4096,
    cpuImpact: '0 ALSA underruns',
    locked: true,
    defaultEnabled: true,
    summary: 'Offloads 241.5 ms fb0/blank to signal-blocked bl_thread; derives lcd_unblanking from (want_blank == ON && !panel_lit).',
    cContract: 'int u = (want_blank == BACKLIGHT_POWER_ON && !panel_lit); __atomic_exchange_n(&lcd_unblanking, u, __ATOMIC_SEQ_CST);',
  },
  {
    id: 'hw_power_hold',
    category: 'hardware',
    name: 'Power Hold (1 s Dark / 3 s Off) + Mask 0x01F',
    shortTag: 'P02',
    ramBytes: 64,
    cpuImpact: '0.0%',
    locked: true,
    defaultEnabled: true,
    summary: 'Short Power = Back/Menu; 1 s = PWM 0 + fb0/blank; 3 s = power off even while charging. Side keys keep screen dark.',
    cContract: '#define POWER_HOLD_OFF_TICKS (HZ)  #define POWER_HOLD_POWEROFF_TICKS (3*HZ)  #define DEFAULT_BL_SELECTIVE_MASK 0x01F',
  },
  {
    id: 'hw_touch_mta',
    category: 'hardware',
    name: 'CST8xx MT Protocol A + (0,0) Ghost Drop',
    shortTag: 'P03',
    ramBytes: 64,
    cpuImpact: '0.0%',
    locked: true,
    defaultEnabled: true,
    summary: 'Parses empty SYN_REPORT release frames and discards the CST8xx wake-up (0,0) phantom coordinate.',
    cContract: 'if (m->cx >= 0 && m->cy >= 0 && (m->cx != 0 || m->cy != 0)) { /* valid contact */ }',
  },
  {
    id: 'hw_tick_thread',
    category: 'hardware',
    name: 'Single Tick Thread + 10 Hz Sysfs + SIGTERM',
    shortTag: 'P04',
    ramBytes: 4096,
    cpuImpact: '-5.1% play CPU',
    locked: true,
    defaultEnabled: true,
    summary: 'Eliminates 96 clone()/s SIGEV_THREAD storm, drops balanced-jack sysfs probe (3.5 mm only), and saves config on SIGTERM.',
    cContract: '#define HAVE_HOSTED_TICK_THREAD  #define HAVE_CLEAN_SIGTERM  #define HIBY_NO_BALANCED_OUT',
  },
  {
    id: 'hw_sgm_led',
    category: 'hardware',
    name: 'SGM31324 LED Priority State Machine',
    shortTag: 'P01',
    ramBytes: 32,
    cpuImpact: '0.0%',
    locked: true,
    defaultEnabled: true,
    summary: 'Playing Green (8) > Charging Red Blink (6, always active) > Paused Orange (4) > Stopped Off (0).',
    cContract: 'int choose_pattern(bool chg, enum v1_play_state p, bool ind); /* 8 > 6 > 4 > 0 */',
  },
];

export const SPEC_PROFILE_PRESETS: SpecProfilePreset[] = [
  {
    id: 'reload',
    label: 'Full Parity + Toolbox',
    summary: 'Every HiBy, Sonix & Flipper-adjacent USB/Hardware tool (USB HDD, HID Macros, Tone Gen, MSEB, Crossfeed, EQ, 20-band FFT) in ~22.5 KB.',
    themeId: 'reload',
    features: V1_FEATURE_CATALOG.filter((f) => f.defaultEnabled).map((f) => f.id),
  },
  {
    id: 'audiophile',
    label: 'Full + Crossfade',
    summary: 'Enables every single module including 2 s crossfade while still using under 0.7% of the 5 MiB audio buffer.',
    themeId: 'velvet',
    features: V1_FEATURE_CATALOG.map((f) => f.id),
  },
  {
    id: 'baseline',
    label: 'Pure Bare Metal',
    summary: 'Strict minimal baseline matching rockbox/theme/v1-mono.* with only locked hardware invariants and UTF-8 marquee.',
    themeId: 'mono',
    features: [
      'repeat_modes',
      'dirty_rect_fb',
      'marquee_utf8',
      'hw_async_blank',
      'hw_power_hold',
      'hw_touch_mta',
      'hw_tick_thread',
      'hw_sgm_led',
    ],
  },
];

export function getLockedFeatureIds(): V1FeatureId[] {
  return V1_FEATURE_CATALOG.filter((f) => f.locked).map((f) => f.id);
}

/**
 * Deterministic xorshift32 PRNG matching the exact C99 firmware implementation
 * so Fisher-Yates shuffle behavior is reproducible and unit-testable.
 */
export function nextXorshift32(state: number): number {
  let x = state >>> 0;
  if (x === 0) x = 0x9e3779b9;
  x ^= (x << 13) >>> 0;
  x ^= x >>> 17;
  x ^= (x << 5) >>> 0;
  return x >>> 0;
}

export function createPlaybackQueue(
  trackCount: number,
  currentTrackIdx: number,
  shuffle: boolean,
  seed: number
): number[] {
  if (trackCount <= 0) return [];
  const clampedCurrent = Math.max(0, Math.min(trackCount - 1, currentTrackIdx));
  const order = Array.from({ length: trackCount }, (_, i) => i);

  if (!shuffle || trackCount <= 1) {
    return order;
  }

  order[0] = clampedCurrent;
  order[clampedCurrent] = 0;

  let rng = seed >>> 0;
  for (let i = trackCount - 1; i > 1; i--) {
    rng = nextXorshift32(rng);
    const j = 1 + (rng % i);
    const tmp = order[i];
    order[i] = order[j];
    order[j] = tmp;
  }

  return order;
}

export function stepQueuePosition(
  queueLength: number,
  queuePos: number,
  delta: 1 | -1,
  repeat: RepeatMode,
  isAutoAdvance = false
): { nextPos: number; stopped: boolean } {
  if (queueLength <= 0) return { nextPos: 0, stopped: true };

  if (isAutoAdvance && repeat === 'one') {
    return { nextPos: queuePos, stopped: false };
  }

  const candidate = queuePos + delta;
  if (candidate >= 0 && candidate < queueLength) {
    return { nextPos: candidate, stopped: false };
  }

  if (repeat === 'all' || repeat === 'one') {
    return {
      nextPos: ((candidate % queueLength) + queueLength) % queueLength,
      stopped: false,
    };
  }

  if (delta > 0) {
    return { nextPos: queueLength - 1, stopped: true };
  }
  return { nextPos: 0, stopped: false };
}

/**
 * Pure A–B loop advancement helper matching C99 sample-accurate loop check.
 */
export function advancePlaybackTime(params: {
  elapsedSec: number;
  stepSec: number;
  durationSec: number;
  abLoopA: number | null;
  abLoopB: number | null;
}): { nextSec: number; trackFinished: boolean } {
  const { elapsedSec, stepSec, durationSec, abLoopA, abLoopB } = params;
  const candidate = elapsedSec + stepSec;

  if (abLoopA !== null && abLoopB !== null && abLoopB > abLoopA + 1) {
    if (candidate >= abLoopB) {
      return { nextSec: abLoopA, trackFinished: false };
    }
  }

  if (candidate >= durationSec) {
    return { nextSec: durationSec, trackFinished: true };
  }

  return { nextSec: candidate, trackFinished: false };
}

export function calculateFeatureBudget(
  enabledFeatures: ReadonlySet<V1FeatureId>,
  maxFilesInDir = 4000,
  albumArtEnabled = false
): FeatureRamBudget {
  const framebufferSingleBytes = 240 * 320 * 2; // 153,600 B
  const framebufferDoubleBytes = framebufferSingleBytes * 2; // 307,200 B
  const dirTableBytes = maxFilesInDir * 92; // ~368 KB at 4000 entries
  const albumArtBytes = albumArtEnabled ? 280 * 1024 : 0;

  let featureOverheadBytes = 0;
  for (const feat of V1_FEATURE_CATALOG) {
    if (feat.locked || enabledFeatures.has(feat.id)) {
      featureOverheadBytes += feat.ramBytes;
    }
  }

  const audioBufferTotalBytes = 5 * 1024 * 1024; // 5 MiB Rockbox V1 audio buffer
  const totalUiAndFeatureBytes =
    framebufferSingleBytes + dirTableBytes + featureOverheadBytes + albumArtBytes;
  const audioBufferRemainingBytes = Math.max(
    0,
    audioBufferTotalBytes - dirTableBytes - featureOverheadBytes - albumArtBytes
  );

  // Baseline after Patch 0004 + Dirty-Rect partial pan: ~7.8% FLAC play CPU
  let playCpu = enabledFeatures.has('dirty_rect_fb') ? 7.8 : 8.5;
  if (enabledFeatures.has('eq_q15')) playCpu += 1.0;
  if (enabledFeatures.has('mseb_q15')) playCpu += 0.4;
  if (enabledFeatures.has('crossfeed_q15')) playCpu += 0.2;
  if (enabledFeatures.has('spectrum_fft')) playCpu += 0.4;
  if (enabledFeatures.has('replaygain')) playCpu += 0.1;
  if (enabledFeatures.has('crossfade')) playCpu += 0.3;
  if (albumArtEnabled) playCpu += 1.4;

  const idleCpu = enabledFeatures.has('dirty_rect_fb')
    ? enabledFeatures.has('marquee_utf8')
      ? 1.6
      : 1.4
    : 2.0;

  return {
    framebufferSingleBytes,
    framebufferDoubleBytes,
    dirTableBytes,
    featureOverheadBytes,
    albumArtBytes,
    totalUiAndFeatureBytes,
    audioBufferTotalBytes,
    audioBufferRemainingBytes,
    estimatedPlayCpuPct: Number(playCpu.toFixed(1)),
    estimatedIdleCpuPct: Number(idleCpu.toFixed(1)),
    safeFor64Mb: audioBufferRemainingBytes >= 4.0 * 1024 * 1024 && !albumArtEnabled,
  };
}
