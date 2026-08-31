import type { FirmwareFile } from '../firmware/v1FirmwareTemplates';

export const V1_TOTAL_RAM_BYTES = 64 * 1024 * 1024;
export const V1_LINUX_TOTAL_RAM_BYTES = 56936 * 1024;
export const V1_AVAILABLE_RAM_BYTES = 27100 * 1024;
export const FILENAME_RE = /^[a-zA-Z0-9_]+\.[ch]$/;

export interface CompileDiagnostic {
  file: string;
  line: number;
  column: number;
  severity: 'error' | 'warning' | 'note';
  message: string;
}

export interface ElfSectionSize {
  file: string;
  text: number;
  data: number;
  bss: number;
  total: number;
}

export interface CompileTargetProfile {
  hostArch: string;
  targetArch: string;
  targetOs: string;
  defines: string[];
  deviceDefines: string[];
  deviceLibs: string[];
}

export interface CompileResponse {
  ok: boolean;
  exitCode: number;
  durationMs: number;
  command: string;
  stdout: string;
  stderr: string;
  diagnostics: CompileDiagnostic[];
  sections: ElfSectionSize[];
  totalSection: ElfSectionSize | null;
  assembly: string;
  targetProfile?: CompileTargetProfile;
  error?: string;
}

export interface V1TargetSpecs {
  soc: string;
  os: string;
  memory: string;
  flash: string;
  display: string;
  audio: string;
  usb: string;
  input: string;
}

export interface ToolchainInfo {
  compiler: string;
  hostArch: string;
  platform: string;
  standards: string[];
  optLevels: string[];
  mipsTarget: string;
  targetSpecs?: V1TargetSpecs;
}

export const V1_DEFAULT_TARGET_SPECS: V1TargetSpecs = {
  soc: 'Ingenic X1600 · MIPS32r2 o32 (little-endian)',
  os: 'Buildroot Linux 4.4.94 · glibc 2.22 max',
  memory: '64 MB configured · 56,936 kB Linux · ~27.1 MiB free',
  flash: 'mtd2 rootfs SquashFS (RO) · mtd6 /usr/data UBIFS (RW)',
  display: 'ST7789 240×320 RGB565 · 8080 8-bit (/dev/fb0, 240×640)',
  audio: 'Dual CS43131 (0x30/0x33, /dev/i2c-3) · ALSA sa_sound_hbc3000',
  usb: 'ConfigFS adb_demo (18d1:d002) · MSC V1 U-DISK (22e1:0101) · UAC2 uac_sa',
  input: '6 keys (4 ADC ch0 + GPIO PC31/PC28) · CST8xx /dev/input/event1',
};

export interface SimStatus {
  running: boolean;
  building: boolean;
  buildOk: boolean;
  buildDurationMs: number;
  buildLog: string;
  width: number;
  height: number;
  frame: number;
  screen: string;
  device_name?: string;
  dir: string;
  cursor: string;
  now: string;
  vol: number;
  state: number;
  elapsed: number;
  length: number;
  rate: number;
  menu: number;
  favs: number;
  queue: number;
  bl_on: number;
  bl_level: number;
  batt_pct?: number;
  charging?: number;
  dac_mode?: number;
  dac_rate?: number;
  dac_filter?: number;
  dac_gain?: number;
  dac_vol_steps?: number;
  dac_vol_db10?: number;
  dac_fb_q16?: number;
  dac_packets?: number;
  dac_clk_reg?: number;
  dac_sig_reg?: number;
  usb_state?: number;
  usb_ro?: number;
}

export const UAC2_PCM_RATES = [
  44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000,
] as const;

export type Uac2PcmRate = (typeof UAC2_PCM_RATES)[number];

export type SimAction =
  | 'PLAYPAUSE'
  | 'PLAY_HOLD'
  | 'NEXT'
  | 'PREV'
  | 'BACK'
  | 'POWER'
  | 'VOL_UP'
  | 'VOL_DOWN';

export function formatBytes(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes < 0) return '0 B';
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KiB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MiB`;
}

export function formatDurationMs(ms: number): string {
  const safe = Math.max(0, Math.floor(ms / 1000));
  const m = Math.floor(safe / 60);
  const s = safe % 60;
  return `${m}:${String(s).padStart(2, '0')}`;
}

export function formatEngineState(state?: number): string {
  if (state === 1) return 'Playing';
  if (state === 2) return 'Paused';
  return 'Stopped';
}

export function formatPcmRateLabel(hz: number, compact = false): string {
  if (!Number.isFinite(hz) || hz <= 0) return compact ? '44.1k' : '44.1 kHz';
  const khz = hz / 1000;
  const num = Number.isInteger(khz) ? String(khz) : khz.toFixed(1);
  return compact ? `${num}k` : `${num} kHz`;
}

export function formatAttenDb(steps: number): string {
  const clamped = Math.max(0, Math.min(192, Math.round(steps)));
  if (clamped >= 192) return 'MUTE (-96.0 dB)';
  if (clamped === 0) return '0.0 dB';
  return `-${(clamped * 0.5).toFixed(1)} dB`;
}

export function formatAsyncFeedback(q16: number): string {
  if (!Number.isFinite(q16) || q16 <= 0) return '5.5125';
  return (q16 / 65536).toFixed(4);
}

export function formatDacFilterLabel(filter?: number): string {
  if (filter === 1) return 'Slow';
  if (filter === 2) return 'NOS';
  return 'Fast';
}

export function formatHexByte(val?: number, fallback = 0): string {
  const n = Number.isFinite(val) ? (val as number) : fallback;
  return `0x${(Math.trunc(n) & 0xff).toString(16).toUpperCase().padStart(2, '0')}`;
}

export function resolveMuteToggleSteps(currentSteps: number, lastUnmutedSteps: number): number {
  const cur = Math.max(0, Math.min(192, Math.round(currentSteps)));
  if (cur < 192) return 192;
  const restored = Math.max(0, Math.min(191, Math.round(lastUnmutedSteps)));
  return Number.isFinite(lastUnmutedSteps) && lastUnmutedSteps < 192 ? restored : 48;
}

export function formatUsbStorageState(usbState?: number, usbRo?: number): string {
  const access = usbRo ? 'RO' : 'RW';
  if (usbState === 1) return `Connecting (${access})…`;
  if (usbState === 2) return `Mounted · ${access}`;
  if (usbState === 3) return 'Ejecting…';
  return `Standby · ${access}`;
}

export interface UsbGadgetBusState {
  active: boolean;
  mode: 'offline' | 'msc' | 'uac2' | 'adb';
  label: string;
  detail: string;
  accent: 'muted' | 'cyan' | 'gold' | 'blue';
}

export function resolveUsbGadgetBusState(
  status: Pick<SimStatus, 'running' | 'dac_mode' | 'dac_rate' | 'usb_state' | 'usb_ro'> | null,
): UsbGadgetBusState {
  if (!status || !status.running) {
    return {
      active: false,
      mode: 'offline',
      label: 'Offline',
      detail: 'Simulator stopped',
      accent: 'muted',
    };
  }
  const usbState = status.usb_state ?? 0;
  const access = status.usb_ro ? 'RO' : 'RW';
  if (usbState === 2) {
    return {
      active: true,
      mode: 'msc',
      label: `MSC · V1 U-DISK (${access})`,
      detail: `22e1:0101 · /dev/mmcblk0 · ro=${status.usb_ro ? 1 : 0}`,
      accent: 'cyan',
    };
  }
  if (usbState === 1 || usbState === 3) {
    return {
      active: true,
      mode: 'msc',
      label: usbState === 1 ? `MSC · Mounting (${access})` : 'MSC · Ejecting',
      detail: 'v1-usbdisk configfs handoff',
      accent: 'cyan',
    };
  }
  if (status.dac_mode === 2) {
    return {
      active: true,
      mode: 'uac2',
      label: `UAC2 · ${formatPcmRateLabel(status.dac_rate ?? 44100, true)}`,
      detail: 'configfs uac_sa · Async Isoch',
      accent: 'gold',
    };
  }
  if (status.dac_mode === 3) {
    return {
      active: true,
      mode: 'uac2',
      label: 'UAC2 · Muted',
      detail: 'configfs uac_sa · CS43131 -96 dB',
      accent: 'gold',
    };
  }
  return {
    active: false,
    mode: 'adb',
    label: 'ADB · 18d1:d002 Idle',
    detail: 'configfs adb_demo (12 Mb/s)',
    accent: 'blue',
  };
}

export function formatScreenLabel(screen?: string): string {
  if (!screen) return 'Initializing';
  const labels: Record<string, string> = {
    splash: 'Startup',
    home: 'Home',
    group: 'Group Menu',
    now: 'Now Playing',
    browse: 'Library',
    library: 'Library',
    artists: 'Artists',
    albums: 'Albums',
    tracks: 'Tracks',
    search: 'Search',
    recent: 'Recent',
    top: 'Top Plays',
    queue: 'Queue',
    favs: 'Favourites',
    playback: 'Playback',
    settings: 'Settings',
    wifi: 'Wi-Fi Networks',
    'wifi:pass': 'Wi-Fi Password',
    'wifi:connect': 'Wi-Fi Connecting',
    usb: 'USB Storage',
    dac: 'USB DAC',
  };
  return labels[screen] ?? screen;
}

export function decodeRgb565ToRgba(
  bytes: Uint8Array,
  dst: Uint8ClampedArray,
  blOn: number,
): void {
  if (!blOn) {
    for (let i = 0; i < dst.length; i += 4) {
      dst[i] = 8;
      dst[i + 1] = 10;
      dst[i + 2] = 15;
      dst[i + 3] = 255;
    }
    return;
  }

  for (let i = 0, p = 0; i + 1 < bytes.length && p + 3 < dst.length; i += 2, p += 4) {
    const v = bytes[i] | (bytes[i + 1] << 8);
    const r5 = (v >> 11) & 0x1f;
    const g6 = (v >> 5) & 0x3f;
    const b5 = v & 0x1f;
    dst[p] = (r5 << 3) | (r5 >> 2);
    dst[p + 1] = (g6 << 2) | (g6 >> 4);
    dst[p + 2] = (b5 << 3) | (b5 >> 2);
    dst[p + 3] = 255;
  }
}

export function computeStaticRamUsage(section: ElfSectionSize | null): {
  bytes: number;
  percent: number;
  availPercent: number;
  barWidthPct: number;
} {
  if (!section) return { bytes: 0, percent: 0, availPercent: 0, barWidthPct: 0 };
  const bytes = Math.max(0, section.data + section.bss);
  const percent = (bytes / V1_TOTAL_RAM_BYTES) * 100;
  const availPercent = (bytes / V1_AVAILABLE_RAM_BYTES) * 100;
  const barWidthPct = bytes === 0 ? 0 : Math.max(1.5, Math.min(100, availPercent * 4));
  return { bytes, percent, availPercent, barWidthPct };
}

export function filterAssemblyOutput(assembly: string, query: string): string {
  if (!assembly) return '';
  const q = query.trim().toLowerCase();
  if (!q) return assembly;
  const lines = assembly.split('\n');
  const matched: string[] = [];
  for (let i = 0; i < lines.length; i++) {
    if (lines[i].toLowerCase().includes(q)) {
      const start = Math.max(0, i - 1);
      const end = Math.min(lines.length, i + 18);
      matched.push(...lines.slice(start, end), '---');
      i = end;
    }
  }
  return matched.length > 0 ? matched.join('\n') : `No assembly lines matched "${query}".`;
}

export function buildMipsCrossCommand(
  files: FirmwareFile[],
  std: 'gnu99' | 'c99' | 'c11',
  optLevel: 'O0' | 'O2' | 'Os',
  strictWarnings = false,
): string {
  const sources = files
    .filter((f) => f.name.endsWith('.c'))
    .map((f) => f.name)
    .join(' ');
  const strict = strictWarnings ? ' -Werror -Wshadow' : '';
  return `mipsel-rockbox-linux-gnu-gcc -std=${std} -${optLevel} -Wall -Wextra${strict} -fno-strict-aliasing -DPLAYER_DEVICE -DPLAYER_ALSA -D_FILE_OFFSET_BITS=64 ${sources} -lasound -lpthread -lm -o build/player.v1`;
}

export function buildShellBundle(files: FirmwareFile[]): string {
  const lines: string[] = [
    '#!/usr/bin/env sh',
    '# TempoTec Variations V1 C99/GNU99 Source Bundle (Ingenic X1600 MIPS32r2 o32)',
    'set -eu',
    'mkdir -p tempotec-v1-c99',
    'cd tempotec-v1-c99',
    '',
  ];
  for (const file of files) {
    const eof = `EOF_${file.name.replace(/[^a-zA-Z0-9]/g, '_').toUpperCase()}`;
    lines.push(`cat <<'${eof}' > "${file.name}"`);
    lines.push(file.content);
    lines.push(eof);
    lines.push('');
  }
  lines.push('echo "Unpacked TempoTec V1 source bundle into ./tempotec-v1-c99"');
  lines.push('echo "Host check: cd tempotec-v1-c99 && make host"');
  lines.push('echo "V1 Colima build: make device CC=mipsel-rockbox-linux-gnu-gcc OUT=build/player.v1"');
  return lines.join('\n');
}

export function groupDiagnosticsByFile(
  diagnostics: CompileDiagnostic[] | undefined,
): Map<string, { errors: number; warnings: number }> {
  const map = new Map<string, { errors: number; warnings: number }>();
  if (!diagnostics) return map;
  for (const d of diagnostics) {
    const prev = map.get(d.file) ?? { errors: 0, warnings: 0 };
    if (d.severity === 'error') prev.errors += 1;
    else if (d.severity === 'warning') prev.warnings += 1;
    map.set(d.file, prev);
  }
  return map;
}
