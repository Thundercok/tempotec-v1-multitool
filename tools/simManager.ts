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
  'player/src/ducky.c',
  'player/src/hidkbd.c',
  'player/src/modem.c',
  'player/src/cue.c',
  'player/src/toolbox.c',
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
  vault_idx: number;
  vault_qr: number;
  vault_code: number;
  vault_rem: number;
  vault_label: string;
  vault_qr_text: string;
  usbnet_active: number;
  usbnet_http: number;
  usbnet_drops: number;
  usbnet_diag: string;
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
    vault_idx: 0,
    vault_qr: 0,
    vault_code: 0,
    vault_rem: 30,
    vault_label: 'GitHub Ops',
    vault_qr_text: 'WIFI:T:WPA;S:V1-AudioLab;P:CS43131-V1;;',
    usbnet_active: 0,
    usbnet_http: 0,
    usbnet_drops: 0,
    usbnet_diag: 'IDLE · usb0 10.66.0.1/24',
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
    // Provision host-simulated v1-usbdisk helper + configfs LUN file so Tools > USB storage works live
    const simUsbdiskScript = [
      '#!/bin/sh',
      `LUN="${SIM_USB_LUN_PATH}"`,
      'case "$1" in',
      '  on)  printf "/dev/mmcblk0\\n" > "$LUN" ;;',
      '  off) : > "$LUN" ;;',
      '  *)   exit 1 ;;',
      'esac',
      'exit 0',
      '',
    ].join('\n');
    await fs.writeFile(SIM_USBDISK_PATH, simUsbdiskScript, { mode: 0o755 });
    await fs.writeFile(SIM_USB_LUN_PATH, '', 'utf8');
    await fs.writeFile(SIM_USB_RO_PATH, '0\n', 'utf8');

    // Seed sample Ducky scripts on the simulated microSD card so Tools > BadUSB has runnable payloads
    const duckyDir = path.join(SIM_CARD_DIR, 'ducky-examples');
    await fs.mkdir(duckyDir, { recursive: true });
    for (const scriptName of ['hello.txt', 'type-hello.txt']) {
      const srcPath = path.join(cwd, 'player/tools/ducky-examples', scriptName);
      const dstPath = path.join(duckyDir, scriptName);
      try {
        const content = await fs.readFile(srcPath, 'utf8');
        await fs.writeFile(dstPath, content, 'utf8');
      } catch {
        // ignore missing example
      }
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
    tool: 'badusb' | 'modem' | 'ir' | 'siggen' | 'vault' | 'usbnet' | 'hex' | 'autoeq' | 'cue',
  ): Promise<SimState> {
    if (!this.proc || !this.status.running) {
      await this.ensureStarted();
    }
    if (!this.proc || !this.status.running) {
      return this.getStatus();
    }
    const wait = this.waitForNextUpdate(260);
    const map: Record<typeof tool, string> = {
      badusb: 'TOOL BADUSB\n',
      modem: 'TOOL MODEM\n',
      ir: 'TOOL IR\n',
      siggen: 'TOOL SIGGEN\n',
      vault: 'TOOL VAULT\n',
      usbnet: 'TOOL USBNET\n',
      hex: 'TOOL HEX\n',
      autoeq: 'TOOL AUTOEQ\n',
      cue: 'TOOL CUE\n',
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
    if (opts.burst) cmds.push('SIGGEN BURST\n');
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
    if (typeof opts.index === 'number' && Number.isInteger(opts.index) && opts.index >= 0 && opts.index <= 2) {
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

  public async usbnetControl(opts: {
    open?: boolean;
    active?: boolean;
    http?: boolean;
    diag?: boolean;
  }): Promise<SimState> {
    if (!this.proc || !this.status.running) await this.ensureStarted();
    if (!this.proc || !this.status.running) return this.getStatus();
    const cmds: string[] = [];
    if (opts.open) cmds.push('USBNET OPEN\n');
    if (typeof opts.active === 'boolean' || typeof opts.http === 'boolean') {
      const a = typeof opts.active === 'boolean' ? (opts.active ? 1 : 0) : -1;
      const h = typeof opts.http === 'boolean' ? (opts.http ? 1 : 0) : -1;
      cmds.push(`USBNET SET ${a} ${h}\n`);
    }
    if (opts.diag) cmds.push('USBNET DIAG\n');
    for (const cmd of cmds) {
      const wait = this.waitForNextUpdate(300);
      this.proc.stdin.write(cmd);
      await wait;
    }
    return this.getStatus();
  }

  public async dropCardFile(opts: {
    folder: '' | 'ir' | 'AutoEQ' | 'ducky-examples';
    filename: string;
    content: string;
  }): Promise<{ savedPath: string; bytes: number; status: SimState }> {
    const allowedFolders = new Set(['', 'ir', 'AutoEQ', 'ducky-examples']);
    if (!allowedFolders.has(opts.folder)) {
      throw new Error('Invalid target folder');
    }
    if (!/^[a-zA-Z0-9][a-zA-Z0-9._-]{0,63}$/.test(opts.filename) || opts.filename.includes('..')) {
      throw new Error('Invalid filename (alphanumeric, dot, dash, underscore only)');
    }
    const buf = Buffer.from(opts.content, 'utf8');
    if (buf.length === 0 || buf.length > 65536) {
      throw new Error('File payload must be 1..65536 bytes');
    }

    const baseDir = path.resolve(SIM_CARD_DIR);
    const targetDir = opts.folder ? path.resolve(baseDir, opts.folder) : baseDir;
    const targetPath = path.resolve(targetDir, opts.filename);
    if (targetPath !== baseDir && !targetPath.startsWith(baseDir + path.sep)) {
      throw new Error('Path escapes simulated microSD card');
    }

    await fs.mkdir(targetDir, { recursive: true });
    await fs.writeFile(targetPath, buf);

    if (!this.proc || !this.status.running) await this.ensureStarted();
    if (this.proc && this.status.running) {
      const wait = this.waitForNextUpdate(300);
      this.proc.stdin.write(`USBNET DROP ${opts.filename}\n`);
      await wait;
    }
    const rel = opts.folder ? `${opts.folder}/${opts.filename}` : opts.filename;
    return { savedPath: rel, bytes: buf.length, status: this.getStatus() };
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
    for (const cmd of cmds) {
      const wait = this.waitForNextUpdate(350);
      this.proc.stdin.write(cmd);
      await wait;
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
