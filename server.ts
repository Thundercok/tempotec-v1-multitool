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
    standards: ['c99', 'c11'],
    optLevels: ['O0', 'O2', 'Os'],
    mipsTarget: 'mipsel-linux-gnu-gcc -march=mips32r2 -mtune=xburst -msoft-float -Os -std=c99',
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

    const std = body.std === 'c11' ? 'c11' : 'c99';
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
          const linkArgs = [...objFiles, '-o', 'v1_firmware.elf'];
          displayCommand = `gcc ${commonFlags.join(' ')} ${cFiles.join(' ')} -o v1_firmware.elf`;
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
