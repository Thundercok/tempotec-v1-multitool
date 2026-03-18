export interface TrackItem {
  id: string;
  filename: string;
  title: string;
  artist: string;
  albumArtist?: string;
  album: string;
  durationSec: number;
  format: string;
  sampleRate: string;
  scriptTag: string;
}

export interface ThemePreset {
  id: 'reload' | 'velvet' | 'mono' | 'lite';
  name: string;
  tagline: string;
  summary: string;
  ramDeltaKb: number;
  bitmapCount: number;
  albumArtEnabled: boolean;
  accentHex: string;
  secondaryHex: string;
  surfaceHex: string;
  wps: string;
  sbs: string;
  cfg: string;
}

export interface HardwareSpec {
  subsystem: string;
  value: string;
  detail: string;
  verification: 'Confirmed' | 'Observed' | 'Unconfirmed';
}

export interface MtdPartition {
  mtd: string;
  name: string;
  sizeBytes: number;
  sizeLabel: string;
  role: string;
  sha256Short: string;
  writableByOta: boolean;
}

export interface BenchmarkRow {
  workload: string;
  hibyCpu: string;
  hibyRss: string;
  hibyThreads: string;
  rockboxCpu: string;
  rockboxThreads: string;
  notes: string;
}

export interface PatchRecord {
  id: string;
  filename: string;
  title: string;
  date: string;
  subsystem: string;
  problem: string;
  solution: string;
  verification: string;
  keySnippet: string;
}

export interface RecoveryRung {
  rung: number;
  title: string;
  requirement: string;
  scope: string;
  command: string;
}

export const V1_RELOAD_WPS = `# v1-reload — Midnight Cobalt & Signal Gold zero-bitmap Now Playing (240x320)
# Subtle Persona 3-4 Reload inspired geometry: pure integer scanlines, 0 bitmaps, 0 album art.
%wd
%X(d)
#
# Angled cobalt header accent + clock / battery / play status
%V(0,0,240,26,1)
%Vf(F4F7FF)
%Vb(070A12)
%dr(0,0,240,24,0E1833)
%dr(0,24,240,2,1040B8)
%V(10,4,220,18,1)
%Vf(F4F7FF)
%Vb(0E1833)
%al%cH:%cM%ac%?mp<STOP|PLAY|PAUSED|FF|RW>%ar%bl%%
#
# Track index + playback flags (SHF / RPT / EQ / FAV rendered by C UI)
%V(12,42,216,18,1)
%Vf(F2C200)
%Vb(070A12)
%al%pp/%pe%ar%?ps<SHF|SEQ> %?mm<OFF|ALL|ONE>
#
# Track title & artist (18-Fixed covers Latin, Vietnamese, CJK, Cyrillic)
%V(12,102,216,22,1)
%Vf(FFFFFF)
%Vb(070A12)
%s%?it<%it|%fn>
%V(12,132,216,20,1)
%Vf(9CB0D9)
%Vb(070A12)
%s%?ia<%ia|%?iA<%iA|>>
#
# Crisp cobalt progress bar + elapsed / length
%V(12,248,216,6,1)
%Vf(1040B8)
%Vb(182238)
%pb(0,0,216,6,-,noborder)
%V(12,262,216,18,1)
%Vf(E2E8F5)
%Vb(070A12)
%al%pc%ar%pt`;

export const V1_RELOAD_SBS = `# v1-reload status bar (240x320) — zero bitmaps, 26 px header + cobalt rule
%Fl(2,12-Adobe-Helvetica-Bold.fnt)
%V(0,0,240,25,1)
%Vf(F4F7FF)
%Vb(0B1326)
%dr(0,23,240,2,1040B8)
%V(8,3,144,18,1)
%Vf(F4F7FF)
%Vb(0B1326)
%s%?Lt<%Lt|Music>
%V(154,6,80,14,2)
%Vf(F2C200)
%Vb(0B1326)
%ar%cH:%cM  %bl%%
# Lists and menus go below the strip. Label MUST be "-".
%Vi(-,0,26,240,294,1)
%Vf(EEF2FA)
%Vb(070A12)`;

export const V1_RELOAD_CFG = `# v1-reload.cfg — Midnight Cobalt + Signal Gold (zero bitmaps, 64 MB safe)
font: /.rockbox/fonts/18-Fixed.fnt
show icons: on
iconset: /.rockbox/icons/tango_icons.16x16.bmp
root menu order: files, wps, queue, quick, settings
start in screen: files
start directory: /Music/
wps: /.rockbox/wps/v1-reload.wps
sbs: /.rockbox/wps/v1-reload.sbs
backdrop: -
album art: off
ui viewport: -
statusbar: top
foreground color: EEF2FA
background color: 070A12
selector type: bar (color)
line selector start color: 1040B8
line selector text color: FFFFFF
scrollbar: right
scrollbar width: 4
list padding: 4
list_accel_start_delay: 1
list_accel_wait: 1
tagcache_ram: off
dircache: off
max files in dir: 4000
usb mode: adb
LED indicators: on`;

export const V1_VELVET_WPS = `# v1-velvet — Signal Gold & Obsidian zero-bitmap Now Playing (240x320)
# High-contrast P4-inspired gold highlight strip on obsidian black, 0 bitmaps.
%wd
%X(d)
%V(0,0,240,26,1)
%Vf(0B0D10)
%Vb(F2C200)
%dr(0,0,240,24,F2C200)
%dr(0,24,240,2,1040B8)
%V(10,4,220,18,1)
%Vf(0B0D10)
%Vb(F2C200)
%al%cH:%cM%ac%?mp<STOP|PLAY|PAUSED|FF|RW>%ar%bl%%
%V(12,42,216,18,1)
%Vf(F2C200)
%Vb(0A0B0E)
%al%pp/%pe%ar%?ps<SHF|SEQ> %?mm<OFF|ALL|ONE>
%V(12,102,216,22,1)
%Vf(FFFFFF)
%Vb(0A0B0E)
%s%?it<%it|%fn>
%V(12,132,216,20,1)
%Vf(B6BCC8)
%Vb(0A0B0E)
%s%?ia<%ia|%?iA<%iA|>>
%V(12,248,216,6,1)
%Vf(F2C200)
%Vb(252830)
%pb(0,0,216,6,-,noborder)
%V(12,262,216,18,1)
%Vf(F0F2F5)
%Vb(0A0B0E)
%al%pc%ar%pt`;

export const V1_VELVET_SBS = `# v1-velvet status bar (240x320) — zero bitmaps, Signal Gold accent bar
%Fl(2,12-Adobe-Helvetica-Bold.fnt)
%V(0,0,240,25,1)
%Vf(0B0D10)
%Vb(F2C200)
%dr(0,23,240,2,0B0D10)
%V(8,3,144,18,1)
%Vf(0B0D10)
%Vb(F2C200)
%s%?Lt<%Lt|Music>
%V(154,6,80,14,2)
%Vf(0B0D10)
%Vb(F2C200)
%ar%cH:%cM  %bl%%
%Vi(-,0,26,240,294,1)
%Vf(F2F4F8)
%Vb(0A0B0E)`;

export const V1_VELVET_CFG = `# v1-velvet.cfg — Signal Gold on Obsidian (zero bitmaps, 64 MB safe)
font: /.rockbox/fonts/18-Fixed.fnt
show icons: on
iconset: /.rockbox/icons/tango_icons.16x16.bmp
root menu order: files, wps, queue, quick, settings
start in screen: files
start directory: /Music/
wps: /.rockbox/wps/v1-velvet.wps
sbs: /.rockbox/wps/v1-velvet.sbs
backdrop: -
album art: off
ui viewport: -
statusbar: top
foreground color: F2F4F8
background color: 0A0B0E
selector type: bar (color)
line selector start color: F2C200
line selector text color: 0B0D10
scrollbar: right
scrollbar width: 4
list padding: 4
list_accel_start_delay: 1
list_accel_wait: 1
tagcache_ram: off
dircache: off
max files in dir: 4000
usb mode: adb
LED indicators: on`;

export const V1_LITE_BASE_CFG = `# Lightest Rockbox look for the TempoTec V1 (240x320)
wps: -
sbs: -
backdrop: -
album art: off
font: /.rockbox/fonts/18-Fixed.fnt
show icons: on
iconset: /.rockbox/icons/tango_icons.16x16.bmp
root menu order: files, wps, settings
start in screen: files
start directory: /Music/
statusbar: top
scrollbar: right
scrollbar width: 6
selector type: bar (color)
background color: 000000
foreground color: E0E0E0
line selector start color: 2050C0
line selector text color: FFFFFF
list padding: 4
list_accel_start_delay: 1
list_accel_wait: 1
tagcache_ram: off
dircache: off
max files in dir: 4000
usb mode: adb
LED indicators: on`;

export const V1_MONO_WPS = `# Mono, Now Playing for the TempoTec V1 (240x320). Written for this repo.
# Title, artist, progress, clock and battery. One font (18-Fixed,
# covers CJK and Vietnamese), one text colour, no album art, no bitmaps.
%wd
%X(d)
%V(12,8,216,20,1)
%Vf(EDEDED)
%Vb(000000)
%al%cH:%cM%ac%?mp<||paused||>%ar%bl%%
%V(12,112,216,20,1)
%Vf(EDEDED)
%Vb(000000)
%s%?it<%it|%fn>
%V(12,140,216,20,1)
%Vf(EDEDED)
%Vb(000000)
%s%?ia<%ia|%?iA<%iA|>>
%V(12,272,216,3,1)
%Vf(EDEDED)
%Vb(333333)
%pb(0,0,216,3,-,noborder)
%V(12,284,216,20,1)
%Vf(EDEDED)
%Vb(000000)
%al%pc%ar%pt`;

export const V1_MONO_SBS = `# Mono, status bar for the TempoTec V1 (240x320).
%Fl(2,12-Adobe-Helvetica-Bold.fnt)
%V(0,0,240,22,1)
%Vf(EDEDED)
%Vb(121212)
%dr(0,21,240,1,2A2A2A)
%V(4,2,146,18,1)
%Vf(EDEDED)
%Vb(121212)
%s%?Lt<%Lt|Rockbox>
%V(150,5,86,14,2)
%Vf(8C8C8C)
%Vb(121212)
%ar%cH:%cM  %bl%%
%Vi(-,0,23,240,297,1)
%Vf(EDEDED)
%Vb(000000)`;

export const V1_MONO_CFG = `# ---- Base from v1-lite.cfg + v1-mono.cfg appended (later lines win) ----
font: /.rockbox/fonts/18-Fixed.fnt
show icons: on
iconset: /.rockbox/icons/tango_icons.16x16.bmp
root menu order: files, wps, settings
start in screen: files
start directory: /Music/
list padding: 4
list_accel_start_delay: 1
list_accel_wait: 1
tagcache_ram: off
dircache: off
max files in dir: 4000
usb mode: adb
LED indicators: on

# ---- Mono look (rockbox/theme/v1-mono.cfg) ----
wps: /.rockbox/wps/v1-mono.wps
sbs: /.rockbox/wps/v1-mono.sbs
backdrop: -
album art: off
ui viewport: -
statusbar: top
foreground color: EDEDED
background color: 000000
selector type: bar (color)
line selector start color: 1E6A8C
line selector text color: FFFFFF
scrollbar: right
scrollbar width: 4`;

export const V1_LITE_WPS = `# Built-in Rockbox text-only Now Playing (no external .wps loaded)
%wd
%X(d)
%V(8,6,224,18,1)
%Vf(E0E0E0)
%Vb(000000)
%al%cH:%cM%ac%?mp<Stop|Play|Pause|FF|RW>%ar%bl%%
%V(8,56,224,20,1)
%Vf(FFFFFF)
%Vb(000000)
%s%?it<%it|%fn>
%V(8,84,224,20,1)
%Vf(A0A0A0)
%Vb(000000)
%s%?ia<%ia|%?iA<%iA|>>
%V(8,268,224,6,1)
%Vf(2050C0)
%Vb(222222)
%pb(0,0,224,6,-,noborder)
%V(8,284,224,20,1)
%Vf(E0E0E0)
%Vb(000000)
%al%pc%ar%pt`;

export const V1_LITE_SBS = `# Built-in Rockbox status bar (no external .sbs loaded)
%V(0,0,240,20,1)
%Vf(E0E0E0)
%Vb(181818)
%dr(0,19,240,1,333333)
%V(4,1,150,18,1)
%Vf(E0E0E0)
%Vb(181818)
%s%?Lt<%Lt|Rockbox>
%V(154,1,82,18,1)
%Vf(A0A0A0)
%Vb(181818)
%ar%cH:%cM %bl%%
%Vi(-,0,21,240,299,1)
%Vf(E0E0E0)
%Vb(000000)`;

export const THEME_PRESETS: ThemePreset[] = [
  {
    id: 'reload',
    name: 'v1-reload',
    tagline: 'Midnight Cobalt + Signal Gold · 0 bitmaps · Integer diagonal scanlines',
    summary:
      'Overhauled super-lightweight C UI subtly inspired by Persona 3–4 Reload. Pure RGB565 integer scanline wedges, crisp typographic hierarchy, Shuffle/Repeat/EQ strip, and Next-Up footer with zero bitmap decode.',
    ramDeltaKb: 0,
    bitmapCount: 0,
    albumArtEnabled: false,
    accentHex: '#1040B8',
    secondaryHex: '#F2C200',
    surfaceHex: '#070A12',
    wps: V1_RELOAD_WPS,
    sbs: V1_RELOAD_SBS,
    cfg: V1_RELOAD_CFG,
  },
  {
    id: 'velvet',
    name: 'v1-velvet',
    tagline: 'Signal Gold + Obsidian · 0 bitmaps · High-contrast daylight read',
    summary:
      'Signal-yellow header and selection bar over deep obsidian for outdoor legibility. Keeps identical zero-bitmap scanline geometry and 0 KB graphics RAM overhead.',
    ramDeltaKb: 0,
    bitmapCount: 0,
    albumArtEnabled: false,
    accentHex: '#F2C200',
    secondaryHex: '#1040B8',
    surfaceHex: '#0A0B0E',
    wps: V1_VELVET_WPS,
    sbs: V1_VELVET_SBS,
    cfg: V1_VELVET_CFG,
  },
  {
    id: 'mono',
    name: 'v1-mono',
    tagline: 'Repo baseline · Pure black · 1 accent (#1E6A8C)',
    summary:
      'Original rockbox/theme/v1-mono.* baseline from this repository. Pure text on #000000 with 18-Fixed, zero bitmaps, and minimal metadata.',
    ramDeltaKb: 0,
    bitmapCount: 0,
    albumArtEnabled: false,
    accentHex: '#1E6A8C',
    secondaryHex: '#EDEDED',
    surfaceHex: '#000000',
    wps: V1_MONO_WPS,
    sbs: V1_MONO_SBS,
    cfg: V1_MONO_CFG,
  },
  {
    id: 'lite',
    name: 'v1-lite',
    tagline: 'Compiled-in Rockbox C fallback · wps: - / sbs: -',
    summary:
      'Absolute minimum Rockbox default C UI with no external skin files, Tango 16x16 icons, and 4 px row padding (~11 rows/screen).',
    ramDeltaKb: 0,
    bitmapCount: 0,
    albumArtEnabled: false,
    accentHex: '#2050C0',
    secondaryHex: '#E0E0E0',
    surfaceHex: '#000000',
    wps: V1_LITE_WPS,
    sbs: V1_LITE_SBS,
    cfg: V1_LITE_BASE_CFG,
  },
];

export const DEMO_TRACKS: TrackItem[] = [
  {
    id: 't1',
    filename: 'Toby Fox - Snowy.flac',
    title: 'Snowy',
    artist: 'Toby Fox',
    album: 'UNDERTALE Soundtrack',
    durationSec: 104,
    format: 'FLAC 16-bit',
    sampleRate: '44.1 kHz',
    scriptTag: 'Latin',
  },
  {
    id: 't2',
    filename: 'Đen Vâu - Đưa Nhau Đi Trốn.flac',
    title: 'Đưa Nhau Đi Trốn',
    artist: 'Đen Vâu feat. Linh Cáo',
    album: 'Single',
    durationSec: 241,
    format: 'FLAC 16-bit',
    sampleRate: '44.1 kHz',
    scriptTag: 'Vietnamese',
  },
  {
    id: 't3',
    filename: 'IU (아이유) - 밤편지 (Through the Night).flac',
    title: '밤편지 (Through the Night)',
    artist: 'IU (아이유)',
    album: 'Palette',
    durationSec: 253,
    format: 'FLAC 24-bit',
    sampleRate: '48.0 kHz',
    scriptTag: 'Korean (Hangul)',
  },
  {
    id: 't4',
    filename: '坂本龍一 - Merry Christmas Mr. Lawrence.flac',
    title: 'Merry Christmas Mr. Lawrence',
    artist: '坂本龍一 (Ryuichi Sakamoto)',
    album: 'Playing the Piano',
    durationSec: 287,
    format: 'FLAC 24-bit',
    sampleRate: '96.0 kHz',
    scriptTag: 'Japanese (Kanji)',
  },
  {
    id: 't5',
    filename: '(K)NoW_NAME - Harvest.flac',
    title: 'Harvest',
    artist: '(K)NoW_NAME',
    album: 'Grimgar of Fantasy and Ash',
    durationSec: 266,
    format: 'FLAC 16-bit',
    sampleRate: '44.1 kHz',
    scriptTag: 'Dir-limit verify',
  },
  {
    id: 't6',
    filename: 'Nujabes - Luv(sic) pt3 (feat. Shing02).flac',
    title: 'Luv(sic) pt3 (feat. Shing02)',
    artist: 'Nujabes',
    album: 'Modal Soul',
    durationSec: 336,
    format: 'FLAC 16-bit',
    sampleRate: '44.1 kHz',
    scriptTag: 'Scroll test',
  },
  {
    id: 't7',
    filename: 'Trịnh Công Sơn - Diễm Xưa.flac',
    title: 'Diễm Xưa',
    artist: 'Khánh Ly / Trịnh Công Sơn',
    album: 'Sơn Ca 7',
    durationSec: 298,
    format: 'FLAC 16-bit',
    sampleRate: '44.1 kHz',
    scriptTag: 'Vietnamese',
  },
  {
    id: 't8',
    filename: 'Кино - Группа крови.flac',
    title: 'Группа крови',
    artist: 'Кино',
    album: 'Группа крови (1988)',
    durationSec: 285,
    format: 'FLAC 16-bit',
    sampleRate: '44.1 kHz',
    scriptTag: 'Cyrillic',
  },
  {
    id: 't9',
    filename: 'Boards of Canada - Roygbiv.flac',
    title: 'Roygbiv',
    artist: 'Boards of Canada',
    album: 'Music Has the Right to Children',
    durationSec: 151,
    format: 'FLAC 16-bit',
    sampleRate: '44.1 kHz',
    scriptTag: 'Latin',
  },
  {
    id: 't10',
    filename: 'Yoko Kanno - Space Lion.flac',
    title: 'Space Lion',
    artist: 'Seatbelts / 菅野よう子',
    album: 'Cowboy Bebop OST',
    durationSec: 430,
    format: 'FLAC 24-bit',
    sampleRate: '48.0 kHz',
    scriptTag: 'Japanese',
  },
  {
    id: 't11',
    filename: 'Chopin - Nocturne Op. 9 No. 2.flac',
    title: 'Nocturne in E-flat Major, Op. 9 No. 2',
    artist: 'Frédéric Chopin',
    album: 'Nocturnes',
    durationSec: 274,
    format: 'FLAC 24-bit',
    sampleRate: '96.0 kHz',
    scriptTag: 'Long scroll',
  },
];

export const HARDWARE_SPECS: HardwareSpec[] = [
  {
    subsystem: 'SoC & ABI',
    value: 'Ingenic X1600 (MIPS32r2 o32)',
    detail: 'Linux 4.4.94+ PREEMPT, glibc 2.22 userland, BusyBox + Buildroot tree',
    verification: 'Confirmed',
  },
  {
    subsystem: 'System RAM',
    value: '64 MB LPDDR2 (56,936 kB Linux)',
    detail: 'No swap. Tight constraint is contiguous memory (order-11 / 8 MiB DMA buffer for sa_hgl_dma)',
    verification: 'Confirmed',
  },
  {
    subsystem: 'Display Panel',
    value: '240 × 320 ST7789 (16-bit RGB565)',
    detail: '8080 8-bit bus, stride 480 B, 153,600 B/frame, virtual 240×640 double-buffered /dev/fb0',
    verification: 'Confirmed',
  },
  {
    subsystem: 'Touch Controller',
    value: 'Hynitron CST8xx (hyn_ts)',
    detail: 'Multi-touch Protocol A (/dev/input/event1); emits phantom (0,0) contact on screen wake',
    verification: 'Confirmed',
  },
  {
    subsystem: 'Dual Audio DAC',
    value: '2× Cirrus Logic CS43131 (3.5 mm)',
    detail: 'I2C-3 addresses 0x30 & 0x33 (ID bytes 43 13 10); codec_cs43198_dual + HIBY_NO_BALANCED_OUT',
    verification: 'Confirmed',
  },
  {
    subsystem: 'Physical Buttons',
    value: '6 Hardware Keys (ADC + GPIO)',
    detail: 'ADC ch0: Play/Pause 0mV, Next 2200mV, Vol+ 1750mV, Vol- 1115mV · GPIO: Power PC31 (active-low), Prev PC28 (active-high)',
    verification: 'Confirmed',
  },
  {
    subsystem: 'Status LED & Power',
    value: 'SGM31324 RGB · AXP2101 · CW2015',
    detail: 'LED priority: Playing green (8) > Charging red blink (6) > Paused orange (4) > Off (0) · Backlight PWM 1–100 (default 30)',
    verification: 'Confirmed',
  },
  {
    subsystem: 'USB & Wireless',
    value: 'USB 2.0 OTG (dwc2) · BCM43438',
    detail: 'Stock VID:PID 22e1:0101, ADB gadget 18d1:d002 (ingenic_2233), Wi-Fi + BT on SDIO, ttyS2 @ 3 Mbaud',
    verification: 'Confirmed',
  },
];

export const MTD_PARTITIONS: MtdPartition[] = [
  {
    mtd: 'mtd0',
    name: 'uboot',
    sizeBytes: 524288,
    sizeLabel: '512 KiB',
    role: 'Bootloader (SPL header 06 05 04 03, untouched by .upt)',
    sha256Short: 'ab1dd078…eab20e5',
    writableByOta: false,
  },
  {
    mtd: 'mtd1',
    name: 'kernel',
    sizeBytes: 5242880,
    sizeLabel: '5 MiB',
    role: 'Main OS uImage kernel (xImage, 3.73 MB used)',
    sha256Short: '59ceb6a1…46c349',
    writableByOta: true,
  },
  {
    mtd: 'mtd2',
    name: 'rootfs',
    sizeBytes: 47185920,
    sizeLabel: '45 MiB',
    role: 'Main OS SquashFS 4.0 LZO rootfs (Rockbox + ADB)',
    sha256Short: '83af64a4…5ac115',
    writableByOta: true,
  },
  {
    mtd: 'mtd3',
    name: 'kernel2',
    sizeBytes: 5242880,
    sizeLabel: '5 MiB',
    role: 'Recovery kernel (identical 1.3 xImage)',
    sha256Short: '59ceb6a1…46c349',
    writableByOta: false,
  },
  {
    mtd: 'mtd4',
    name: 'rootfs (recovery)',
    sizeBytes: 25165824,
    sizeLabel: '24 MiB',
    role: 'Recovery Buildroot OS with /usr/bin/recoveryd (~10 MB)',
    sha256Short: '76b1ec4f…770e86',
    writableByOta: false,
  },
  {
    mtd: 'mtd5',
    name: 'ota',
    sizeBytes: 524288,
    sizeLabel: '512 KiB',
    role: 'Boot selector string ("ota:kernel" or "ota:kernel2")',
    sha256Short: '554654ea…ed1617',
    writableByOta: true,
  },
  {
    mtd: 'mtd6',
    name: 'userdata',
    sizeBytes: 47185920,
    sizeLabel: '45 MiB',
    role: 'UBIFS mounted sync at /usr/data (survives updates)',
    sha256Short: 'ea89ca04…e1991a4',
    writableByOta: false,
  },
];

export const BENCHMARK_ROWS: BenchmarkRow[] = [
  {
    workload: 'Idle in menu (nothing playing)',
    hibyCpu: '1.9% – 4.3%',
    hibyRss: '12.7 – 14.8 MB',
    hibyThreads: '31 threads',
    rockboxCpu: '~2.0%',
    rockboxThreads: '3 threads',
    notes: 'After patch 0004 replaced per-tick SIGEV_THREAD with one tick thread',
  },
  {
    workload: 'Playing FLAC, screen on',
    hibyCpu: '4.7% (7% max)',
    hibyRss: '14.1 MB',
    hibyThreads: '31 threads',
    rockboxCpu: '~8.5% (down from 13.6%)',
    rockboxThreads: '3 threads',
    notes: 'Measured via nice-19 shell loop slowdown (top overcharges tick wakeups)',
  },
  {
    workload: 'Scrolling long directory list',
    hibyCpu: '9.0% (80% spike)',
    hibyRss: '13.5 MB',
    hibyThreads: '31 threads',
    rockboxCpu: 'Flat / zero bitmap decode',
    rockboxThreads: '3 threads',
    notes: 'v1-mono skips album art & bitmaps; max files raised to 4000 (368 KB)',
  },
  {
    workload: 'Screen wake from backlight timeout',
    hibyCpu: 'N/A',
    hibyRss: 'N/A',
    hibyThreads: '31 threads',
    rockboxCpu: '0 ALSA underruns',
    rockboxThreads: 'Main + Tick + BL helper',
    notes: 'Patch 0005 moves 241.5 ms st7789 unblank off the ALSA SIGIO main thread',
  },
];

export const PATCH_RECORDS: PatchRecord[] = [
  {
    id: '0001',
    filename: '0001-tempotecv1-hosted-target.patch',
    title: 'TempoTec V1 Hosted Target (Model 134)',
    date: '2026-12-02',
    subsystem: 'Target & LED',
    problem:
      'Rockbox supported the HiBy R1 (480×800, 16 MiB audio buffer, VID 32BB) but had no target for the 240×320 TempoTec V1 or its SGM31324 RGB LED.',
    solution:
      'Adds target tempotecv1 (MODEL_NUMBER 134, 240×320 200 DPI, 6 MiB memory -> 5 MiB audio buffer, PIVOT_ROOT "/usr/data/mnt/sd_0", PWM 1–100 default 30, USBMODE_DEFAULT ADB) and led-tempotecv1.c (playing green wins over charging red blink, then paused orange, then off).',
    verification: 'Built against glibc <= 2.22 (check_glibc.sh) and booted from /usr/bin/rockbox.',
    keySnippet: `/* firmware/export/config/tempotecv1.h + led-tempotecv1.c */
#define MODEL_NUMBER 134
#define LCD_WIDTH 240
#define LCD_HEIGHT 320
#define MAX_BRIGHTNESS_SETTING 100
#define HAVE_GENERAL_PURPOSE_LED

static int choose_pattern(bool charging, enum v1_play_state play,
                          bool indicators) {
    if (indicators && play == V1_PLAYING) return LED_GREEN;     /* 8 */
    if (charging)                         return LED_RED_BLINK; /* 6 */
    if (indicators && play == V1_PAUSED)  return LED_ORANGE;    /* 4 */
    return LED_OFF;                                             /* 0 */
}`,
  },
  {
    id: '0002',
    filename: '0002-tempotecv1-power-hold-screen-off.patch',
    title: 'Hold Power 1 s Screen Off / 3 s Power Off',
    date: '2026-12-05',
    subsystem: 'Input & Power',
    problem:
      'Short-press Power is Back (lists) / Menu (WPS), so there was no manual screen-off key. Worse, fb0/blank alone leaves backlight_pwm0 lit on the V1.',
    solution:
      'power_hold_filter() hides Power while held: release < 1 s pulses short-press Back/Menu; hold 1 s (HZ ticks) fires POWER_HOLD_SCREEN_OFF; hold 3 s (3*HZ) fires POWER_HOLD_POWER_OFF (works while charging). BACKLIGHT_OFF_ZEROES_PWM writes PWM 0, and DEFAULT_BL_SELECTIVE_MASK=0x01F keeps the screen dark on Vol+/−, Play/Pause, Prev, and Next.',
    verification: 'Verified by host unit test tests/test_power_hold.sh + on-device checks.',
    keySnippet: `/* firmware/target/hosted/hiby/tempotecv1/power-hold.h & .c */
#define POWER_HOLD_OFF_TICKS      (HZ)    /* 1 s -> screen off */
#define POWER_HOLD_POWEROFF_TICKS (3*HZ)  /* 3 s -> power off  */
#define DEFAULT_BL_SELECTIVE_MASK 0x01F   /* VOL|PLAY|SEEK|SKIP */
#define BACKLIGHT_OFF_ZEROES_PWM

if (held >= POWER_HOLD_OFF_TICKS) {
    ph->state = PH_DARK;
    ph->event = POWER_HOLD_SCREEN_OFF;
} else if (ph->state == PH_DARK && held >= POWER_HOLD_POWEROFF_TICKS) {
    ph->state = PH_DONE;
    ph->event = POWER_HOLD_POWER_OFF;
}`,
  },
  {
    id: '0003',
    filename: '0003-tempotecv1-read-the-touch-screen-as-multi-touch-prot.patch',
    title: 'Hynitron CST8xx Multi-Touch Protocol A Fix',
    date: '2026-12-07',
    subsystem: 'Touch Driver',
    problem:
      'hyn_ts emits MT Protocol A (empty frame on release, never tracking_id=-1) and sends a phantom (0,0) touch after every screen wake, locking BUTTON_TOPLEFT down forever so every key becomes an unmapped combo.',
    solution:
      'HAVE_TOUCHSCREEN_MT_PROTOCOL_A routes EV_ABS and touch-device EV_SYN through touch_mta_event() in touch-mta.c, dropping the (0,0) resume ghost and clearing touch state on empty SYN_REPORT frames.',
    verification: 'Passed host unit test tests/test_touch_mta.sh + V1 resume soak.',
    keySnippet: `/* firmware/target/hosted/hiby/tempotecv1/touch-mta.c */
if (code == SYN_MT_REPORT) {
    m->in_frame = 1;
    /* valid: has a position, and is not the (0,0) ghost */
    if (m->cx >= 0 && m->cy >= 0 && (m->cx != 0 || m->cy != 0)) {
        if (m->contacts++ == 0) { m->fx = m->cx; m->fy = m->cy; }
    }
    start_contact(m);
    return 0;
}
if (code == SYN_REPORT && m->in_frame) {
    m->down = m->contacts > 0;
    start_frame(m);
    return 1;
}`,
  },
  {
    id: '0004',
    filename: '0004-tempotecv1-lighter-idle-clean-SIGTERM.patch',
    title: 'Single Tick Thread, Throttled Sysfs & Clean SIGTERM',
    date: '2026-12-07',
    subsystem: 'Core Runtime',
    problem:
      'SIGEV_THREAD POSIX timer spawned ~96 threads/sec (193 clone() calls in 2 s), sysfs polled at 100 Hz (~300 opens/s including missing balance/state), and SIGTERM entered the 90% CPU crash handler instead of saving settings.',
    solution:
      'HAVE_HOSTED_TICK_THREAD uses one detached thread with clock_nanosleep(TIMER_ABSTIME); HIBY_SYSFS_POLL_TICKS=(HZ/10) + HIBY_NO_BALANCED_OUT cut sysfs opens; FB_ACTIVATE_NOW pans directly; HAVE_CLEAN_SIGTERM triggers sys_poweroff() on next tick.',
    verification: 'FLAC CPU dropped from ~13.6% to ~8.5%; paused ~2%; steady thread count.',
    keySnippet: `/* tempotecv1.h + kernel-unix.c + system-hosted.c */
#define HAVE_HOSTED_TICK_THREAD
#define HAVE_CLEAN_SIGTERM
#define HIBY_SYSFS_POLL_TICKS (HZ/10)
#define HIBY_NO_BALANCED_OUT  /* 3.5 mm output only */

while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR)
    ;
timer_signal((union sigval){ .sival_int = 0 });`,
  },
  {
    id: '0005',
    filename: '0005-tempotecv1-wake-the-screen-from-a-helper-thread-no-A.patch',
    title: 'Async Backlight Unblank (Zero ALSA Underruns)',
    date: '2026-12-08',
    subsystem: 'Display & Audio',
    problem:
      'ST7789 power-on (jzfb_blank -> st7789_8080_8bit_power_on) blocks for 241 ms in D state—nearly 3× the 85 ms ALSA buffer, causing 4/4 "snd_pcm_recover) underrun occurred" on every wake.',
    solution:
      'BACKLIGHT_ASYNC_BLANK offloads fb0/blank and PWM writes to a detached signal-blocked helper thread (bl_thread). Dark: PWM 0 then blank. Wake: unblank, lcd_pan_after_unblank(), then PWM. redraw() skips pan while lcd_unblanking is set.',
    verification: 'Checked on V1 2026-12-08: 3/3 wakes with 0 ALSA underruns; main thread never in D state.',
    keySnippet: `/* firmware/target/hosted/backlight-unix.c (BACKLIGHT_ASYNC_BLANK) */
if (b != BACKLIGHT_POWER_ON && p != done_pwm) {
    sysfs_set_int(sysfs_bl_brightness, p); /* dark: PWM first */
    done_pwm = p;
}
if (b != done_blank) {
    sysfs_set_int(sysfs_bl_power, b);      /* 241 ms on helper */
    done_blank = b;
}
/* Lighting up: PWM last, after lcd_pan_after_unblank() */`,
  },
  {
    id: '0006',
    filename: '0006-tempotecv1-keep-the-screen-wake-flag-from-sticking-p.patch',
    title: 'Prevent Sticky lcd_unblanking Race Freeze',
    date: '2026-12-08',
    subsystem: 'Concurrency',
    problem:
      'Owner reported the screen freezing while music played on after an accidental touch: if an on arrived right after an off before bl_thread saw the off, nothing unblanked so lcd_unblanking stayed 1 forever and redraw() skipped every pan.',
    solution:
      'Tracks panel_lit under bl_mtx and derives lcd_unblanking via update_unblanking() = (want_blank == BACKLIGHT_POWER_ON && !panel_lit) using __atomic_exchange_n(..., __ATOMIC_SEQ_CST). Only the helper pans once lit.',
    verification: 'Passed 10/10 runs of tests/test_backlight_async.sh + 6/6 V1 wakes (3 late, 3 mid-blank).',
    keySnippet: `/* firmware/target/hosted/backlight-unix.c (patch 0006) */
static bool panel_lit;

/* Under bl_mtx. Returns true if the flag went from set to clear. */
static bool update_unblanking(void)
{
    int u = want_blank == BACKLIGHT_POWER_ON && !panel_lit;
    return __atomic_exchange_n(&lcd_unblanking, u, __ATOMIC_SEQ_CST) && !u;
}`,
  },
];

export const RECOVERY_LADDER: RecoveryRung[] = [
  {
    rung: 1,
    title: 'ADB Over-the-Air Recovery Flash (Current Rockbox Method)',
    requirement: 'Working ADB shell (18d1:d002) and verified v1.upt on microSD',
    scope: 'Replaces mtd1 (kernel) + mtd2 (rootfs) via recovery OS in mtd4',
    command: `adb push v1.upt /usr/data/mnt/sd_0/v1.upt.part
adb shell 'cd /usr/data/mnt/sd_0 && sync && echo 3 > /proc/sys/vm/drop_caches && md5sum v1.upt.part'
adb shell 'cd /usr/data/mnt/sd_0 && mv v1.upt.part v1.upt'
adb shell '/usr/bin/bootmode.sh Recovery; nanddump -q -l 2048 /dev/mtd5 | head -c 16; echo'
adb shell 'setsid sh -c "sleep 2; sync; reboot" </dev/null >/dev/null 2>&1 & sleep 1'`,
  },
  {
    rung: 2,
    title: 'Direct mtd5 Boot-Slot Flip Over ADB',
    requirement: 'Root ADB shell, verified /proc/mtd shows mtd5 = "ota"',
    scope: 'Switches u-boot target between main OS (ota:kernel) and recovery (ota:kernel2)',
    command: `adb shell 'cat /proc/mtd | grep mtd5'
adb shell 'flash_erase /dev/mtd5 0 1 && printf "%-256s" ota:kernel2 | nandwrite -s 0 -p /dev/mtd5 -'`,
  },
  {
    rung: 3,
    title: 'Offline microSD Card Reader Restore',
    requirement: 'External USB card reader + backup hiby-usbmode-v1.upt.bak or stock 1.3 v1.upt',
    scope: 'Recovers when the V1 card drops out over USB or recoveryd needs a clean .upt',
    command: `cp v1.upt /Volumes/V1_SD/v1.upt && cp v1_md5.txt /Volumes/V1_SD/v1_md5.txt && sync`,
  },
  {
    rung: 4,
    title: 'Internal UART2 Root Console (ttyS2)',
    requirement: '3.3V FT232H / CP2102N adapter capable of 3,000,000 baud 8N1',
    scope: 'Unauthenticated root shell (/etc/inittab) in both main OS and recovery OS + u-boot prompt',
    command: `picocom -b 3000000 /dev/tty.usbserial-*`,
  },
  {
    rung: 5,
    title: 'Ingenic Boot-ROM USB Mode (VID a108)',
    requirement: 'Full 7-partition NAND backup (tools/dump_mtd.sh) + boot-select trigger',
    scope: 'Last-resort bare-metal NAND restore if u-boot in mtd0 is ever damaged',
    command: `python3 tools/probe_v1.py --json   # detects Ingenic bootrom (a108:*)`,
  },
];

export const ALSA_CONTROLS = [
  'Left Playback Volume',
  'Right Playback Volume',
  'Mute Output',
  'Soft Mute',
  'Digital Filter',
  'Output Port Switch',
  'DOP_EN',
  'NOS_EN',
  'DRE_EN',
];
