import express from 'express';
import { execFile } from 'node:child_process';
import { promises as fs } from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { promisify } from 'node:util';
import { playerSim, VALID_SIM_ACTIONS, VALID_UAC2_RATES } from './tools/simManager.ts';

const execFileAsync = promisify(execFile);

const PORT = Number(process.env.PORT) || 3000;
const IS_PROD = process.env.NODE_ENV === 'production';

const GCC_BIN = '/usr/bin/gcc';
const SIZE_BIN = '/usr/bin/size';
const OBJDUMP_BIN = '/usr/bin/objdump';

const SAFE_ENV: NodeJS.ProcessEnv = {
  PATH: '/usr/bin:/bin',
  LC_ALL: 'C',
};

const FILENAME_RE = /^[a-zA-Z0-9_]+\.[ch]$/;
const UNSAFE_INCLUDE_RE = /^\s*#\s*(?:include|include_next|embed)\s*["<]\s*(?:\/|\\|.*\.\.)/m;
const MAX_FILES = 16;
const MAX_FILE_BYTES = 256 * 1024;

interface CompileDiagnostic {
  file: string;
  line: number;
  column: number;
  severity: 'error' | 'warning' | 'note';
  message: string;
}

interface ElfSectionSize {
  file: string;
  text: number;
  data: number;
  bss: number;
  total: number;
}

interface ExecOutput {
  exitCode: number;
  stdout: string;
  stderr: string;
}

async function runTool(
  bin: string,
  args: string[],
  cwd: string,
  timeoutMs = 8000,
): Promise<ExecOutput> {
  try {
    const { stdout, stderr } = await execFileAsync(bin, args, {
      cwd,
      timeout: timeoutMs,
      maxBuffer: 2 * 1024 * 1024,
      env: SAFE_ENV,
      windowsHide: true,
    });
    return { exitCode: 0, stdout: String(stdout), stderr: String(stderr) };
  } catch (err: unknown) {
    const e = err as {
      code?: number | string;
      killed?: boolean;
      stdout?: string;
      stderr?: string;
      message?: string;
    };
    const exitCode = typeof e.code === 'number' ? e.code : 1;
    const stderr = e.killed
      ? `Compiler timed out after ${timeoutMs}ms`
      : String(e.stderr || e.message || 'Execution failed');
    return {
      exitCode,
      stdout: String(e.stdout || ''),
      stderr,
    };
  }
}

function parseGccDiagnostics(stderr: string): CompileDiagnostic[] {
  const diagnostics: CompileDiagnostic[] = [];
  const lines = stderr.split(/\r?\n/);
  const re = /^([a-zA-Z0-9_]+\.[ch]):(\d+):(\d+):\s+(fatal error|error|warning|note):\s+(.+)$/;
  for (const line of lines) {
    const match = re.exec(line.trim());
    if (!match) continue;
    const rawSeverity = match[4];
    const severity: CompileDiagnostic['severity'] =
      rawSeverity === 'warning'
        ? 'warning'
        : rawSeverity === 'note'
          ? 'note'
          : 'error';
    diagnostics.push({
      file: match[1],
      line: Number(match[2]),
      column: Number(match[3]),
      severity,
      message: match[5],
    });
  }
  return diagnostics;
}

function parseSizeOutput(stdout: string): ElfSectionSize[] {
  const rows: ElfSectionSize[] = [];
  const lines = stdout.split(/\r?\n/).slice(1);
  for (const line of lines) {
    const trimmed = line.trim();
    if (!trimmed) continue;
    const parts = trimmed.split(/\s+/);
    if (parts.length < 6) continue;
    const text = Number(parts[0]);
    const data = Number(parts[1]);
    const bss = Number(parts[2]);
    const total = Number(parts[3]);
    const file = parts.slice(5).join(' ');
    if (Number.isFinite(text) && Number.isFinite(data) && Number.isFinite(bss)) {
      rows.push({ file, text, data, bss, total });
    }
  }
  return rows;
}

async function getToolchainInfo() {
  const gccVer = await runTool(GCC_BIN, ['--version'], os.tmpdir(), 3000);
  const firstLine = gccVer.stdout.split(/\r?\n/)[0] || 'gcc (unavailable)';
  return {
    compiler: firstLine,
    hostArch: process.arch,
    platform: process.platform,
    standards: ['gnu99', 'c99', 'c11'],
    optLevels: ['O0', 'O2', 'Os'],
    mipsTarget:
      'mipsel-rockbox-linux-gnu-gcc -O2 -Wall -Wextra -std=gnu99 -DPLAYER_DEVICE -DPLAYER_ALSA -D_FILE_OFFSET_BITS=64',
    targetSpecs: {
      soc: 'Ingenic X1600 · MIPS32r2 o32 (little-endian)',
      os: 'Buildroot Linux 4.4.94 · glibc 2.22 max',
      memory: '64 MB configured · 56,936 kB Linux · ~27.1 MiB free',
      flash: 'mtd2 rootfs SquashFS (RO) · mtd6 /usr/data UBIFS (RW)',
      display: 'ST7789 240×320 RGB565 · 8080 8-bit (/dev/fb0, 240×640)',
      audio: 'Dual CS43131 (0x30/0x33, /dev/i2c-3) · ALSA sa_sound_hbc3000',
      usb: 'ConfigFS adb_demo (18d1:d002) · MSC V1 U-DISK (22e1:0101) · UAC2 uac_sa',
      input: '6 keys (4 ADC ch0 + GPIO PC31/PC28) · CST8xx /dev/input/event1',
    },
  };
}

const REAL_PLAYER_CHECK_C = `/*
 * player_check.c — Host verification harness for real TempoTec V1 player/src drivers
 * Target device: Ingenic X1600 (MIPS32r2 o32), Linux 4.4.94, glibc 2.22
 *   Display: ST7789 240x320 RGB565 on 8080 8-bit bus (/dev/fb0, 240x640 virtual)
 *   DAC:     Dual CS43131 at 0x30 (L) / 0x33 (R) on /dev/i2c-3
 *   Light:   /sys/class/backlight/backlight_pwm0/brightness (1..101)
 */
#include "backlight.h"
#include "v1_dac.h"
#include "v1_display.h"

#include <stdio.h>

int main(void)
{
    backlight_init();
    backlight_level(64);
    backlight_set(1);

    if (v1_display_open(NULL) != 0)
        return 1;

    uint16_t *back = v1_display_back_buffer();
    back[0] = 0xFEA0u; /* Persona 4 yellow RGB565 accent check */

    v1_disp_rect_t dirty = { 0, 0, V1_DISP_W - 1, 63 };
    v1_dma_desc_t desc;
    if (v1_display_build_dma_desc(&dirty, 1u, &desc) != 0)
        return 2;
    if (v1_display_swap_dma(&dirty) != 0)
        return 3;

    v1_display_stats_t disp_stats;
    v1_display_get_stats(&disp_stats);

    v1_dac_probe_t probe;
    if (v1_dac_probe_dual(&probe) != 0)
        return 4;

    /* Safety contract: keep allow_raw_write = 0 so live kernel codec_cs43198_dual is never touched */
    v1_uac2_state_t uac;
    v1_uac2_init(&uac);
    if (v1_uac2_set_mode(&uac, 1, 0) != 0)
        return 5;
    if (v1_uac2_set_sample_rate(&uac, 384000u, 0) != 0)
        return 6;
    if (v1_uac2_set_hw_volume(&uac, 48u, 0) != 0)
        return 7;
    if (v1_uac2_set_filter(&uac, V1_DAC_FILT_NOS, 0) != 0)
        return 8;
    if (v1_uac2_set_gain(&uac, 1, 0) != 0)
        return 9;
    v1_uac2_tick(&uac, 100u);

    printf("TempoTec V1 real player/src driver check OK\\n");
    printf("  Display: %dx%d RGB565 | swaps=%u partial=%u last_bytes=%u\\n",
           V1_DISP_W, V1_DISP_H,
           (unsigned)disp_stats.swap_count,
           (unsigned)disp_stats.partial_count,
           (unsigned)disp_stats.last_bytes);
    printf("  CS43131: L=0x%02X (%02X%02X%02X) R=0x%02X (%02X%02X%02X)\\n",
           (unsigned)probe.left.addr,
           (unsigned)probe.left.devid[0], (unsigned)probe.left.devid[1], (unsigned)probe.left.devid[2],
           (unsigned)probe.right.addr,
           (unsigned)probe.right.devid[0], (unsigned)probe.right.devid[1], (unsigned)probe.right.devid[2]);
    printf("  UAC2:    %u Hz | vol=%.1f dB | clk=0x%02X sig=0x%02X | packets=%u\\n",
           (unsigned)uac.sample_rate_hz,
           (double)v1_uac2_volume_db_x10(uac.hw_vol_steps) / 10.0,
           (unsigned)uac.last_clk_reg,
           (unsigned)uac.last_sig_reg,
           (unsigned)uac.packet_count);

    v1_display_close();
    backlight_close();
    return 0;
}
`;

async function loadRealPlayerPreset() {
  const playerRoot = path.resolve(process.cwd(), 'player');
  const specs: Array<{
    name: string;
    relPath: string;
    language: 'c' | 'h' | 'makefile';
    description: string;
  }> = [
    {
      name: 'v1_dac.h',
      relPath: 'src/v1_dac.h',
      language: 'h',
      description: 'Dual CS43131 I2C + UAC2 ABI (player/src)',
    },
    {
      name: 'v1_dac.c',
      relPath: 'src/v1_dac.c',
      language: 'c',
      description: 'Dual CS43131 + UAC2 driver (player/src)',
    },
    {
      name: 'v1_display.h',
      relPath: 'src/v1_display.h',
      language: 'h',
      description: 'ST7789 8080/fb0 display ABI (player/src)',
    },
    {
      name: 'v1_display.c',
      relPath: 'src/v1_display.c',
      language: 'c',
      description: 'ST7789 ping-pong fb0 driver (player/src)',
    },
    {
      name: 'backlight.h',
      relPath: 'src/backlight.h',
      language: 'h',
      description: 'PWM backlight sysfs ABI (player/src)',
    },
    {
      name: 'backlight.c',
      relPath: 'src/backlight.c',
      language: 'c',
      description: 'PWM backlight_pwm0 driver (player/src)',
    },
    {
      name: 'Makefile',
      relPath: 'Makefile',
      language: 'makefile',
      description: 'Real player/Makefile (host + Colima MIPS32r2)',
    },
  ];

  const loaded = await Promise.all(
    specs.map(async (spec) => ({
      name: spec.name,
      language: spec.language,
      description: spec.description,
      content: await fs.readFile(path.join(playerRoot, spec.relPath), 'utf8'),
    })),
  );

  return {
    id: 'real-player-src',
    label: 'Real V1 Player Drivers (player/src)',
    description:
      'Live sources from player/src/ (v1_dac, v1_display, backlight) + player/Makefile with host self-check',
    files: [
      {
        name: 'player_check.c',
        language: 'c' as const,
        description: 'Host check harness exercising real player/src drivers',
        content: REAL_PLAYER_CHECK_C,
      },
      ...loaded,
    ],
  };
}

async function startServer() {
  const app = express();
  app.disable('x-powered-by');
  app.use(express.json({ limit: '2mb' }));

  app.get('/api/toolchain', async (_req, res) => {
    try {
      const info = await getToolchainInfo();
      res.json(info);
    } catch {
      res.status(500).json({ error: 'Failed to inspect GCC toolchain' });
    }
  });

  app.get('/api/player-sources', async (_req, res) => {
    try {
      const preset = await loadRealPlayerPreset();
      res.setHeader('Cache-Control', 'no-store');
      res.json(preset);
    } catch {
      res.status(500).json({ error: 'Failed to read real player/src driver sources' });
    }
  });

  app.get('/api/sim/status', async (_req, res) => {
    try {
      const st = await playerSim.ensureStarted();
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to start V1 C player simulator' });
    }
  });

  app.get('/api/sim/frame', async (_req, res) => {
    try {
      const st = await playerSim.ensureStarted();
      const buf = await playerSim.getFrameBuffer();
      if (!buf) {
        res.status(503).json({ error: 'Framebuffer not ready yet' });
        return;
      }
      res.setHeader('Content-Type', 'application/octet-stream');
      res.setHeader('Cache-Control', 'no-store');
      res.setHeader('X-Frame-Seq', String(st.frame));
      res.send(buf);
    } catch {
      res.status(500).json({ error: 'Failed to read framebuffer' });
    }
  });

  app.post('/api/sim/key', async (req, res) => {
    const body = req.body as { action?: unknown; repeat?: unknown };
    if (!body || typeof body.action !== 'string' || !VALID_SIM_ACTIONS.has(body.action)) {
      res.status(400).json({ error: 'Invalid key action' });
      return;
    }
    const repeat = typeof body.repeat === 'number' && Number.isFinite(body.repeat) ? body.repeat : 0;
    try {
      const st = await playerSim.sendKey(body.action, repeat);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to send key to V1 simulator' });
    }
  });

  app.post('/api/sim/rebuild', async (_req, res) => {
    try {
      const st = await playerSim.rebuildAndStart(false, true);
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to rebuild V1 C player' });
    }
  });

  app.post('/api/sim/reset', async (_req, res) => {
    try {
      const st = await playerSim.rebuildAndStart(true, false);
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to reset V1 C player state' });
    }
  });

  app.post('/api/sim/splash', async (_req, res) => {
    try {
      const st = await playerSim.toggleSplash();
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to toggle startup screen' });
    }
  });

  app.post('/api/sim/charge', async (req, res) => {
    const body = req.body as { charging?: unknown } | undefined;
    const explicit = typeof body?.charging === 'boolean' ? body.charging : undefined;
    try {
      const st = await playerSim.toggleCharging(explicit);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to toggle charging indicator' });
    }
  });

  app.post('/api/sim/dac', async (req, res) => {
    const body = req.body as {
      open?: unknown;
      stream?: unknown;
      toggle?: unknown;
      rate?: unknown;
      volSteps?: unknown;
      filter?: unknown;
      gain?: unknown;
    } | undefined;

    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid USB DAC control payload' });
      return;
    }

    const opts: {
      open?: boolean;
      stream?: boolean;
      toggle?: boolean;
      rate?: number;
      volSteps?: number;
      filter?: number;
      gain?: number;
    } = {};

    if (typeof body.open === 'boolean') opts.open = body.open;
    if (typeof body.stream === 'boolean') opts.stream = body.stream;
    if (typeof body.toggle === 'boolean') opts.toggle = body.toggle;

    if (body.rate !== undefined) {
      if (typeof body.rate !== 'number' || !VALID_UAC2_RATES.has(body.rate)) {
        res.status(400).json({ error: 'Unsupported PCM sample rate (expected 44.1kHz-384kHz)' });
        return;
      }
      opts.rate = body.rate;
    }

    if (body.volSteps !== undefined) {
      if (
        typeof body.volSteps !== 'number' ||
        !Number.isInteger(body.volSteps) ||
        body.volSteps < 0 ||
        body.volSteps > 192
      ) {
        res.status(400).json({ error: 'CS43131 hardware volume steps must be an integer 0..192' });
        return;
      }
      opts.volSteps = body.volSteps;
    }

    if (body.filter !== undefined) {
      if (body.filter !== 0 && body.filter !== 1 && body.filter !== 2) {
        res.status(400).json({ error: 'Invalid CS43131 filter index (expected 0..2)' });
        return;
      }
      opts.filter = body.filter;
    }

    if (body.gain !== undefined) {
      if (body.gain !== 0 && body.gain !== 1) {
        res.status(400).json({ error: 'Invalid amp gain value (expected 0 or 1)' });
        return;
      }
      opts.gain = body.gain;
    }

    try {
      const st = await playerSim.dacControl(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to update USB DAC state' });
    }
  });

  app.post('/api/sim/usb', async (req, res) => {
    const body = req.body as { action?: unknown; readOnly?: unknown } | undefined;
    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid USB storage control payload' });
      return;
    }

    const opts: { action?: 'connect' | 'eject' | 'toggle'; readOnly?: boolean } = {};
    if (body.action !== undefined) {
      if (body.action !== 'connect' && body.action !== 'eject' && body.action !== 'toggle') {
        res.status(400).json({ error: 'Invalid USB storage action (expected connect, eject, or toggle)' });
        return;
      }
      opts.action = body.action;
    }
    if (body.readOnly !== undefined) {
      if (typeof body.readOnly !== 'boolean') {
        res.status(400).json({ error: 'readOnly must be a boolean' });
        return;
      }
      opts.readOnly = body.readOnly;
    }

    try {
      const st = await playerSim.usbControl(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to update USB mass storage state' });
    }
  });

  const VALID_TOOLS = new Set([
    'modem',
    'ir',
    'siggen',
    'vault',
    'hex',
    'autoeq',
    'cue',
    'netdiag',
    'iso',
    'wifiradar',
    'serial',
  ]);

  app.post('/api/sim/tool', async (req, res) => {
    const body = req.body as { tool?: unknown } | undefined;
    if (!body || typeof body.tool !== 'string' || !VALID_TOOLS.has(body.tool)) {
      res.status(400).json({ error: 'Invalid tool name' });
      return;
    }
    try {
      const st = await playerSim.openTool(
        body.tool as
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
      );
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to open V1 hardware tool screen' });
    }
  });

  app.post('/api/sim/ir', async (req, res) => {
    const body = req.body as {
      open?: unknown;
      category?: unknown;
      preset?: unknown;
      rate?: unknown;
      blast?: unknown;
      sweep?: unknown;
      sweepCategory?: unknown;
      reload?: unknown;
    } | undefined;
    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid IR Blaster control payload' });
      return;
    }
    const opts: {
      open?: boolean;
      category?: number;
      preset?: number;
      rate?: number;
      blast?: boolean;
      sweep?: boolean;
      sweepCategory?: number;
      reload?: boolean;
    } = {};
    if (typeof body.open === 'boolean') opts.open = body.open;
    if (typeof body.blast === 'boolean') opts.blast = body.blast;
    if (typeof body.sweep === 'boolean') opts.sweep = body.sweep;
    if (typeof body.reload === 'boolean') opts.reload = body.reload;
    if (body.category !== undefined) {
      if (typeof body.category !== 'number' || !Number.isInteger(body.category) || body.category < 0 || body.category > 2) {
        res.status(400).json({ error: 'IR category must be 0 (All), 1 (TV), or 2 (Projector)' });
        return;
      }
      opts.category = body.category;
    }
    if (body.sweepCategory !== undefined) {
      if (typeof body.sweepCategory !== 'number' || !Number.isInteger(body.sweepCategory) || body.sweepCategory < 0 || body.sweepCategory > 2) {
        res.status(400).json({ error: 'IR sweepCategory must be 0, 1, or 2' });
        return;
      }
      opts.sweepCategory = body.sweepCategory;
    }
    if (body.preset !== undefined) {
      if (typeof body.preset !== 'number' || !Number.isInteger(body.preset) || body.preset < 0 || body.preset > 55) {
        res.status(400).json({ error: 'IR preset index must be an integer 0..55' });
        return;
      }
      opts.preset = body.preset;
    }
    if (body.rate !== undefined) {
      if (body.rate !== 48000 && body.rate !== 96000) {
        res.status(400).json({ error: 'IR carrier PCM rate must be 48000 or 96000 Hz' });
        return;
      }
      opts.rate = body.rate;
    }
    try {
      const st = await playerSim.irControl(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to control Audio-to-IR Blaster' });
    }
  });

  app.post('/api/sim/siggen', async (req, res) => {
    const body = req.body as {
      open?: unknown;
      wave?: unknown;
      freq?: unknown;
      invert?: unknown;
      level?: unknown;
      burst?: unknown;
      continuous?: unknown;
      toggle?: unknown;
    } | undefined;
    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid SigGen payload' });
      return;
    }
    const opts: {
      open?: boolean;
      wave?: number;
      freq?: number;
      invert?: number;
      level?: number;
      burst?: boolean;
      continuous?: boolean;
      toggle?: boolean;
    } = {};
    if (typeof body.open === 'boolean') opts.open = body.open;
    if (typeof body.invert === 'boolean') {
      opts.invert = body.invert ? 1 : 0;
    } else if (body.invert !== undefined) {
      if (typeof body.invert !== 'number' || !Number.isInteger(body.invert) || body.invert < 0 || body.invert > 3) {
        res.status(400).json({ error: 'SigGen channel mode must be 0..3' });
        return;
      }
      opts.invert = body.invert;
    }
    if (typeof body.burst === 'boolean') opts.burst = body.burst;
    if (typeof body.continuous === 'boolean') opts.continuous = body.continuous;
    if (typeof body.toggle === 'boolean') opts.toggle = body.toggle;
    if (body.wave !== undefined) {
      if (typeof body.wave !== 'number' || !Number.isInteger(body.wave) || body.wave < 0 || body.wave > 3) {
        res.status(400).json({ error: 'SigGen wave must be 0..3' });
        return;
      }
      opts.wave = body.wave;
    }
    if (body.freq !== undefined) {
      if (typeof body.freq !== 'number' || !Number.isFinite(body.freq) || body.freq < 20 || body.freq > 20000) {
        res.status(400).json({ error: 'SigGen frequency must be 20..20000 Hz' });
        return;
      }
      opts.freq = Math.round(body.freq);
    }
    if (body.level !== undefined) {
      if (typeof body.level !== 'number' || !Number.isInteger(body.level) || body.level < 0 || body.level > 2) {
        res.status(400).json({ error: 'SigGen level must be 0..2' });
        return;
      }
      opts.level = body.level;
    }
    try {
      const st = await playerSim.siggenControl(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to control SigGen' });
    }
  });

  app.post('/api/sim/vault', async (req, res) => {
    const body = req.body as { open?: unknown; index?: unknown; qr?: unknown } | undefined;
    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid Vault payload' });
      return;
    }
    const opts: { open?: boolean; index?: number; qr?: boolean } = {};
    if (typeof body.open === 'boolean') opts.open = body.open;
    if (typeof body.qr === 'boolean') opts.qr = body.qr;
    if (body.index !== undefined) {
      if (typeof body.index !== 'number' || !Number.isInteger(body.index) || body.index < 0 || body.index > 15) {
        res.status(400).json({ error: 'Vault index must be 0..15' });
        return;
      }
      opts.index = body.index;
    }
    try {
      const st = await playerSim.vaultControl(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to control 2FA Vault' });
    }
  });

  app.post('/api/sim/hex', async (req, res) => {
    const body = req.body as {
      open?: unknown;
      index?: unknown;
      offset?: unknown;
      hash?: unknown;
    } | undefined;
    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid Hex Viewer payload' });
      return;
    }
    const opts: { open?: boolean; index?: number; offset?: number; hash?: boolean } = {};
    if (typeof body.open === 'boolean') opts.open = body.open;
    if (typeof body.hash === 'boolean') opts.hash = body.hash;
    if (body.index !== undefined) {
      if (typeof body.index !== 'number' || !Number.isInteger(body.index) || body.index < 0 || body.index > 63) {
        res.status(400).json({ error: 'Hex file index must be 0..63' });
        return;
      }
      opts.index = body.index;
    }
    if (body.offset !== undefined) {
      if (typeof body.offset !== 'number' || !Number.isInteger(body.offset) || body.offset < 0 || body.offset > 16777216) {
        res.status(400).json({ error: 'Hex offset must be 0..16777216' });
        return;
      }
      opts.offset = body.offset;
    }
    try {
      const st = await playerSim.hexControl(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to control Hex Viewer' });
    }
  });

  // Strict allowlist of safe diagnostic probe targets (prevents arbitrary SSRF / metadata probing)
  const NETDIAG_TARGET_MAP: Record<string, string> = {
    localhost: '127.0.0.1',
    'cloudflare-dns': '1.1.1.1',
    'google-dns': '8.8.8.8',
    'quad9-dns': '9.9.9.9',
  };

  app.post('/api/sim/netdiag', async (req, res) => {
    const body = req.body as {
      open?: unknown;
      refresh?: unknown;
      view?: unknown;
      action?: unknown;
      target?: unknown;
      port?: unknown;
      exportCard?: unknown;
    } | undefined;
    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid Net Diag payload' });
      return;
    }
    const opts: {
      open?: boolean;
      refresh?: boolean;
      view?: number;
      pingHost?: string;
      tcpHost?: string;
      tcpPort?: number;
      exportCard?: boolean;
    } = {};
    if (typeof body.open === 'boolean') opts.open = body.open;
    if (typeof body.refresh === 'boolean') opts.refresh = body.refresh;
    if (typeof body.exportCard === 'boolean') opts.exportCard = body.exportCard;
    if (body.view !== undefined) {
      if (typeof body.view !== 'number' || !Number.isInteger(body.view) || body.view < 0 || body.view > 2) {
        res.status(400).json({ error: 'Net Diag view must be 0, 1, or 2' });
        return;
      }
      opts.view = body.view;
    }
    if (body.action === 'ping' || body.action === 'tcp') {
      const targetKey = typeof body.target === 'string' ? body.target : 'localhost';
      let resolvedHost: string | null = null;
      if (targetKey === 'gateway') {
        const gw = playerSim.getStatus().net_default_gw || '';
        const isSafeIpv4 =
          /^\d{1,3}(\.\d{1,3}){3}$/.test(gw) &&
          !gw.startsWith('169.254.');
        resolvedHost = isSafeIpv4 ? gw : '127.0.0.1';
      } else if (Object.prototype.hasOwnProperty.call(NETDIAG_TARGET_MAP, targetKey)) {
        resolvedHost = NETDIAG_TARGET_MAP[targetKey];
      }
      if (!resolvedHost) {
        res.status(400).json({ error: 'Target must be one of: gateway, localhost, cloudflare-dns, google-dns, quad9-dns' });
        return;
      }
      if (body.action === 'ping') {
        opts.pingHost = resolvedHost;
      } else {
        const portNum = body.port === undefined ? (resolvedHost === '127.0.0.1' ? 3000 : 443) : body.port;
        if (typeof portNum !== 'number' || !Number.isInteger(portNum) || portNum < 1 || portNum > 65535) {
          res.status(400).json({ error: 'TCP port must be an integer 1..65535' });
          return;
        }
        opts.tcpHost = resolvedHost;
        opts.tcpPort = portNum;
      }
    }
    try {
      const st = await playerSim.netdiagControl(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to run Pocket Net Diagnostics' });
    }
  });

  app.post('/api/sim/iso', async (req, res) => {
    const body = req.body as {
      open?: unknown;
      reload?: unknown;
      select?: unknown;
      mount?: unknown;
      eject?: unknown;
    } | undefined;
    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid Rescue ISO payload' });
      return;
    }
    const opts: {
      open?: boolean;
      reload?: boolean;
      select?: number;
      mount?: number;
      eject?: boolean;
    } = {};
    if (typeof body.open === 'boolean') opts.open = body.open;
    if (typeof body.reload === 'boolean') opts.reload = body.reload;
    if (typeof body.eject === 'boolean') opts.eject = body.eject;
    if (body.select !== undefined) {
      if (typeof body.select !== 'number' || !Number.isInteger(body.select) || body.select < 0 || body.select > 15) {
        res.status(400).json({ error: 'ISO select index must be 0..15' });
        return;
      }
      opts.select = body.select;
    }
    if (body.mount !== undefined) {
      if (typeof body.mount !== 'number' || !Number.isInteger(body.mount) || body.mount < 0 || body.mount > 15) {
        res.status(400).json({ error: 'ISO mount index must be 0..15' });
        return;
      }
      opts.mount = body.mount;
    }
    try {
      const st = await playerSim.isoControl(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to control Read-Only Rescue ISO mount' });
    }
  });

  app.post('/api/sim/wifi-radar', async (req, res) => {
    const body = req.body as {
      open?: unknown;
      scan?: unknown;
      exportCsv?: unknown;
      selectCh?: unknown;
    } | undefined;
    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid Wi-Fi Radar payload' });
      return;
    }
    const opts: {
      open?: boolean;
      scan?: boolean;
      exportCsv?: boolean;
      selectCh?: number;
    } = {};
    if (typeof body.open === 'boolean') opts.open = body.open;
    if (typeof body.scan === 'boolean') opts.scan = body.scan;
    if (typeof body.exportCsv === 'boolean') opts.exportCsv = body.exportCsv;
    if (body.selectCh !== undefined) {
      if (
        typeof body.selectCh !== 'number' ||
        !Number.isInteger(body.selectCh) ||
        body.selectCh < 0 ||
        body.selectCh > 13
      ) {
        res.status(400).json({ error: 'selectCh must be an integer 0..13' });
        return;
      }
      opts.selectCh = body.selectCh;
    }
    try {
      const st = await playerSim.wifiRadarControl(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to control Wi-Fi Channel Radar' });
    }
  });

  app.get('/api/sim/wifi-csv', async (req, res) => {
    try {
      const data = await playerSim.readWifiCsv();
      res.setHeader('Cache-Control', 'no-store');
      res.setHeader('X-Content-Type-Options', 'nosniff');
      if (req.query.download === '1') {
        if (!data.exists) {
          res.status(404).json({ error: 'No wifi_bssids.csv logged yet' });
          return;
        }
        res.setHeader('Content-Type', 'text/csv; charset=utf-8');
        res.setHeader('Content-Disposition', 'attachment; filename="wifi_bssids.csv"');
        res.send(data.csv);
        return;
      }
      res.json({ ...data, filename: 'wifi_bssids.csv' });
    } catch {
      res.status(500).json({ error: 'Failed to read BSSID CSV log' });
    }
  });

  app.post('/api/sim/audio-tools', async (req, res) => {
    const body = req.body as {
      rgMode?: unknown;
      openAutoEq?: unknown;
      applyAutoEq?: unknown;
      openCue?: unknown;
      playCueTrack?: unknown;
      speedPct?: unknown;
      bookmarkAction?: unknown;
      bookmarkIdx?: unknown;
    } | undefined;
    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid audio tools payload' });
      return;
    }
    const opts: {
      rgMode?: number;
      openAutoEq?: boolean;
      applyAutoEq?: number;
      openCue?: boolean;
      playCueTrack?: number;
      speedPct?: number;
      bookmarkAction?: 'save' | 'jump' | 'clear';
      bookmarkIdx?: number;
    } = {};
    if (body.rgMode !== undefined) {
      if (typeof body.rgMode !== 'number' || !Number.isInteger(body.rgMode) || body.rgMode < 0 || body.rgMode > 2) {
        res.status(400).json({ error: 'rgMode must be 0 (Off), 1 (Track), or 2 (Album)' });
        return;
      }
      opts.rgMode = body.rgMode;
    }
    if (typeof body.openAutoEq === 'boolean') opts.openAutoEq = body.openAutoEq;
    if (body.applyAutoEq !== undefined) {
      if (typeof body.applyAutoEq !== 'number' || !Number.isInteger(body.applyAutoEq) || body.applyAutoEq < -1 || body.applyAutoEq > 31) {
        res.status(400).json({ error: 'applyAutoEq must be -1..31' });
        return;
      }
      opts.applyAutoEq = body.applyAutoEq;
    }
    if (typeof body.openCue === 'boolean') opts.openCue = body.openCue;
    if (body.playCueTrack !== undefined) {
      if (typeof body.playCueTrack !== 'number' || !Number.isInteger(body.playCueTrack) || body.playCueTrack < 0 || body.playCueTrack > 98) {
        res.status(400).json({ error: 'playCueTrack must be 0..98' });
        return;
      }
      opts.playCueTrack = body.playCueTrack;
    }
    if (body.speedPct !== undefined) {
      if (body.speedPct !== 75 && body.speedPct !== 100 && body.speedPct !== 125) {
        res.status(400).json({ error: 'speedPct must be 75, 100, or 125' });
        return;
      }
      opts.speedPct = body.speedPct;
    }
    if (body.bookmarkAction !== undefined) {
      if (body.bookmarkAction !== 'save' && body.bookmarkAction !== 'jump' && body.bookmarkAction !== 'clear') {
        res.status(400).json({ error: 'bookmarkAction must be save, jump, or clear' });
        return;
      }
      opts.bookmarkAction = body.bookmarkAction;
      if (body.bookmarkAction === 'jump' || body.bookmarkAction === 'clear') {
        if (
          typeof body.bookmarkIdx !== 'number' ||
          !Number.isInteger(body.bookmarkIdx) ||
          body.bookmarkIdx < 0 ||
          body.bookmarkIdx > 31
        ) {
          res.status(400).json({ error: 'bookmarkIdx must be an integer 0..31' });
          return;
        }
        opts.bookmarkIdx = body.bookmarkIdx;
      }
    }
    try {
      const st = await playerSim.audioToolsControl(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to control Audio Lab tools' });
    }
  });

  const VALID_SERIAL_BAUDS = new Set([9600, 57600, 115200, 921600]);
  app.post('/api/sim/serial', async (req, res) => {
    const body = req.body as {
      open?: unknown;
      baud?: unknown;
      beacon?: unknown;
      frozen?: unknown;
      clear?: unknown;
    } | undefined;
    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid USB-Serial payload' });
      return;
    }
    const opts: {
      open?: boolean;
      baud?: number;
      beacon?: boolean;
      frozen?: boolean;
      clear?: boolean;
    } = {};
    if (typeof body.open === 'boolean') opts.open = body.open;
    if (typeof body.beacon === 'boolean') opts.beacon = body.beacon;
    if (typeof body.frozen === 'boolean') opts.frozen = body.frozen;
    if (typeof body.clear === 'boolean') opts.clear = body.clear;
    if (body.baud !== undefined) {
      if (typeof body.baud !== 'number' || !VALID_SERIAL_BAUDS.has(body.baud)) {
        res.status(400).json({ error: 'baud must be one of 9600, 57600, 115200, or 921600' });
        return;
      }
      opts.baud = body.baud;
    }
    try {
      const st = await playerSim.serialControl(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to control USB-Serial console' });
    }
  });

  const VALID_BEAT_JUMPS = new Set([-5000, -1000, 1000, 5000]);
  const VALID_SLEEP_MODES = new Set([0, 15, 30, 60, -1]);
  app.post('/api/sim/playback-tools', async (req, res) => {
    const body = req.body as {
      abAction?: unknown;
      beatJumpMs?: unknown;
      sleepMode?: unknown;
      lyricsJumpIdx?: unknown;
      nowView?: unknown;
      smartOpen?: unknown;
      smartPlay?: unknown;
    } | undefined;
    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid playback tools payload' });
      return;
    }
    const opts: {
      abAction?: 'set_a' | 'set_b' | 'clear';
      beatJumpMs?: number;
      sleepMode?: number;
      lyricsJumpIdx?: number;
      nowView?: number;
      smartOpen?: number;
      smartPlay?: number;
    } = {};
    if (body.abAction !== undefined) {
      if (body.abAction !== 'set_a' && body.abAction !== 'set_b' && body.abAction !== 'clear') {
        res.status(400).json({ error: 'abAction must be set_a, set_b, or clear' });
        return;
      }
      opts.abAction = body.abAction;
    }
    if (body.beatJumpMs !== undefined) {
      if (typeof body.beatJumpMs !== 'number' || !VALID_BEAT_JUMPS.has(body.beatJumpMs)) {
        res.status(400).json({ error: 'beatJumpMs must be -5000, -1000, 1000, or 5000' });
        return;
      }
      opts.beatJumpMs = body.beatJumpMs;
    }
    if (body.sleepMode !== undefined) {
      if (typeof body.sleepMode !== 'number' || !VALID_SLEEP_MODES.has(body.sleepMode)) {
        res.status(400).json({ error: 'sleepMode must be 0, 15, 30, 60, or -1 (end of track)' });
        return;
      }
      opts.sleepMode = body.sleepMode;
    }
    if (body.nowView !== undefined) {
      if (typeof body.nowView !== 'number' || !Number.isInteger(body.nowView) || body.nowView < 0 || body.nowView > 3) {
        res.status(400).json({ error: 'nowView must be 0..3' });
        return;
      }
      opts.nowView = body.nowView;
    }
    if (body.lyricsJumpIdx !== undefined) {
      if (
        typeof body.lyricsJumpIdx !== 'number' ||
        !Number.isInteger(body.lyricsJumpIdx) ||
        body.lyricsJumpIdx < 0 ||
        body.lyricsJumpIdx > 511
      ) {
        res.status(400).json({ error: 'lyricsJumpIdx must be an integer 0..511' });
        return;
      }
      opts.lyricsJumpIdx = body.lyricsJumpIdx;
    }
    if (body.smartOpen !== undefined) {
      if (typeof body.smartOpen !== 'number' || !Number.isInteger(body.smartOpen) || body.smartOpen < 0 || body.smartOpen > 2) {
        res.status(400).json({ error: 'smartOpen must be 0, 1, or 2' });
        return;
      }
      opts.smartOpen = body.smartOpen;
    }
    if (body.smartPlay !== undefined) {
      if (typeof body.smartPlay !== 'number' || !Number.isInteger(body.smartPlay) || body.smartPlay < 0 || body.smartPlay > 2) {
        res.status(400).json({ error: 'smartPlay must be 0, 1, or 2' });
        return;
      }
      opts.smartPlay = body.smartPlay;
    }
    try {
      const st = await playerSim.playbackToolsControl(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to update playback tools' });
    }
  });

  app.get('/api/sim/autoeq-profiles', async (_req, res) => {
    try {
      const profiles = await playerSim.listAutoEqProfiles();
      res.setHeader('Cache-Control', 'no-store');
      res.json({ profiles });
    } catch {
      res.status(500).json({ error: 'Failed to list AutoEQ profiles' });
    }
  });

  app.post('/api/sim/identity', async (req, res) => {
    const body = req.body as { deviceName?: unknown; accent?: unknown } | undefined;
    if (!body || typeof body !== 'object') {
      res.status(400).json({ error: 'Invalid identity payload' });
      return;
    }
    const opts: { deviceName?: string; accent?: number } = {};
    if (body.accent !== undefined) {
      if (body.accent !== 0 && body.accent !== 1 && body.accent !== 2) {
        res.status(400).json({ error: 'Invalid OLED accent index (expected 0, 1, or 2)' });
        return;
      }
      opts.accent = body.accent;
    }
    if (body.deviceName !== undefined) {
      if (typeof body.deviceName !== 'string') {
        res.status(400).json({ error: 'deviceName must be a string' });
        return;
      }
      const cleaned = body.deviceName.replace(/[^\x20-\x7e]/g, '').trim().slice(0, 24);
      if (!cleaned) {
        res.status(400).json({ error: 'deviceName must contain at least 1 printable ASCII character' });
        return;
      }
      opts.deviceName = cleaned;
    }
    if (opts.accent === undefined && opts.deviceName === undefined) {
      res.status(400).json({ error: 'Provide deviceName and/or accent' });
      return;
    }
    try {
      const st = await playerSim.setIdentity(opts);
      res.setHeader('Cache-Control', 'no-store');
      res.json(st);
    } catch {
      res.status(500).json({ error: 'Failed to update device identity' });
    }
  });

  app.post('/api/compile', async (req, res) => {
    const body = req.body as {
      files?: Record<string, unknown>;
      std?: unknown;
      optLevel?: unknown;
      strictWarnings?: unknown;
      mode?: unknown;
      asmFile?: unknown;
    };

    if (!body || typeof body !== 'object' || !body.files || typeof body.files !== 'object' || Array.isArray(body.files)) {
      res.status(400).json({ error: 'Request body must include a files map.' });
      return;
    }

    const std = body.std === 'c11' ? 'c11' : body.std === 'c99' ? 'c99' : 'gnu99';
    const optLevel =
      body.optLevel === 'O0' || body.optLevel === 'Os' || body.optLevel === 'O2'
        ? body.optLevel
        : 'O2';
    const strictWarnings = Boolean(body.strictWarnings);
    const mode =
      body.mode === 'compile' || body.mode === 'asm' || body.mode === 'link'
        ? body.mode
        : 'link';

    const rawEntries = Object.entries(body.files);
    if (rawEntries.length === 0 || rawEntries.length > MAX_FILES) {
      res.status(400).json({ error: `Provide between 1 and ${MAX_FILES} C/H source files.` });
      return;
    }

    const validatedFiles: Array<{ name: string; content: string }> = [];
    for (const [name, value] of rawEntries) {
      if (name === 'Makefile') continue;
      if (!FILENAME_RE.test(name)) {
        res.status(400).json({ error: `Invalid filename "${name}". Use alphanumeric/underscore .c or .h files.` });
        return;
      }
      if (typeof value !== 'string') {
        res.status(400).json({ error: `File "${name}" content must be a string.` });
        return;
      }
      if (Buffer.byteLength(value, 'utf8') > MAX_FILE_BYTES) {
        res.status(400).json({ error: `File "${name}" exceeds 256 KiB limit.` });
        return;
      }
      if (UNSAFE_INCLUDE_RE.test(value)) {
        res.status(400).json({
          error: `File "${name}" contains a disallowed relative-parent or absolute #include path.`,
        });
        return;
      }
      validatedFiles.push({ name, content: value });
    }

    const cFiles = validatedFiles.filter((f) => f.name.endsWith('.c')).map((f) => f.name);
    if (cFiles.length === 0) {
      res.status(400).json({ error: 'At least one .c source file is required to compile.' });
      return;
    }

    let tmpDir = '';
    const startedAt = Date.now();
    try {
      tmpDir = await fs.mkdtemp(path.join(os.tmpdir(), 'v1cc-'));

      for (const file of validatedFiles) {
        const resolved = path.resolve(tmpDir, file.name);
        if (!resolved.startsWith(tmpDir + path.sep)) {
          res.status(400).json({ error: 'Path confinement check failed.' });
          return;
        }
        await fs.writeFile(resolved, file.content, 'utf8');
      }

      const commonFlags = [
        `-std=${std}`,
        `-${optLevel}`,
        '-Wall',
        '-Wextra',
        ...(strictWarnings ? ['-Werror', '-Wshadow'] : []),
        '-fno-strict-aliasing',
        '-D_FILE_OFFSET_BITS=64',
        '-I.',
      ];

      let gccArgs: string[] = [];
      let sections: ElfSectionSize[] = [];
      let totalSection: ElfSectionSize | null = null;
      let assembly = '';

      if (mode === 'asm') {
        const requestedAsm = typeof body.asmFile === 'string' && cFiles.includes(body.asmFile)
          ? body.asmFile
          : cFiles[0];
        gccArgs = [...commonFlags, '-S', '-masm=intel', '-fno-asynchronous-unwind-tables', requestedAsm, '-o', 'out.s'];
        const compileRes = await runTool(GCC_BIN, gccArgs, tmpDir);
        const durationMs = Date.now() - startedAt;
        const diagnostics = parseGccDiagnostics(compileRes.stderr);

        if (compileRes.exitCode === 0) {
          assembly = await fs.readFile(path.join(tmpDir, 'out.s'), 'utf8');
        }

        const targetProfile = {
          hostArch: process.arch,
          targetArch: 'MIPS32r2 o32 (Ingenic X1600)',
          targetOs: 'Linux 4.4.94 · glibc 2.22 max',
          defines: ['_FILE_OFFSET_BITS=64'],
          deviceDefines: ['PLAYER_DEVICE', 'PLAYER_ALSA', '_FILE_OFFSET_BITS=64'],
          deviceLibs: ['-lasound', '-lpthread', '-lm'],
        };

        res.json({
          ok: compileRes.exitCode === 0,
          exitCode: compileRes.exitCode,
          durationMs,
          command: `gcc ${gccArgs.join(' ')}`,
          stdout: compileRes.stdout,
          stderr: compileRes.stderr,
          diagnostics,
          sections: [],
          totalSection: null,
          assembly,
          targetProfile,
        });
        return;
      }

      // First compile each .c file to .o so we can inspect per-module ELF section sizes
      const objFiles: string[] = [];
      let combinedStderr = '';
      let combinedStdout = '';
      let failedCode = 0;

      for (const cFile of cFiles) {
        const objName = cFile.replace(/\.c$/, '.o');
        const stepArgs = [...commonFlags, '-c', cFile, '-o', objName];
        const stepRes = await runTool(GCC_BIN, stepArgs, tmpDir);
        if (stepRes.stdout) combinedStdout += stepRes.stdout;
        if (stepRes.stderr) combinedStderr += stepRes.stderr;
        if (stepRes.exitCode !== 0) {
          failedCode = stepRes.exitCode;
        } else {
          objFiles.push(objName);
        }
      }

      let displayCommand = `gcc ${commonFlags.join(' ')} ${cFiles.join(' ')}`;

      if (failedCode === 0 && objFiles.length > 0) {
        const sizeObjRes = await runTool(SIZE_BIN, ['-B', ...objFiles], tmpDir);
        sections = parseSizeOutput(sizeObjRes.stdout);

        if (mode === 'link') {
          const linkArgs = [...objFiles, '-lpthread', '-lm', '-o', 'v1_firmware.elf'];
          displayCommand = `gcc ${commonFlags.join(' ')} ${cFiles.join(' ')} -lpthread -lm -o v1_firmware.elf`;
          const linkRes = await runTool(GCC_BIN, linkArgs, tmpDir);
          if (linkRes.stdout) combinedStdout += linkRes.stdout;
          if (linkRes.stderr) combinedStderr += linkRes.stderr;
          if (linkRes.exitCode !== 0) {
            failedCode = linkRes.exitCode;
          } else {
            const sizeElfRes = await runTool(SIZE_BIN, ['-B', 'v1_firmware.elf'], tmpDir);
            const elfRows = parseSizeOutput(sizeElfRes.stdout);
            totalSection = elfRows[0] || null;

            const disasmRes = await runTool(
              OBJDUMP_BIN,
              ['-d', '-M', 'intel', '--no-show-raw-insn', 'v1_firmware.elf'],
              tmpDir,
            );
            if (disasmRes.exitCode === 0) {
              assembly = disasmRes.stdout.slice(0, 48000);
            }
          }
        } else {
          displayCommand = `gcc ${commonFlags.join(' ')} -c ${cFiles.join(' ')}`;
          const sum = sections.reduce(
            (acc, row) => ({
              file: 'total (.o)',
              text: acc.text + row.text,
              data: acc.data + row.data,
              bss: acc.bss + row.bss,
              total: acc.total + row.total,
            }),
            { file: 'total (.o)', text: 0, data: 0, bss: 0, total: 0 },
          );
          totalSection = sum;
        }
      }

      const durationMs = Date.now() - startedAt;
      const diagnostics = parseGccDiagnostics(combinedStderr);

      res.json({
        ok: failedCode === 0,
        exitCode: failedCode,
        durationMs,
        command: displayCommand,
        stdout: combinedStdout,
        stderr: combinedStderr,
        diagnostics,
        sections,
        totalSection,
        assembly,
        targetProfile: {
          hostArch: process.arch,
          targetArch: 'MIPS32r2 o32 (Ingenic X1600)',
          targetOs: 'Linux 4.4.94 · glibc 2.22 max',
          defines: ['_FILE_OFFSET_BITS=64'],
          deviceDefines: ['PLAYER_DEVICE', 'PLAYER_ALSA', '_FILE_OFFSET_BITS=64'],
          deviceLibs: ['-lasound', '-lpthread', '-lm'],
        },
      });
    } catch {
      res.status(500).json({ error: 'Internal compiler error while running GCC.' });
    } finally {
      if (tmpDir) {
        await fs.rm(tmpDir, { recursive: true, force: true }).catch(() => {});
      }
    }
  });

  if (!IS_PROD) {
    const { createServer: createViteServer } = await import('vite');
    const vite = await createViteServer({
      server: { middlewareMode: true, hmr: false, ws: false },
      appType: 'spa',
    });
    // HMR is disabled behind the preview proxy; serve a WebSocket-free Vite client shim
    // so CSS injection (updateStyle) and React modules work without WebSocket errors.
    app.get('/@vite/client', (_req, res) => {
      res.type('application/javascript; charset=utf-8');
      res.send(`
const sheetsMap = new Map();
export function updateStyle(id, content) {
  let style = sheetsMap.get(id);
  if (!style) {
    style = document.createElement('style');
    style.setAttribute('type', 'text/css');
    style.setAttribute('data-vite-dev-id', id);
    document.head.appendChild(style);
    sheetsMap.set(id, style);
  }
  style.textContent = content;
}
export function removeStyle(id) {
  const style = sheetsMap.get(id);
  if (style) {
    style.remove();
    sheetsMap.delete(id);
  }
}
export function injectQuery(url) { return url; }
export function createHotContext() {
  return {
    data: {},
    accept() {},
    acceptExports() {},
    dispose() {},
    prune() {},
    invalidate() {},
    on() {},
    off() {},
    send() {},
  };
}
export class ErrorOverlay extends HTMLElement {}
`);
    });
    app.use(vite.middlewares);
  } else {
    const distDir = path.resolve(process.cwd(), 'dist');
    app.use(express.static(distDir));
    app.get('*', (_req, res) => {
      res.sendFile(path.join(distDir, 'index.html'));
    });
  }

  app.listen(PORT, '0.0.0.0', () => {
    console.log(`V1 C99 Simulator & Compiler Server listening on http://0.0.0.0:${PORT}`);
    // Pre-build and start the live player/ C simulator in background so the first frame is instant
    void playerSim.ensureStarted();
  });

  process.on('SIGTERM', () => {
    void playerSim.stop().finally(() => process.exit(0));
  });
  process.on('SIGINT', () => {
    void playerSim.stop().finally(() => process.exit(0));
  });
}

startServer();
