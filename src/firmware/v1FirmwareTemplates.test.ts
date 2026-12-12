import { describe, it } from 'node:test';
import assert from 'node:assert/strict';
import { execFile } from 'node:child_process';
import { promises as fs } from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { promisify } from 'node:util';
import { COMPILER_PRESETS } from './v1FirmwareTemplates.ts';

const execFileAsync = promisify(execFile);

describe('TempoTec V1 C99 Firmware Real GCC Compilation', () => {
  it('compiles all TempoTec V1 reference C files with -std=gnu99 -Wall -Wextra -Werror -Wshadow -O2 -D_FILE_OFFSET_BITS=64 and zero warnings', async () => {
    const preset = COMPILER_PRESETS.find((p) => p.id === 'tempotec-v1');
    assert.ok(preset, 'tempotec-v1 preset should exist');

    const tmpDir = await fs.mkdtemp(path.join(os.tmpdir(), 'v1test-'));
    try {
      const cFiles: string[] = [];
      for (const f of preset.files) {
        if (f.name.endsWith('.c') || f.name.endsWith('.h')) {
          await fs.writeFile(path.join(tmpDir, f.name), f.content, 'utf8');
          if (f.name.endsWith('.c')) cFiles.push(f.name);
        }
      }

      const { stderr } = await execFileAsync(
        '/usr/bin/gcc',
        [
          '-std=gnu99',
          '-O2',
          '-Wall',
          '-Wextra',
          '-Werror',
          '-Wshadow',
          '-fno-strict-aliasing',
          '-D_FILE_OFFSET_BITS=64',
          '-I.',
          ...cFiles,
          '-lm',
          '-o',
          'v1_test',
        ],
        { cwd: tmpDir, timeout: 8000 },
      );
      assert.equal(stderr.trim(), '', 'GCC should emit zero warnings');

      const { stdout: sizeOut } = await execFileAsync('/usr/bin/size', ['-B', 'v1_test'], {
        cwd: tmpDir,
      });
      assert.match(sizeOut, /v1_test/);

      const { stdout: runOut } = await execFileAsync(path.join(tmpDir, 'v1_test'), [], {
        cwd: tmpDir,
      });
      assert.match(runOut, /V1 C99 firmware self-check OK/);
      assert.match(runOut, /FB bytes: 153600/);
      assert.match(runOut, /Fav\[7\]: 1/);
      assert.match(runOut, /v1-usbdisk on --detached/);
      assert.match(runOut, /TouchLock: 0/);
      assert.match(runOut, /Keys: 0x3F/);
      assert.match(runOut, /VN glyphs: 2/);
    } finally {
      await fs.rm(tmpDir, { recursive: true, force: true });
    }
  });
});
