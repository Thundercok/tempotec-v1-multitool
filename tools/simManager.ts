import { execFile, spawn, type ChildProcessWithoutNullStreams } from 'node:child_process';
import { promises as fs } from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { promisify } from 'node:util';
import { ensureSimCardPopulated } from './flacFixtureGen.ts';

const execFileAsync = promisify(execFile);

const GCC_BIN = '/usr/bin/gcc';
const WORK_DIR = path.join(os.tmpdir(), 'tempotec-v1-sim');
const SIM_BIN = path.join(WORK_DIR, 'player_sim');
const SIM_CARD_DIR = path.join(WORK_DIR, 'card');
const SIM_STATE_DIR = path.join(WORK_DIR, 'state');
const SIM_FRAME_PATH = path.join(WORK_DIR, 'frame.raw');

const PLAYER_CORE_SRCS = [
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
  'player/src/tools_ui.c',
  'link/link.c',
  'player/src/ui.c',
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
    this.startingPromise = this.rebuildAndStart(false).finally(() => {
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

  public async rebuildAndStart(wipeState: boolean): Promise<SimState> {
    await this.stop();
    this.status.building = true;

    const cwd = process.cwd();
    await fs.mkdir(WORK_DIR, { recursive: true });
    await ensureSimCardPopulated(SIM_CARD_DIR);
    if (wipeState) {
      await fs.rm(SIM_STATE_DIR, { recursive: true, force: true }).catch(() => {});
    }
    await fs.mkdir(SIM_STATE_DIR, { recursive: true });

    const startedAt = Date.now();
    const args = [
      '-O2',
      '-Wall',
      '-Wextra',
      '-std=gnu99',
      '-Iplayer/src',
      '-Iplayer/third_party',
      '-Ilink',
      '-D_FILE_OFFSET_BITS=64',
      'tools/player_sim.c',
      ...PLAYER_CORE_SRCS,
      '-o',
      SIM_BIN,
      '-lm',
      '-lpthread',
    ];

    try {
      const { stdout, stderr } = await execFileAsync(GCC_BIN, args, {
        cwd,
        timeout: 25000,
        maxBuffer: 4 * 1024 * 1024,
        env: { PATH: '/usr/bin:/bin', LC_ALL: 'C' },
      });
      this.status.buildOk = true;
      this.status.buildDurationMs = Date.now() - startedAt;
      this.status.buildLog = (stderr || stdout || 'Compiled player/src/*.c cleanly (0 errors).').trim();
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
}

export const playerSim = new PlayerSimManager();
