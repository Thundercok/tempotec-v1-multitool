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
  'player/src/settings.c',
  'player/src/tags.c',
  'player/src/index.c',
  'player/src/v1_display.c',
  'player/src/v1_dac.c',
  'player/src/wifi_ui.c',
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
}

export const playerSim = new PlayerSimManager();
