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
  dac_simulated?: number;
  dac_hw_i2c?: number;
  dac_probe_ok?: number;
  dac_probe_sim?: number;
  usb_state?: number;
  usb_ro?: number;
  accent?: number;
  ir_cat?: number;
  ir_preset?: number;
  ir_rate?: number;
  ir_tx_count?: number;
  ir_last_frames?: number;
  ir_custom_count?: number;
  ir_total_count?: number;
  sig_wave?: number;
  sig_freq?: number;
  sig_invert?: number;
  sig_level?: number;
  sig_tx_count?: number;
  sig_running?: number;
  sig_last_frames?: number;
  vault_idx?: number;
  vault_count?: number;
  vault_from_card?: number;
  vault_clock_synced?: number;
  vault_qr?: number;
  vault_code?: number;
  vault_rem?: number;
  vault_label?: string;
  vault_qr_text?: string;
  hex_idx?: number;
  hex_count?: number;
  hex_offset?: number;
  hex_size?: number;
  hex_name?: string;
  hex_sha256?: string;
  rg_mode?: number;
  autoeq_count?: number;
  autoeq_on?: number;
  autoeq_name?: string;
  cue_active?: number;
  cue_tracks?: number;
  cue_cursor?: number;
  cue_album?: string;
  cue_track?: string;
  net_view?: number;
  net_ifaces?: number;
  net_routes?: number;
  net_arp?: number;
  net_exported?: number;
  net_primary_iface?: string;
  net_primary_ip?: string;
  net_default_gw?: string;
  net_probe_host?: string;
  net_probe_port?: number;
  net_probe_method?: string;
  net_probe_status?: string;
  net_probe_detail?: string;
  net_probe_rtt_us?: number;
  net_probe_reachable?: number;
  net_ifaces_list?: Array<{ name: string; ip: string; mask: string; up: number; loopback: number }>;
  net_routes_list?: Array<{ iface: string; dest: string; gateway: string; mask: string; metric: number; is_default: number }>;
  net_arp_list?: Array<{ ip: string; mac: string; iface: string; state: string }>;
  iso_idx?: number;
  iso_count?: number;
  iso_mounted?: number;
  iso_cdrom?: number;
  iso_active_name?: string;
  iso_selected_name?: string;
  iso_list?: Array<{ index: number; name: string; size_bytes: number; is_iso: number }>;
  wifi_best_ch?: number;
  wifi_radar_ch?: number;
  wifi_csv_exports?: number;
  wifi_sec_open?: number;
  wifi_sec_wep?: number;
  wifi_sec_wpa?: number;
  wifi_sec_wpa2?: number;
  wifi_sec_wpa3?: number;
  wifi_n_24g?: number;
  wifi_n_5g?: number;
  wifi_ch_score?: number[];
  wifi_ch_count?: number[];
  wifi_aps_list?: Array<{
    ssid: string;
    bssid: string;
    freq: number;
    ch: number;
    rssi: number;
    sec: string;
    flags: string;
  }>;
  wifi_alerts_list?: Array<{
    type: number;
    label: string;
    ssid: string;
    bssid: string;
    ch: number;
    rssi: number;
    delta_db: number;
    detail: string;
  }>;
  serial_port?: string;
  serial_lines?: string[];
  serial_baud?: number;
  serial_frozen?: number;
  serial_connected?: number;
  serial_beacons?: number;
  ab_a_ms?: number;
  ab_b_ms?: number;
  sleep_mode?: number;
  sleep_rem_sec?: number;
  sleep_fading?: number;
  now_view?: number;
  lyrics_synced?: number;
  lyrics_active?: number;
  lyrics_list?: Array<{
    idx: number;
    ms: number;
    text: string;
  }>;
  smart_kind?: number;
  smart_counts?: [number, number, number];
  smart_tracks?: Array<{
    title: string;
    artist: string;
    plays: number;
  }>;
  speed_pct?: number;
  tempo_active?: number;
  bookmarks_list?: Array<{
    index: number;
    folder: string;
    track: string;
    pos_ms: number;
    label: string;
  }>;
}

export type IrCategoryId = 0 | 1 | 2;

export const IR_CATEGORY_OPTIONS = [
  { id: 0 as const, label: 'All', count: 24 },
  { id: 1 as const, label: 'TV', count: 14 },
  { id: 2 as const, label: 'Proj', count: 10 },
] as const;

export interface IrRemotePreset {
  index: number;
  name: string;
  brand: string;
  category: 1 | 2;
  protocol: 'NEC' | 'NEC16' | 'SIRC12' | 'RC5';
  code: string;
  audioKhz: number;
  opticalKhz: number;
}

export const IR_REMOTE_PRESETS: readonly IrRemotePreset[] = [
  // Common TV IR Hex Presets (14)
  { index: 0, name: 'LG TV Power', brand: 'LG', category: 1, protocol: 'NEC', code: '04:08', audioKhz: 19, opticalKhz: 38 },
  { index: 1, name: 'LG TV Mute', brand: 'LG', category: 1, protocol: 'NEC', code: '04:09', audioKhz: 19, opticalKhz: 38 },
  { index: 2, name: 'LG TV Vol +', brand: 'LG', category: 1, protocol: 'NEC', code: '04:02', audioKhz: 19, opticalKhz: 38 },
  { index: 3, name: 'LG TV Vol -', brand: 'LG', category: 1, protocol: 'NEC', code: '04:03', audioKhz: 19, opticalKhz: 38 },
  { index: 4, name: 'LG TV Input', brand: 'LG', category: 1, protocol: 'NEC', code: '04:0B', audioKhz: 19, opticalKhz: 38 },
  { index: 5, name: 'Samsung Power', brand: 'Samsung', category: 1, protocol: 'NEC16', code: '0707:02', audioKhz: 19, opticalKhz: 38 },
  { index: 6, name: 'Samsung Mute', brand: 'Samsung', category: 1, protocol: 'NEC16', code: '0707:0F', audioKhz: 19, opticalKhz: 38 },
  { index: 7, name: 'Samsung Source', brand: 'Samsung', category: 1, protocol: 'NEC16', code: '0707:01', audioKhz: 19, opticalKhz: 38 },
  { index: 8, name: 'Sony TV Power', brand: 'Sony', category: 1, protocol: 'SIRC12', code: '01:15', audioKhz: 20, opticalKhz: 40 },
  { index: 9, name: 'Sony TV Mute', brand: 'Sony', category: 1, protocol: 'SIRC12', code: '01:14', audioKhz: 20, opticalKhz: 40 },
  { index: 10, name: 'Sony TV Input', brand: 'Sony', category: 1, protocol: 'SIRC12', code: '01:25', audioKhz: 20, opticalKhz: 40 },
  { index: 11, name: 'TCL/Roku Power', brand: 'TCL/Roku', category: 1, protocol: 'NEC16', code: 'C7EA:17', audioKhz: 19, opticalKhz: 38 },
  { index: 12, name: 'Toshiba Power', brand: 'Toshiba', category: 1, protocol: 'NEC', code: '40:12', audioKhz: 19, opticalKhz: 38 },
  { index: 13, name: 'Philips Power', brand: 'Philips', category: 1, protocol: 'RC5', code: '00:0C', audioKhz: 18, opticalKhz: 36 },
  // Common Projector IR Hex Presets (10)
  { index: 14, name: 'Epson Power', brand: 'Epson', category: 2, protocol: 'NEC16', code: '5583:90', audioKhz: 19, opticalKhz: 38 },
  { index: 15, name: 'Epson AV Mute', brand: 'Epson', category: 2, protocol: 'NEC16', code: '5583:92', audioKhz: 19, opticalKhz: 38 },
  { index: 16, name: 'Epson Source', brand: 'Epson', category: 2, protocol: 'NEC16', code: '5583:91', audioKhz: 19, opticalKhz: 38 },
  { index: 17, name: 'BenQ Power', brand: 'BenQ', category: 2, protocol: 'NEC16', code: '3000:02', audioKhz: 19, opticalKhz: 38 },
  { index: 18, name: 'BenQ Blank', brand: 'BenQ', category: 2, protocol: 'NEC16', code: '3000:07', audioKhz: 19, opticalKhz: 38 },
  { index: 19, name: 'BenQ Source', brand: 'BenQ', category: 2, protocol: 'NEC16', code: '3000:04', audioKhz: 19, opticalKhz: 38 },
  { index: 20, name: 'Optoma Power', brand: 'Optoma', category: 2, protocol: 'NEC16', code: 'CD32:02', audioKhz: 19, opticalKhz: 38 },
  { index: 21, name: 'Optoma AV Mute', brand: 'Optoma', category: 2, protocol: 'NEC16', code: 'CD32:0B', audioKhz: 19, opticalKhz: 38 },
  { index: 22, name: 'NEC Proj Power', brand: 'NEC Proj', category: 2, protocol: 'NEC', code: '18:08', audioKhz: 19, opticalKhz: 38 },
  { index: 23, name: 'Sony VPL Power', brand: 'Sony VPL', category: 2, protocol: 'SIRC12', code: '1A:15', audioKhz: 20, opticalKhz: 40 },
];

export function filterIrPresets(category: IrCategoryId, query = ''): IrRemotePreset[] {
  const q = query.trim().toLowerCase();
  return IR_REMOTE_PRESETS.filter((p) => {
    if (category !== 0 && p.category !== category) return false;
    if (!q) return true;
    return (
      p.name.toLowerCase().includes(q) ||
      p.brand.toLowerCase().includes(q) ||
      p.protocol.toLowerCase().includes(q) ||
      p.code.toLowerCase().includes(q)
    );
  });
}

export function formatIrCarrierSummary(presetIdx?: number, rateHz?: number): string {
  const pcmKhz = rateHz === 96000 ? 96 : 48;
  if (typeof presetIdx === 'number' && presetIdx >= IR_REMOTE_PRESETS.length) {
    return `19 kHz L/-R → 38 kHz /card/ir .ir #${presetIdx - IR_REMOTE_PRESETS.length + 1} · ${pcmKhz}k PCM`;
  }
  const idx = typeof presetIdx === 'number' && presetIdx >= 0 && presetIdx < IR_REMOTE_PRESETS.length
    ? presetIdx
    : 0;
  const preset = IR_REMOTE_PRESETS[idx];
  return `${preset.audioKhz} kHz L/-R → ${preset.opticalKhz} kHz ${preset.protocol} · ${pcmKhz}k PCM`;
}

export const SIGGEN_WAVES = [
  { id: 0 as const, label: 'Sine' },
  { id: 1 as const, label: 'Square' },
  { id: 2 as const, label: 'Pink' },
  { id: 3 as const, label: '20-20k' },
] as const;

export const SIGGEN_FREQS = [100, 440, 1000, 3000, 10000] as const;

export const SIGGEN_LEVELS = [
  { id: 0 as const, label: '-12 dB' },
  { id: 1 as const, label: '-6 dB' },
  { id: 2 as const, label: '-3 dB' },
] as const;

export const SIGGEN_ROUTES = [
  { id: 0 as const, label: 'L=R', desc: 'In-Phase' },
  { id: 1 as const, label: 'L=-R', desc: 'Polarity Inv' },
  { id: 2 as const, label: 'L-Only', desc: 'Left Driver' },
  { id: 3 as const, label: 'R-Only', desc: 'Right Driver' },
] as const;

export const IR_SWEEP_SCOPES = [
  {
    id: 0 as const,
    label: 'All',
    count: IR_REMOTE_PRESETS.filter((p) => /power/i.test(p.name)).length,
  },
  {
    id: 1 as const,
    label: 'TVs',
    count: IR_REMOTE_PRESETS.filter((p) => p.category === 1 && /power/i.test(p.name)).length,
  },
  {
    id: 2 as const,
    label: 'Proj',
    count: IR_REMOTE_PRESETS.filter((p) => p.category === 2 && /power/i.test(p.name)).length,
  },
] as const;

export const VAULT_ACCOUNTS = [
  { id: 0 as const, label: 'GitHub Ops' },
  { id: 1 as const, label: 'Lab SSH Root' },
  { id: 2 as const, label: 'HomeLab VPN' },
] as const;

export const REPLAYGAIN_MODES = [
  { id: 0 as const, label: 'Off' },
  { id: 1 as const, label: 'Track' },
  { id: 2 as const, label: 'Album' },
] as const;

export const PRACTICE_SPEED_PRESETS = [
  { pct: 75 as const, label: '0.75×', desc: 'Practice Slowdown' },
  { pct: 100 as const, label: '1.00×', desc: 'Bit-Exact Bypass' },
  { pct: 125 as const, label: '1.25×', desc: 'Fast Review' },
] as const;

export type PracticeSpeedPct = (typeof PRACTICE_SPEED_PRESETS)[number]['pct'];

export function formatPracticeSpeed(pct?: number): string {
  if (pct === 75) return '0.75×';
  if (pct === 125) return '1.25×';
  return '1.00×';
}

export const SLEEP_TIMER_PRESETS = [
  { mode: 0 as const, label: 'Off', desc: 'Disable sleep timer' },
  { mode: 15 as const, label: '15m', desc: '15 min + 15s gentle fade' },
  { mode: 30 as const, label: '30m', desc: '30 min + 15s gentle fade' },
  { mode: 60 as const, label: '60m', desc: '60 min + 15s gentle fade' },
  { mode: -1 as const, label: 'End', desc: 'Fade & stop at end of track' },
] as const;

export const BEAT_JUMP_DELTAS = [
  { ms: -5000 as const, label: '-5s' },
  { ms: -1000 as const, label: '-1s' },
  { ms: 1000 as const, label: '+1s' },
  { ms: 5000 as const, label: '+5s' },
] as const;

export const SERIAL_BAUD_RATES = [9600, 57600, 115200, 921600] as const;
export type SerialBaudRate = (typeof SERIAL_BAUD_RATES)[number];

export const SMART_PLAYLIST_KINDS = [
  { id: 0 as const, label: 'Recently Added', short: 'Recent' },
  { id: 1 as const, label: 'Unplayed', short: 'Unplayed' },
  { id: 2 as const, label: 'Top 25', short: 'Top 25' },
] as const;

export const NOW_PLAYING_VIEWS = [
  { id: 0 as const, label: 'Spectrum' },
  { id: 1 as const, label: 'Lyrics' },
  { id: 2 as const, label: 'Cover' },
  { id: 3 as const, label: 'Meter' },
] as const;

export function formatSleepRemaining(
  mode?: number,
  remSec?: number,
  fading?: number,
): string {
  if (!mode) return 'Off';
  if (mode === -1) return fading ? 'Fading (End)' : 'End of Track';
  const safe = Math.max(0, Math.floor(remSec ?? 0));
  const m = Math.floor(safe / 60);
  const s = safe % 60;
  const clock = `${m}:${String(s).padStart(2, '0')}`;
  return fading ? `Fading ${clock}` : clock;
}

export function formatAbRange(aMs?: number, bMs?: number): string {
  const hasA = typeof aMs === 'number' && Number.isFinite(aMs) && aMs >= 0;
  const hasB = typeof bMs === 'number' && Number.isFinite(bMs) && bMs >= 0;
  if (!hasA) return 'No loop';
  if (!hasB) return `A ${formatDurationMs(aMs)} → …`;
  return `A ${formatDurationMs(aMs)} → B ${formatDurationMs(bMs)}`;
}

export function formatLrcTimestamp(ms?: number): string {
  if (typeof ms !== 'number' || !Number.isFinite(ms) || ms < 0) return '--:--';
  const totalSec = Math.floor(ms / 1000);
  const m = Math.floor(totalSec / 60);
  const s = totalSec % 60;
  return `${String(m).padStart(2, '0')}:${String(s).padStart(2, '0')}`;
}

export type ChannelCongestionLevel = 'clear' | 'low' | 'med' | 'high';

export function classifyChannelCongestion(
  score: number,
  maxScore: number,
): ChannelCongestionLevel {
  if (!Number.isFinite(score) || score <= 0) return 'clear';
  const safeMax = Number.isFinite(maxScore) && maxScore > 0 ? maxScore : score;
  const ratio = score / safeMax;
  if (ratio >= 0.68) return 'high';
  if (ratio >= 0.34) return 'med';
  return 'low';
}

export function formatTotpCode(code?: number): string {
  if (typeof code === 'number' && Number.isFinite(code) && code < 0) {
    return '--- ---';
  }
  const safe = typeof code === 'number' && Number.isFinite(code)
    ? Math.abs(Math.trunc(code)) % 1000000
    : 0;
  const s = String(safe).padStart(6, '0');
  return `${s.slice(0, 3)} ${s.slice(3)}`;
}

export function formatSigGenSummary(
  wave?: number,
  freq?: number,
  invert?: number,
  level?: number,
): string {
  const waveLabel =
    wave === 1 ? 'Square' : wave === 2 ? 'Pink Noise' : wave === 3 ? '20Hz–20kHz Log Sweep' : 'Sine';
  const freqStr =
    wave === 2 || wave === 3
      ? ''
      : ` · ${freq && freq >= 1000 ? `${(freq / 1000).toFixed(freq % 1000 === 0 ? 0 : 1)} kHz` : `${freq ?? 1000} Hz`}`;
  const phase =
    invert === 1
      ? 'L=-R Inv'
      : invert === 2
        ? 'Left Only'
        : invert === 3
          ? 'Right Only'
          : 'L=R In-Phase';
  const lvl = level === 2 ? '-3 dBFS' : level === 1 ? '-6 dBFS' : '-12 dBFS';
  return `${waveLabel}${freqStr} · ${phase} · ${lvl}`;
}

export function formatReplayGainLabel(mode?: number): string {
  if (mode === 1) return 'Track';
  if (mode === 2) return 'Album';
  return 'Off';
}

export const NETDIAG_TARGETS = [
  { id: 'localhost' as const, label: 'Localhost (127.0.0.1)', defaultPort: 3000 },
  { id: 'gateway' as const, label: 'Default Gateway', defaultPort: 80 },
  { id: 'cloudflare-dns' as const, label: 'Cloudflare (1.1.1.1)', defaultPort: 443 },
  { id: 'google-dns' as const, label: 'Google DNS (8.8.8.8)', defaultPort: 53 },
  { id: 'quad9-dns' as const, label: 'Quad9 (9.9.9.9)', defaultPort: 443 },
] as const;

export type NetDiagTargetId = (typeof NETDIAG_TARGETS)[number]['id'];

export const NETDIAG_PORTS = [22, 53, 80, 443, 3000, 8080] as const;

export const NETDIAG_VIEWS = [
  { id: 0 as const, label: 'Ifaces & Routes' },
  { id: 1 as const, label: 'ARP Cache' },
  { id: 2 as const, label: 'Ping / TCP' },
] as const;

export function formatProbeRtt(rttUs?: number): string {
  if (!Number.isFinite(rttUs) || !rttUs || rttUs <= 0) return '-- ms';
  return `${(Math.round(rttUs / 100) / 10).toFixed(1)} ms`;
}

export function formatIsoBadge(isIso?: number, mounted?: boolean): string {
  if (mounted) return isIso ? 'CDROM · RO LIVE' : 'IMG · RO LIVE';
  return isIso ? 'CDROM · ro=1' : 'IMG · ro=1';
}

export const OLED_ACCENT_OPTIONS = [
  { id: 0 as const, label: 'Ice Blue', swatch: '#38BDF8' },
  { id: 1 as const, label: 'Amber Pager', swatch: '#F5B82E' },
  { id: 2 as const, label: 'Monochrome', swatch: '#D0D6DE' },
] as const;

export type OledAccentId = (typeof OLED_ACCENT_OPTIONS)[number]['id'];

export function formatOledAccentLabel(accent?: number): string {
  if (accent === 1) return 'Amber Pager';
  if (accent === 2) return 'Monochrome';
  return 'Ice Blue';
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
  mode: 'offline' | 'msc' | 'iso' | 'uac2' | 'adb';
  label: string;
  detail: string;
  accent: 'muted' | 'cyan' | 'gold' | 'blue';
}

export function resolveUsbGadgetBusState(
  status: Pick<
    SimStatus,
    | 'running'
    | 'dac_mode'
    | 'dac_rate'
    | 'dac_simulated'
    | 'usb_state'
    | 'usb_ro'
    | 'iso_mounted'
    | 'iso_cdrom'
    | 'iso_active_name'
  > | null,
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
  const isoActive = Boolean(status.iso_mounted) || Boolean(status.iso_active_name);
  const access = status.usb_ro ? 'RO' : 'RW';
  if (isoActive && (usbState === 1 || usbState === 2 || usbState === 3)) {
    const imgName = status.iso_active_name || 'rescue.iso';
    const cdrom = status.iso_cdrom ? 1 : 0;
    return {
      active: true,
      mode: 'iso',
      label:
        usbState === 2
          ? `ISO · ${imgName} (RO)`
          : usbState === 1
            ? 'ISO · Mounting (RO)'
            : 'ISO · Ejecting',
      detail: `22e1:0101 · lun.0/ro=1 · cdrom=${cdrom}`,
      accent: 'gold',
    };
  }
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
    const sim = status.dac_simulated !== 0;
    return {
      active: true,
      mode: 'uac2',
      label: `${sim ? 'DAC SIM' : 'UAC2'} · ${formatPcmRateLabel(status.dac_rate ?? 44100, true)}`,
      detail: sim ? 'Simulated dry-run · no uac_sa gadget' : 'configfs uac_sa · Async Isoch',
      accent: 'gold',
    };
  }
  if (status.dac_mode === 3) {
    const sim = status.dac_simulated !== 0;
    return {
      active: true,
      mode: 'uac2',
      label: sim ? 'DAC SIM · Muted' : 'UAC2 · Muted',
      detail: sim ? 'Simulated dry-run · staged -96 dB' : 'configfs uac_sa · CS43131 -96 dB',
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
    'wifi:radar': 'Wi-Fi Radar',
    'wifi:detail': 'AP Detail',
    'wifi:pass': 'Wi-Fi Password',
    'wifi:connect': 'Wi-Fi Connecting',
    usb: 'USB Storage',
    dac: 'USB DAC',
    genres: 'Genres',
    playlists: 'Playlists',
    playlist: 'Playlist',
    modem: 'Audio Modem',
    ir: 'IR Blaster',
    siggen: 'SigGen Lab',
    vault: '2FA Vault & QR',
    hex: 'Hex / SHA-256',
    cue: 'CUE Album',
    autoeq: 'AutoEQ',
    netdiag: 'Net Diag',
    iso: 'Rescue ISO',
    serial: 'USB Serial',
    smart: 'Smart Playlist',
  };
  return labels[screen] ?? screen;
}

export interface CompileBadgeState {
  state: 'building' | 'ok' | 'error' | 'idle';
  label: string;
  detail: string;
}

export function resolveCompileBadgeState(
  isCompiling: boolean,
  result: Pick<CompileResponse, 'ok' | 'exitCode' | 'durationMs'> | null,
): CompileBadgeState {
  if (isCompiling) {
    return {
      state: 'building',
      label: 'Building…',
      detail: 'GCC active',
    };
  }
  if (!result) {
    return {
      state: 'idle',
      label: 'Ready',
      detail: 'Idle',
    };
  }
  if (result.ok) {
    return {
      state: 'ok',
      label: 'Build OK',
      detail: `${result.durationMs} ms`,
    };
  }
  return {
    state: 'error',
    label: `Exit ${result.exitCode}`,
    detail: `${result.durationMs} ms`,
  };
}

export interface CompileBuildStep {
  label: string;
  atMs: number;
  targetPct: number;
}

export interface CompileProgressSnapshot {
  stepIndex: number;
  totalSteps: number;
  stepLabel: string;
  percent: number;
}

export function getCompileBuildSteps(mode: 'link' | 'compile' | 'asm'): CompileBuildStep[] {
  if (mode === 'asm') {
    return [
      { label: 'Staging sources', atMs: 0, targetPct: 24 },
      { label: 'Emitting Intel asm', atMs: 140, targetPct: 68 },
      { label: 'Indexing symbols', atMs: 360, targetPct: 92 },
    ];
  }
  if (mode === 'compile') {
    return [
      { label: 'Staging sources', atMs: 0, targetPct: 22 },
      { label: 'Compiling objects', atMs: 140, targetPct: 66 },
      { label: 'Sizing ELF sections', atMs: 340, targetPct: 92 },
    ];
  }
  return [
    { label: 'Staging sources', atMs: 0, targetPct: 18 },
    { label: 'Compiling C units', atMs: 120, targetPct: 50 },
    { label: 'Linking ELF (-lm)', atMs: 320, targetPct: 78 },
    { label: 'Sizing & objdump', atMs: 560, targetPct: 94 },
  ];
}

export function resolveCompileProgress(
  elapsedMs: number,
  mode: 'link' | 'compile' | 'asm',
): CompileProgressSnapshot {
  const steps = getCompileBuildSteps(mode);
  const safeMs = Math.max(0, Number.isFinite(elapsedMs) ? elapsedMs : 0);
  let idx = 0;
  for (let i = steps.length - 1; i >= 0; i--) {
    if (safeMs >= steps[i].atMs) {
      idx = i;
      break;
    }
  }
  const current = steps[idx];
  const next = steps[idx + 1];
  let percent: number;
  if (next) {
    const span = Math.max(1, next.atMs - current.atMs);
    const t = Math.min(1, (safeMs - current.atMs) / span);
    const prevPct = idx === 0 ? 8 : steps[idx - 1].targetPct;
    percent = Math.round(prevPct + (current.targetPct - prevPct) * t);
  } else {
    const prevPct = idx > 0 ? steps[idx - 1].targetPct : 12;
    const tailT = Math.min(1, (safeMs - current.atMs) / 700);
    percent = Math.round(prevPct + (current.targetPct - prevPct) * tailT);
  }
  return {
    stepIndex: idx + 1,
    totalSteps: steps.length,
    stepLabel: current.label,
    percent: Math.max(8, Math.min(96, percent)),
  };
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

export type CompilerLogFilter = 'all' | 'error' | 'warning' | 'note';

export interface CompilerLogLine {
  lineNumber: number;
  text: string;
  severity: 'error' | 'warning' | 'note' | 'info';
}

export function classifyCompilerLogLine(line: string): CompilerLogLine['severity'] {
  if (/\b(?:fatal )?error:/i.test(line) || /\bundefined reference to\b/i.test(line) || /\bld returned \d+ exit status\b/i.test(line)) {
    return 'error';
  }
  if (/\bwarning:/i.test(line)) {
    return 'warning';
  }
  if (/\bnote:/i.test(line)) {
    return 'note';
  }
  return 'info';
}

export function parseCompilerLogLines(
  stderr: string,
  stdout: string,
  fallbackSummary: string,
): CompilerLogLine[] {
  const combined = [stderr.trim(), stdout.trim()].filter(Boolean).join('\n');
  const raw = combined || fallbackSummary;
  if (!raw) return [];
  return raw.split('\n').map((text, idx) => ({
    lineNumber: idx + 1,
    text,
    severity: classifyCompilerLogLine(text),
  }));
}

export function filterCompilerDiagnostics(
  diagnostics: CompileDiagnostic[] | undefined,
  severity: CompilerLogFilter,
  query: string,
): CompileDiagnostic[] {
  if (!diagnostics || diagnostics.length === 0) return [];
  const q = query.trim().toLowerCase();
  return diagnostics.filter((d) => {
    if (severity !== 'all' && d.severity !== severity) return false;
    if (!q) return true;
    const haystack = `${d.file}:${d.line}:${d.column} ${d.severity} ${d.message}`.toLowerCase();
    return haystack.includes(q);
  });
}

export function filterCompilerLogLines(
  entries: CompilerLogLine[],
  severity: CompilerLogFilter,
  query: string,
): CompilerLogLine[] {
  const q = query.trim().toLowerCase();
  return entries.filter((entry) => {
    if (severity !== 'all' && entry.severity !== severity) return false;
    if (!q) return true;
    return entry.text.toLowerCase().includes(q);
  });
}

export function countCompilerSeverities(
  diagnostics: CompileDiagnostic[] | undefined,
  entries: CompilerLogLine[],
): { all: number; error: number; warning: number; note: number } {
  const diags = diagnostics ?? [];
  let diagError = 0;
  let diagWarning = 0;
  let diagNote = 0;
  for (const d of diags) {
    if (d.severity === 'error') diagError += 1;
    else if (d.severity === 'warning') diagWarning += 1;
    else if (d.severity === 'note') diagNote += 1;
  }

  let logError = 0;
  let logWarning = 0;
  let logNote = 0;
  for (const e of entries) {
    if (e.severity === 'error') logError += 1;
    else if (e.severity === 'warning') logWarning += 1;
    else if (e.severity === 'note') logNote += 1;
  }

  const error = Math.max(diagError, logError);
  const warning = Math.max(diagWarning, logWarning);
  const note = Math.max(diagNote, logNote);
  return {
    all: Math.max(diags.length, entries.length),
    error,
    warning,
    note,
  };
}

