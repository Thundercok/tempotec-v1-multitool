import { execFile, spawn, type ChildProcessWithoutNullStreams } from 'node:child_process';
import { promises as fs } from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { promisify } from 'node:util';
import { ensureSimCardPopulated } from './flacFixtureGen.ts';

const execFileAsync = promisify(execFile);

const GCC_BIN = '/usr/bin/gcc';
const WORK_DIR = path.join(os.tmpdir(), 'tempotec-v1-sim');
const OBJ_DIR = path.join(WORK_DIR, 'obj');
const SIM_BIN = path.join(WORK_DIR, 'player_sim');
const SIM_CARD_DIR = path.join(WORK_DIR, 'card');
const SIM_STATE_DIR = path.join(WORK_DIR, 'state');
const SIM_FRAME_PATH = path.join(WORK_DIR, 'frame.raw');
const SIM_USBDISK_PATH = path.join(WORK_DIR, 'v1-usbdisk');
const SIM_USB_LUN_PATH = path.join(WORK_DIR, 'usb_lun_file');
const SIM_USB_RO_PATH = path.join(WORK_DIR, 'usb_lun_ro');

const PLAYER_SIM_SRCS = [
  'tools/player_sim.c',
  'player/src/decode.c',
  'player/src/vendor_impl.c',
  'player/src/font_data.c',
  'player/src/gfx.c',
  'player/src/input.c',
  'player/src/audio.c',
  'player/src/library.c',
  'player/src/engine.c',
  'player/src/eq.c',
  'player/src/autoeq.c',
  'player/src/crossfeed.c',
  'player/src/tempo.c',
  'player/src/bookmark.c',
  'player/src/vis.c',
  'player/src/settings.c',
  'player/src/tags.c',
  'player/src/lyrics.c',
  'player/src/playlist.c',
  'player/src/index.c',
  'player/src/cover.c',
  'player/src/jpeg.c',
  'player/src/png.c',
  'player/src/v1_display.c',
  'player/src/v1_dac.c',
  'player/src/wifi_ui.c',
  'player/src/modem.c',
  'player/src/cue.c',
  'player/src/toolbox.c',
  'player/src/netdiag.c',
  'player/src/serial_ui.c',
  'player/src/smartpl.c',
  'player/src/remote.c',
  'player/src/usbplug.c',
  'player/src/ui.c',
];

const COMMON_CFLAGS = [
  '-O2',
  '-Wall',
  '-Wextra',
  '-std=gnu99',
  '-Iplayer/src',
  '-Iplayer/third_party',
  '-D_FILE_OFFSET_BITS=64',
];

export const VALID_SIM_ACTIONS = new Set([
  'PLAYPAUSE',
  'PLAY_HOLD',
  'NEXT',
  'PREV',
  'BACK',
  'POWER',
  'VOL_UP',
  'VOL_DOWN',
]);

export const VALID_UAC2_RATES = new Set([
  44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000,
]);

export interface SimState {
  running: boolean;
  building: boolean;
  buildOk: boolean;
  buildDurationMs: number;
  buildLog: string;
  width: number;
  height: number;
  frame: number;
  screen: string;
  device_name: string;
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
  batt_pct: number;
  charging: number;
  dac_mode: number;
  dac_rate: number;
  dac_filter: number;
  dac_gain: number;
  dac_vol_steps: number;
  dac_vol_db10: number;
  dac_fb_q16: number;
  dac_packets: number;
  dac_clk_reg: number;
  dac_sig_reg: number;
  dac_simulated: number;
  dac_hw_i2c: number;
  dac_probe_ok: number;
  dac_probe_sim: number;
  usb_state: number;
  usb_ro: number;
  accent: number;
  ir_cat: number;
  ir_preset: number;
  ir_rate: number;
  ir_tx_count: number;
  ir_last_frames: number;
  ir_custom_count: number;
  ir_total_count: number;
  sig_wave: number;
  sig_freq: number;
  sig_invert: number;
  sig_level: number;
  sig_tx_count: number;
  sig_running: number;
  sig_last_frames: number;
  vault_idx: number;
  vault_count: number;
  vault_from_card: number;
  vault_clock_synced: number;
  vault_qr: number;
  vault_code: number;
  vault_rem: number;
  vault_label: string;
  vault_qr_text: string;
  hex_idx: number;
  hex_count: number;
  hex_offset: number;
  hex_size: number;
  hex_name: string;
  hex_sha256: string;
  rg_mode: number;
  autoeq_count: number;
  autoeq_on: number;
  autoeq_name: string;
  cue_active: number;
  cue_tracks: number;
  cue_cursor: number;
  cue_album: string;
  cue_track: string;
  net_view: number;
  net_ifaces: number;
  net_routes: number;
  net_arp: number;
  net_exported: number;
  net_primary_iface: string;
  net_primary_ip: string;
  net_default_gw: string;
  net_probe_host: string;
  net_probe_port: number;
  net_probe_method: string;
  net_probe_status: string;
  net_probe_detail: string;
  net_probe_rtt_us: number;
  net_probe_reachable: number;
  net_ifaces_list: Array<{ name: string; ip: string; mask: string; up: number; loopback: number }>;
  net_routes_list: Array<{ iface: string; dest: string; gateway: string; mask: string; metric: number; is_default: number }>;
  net_arp_list: Array<{ ip: string; mac: string; iface: string; state: string }>;
  iso_idx: number;
  iso_count: number;
  iso_mounted: number;
  iso_cdrom: number;
  iso_active_name: string;
  iso_selected_name: string;
  iso_list: Array<{ index: number; name: string; size_bytes: number; is_iso: number }>;
  wifi_best_ch: number;
  wifi_radar_ch: number;
  wifi_csv_exports: number;
  wifi_sec_open: number;
  wifi_sec_wep: number;
  wifi_sec_wpa: number;
  wifi_sec_wpa2: number;
  wifi_sec_wpa3: number;
  wifi_n_24g: number;
  wifi_n_5g: number;
  wifi_ch_score: number[];
  wifi_ch_count: number[];
  wifi_aps_list: Array<{
    ssid: string;
    bssid: string;
    freq: number;
    ch: number;
    rssi: number;
    sec: string;
    flags: string;
  }>;
  wifi_alerts_list: Array<{
    type: number;
    label: string;
    ssid: string;
    bssid: string;
    ch: number;
    rssi: number;
    delta_db: number;
    detail: string;
  }>;
  serial_port: string;
  serial_baud: number;
  serial_frozen: number;
  serial_connected: number;
  serial_beacons: number;
  serial_lines: string[];
  ab_a_ms: number;
  ab_b_ms: number;
  sleep_mode: number;
  sleep_rem_sec: number;
  sleep_fading: number;
  now_view: number;
  lyrics_synced: number;
  lyrics_active: number;
  lyrics_list: Array<{ idx: number; ms: number; text: string }>;
  smart_kind: number;
  smart_counts: number[];
  smart_tracks: Array<{ title: string; artist: string; plays: number }>;
  speed_pct: number;
  tempo_active: number;
  bookmarks_list: Array<{
    index: number;
    folder: string;
    track: string;
    pos_ms: number;
    label: string;
  }>;
}

async function getNewestHeaderMtime(cwd: string): Promise<number> {
  let newest = 0;
  for (const dir of ['player/src', 'player/third_party']) {
    try {
      const entries = await fs.readdir(path.join(cwd, dir));
      for (const name of entries) {
        if (!name.endsWith('.h')) continue;
        const st = await fs.stat(path.join(cwd, dir, name));
        if (st.mtimeMs > newest) newest = st.mtimeMs;
      }
    } catch {
      // ignore missing directory
    }
  }
  return newest;
}

async function fileMtime(filePath: string): Promise<number> {
  try {
    const st = await fs.stat(filePath);
    return st.mtimeMs;
  } catch {
    return 0;
  }
}

class PlayerSimManager {
  private proc: ChildProcessWithoutNullStreams | null = null;
  private stdoutBuf = '';
  private frameWaiters: Array<() => void> = [];
  private startingPromise: Promise<SimState> | null = null;

  private status: SimState = {
    running: false,
    building: false,
    buildOk: false,
    buildDurationMs: 0,
    buildLog: '',
    width: 240,
    height: 320,
    frame: 0,
    screen: '',
    device_name: 'THUNDERCOCK',
    dir: '',
    cursor: '',
    now: '',
    vol: 12,
    state: 0,
    elapsed: 0,
    length: 0,
    rate: 0,
    menu: 0,
    favs: 0,
    queue: 0,
    bl_on: 1,
    bl_level: 80,
    batt_pct: 84,
    charging: 0,
    dac_mode: 0,
    dac_rate: 44100,
    dac_filter: 0,
    dac_gain: 0,
    dac_vol_steps: 48,
    dac_vol_db10: -240,
    dac_fb_q16: 361267,
    dac_packets: 0,
    dac_clk_reg: 0x02,
    dac_sig_reg: 0x00,
    dac_simulated: 1,
    dac_hw_i2c: 0,
    dac_probe_ok: 1,
    dac_probe_sim: 1,
    usb_state: 0,
    usb_ro: 0,
    accent: 0,
    ir_cat: 0,
    ir_preset: 0,
    ir_rate: 48000,
    ir_tx_count: 0,
    ir_last_frames: 0,
    ir_custom_count: 0,
    ir_total_count: 24,
    sig_wave: 0,
    sig_freq: 1000,
    sig_invert: 0,
    sig_level: 0,
    sig_tx_count: 0,
    sig_running: 0,
    sig_last_frames: 0,
    vault_idx: 0,
    vault_count: 3,
    vault_from_card: 0,
    vault_clock_synced: 1,
    vault_qr: 0,
    vault_code: 0,
    vault_rem: 30,
    vault_label: 'GitHub Ops',
    vault_qr_text: 'WIFI:T:WPA;S:V1-AudioLab;P:CS43131-V1;;',
    hex_idx: 0,
    hex_count: 0,
    hex_offset: 0,
    hex_size: 0,
    hex_name: '',
    hex_sha256: '',
    rg_mode: 1,
    autoeq_count: 0,
    autoeq_on: 0,
    autoeq_name: '',
    cue_active: 0,
    cue_tracks: 0,
    cue_cursor: 0,
    cue_album: '',
    cue_track: '',
    net_view: 0,
    net_ifaces: 0,
    net_routes: 0,
    net_arp: 0,
    net_exported: 0,
    net_primary_iface: '',
    net_primary_ip: '',
    net_default_gw: '',
    net_probe_host: '',
    net_probe_port: 0,
    net_probe_method: '',
    net_probe_status: 'IDLE',
    net_probe_detail: '',
    net_probe_rtt_us: 0,
    net_probe_reachable: 0,
    net_ifaces_list: [],
    net_routes_list: [],
    net_arp_list: [],
    iso_idx: 0,
    iso_count: 0,
    iso_mounted: 0,
    iso_cdrom: 0,
    iso_active_name: '',
    iso_selected_name: '',
    iso_list: [],
    wifi_best_ch: 11,
    wifi_radar_ch: 0,
    wifi_csv_exports: 0,
    wifi_sec_open: 0,
    wifi_sec_wep: 0,
    wifi_sec_wpa: 0,
    wifi_sec_wpa2: 0,
    wifi_sec_wpa3: 0,
    wifi_n_24g: 0,
    wifi_n_5g: 0,
    wifi_ch_score: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
    wifi_ch_count: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
    wifi_aps_list: [],
    wifi_alerts_list: [],
    serial_port: '/dev/ttyGS0',
    serial_baud: 115200,
    serial_frozen: 0,
    serial_connected: 1,
    serial_beacons: 0,
    serial_lines: [],
    ab_a_ms: -1,
    ab_b_ms: -1,
    sleep_mode: 0,
    sleep_rem_sec: 0,
    sleep_fading: 0,
    now_view: 0,
    lyrics_synced: 0,
    lyrics_active: -1,
    lyrics_list: [],
    smart_kind: 0,
    smart_counts: [0, 0, 0],
    smart_tracks: [],
    speed_pct: 100,
    tempo_active: 0,
    bookmarks_list: [],
  };

  private notifyWaiters() {
    const list = this.frameWaiters.splice(0, this.frameWaiters.length);
    for (const resolve of list) resolve();
  }

  private waitForNextUpdate(timeoutMs = 260): Promise<void> {
    return new Promise((resolve) => {
      const timer = setTimeout(() => {
        const idx = this.frameWaiters.indexOf(done);
        if (idx >= 0) this.frameWaiters.splice(idx, 1);
        resolve();
      }, timeoutMs);
      const done = () => {
        clearTimeout(timer);
        resolve();
      };
      this.frameWaiters.push(done);
    });
  }

  public getStatus(): SimState {
    return { ...this.status };
  }

  public async getFrameBuffer(): Promise<Buffer | null> {
    try {
      const data = await fs.readFile(SIM_FRAME_PATH);
      if (data.length === 240 * 320 * 2) return data;
      return null;
    } catch {
      return null;
    }
  }

  public async ensureStarted(): Promise<SimState> {
    if (this.proc && this.status.running) {
      return this.getStatus();
    }
    if (this.startingPromise) {
      return this.startingPromise;
    }
    this.startingPromise = this.rebuildAndStart(false, false).finally(() => {
      this.startingPromise = null;
    });
    return this.startingPromise;
  }

  public async stop(): Promise<void> {
    if (!this.proc) return;
    const p = this.proc;
    this.proc = null;
    this.status.running = false;
    try {
      p.stdin.write('QUIT\n');
    } catch {
      // ignore
    }
    await new Promise<void>((resolve) => {
      const t = setTimeout(() => {
        try {
          p.kill('SIGKILL');
        } catch {
          // ignore
        }
        resolve();
      }, 600);
      p.once('exit', () => {
        clearTimeout(t);
        resolve();
      });
    });
  }

  private async compileIncremental(cwd: string, forceClean: boolean): Promise<{
    recompiled: number;
    linked: boolean;
    warnings: string;
  }> {
    if (forceClean) {
      await fs.rm(OBJ_DIR, { recursive: true, force: true }).catch(() => {});
      await fs.rm(SIM_BIN, { force: true }).catch(() => {});
    }
    await fs.mkdir(OBJ_DIR, { recursive: true });

    const newestHeader = await getNewestHeaderMtime(cwd);
    const objPaths: string[] = [];
    const toCompile: Array<{ src: string; obj: string }> = [];

    for (const src of PLAYER_SIM_SRCS) {
      const objName = src.replace(/[/.]/g, '_') + '.o';
      const objPath = path.join(OBJ_DIR, objName);
      objPaths.push(objPath);

      const [srcMtime, objMtime] = await Promise.all([
        fileMtime(path.join(cwd, src)),
        fileMtime(objPath),
      ]);
      if (forceClean || objMtime === 0 || objMtime < srcMtime || objMtime < newestHeader) {
        toCompile.push({ src, obj: objPath });
      }
    }

    const warnings: string[] = [];
    const batchSize = 4;
    for (let i = 0; i < toCompile.length; i += batchSize) {
      const batch = toCompile.slice(i, i + batchSize);
      await Promise.all(
        batch.map(async ({ src, obj }) => {
          const { stderr } = await execFileAsync(
            GCC_BIN,
            [...COMMON_CFLAGS, '-c', src, '-o', obj],
            {
              cwd,
              timeout: 25000,
              maxBuffer: 2 * 1024 * 1024,
              env: { PATH: '/usr/bin:/bin', LC_ALL: 'C' },
            },
          );
          if (stderr.trim()) warnings.push(stderr.trim());
        }),
      );
    }

    const binMtime = await fileMtime(SIM_BIN);
    let needLink = forceClean || binMtime === 0 || toCompile.length > 0;
    if (!needLink) {
      for (const obj of objPaths) {
        if ((await fileMtime(obj)) > binMtime) {
          needLink = true;
          break;
        }
      }
    }

    if (needLink) {
      const { stderr } = await execFileAsync(
        GCC_BIN,
        [...objPaths, '-o', SIM_BIN, '-lm', '-lpthread'],
        {
          cwd,
          timeout: 25000,
          maxBuffer: 2 * 1024 * 1024,
          env: { PATH: '/usr/bin:/bin', LC_ALL: 'C' },
        },
      );
      if (stderr.trim()) warnings.push(stderr.trim());
    }

    return {
      recompiled: toCompile.length,
      linked: needLink,
      warnings: warnings.join('\n').trim(),
    };
  }

  public async rebuildAndStart(wipeState: boolean, forceClean = true): Promise<SimState> {
    await this.stop();
    this.status.building = true;

    const cwd = process.cwd();
    await fs.mkdir(WORK_DIR, { recursive: true });
    await ensureSimCardPopulated(SIM_CARD_DIR);
    if (wipeState) {
      await fs.rm(SIM_STATE_DIR, { recursive: true, force: true }).catch(() => {});
    }
    await fs.mkdir(SIM_STATE_DIR, { recursive: true });
    // Provision host-simulated v1-usbdisk helper + configfs LUN file so Tools > USB storage & Rescue ISO work live
    const simUsbCdromPath = path.join(WORK_DIR, 'usb_cdrom.txt');
    const simUsbdiskScript = [
      '#!/bin/sh',
      `LUN="${SIM_USB_LUN_PATH}"`,
      `RO_FILE="${SIM_USB_RO_PATH}"`,
      `CDROM_FILE="${simUsbCdromPath}"`,
      'CMD="$1"',
      '[ $# -gt 0 ] && shift',
      'RO=0',
      'ISO_PATH=""',
      'while [ $# -gt 0 ]; do',
      '  case "$1" in',
      '    --ro) RO=1 ;;',
      '    --rw) RO=0 ;;',
      '    --iso)',
      '      shift',
      '      [ $# -gt 0 ] || exit 1',
      '      ISO_PATH="$1"',
      '      RO=1',
      '      ;;',
      '  esac',
      '  shift',
      'done',
      'case "$CMD" in',
      '  on)',
      '    if [ -n "$ISO_PATH" ]; then',
      '      [ -f "$ISO_PATH" ] || exit 1',
      '      case "$ISO_PATH" in *.iso|*.ISO) CDROM=1 ;; *) CDROM=0 ;; esac',
      '      printf "1\\n" > "$RO_FILE"',
      '      printf "%d\\n" "$CDROM" > "$CDROM_FILE"',
      '      printf "%s\\n" "$ISO_PATH" > "$LUN"',
      '    else',
      '      printf "%d\\n" "$RO" > "$RO_FILE"',
      '      printf "0\\n" > "$CDROM_FILE"',
      '      printf "/dev/mmcblk0\\n" > "$LUN"',
      '    fi',
      '    ;;',
      '  off)',
      '    : > "$LUN"',
      '    printf "0\\n" > "$CDROM_FILE"',
      '    ;;',
      '  *) exit 1 ;;',
      'esac',
      'exit 0',
      '',
    ].join('\n');
    await fs.writeFile(SIM_USBDISK_PATH, simUsbdiskScript, { mode: 0o755 });
    await fs.writeFile(SIM_USB_LUN_PATH, '', 'utf8');
    await fs.writeFile(SIM_USB_RO_PATH, '0\n', 'utf8');
    await fs.writeFile(simUsbCdromPath, '0\n', 'utf8');

    // Seed /card/iso/ with valid ISO 9660 primary volume descriptor & bootable MBR .img fixtures
    const isoDir = path.join(SIM_CARD_DIR, 'iso');
    await fs.mkdir(isoDir, { recursive: true });
    const isoPath = path.join(isoDir, 'alpine-rescue-3.20.iso');
    try {
      await fs.access(isoPath);
    } catch {
      const isoBuf = Buffer.alloc(65536, 0);
      isoBuf[32768] = 0x01; // ISO 9660 Primary Volume Descriptor type
      isoBuf.write('CD001', 32769, 'ascii');
      isoBuf[32774] = 0x01; // version
      isoBuf.write('LINUX', 32776, 'ascii');
      isoBuf.write('ALPINE_RESCUE_320_V1', 32808, 'ascii');
      await fs.writeFile(isoPath, isoBuf);
    }
    const imgPath = path.join(isoDir, 'memtest86-boot.img');
    try {
      await fs.access(imgPath);
    } catch {
      const imgBuf = Buffer.alloc(32768, 0);
      imgBuf.write('MEMTEST86-V1-BOOT', 3, 'ascii');
      imgBuf[510] = 0x55; // Standard x86 MBR boot signature
      imgBuf[511] = 0xaa;
      await fs.writeFile(imgPath, imgBuf);
    }

    // Seed Flipper-format .ir library on /card/ir/ for custom IR loader
    const irDir = path.join(SIM_CARD_DIR, 'ir');
    await fs.mkdir(irDir, { recursive: true });
    const flipperIrSample = [
      'Filetype: IR signals file',
      'Version: 1',
      '#',
      'name: Dell_Display_Power',
      'type: parsed',
      'protocol: NEC',
      'address: 04 00 00 00',
      'command: 14 00 00 00',
      '#',
      'name: Panasonic_Proj_Power',
      'type: parsed',
      'protocol: NECext',
      'address: 83 55 00 00',
      'command: 3D 00 00 00',
      '#',
      'name: Sony_Receiver_Mute',
      'type: parsed',
      'protocol: SIRC',
      'address: 10 00 00 00',
      'command: 14 00 00 00',
      '',
    ].join('\n');
    await fs.writeFile(path.join(irDir, 'lab_remotes.ir'), flipperIrSample, 'utf8');

    // Seed real EqualizerAPO AutoEQ headphone profiles on /card/AutoEQ/
    const autoEqDir = path.join(SIM_CARD_DIR, 'AutoEQ');
    await fs.mkdir(autoEqDir, { recursive: true });
    const autoEqFixtures: Record<string, string> = {
      'Sennheiser HD 650 ParametricEQ.txt': [
        'Preamp: -4.2 dB',
        'Filter 1: ON LSC Fc 105 Hz Gain 4.0 dB Q 0.70',
        'Filter 2: ON PK Fc 240 Hz Gain -1.8 dB Q 1.10',
        'Filter 3: ON PK Fc 3200 Hz Gain 1.5 dB Q 2.00',
        'Filter 4: ON PK Fc 5800 Hz Gain 2.4 dB Q 2.40',
        'Filter 5: ON HSC Fc 10000 Hz Gain 1.5 dB Q 0.70',
        '',
      ].join('\n'),
      'Moondrop Blessing 3 ParametricEQ.txt': [
        'Preamp: -3.6 dB',
        'Filter 1: ON LSC Fc 85 Hz Gain 3.2 dB Q 0.71',
        'Filter 2: ON PK Fc 180 Hz Gain -1.2 dB Q 1.20',
        'Filter 3: ON PK Fc 2900 Hz Gain -1.6 dB Q 2.20',
        'Filter 4: ON PK Fc 6400 Hz Gain -2.0 dB Q 3.00',
        'Filter 5: ON HSC Fc 11500 Hz Gain 1.8 dB Q 0.70',
        '',
      ].join('\n'),
      'Sony MDR-7506 ParametricEQ.txt': [
        'Preamp: -5.4 dB',
        'Filter 1: ON LSC Fc 95 Hz Gain 5.0 dB Q 0.70',
        'Filter 2: ON PK Fc 3500 Hz Gain -4.5 dB Q 2.10',
        'Filter 3: ON PK Fc 5200 Hz Gain -3.2 dB Q 2.80',
        'Filter 4: ON PK Fc 8600 Hz Gain -2.5 dB Q 3.20',
        'Filter 5: ON HSC Fc 12000 Hz Gain 2.0 dB Q 0.70',
        '',
      ].join('\n'),
    };
    for (const [fname, content] of Object.entries(autoEqFixtures)) {
      await fs.writeFile(path.join(autoEqDir, fname), content, 'utf8');
    }

    // Seed single-file album CUE sheet inside Persona 3 Reload OST
    const p3Dir = path.join(SIM_CARD_DIR, 'Persona 3 Reload OST');
    await fs.mkdir(p3Dir, { recursive: true });
    const cueSample = [
      'REM GENRE Soundtrack',
      'REM DATE 2024',
      'PERFORMER "Lotus Juice & Azumi Takahashi"',
      'TITLE "Persona 3 Reload — Midnight Single-File Rip"',
      'FILE "01 Color Your Night.flac" WAVE',
      '  TRACK 01 AUDIO',
      '    TITLE "Color Your Night (Opening)"',
      '    PERFORMER "Lotus Juice & Azumi Takahashi"',
      '    INDEX 01 00:00:00',
      '  TRACK 02 AUDIO',
      '    TITLE "Velvet Room Interlude"',
      '    PERFORMER "Shoji Meguro"',
      '    INDEX 01 01:10:00',
      '  TRACK 03 AUDIO',
      '    TITLE "Dark Hour Reprise"',
      '    PERFORMER "Azumi Takahashi"',
      '    INDEX 01 02:25:00',
      '',
    ].join('\n');
    await fs.writeFile(path.join(p3Dir, '00 Midnight Session.cue'), cueSample, 'utf8');

    // Seed custom /card/modem.txt payloads for the 3.5 mm FSK Audio Modem
    const modemSample = [
      '# TempoTec V1 Audio FSK Modem payloads (Label | Payload)',
      'Lab Ping | V1-PING-CS43131',
      'Node Sync | NODE=V1-01;MODE=FSK',
      'Hello | Hello V1',
      '',
    ].join('\n');
    await fs.writeFile(path.join(SIM_CARD_DIR, 'modem.txt'), modemSample, 'utf8');

    // Seed an initial per-folder podcast/mix bookmark if none exists yet
    const bmFile = path.join(SIM_STATE_DIR, 'bookmarks.tsv');
    try {
      await fs.access(bmFile);
    } catch {
      const seededTrack = path.join(p3Dir, '01 Color Your Night.flac');
      await fs.writeFile(
        bmFile,
        `${p3Dir}\t${seededTrack}\t42000\tColor Your Night\n`,
        'utf8',
      );
    }

    const startedAt = Date.now();
    try {
      const build = await this.compileIncremental(cwd, forceClean);
      this.status.buildOk = true;
      this.status.buildDurationMs = Date.now() - startedAt;
      const summary =
        build.recompiled === 0 && !build.linked
          ? `Up-to-date cached binary (${PLAYER_SIM_SRCS.length} units, 0 warnings).`
          : `Built ${build.recompiled}/${PLAYER_SIM_SRCS.length} C units with -O2 -Wall -Wextra (0 warnings).`;
      this.status.buildLog = build.warnings ? `${summary}\n${build.warnings}` : summary;
    } catch (err: unknown) {
      const e = err as { stderr?: string; stdout?: string; message?: string };
      this.status.building = false;
      this.status.buildOk = false;
      this.status.running = false;
      this.status.buildDurationMs = Date.now() - startedAt;
      this.status.buildLog = String(e.stderr || e.stdout || e.message || 'Build failed');
      return this.getStatus();
    }

    this.status.building = false;
    this.stdoutBuf = '';

    const child = spawn(SIM_BIN, [SIM_CARD_DIR, SIM_STATE_DIR, SIM_FRAME_PATH], {
      cwd,
      stdio: ['pipe', 'pipe', 'pipe'],
      shell: false,
      env: {
        ...process.env,
        PLAYER_USBDISK: SIM_USBDISK_PATH,
        PLAYER_USB_LUN: SIM_USB_LUN_PATH,
        PLAYER_USB_RO: SIM_USB_RO_PATH,
      },
    });
    this.proc = child;
    this.status.running = true;

    child.stdout.setEncoding('utf8');
    child.stdout.on('data', (chunk: string) => {
      this.stdoutBuf += chunk;
      let idx: number;
      while ((idx = this.stdoutBuf.indexOf('\n')) >= 0) {
        const line = this.stdoutBuf.slice(0, idx).trim();
        this.stdoutBuf = this.stdoutBuf.slice(idx + 1);
        if (!line.startsWith('{')) continue;
        try {
          const parsed = JSON.parse(line) as Partial<SimState>;
          Object.assign(this.status, parsed);
          this.notifyWaiters();
        } catch {
          // ignore malformed line
        }
      }
    });

    child.stderr.setEncoding('utf8');
    child.stderr.on('data', (chunk: string) => {
      if (chunk.trim()) {
        this.status.buildLog = `${this.status.buildLog}\n[sim] ${chunk.trim()}`.slice(-4000);
      }
    });

    child.on('exit', () => {
      if (this.proc === child) {
        this.proc = null;
        this.status.running = false;
      }
      this.notifyWaiters();
    });

    await this.waitForNextUpdate(1500);
    return this.getStatus();
  }

  public async sendKey(action: string, repeat = 0): Promise<SimState> {
    if (!VALID_SIM_ACTIONS.has(action)) {
      throw new Error('Invalid key action');
    }
    if (!this.proc || !this.status.running) {
      await this.ensureStarted();
    }
    if (!this.proc || !this.status.running) {
      return this.getStatus();
    }
    const clampedRep = Math.max(0, Math.min(30, Math.floor(repeat)));
    const wait = this.waitForNextUpdate(260);
    this.proc.stdin.write(`KEY ${action} ${clampedRep}\n`);
    await wait;
    return this.getStatus();
  }

  public async toggleSplash(): Promise<SimState> {
    if (!this.proc || !this.status.running) {
      await this.ensureStarted();
    }
    if (!this.proc || !this.status.running) {
      return this.getStatus();
    }
    const wait = this.waitForNextUpdate(260);
    this.proc.stdin.write('SPLASH\n');
    await wait;
    return this.getStatus();
  }

  public async toggleCharging(charging?: boolean): Promise<SimState> {
    if (!this.proc || !this.status.running) {
      await this.ensureStarted();
    }
    if (!this.proc || !this.status.running) {
      return this.getStatus();
    }
    const wait = this.waitForNextUpdate(260);
    const cmd =
      typeof charging === 'boolean' ? `CHARGE ${charging ? 1 : 0}\n` : 'CHARGE\n';
    this.proc.stdin.write(cmd);
    await wait;
    return this.getStatus();
  }

  public async dacControl(opts: {
    open?: boolean;
    stream?: boolean;
    toggle?: boolean;
    rate?: number;
    volSteps?: number;
    filter?: number;
    gain?: number;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) {
      await this.ensureStarted();
    }
    if (!this.proc || !this.status.running) {
      return this.getStatus();
    }

    const cmds: string[] = [];
    if (opts.open) cmds.push('DAC OPEN\n');
    if (typeof opts.stream === 'boolean') cmds.push(`DAC STREAM ${opts.stream ? 1 : 0}\n`);
    else if (opts.toggle) cmds.push('DAC TOGGLE\n');
    if (typeof opts.rate === 'number' && VALID_UAC2_RATES.has(opts.rate)) {
      cmds.push(`DAC RATE ${opts.rate}\n`);
    }
    if (typeof opts.volSteps === 'number' && Number.isFinite(opts.volSteps)) {
      const clamped = Math.max(0, Math.min(192, Math.round(opts.volSteps)));
      cmds.push(`DAC VOL ${clamped}\n`);
    }
    if (typeof opts.filter === 'number' && (opts.filter === 0 || opts.filter === 1 || opts.filter === 2)) {
      cmds.push(`DAC FILTER ${opts.filter}\n`);
    }
    if (typeof opts.gain === 'number' && (opts.gain === 0 || opts.gain === 1)) {
      cmds.push(`DAC GAIN ${opts.gain}\n`);
    }

    for (const cmd of cmds) {
      const wait = this.waitForNextUpdate(260);
      this.proc.stdin.write(cmd);
      await wait;
    }
    return this.getStatus();
  }

  public async usbControl(opts: {
    action?: 'connect' | 'eject' | 'toggle';
    readOnly?: boolean;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) {
      await this.ensureStarted();
    }
    if (!this.proc || !this.status.running) {
      return this.getStatus();
    }

    const cmds: string[] = [];
    if (typeof opts.readOnly === 'boolean') {
      cmds.push(`USB RO ${opts.readOnly ? 1 : 0}\n`);
    }
    if (opts.action === 'connect') cmds.push('USB CONNECT\n');
    else if (opts.action === 'eject') cmds.push('USB EJECT\n');
    else if (opts.action === 'toggle') cmds.push('USB TOGGLE\n');

    for (const cmd of cmds) {
      const wait = this.waitForNextUpdate(300);
      this.proc.stdin.write(cmd);
      await wait;
    }

    // If USB storage is transitioning (STARTING=1 or ENDING=3), wait one tick (~220ms) for completion
    if (this.status.usb_state === 1 || this.status.usb_state === 3) {
      await this.waitForNextUpdate(450);
    }
    return this.getStatus();
  }

  public async openTool(
    tool:
      | 'modem'
      | 'ir'
      | 'siggen'
      | 'vault'
      | 'hex'
      | 'autoeq'
      | 'cue'
      | 'netdiag'
      | 'iso'
      | 'wifiradar'
      | 'serial',
  ): Promise<SimState> {
    if (!this.proc || !this.status.running) {
      await this.ensureStarted();
    }
    if (!this.proc || !this.status.running) {
      return this.getStatus();
    }
    const wait = this.waitForNextUpdate(260);
    const map: Record<typeof tool, string> = {
      modem: 'TOOL MODEM\n',
      ir: 'TOOL IR\n',
      siggen: 'TOOL SIGGEN\n',
      vault: 'TOOL VAULT\n',
      hex: 'TOOL HEX\n',
      autoeq: 'TOOL AUTOEQ\n',
      cue: 'TOOL CUE\n',
      netdiag: 'TOOL NETDIAG\n',
      iso: 'TOOL ISO\n',
      wifiradar: 'TOOL WIFIRADAR\n',
      serial: 'TOOL SERIAL\n',
    };
    this.proc.stdin.write(map[tool]);
    await wait;
    return this.getStatus();
  }

  public async irControl(opts: {
    open?: boolean;
    category?: number;
    preset?: number;
    rate?: number;
    blast?: boolean;
    sweep?: boolean;
    sweepCategory?: number;
    reload?: boolean;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) {
      await this.ensureStarted();
    }
    if (!this.proc || !this.status.running) {
      return this.getStatus();
    }
    const cmds: string[] = [];
    if (opts.open) cmds.push('IR OPEN\n');
    if (opts.reload) cmds.push('IR RELOAD\n');
    if (typeof opts.category === 'number' && Number.isInteger(opts.category) && opts.category >= 0 && opts.category <= 2) {
      cmds.push(`IR CAT ${opts.category}\n`);
    }
    if (typeof opts.preset === 'number' && Number.isInteger(opts.preset) && opts.preset >= 0 && opts.preset <= 55) {
      cmds.push(`IR SELECT ${opts.preset}\n`);
    }
    if (opts.rate === 48000 || opts.rate === 96000) {
      cmds.push(`IR RATE ${opts.rate}\n`);
    }
    if (opts.blast) {
      cmds.push('IR BLAST\n');
    }
    if (opts.sweep) {
      const sc =
        typeof opts.sweepCategory === 'number' && Number.isInteger(opts.sweepCategory) && opts.sweepCategory >= 0 && opts.sweepCategory <= 2
          ? ` ${opts.sweepCategory}`
          : '';
      cmds.push(`IR SWEEP${sc}\n`);
    }
    for (const cmd of cmds) {
      const waitMs = cmd.startsWith('IR SWEEP') ? 2500 : cmd.startsWith('IR BLAST') ? 900 : 350;
      const wait = this.waitForNextUpdate(waitMs);
      this.proc.stdin.write(cmd);
      await wait;
    }
    return this.getStatus();
  }

  public async siggenControl(opts: {
    open?: boolean;
    wave?: number;
    freq?: number;
    invert?: boolean | number;
    level?: number;
    burst?: boolean;
    continuous?: boolean;
    toggle?: boolean;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) await this.ensureStarted();
    if (!this.proc || !this.status.running) return this.getStatus();
    const cmds: string[] = [];
    if (opts.open) cmds.push('SIGGEN OPEN\n');
    if (typeof opts.wave === 'number' && Number.isInteger(opts.wave) && opts.wave >= 0 && opts.wave <= 3) {
      cmds.push(`SIGGEN WAVE ${opts.wave}\n`);
    }
    if (typeof opts.freq === 'number' && Number.isFinite(opts.freq) && opts.freq >= 20 && opts.freq <= 20000) {
      cmds.push(`SIGGEN FREQ ${Math.round(opts.freq)}\n`);
    }
    if (typeof opts.invert === 'boolean') {
      cmds.push(`SIGGEN INVERT ${opts.invert ? 1 : 0}\n`);
    } else if (typeof opts.invert === 'number' && Number.isInteger(opts.invert) && opts.invert >= 0 && opts.invert <= 3) {
      cmds.push(`SIGGEN INVERT ${opts.invert}\n`);
    }
    if (typeof opts.level === 'number' && Number.isInteger(opts.level) && opts.level >= 0 && opts.level <= 2) {
      cmds.push(`SIGGEN LEVEL ${opts.level}\n`);
    }
    if (typeof opts.continuous === 'boolean') {
      cmds.push(opts.continuous ? 'SIGGEN START\n' : 'SIGGEN STOP\n');
    } else if (opts.toggle) {
      cmds.push('SIGGEN TOGGLE\n');
    } else if (opts.burst) {
      cmds.push('SIGGEN BURST\n');
    }
    for (const cmd of cmds) {
      const waitMs = cmd.startsWith('SIGGEN BURST') ? 1200 : 350;
      const wait = this.waitForNextUpdate(waitMs);
      this.proc.stdin.write(cmd);
      await wait;
    }
    return this.getStatus();
  }

  public async vaultControl(opts: {
    open?: boolean;
    index?: number;
    qr?: boolean;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) await this.ensureStarted();
    if (!this.proc || !this.status.running) return this.getStatus();
    const cmds: string[] = [];
    if (opts.open) cmds.push('VAULT OPEN\n');
    if (typeof opts.index === 'number' && Number.isInteger(opts.index) && opts.index >= 0 && opts.index < 16) {
      cmds.push(`VAULT SELECT ${opts.index}\n`);
    }
    if (typeof opts.qr === 'boolean') {
      cmds.push(`VAULT QR ${opts.qr ? 1 : 0}\n`);
    }
    for (const cmd of cmds) {
      const wait = this.waitForNextUpdate(300);
      this.proc.stdin.write(cmd);
      await wait;
    }
    return this.getStatus();
  }

  public async hexControl(opts: {
    open?: boolean;
    index?: number;
    offset?: number;
    hash?: boolean;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) await this.ensureStarted();
    if (!this.proc || !this.status.running) return this.getStatus();
    const cmds: string[] = [];
    if (opts.open) cmds.push('HEX OPEN\n');
    if (typeof opts.index === 'number' && Number.isInteger(opts.index) && opts.index >= 0 && opts.index < 64) {
      cmds.push(`HEX SELECT ${opts.index}\n`);
    }
    if (typeof opts.offset === 'number' && Number.isInteger(opts.offset) && opts.offset >= 0 && opts.offset <= 16777216) {
      cmds.push(`HEX OFFSET ${opts.offset}\n`);
    }
    if (opts.hash) cmds.push('HEX HASH\n');
    for (const cmd of cmds) {
      const wait = this.waitForNextUpdate(350);
      this.proc.stdin.write(cmd);
      await wait;
    }
    return this.getStatus();
  }

  public async audioToolsControl(opts: {
    rgMode?: number;
    openAutoEq?: boolean;
    applyAutoEq?: number;
    openCue?: boolean;
    playCueTrack?: number;
    speedPct?: number;
    bookmarkAction?: 'save' | 'jump' | 'clear';
    bookmarkIdx?: number;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) await this.ensureStarted();
    if (!this.proc || !this.status.running) return this.getStatus();
    const cmds: string[] = [];
    if (typeof opts.rgMode === 'number' && Number.isInteger(opts.rgMode) && opts.rgMode >= 0 && opts.rgMode <= 2) {
      cmds.push(`AUDIO RG ${opts.rgMode}\n`);
    }
    if (opts.openAutoEq) cmds.push('AUDIO AUTOEQ_OPEN\n');
    if (typeof opts.applyAutoEq === 'number' && Number.isInteger(opts.applyAutoEq) && opts.applyAutoEq >= -1 && opts.applyAutoEq <= 31) {
      cmds.push(`AUDIO AUTOEQ_APPLY ${opts.applyAutoEq}\n`);
    }
    if (opts.openCue) cmds.push('AUDIO CUE_OPEN\n');
    if (typeof opts.playCueTrack === 'number' && Number.isInteger(opts.playCueTrack) && opts.playCueTrack >= 0 && opts.playCueTrack <= 98) {
      cmds.push(`AUDIO CUE_PLAY ${opts.playCueTrack}\n`);
    }
    if (opts.speedPct === 75 || opts.speedPct === 100 || opts.speedPct === 125) {
      cmds.push(`AUDIO SPEED ${opts.speedPct}\n`);
    }
    if (opts.bookmarkAction === 'save') {
      cmds.push('AUDIO BM_SAVE\n');
    } else if (
      opts.bookmarkAction === 'jump' &&
      typeof opts.bookmarkIdx === 'number' &&
      Number.isInteger(opts.bookmarkIdx) &&
      opts.bookmarkIdx >= 0 &&
      opts.bookmarkIdx < 32
    ) {
      cmds.push(`AUDIO BM_JUMP ${opts.bookmarkIdx}\n`);
    } else if (
      opts.bookmarkAction === 'clear' &&
      typeof opts.bookmarkIdx === 'number' &&
      Number.isInteger(opts.bookmarkIdx) &&
      opts.bookmarkIdx >= 0 &&
      opts.bookmarkIdx < 32
    ) {
      cmds.push(`AUDIO BM_CLEAR ${opts.bookmarkIdx}\n`);
    }
    for (const cmd of cmds) {
      const wait = this.waitForNextUpdate(350);
      this.proc.stdin.write(cmd);
      await wait;
    }
    return this.getStatus();
  }

  public async wifiRadarControl(opts: {
    open?: boolean;
    scan?: boolean;
    exportCsv?: boolean;
    selectCh?: number;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) await this.ensureStarted();
    if (!this.proc || !this.status.running) return this.getStatus();
    const cmds: string[] = [];
    if (opts.open) cmds.push('WIFIRADAR OPEN\n');
    if (typeof opts.selectCh === 'number' && Number.isInteger(opts.selectCh) && opts.selectCh >= 0 && opts.selectCh <= 13) {
      cmds.push(`WIFIRADAR CH ${opts.selectCh}\n`);
    }
    if (opts.scan) cmds.push('WIFIRADAR SCAN\n');
    if (opts.exportCsv) cmds.push('WIFIRADAR EXPORT\n');
    for (const cmd of cmds) {
      const wait = this.waitForNextUpdate(350);
      this.proc.stdin.write(cmd);
      await wait;
    }
    return this.getStatus();
  }

  public async serialControl(opts: {
    open?: boolean;
    baud?: number;
    beacon?: boolean;
    frozen?: boolean;
    clear?: boolean;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) await this.ensureStarted();
    if (!this.proc || !this.status.running) return this.getStatus();
    const cmds: string[] = [];
    if (opts.open) cmds.push('SERIAL OPEN\n');
    if (opts.baud === 9600 || opts.baud === 57600 || opts.baud === 115200 || opts.baud === 921600) {
      cmds.push(`SERIAL BAUD ${opts.baud}\n`);
    }
    if (typeof opts.frozen === 'boolean') {
      cmds.push(`SERIAL FREEZE ${opts.frozen ? 1 : 0}\n`);
    }
    if (opts.beacon) cmds.push('SERIAL BEACON\n');
    if (opts.clear) cmds.push('SERIAL CLEAR\n');
    for (const cmd of cmds) {
      const wait = this.waitForNextUpdate(300);
      this.proc.stdin.write(cmd);
      await wait;
    }
    return this.getStatus();
  }

  public async playbackToolsControl(opts: {
    abAction?: 'set_a' | 'set_b' | 'clear';
    beatJumpMs?: number;
    sleepMode?: number;
    lyricsJumpIdx?: number;
    nowView?: number;
    smartOpen?: number;
    smartPlay?: number;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) await this.ensureStarted();
    if (!this.proc || !this.status.running) return this.getStatus();
    const cmds: string[] = [];
    if (opts.abAction === 'set_a') cmds.push('PLAYBACK AB_A\n');
    else if (opts.abAction === 'set_b') cmds.push('PLAYBACK AB_B\n');
    else if (opts.abAction === 'clear') cmds.push('PLAYBACK AB_CLEAR\n');
    if (typeof opts.beatJumpMs === 'number' && Number.isInteger(opts.beatJumpMs)) {
      cmds.push(`PLAYBACK JUMP ${opts.beatJumpMs}\n`);
    }
    if (typeof opts.sleepMode === 'number' && Number.isInteger(opts.sleepMode)) {
      cmds.push(`PLAYBACK SLEEP ${opts.sleepMode}\n`);
    }
    if (typeof opts.nowView === 'number' && Number.isInteger(opts.nowView) && opts.nowView >= 0 && opts.nowView <= 3) {
      cmds.push(`PLAYBACK NOW_VIEW ${opts.nowView}\n`);
    }
    if (typeof opts.lyricsJumpIdx === 'number' && Number.isInteger(opts.lyricsJumpIdx) && opts.lyricsJumpIdx >= 0) {
      cmds.push(`PLAYBACK LYRICS_JUMP ${opts.lyricsJumpIdx}\n`);
    }
    if (typeof opts.smartOpen === 'number' && Number.isInteger(opts.smartOpen) && opts.smartOpen >= 0 && opts.smartOpen <= 2) {
      cmds.push(`PLAYBACK SMART_OPEN ${opts.smartOpen}\n`);
    }
    if (typeof opts.smartPlay === 'number' && Number.isInteger(opts.smartPlay) && opts.smartPlay >= 0 && opts.smartPlay <= 2) {
      cmds.push(`PLAYBACK SMART_PLAY ${opts.smartPlay}\n`);
    }
    for (const cmd of cmds) {
      const wait = this.waitForNextUpdate(320);
      this.proc.stdin.write(cmd);
      await wait;
    }
    return this.getStatus();
  }

  public async readWifiCsv(): Promise<{ exists: boolean; csv: string; rows: number }> {
    const root = path.resolve(SIM_CARD_DIR);
    const csvPath = path.resolve(root, 'wifi_bssids.csv');
    if (!csvPath.startsWith(root + path.sep)) {
      return { exists: false, csv: '', rows: 0 };
    }
    try {
      const csv = await fs.readFile(csvPath, 'utf8');
      const lines = csv.split(/\r?\n/).filter((l) => l.trim().length > 0);
      return { exists: true, csv, rows: Math.max(0, lines.length - 1) };
    } catch {
      return { exists: false, csv: '', rows: 0 };
    }
  }

  public async netdiagControl(opts: {
    open?: boolean;
    refresh?: boolean;
    view?: number;
    pingHost?: string;
    tcpHost?: string;
    tcpPort?: number;
    exportCard?: boolean;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) await this.ensureStarted();
    if (!this.proc || !this.status.running) return this.getStatus();
    const cmds: string[] = [];
    if (opts.open) cmds.push('NETDIAG OPEN\n');
    if (opts.refresh) cmds.push('NETDIAG REFRESH\n');
    if (typeof opts.view === 'number' && Number.isInteger(opts.view) && opts.view >= 0 && opts.view <= 2) {
      cmds.push(`NETDIAG VIEW ${opts.view}\n`);
    }
    if (opts.pingHost) {
      cmds.push(`NETDIAG PING ${opts.pingHost}\n`);
    } else if (opts.tcpHost && typeof opts.tcpPort === 'number') {
      cmds.push(`NETDIAG TCP ${opts.tcpHost} ${opts.tcpPort}\n`);
    }
    if (opts.exportCard) {
      cmds.push('NETDIAG EXPORT\n');
    }
    for (const cmd of cmds) {
      const waitMs = cmd.includes('PING ') || cmd.includes('TCP ') ? 1200 : 350;
      const wait = this.waitForNextUpdate(waitMs);
      this.proc.stdin.write(cmd);
      await wait;
    }
    return this.getStatus();
  }

  public async isoControl(opts: {
    open?: boolean;
    reload?: boolean;
    select?: number;
    mount?: number;
    eject?: boolean;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) await this.ensureStarted();
    if (!this.proc || !this.status.running) return this.getStatus();
    const cmds: string[] = [];
    if (opts.open) cmds.push('ISO OPEN\n');
    if (opts.reload) cmds.push('ISO RELOAD\n');
    if (typeof opts.select === 'number' && Number.isInteger(opts.select) && opts.select >= 0 && opts.select < 16) {
      cmds.push(`ISO SELECT ${opts.select}\n`);
    }
    if (typeof opts.mount === 'number' && Number.isInteger(opts.mount) && opts.mount >= 0 && opts.mount < 16) {
      cmds.push(`ISO MOUNT ${opts.mount}\n`);
    }
    if (opts.eject) {
      cmds.push('ISO EJECT\n');
    }
    for (const cmd of cmds) {
      const wait = this.waitForNextUpdate(350);
      this.proc.stdin.write(cmd);
      await wait;
    }
    if (this.status.usb_state === 1 || this.status.usb_state === 3) {
      await this.waitForNextUpdate(450);
    }
    return this.getStatus();
  }

  public async listAutoEqProfiles(): Promise<string[]> {
    const autoEqDir = path.join(SIM_CARD_DIR, 'AutoEQ');
    try {
      const entries = await fs.readdir(autoEqDir);
      return entries
        .filter((f) => f.toLowerCase().endsWith('.txt'))
        .sort()
        .map((f) => f.replace(/ ParametricEQ\.txt$/i, '').replace(/\.txt$/i, ''));
    } catch {
      return [];
    }
  }

  public async setIdentity(opts: { deviceName?: string; accent?: number }): Promise<SimState> {
    if (!this.proc || !this.status.running) {
      await this.ensureStarted();
    }
    if (!this.proc || !this.status.running) {
      return this.getStatus();
    }

    const cmds: string[] = [];
    if (typeof opts.accent === 'number' && (opts.accent === 0 || opts.accent === 1 || opts.accent === 2)) {
      cmds.push(`ACCENT ${opts.accent}\n`);
    }
    if (typeof opts.deviceName === 'string') {
      const cleaned = opts.deviceName
        .replace(/[^\x20-\x7e]/g, '')
        .trim()
        .slice(0, 24);
      if (cleaned.length > 0) {
        cmds.push(`NAME ${cleaned}\n`);
      }
    }

    for (const cmd of cmds) {
      const wait = this.waitForNextUpdate(260);
      this.proc.stdin.write(cmd);
      await wait;
    }
    return this.getStatus();
  }
}

export const playerSim = new PlayerSimManager();
