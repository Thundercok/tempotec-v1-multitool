import { describe, it } from 'node:test';
import assert from 'node:assert/strict';
import {
  buildMipsCrossCommand,
  buildShellBundle,
  computeStaticRamUsage,
  decodeRgb565ToRgba,
  filterAssemblyOutput,
  formatAsyncFeedback,
  formatAttenDb,
  formatBytes,
  formatDacFilterLabel,
  formatDurationMs,
  formatEngineState,
  formatHexByte,
  formatPcmRateLabel,
  formatScreenLabel,
  formatUsbStorageState,
  groupDiagnosticsByFile,
  resolveMuteToggleSteps,
  resolveUsbGadgetBusState,
  UAC2_PCM_RATES,
} from './workbench';

describe('workbench utilities', () => {
  it('formats byte sizes cleanly', () => {
    assert.equal(formatBytes(512), '512 B');
    assert.equal(formatBytes(153600), '150.0 KiB');
    assert.equal(formatBytes(2 * 1024 * 1024), '2.00 MiB');
    assert.equal(formatBytes(-5), '0 B');
  });

  it('formats playback durations and engine/screen states', () => {
    assert.equal(formatDurationMs(0), '0:00');
    assert.equal(formatDurationMs(65400), '1:05');
    assert.equal(formatEngineState(1), 'Playing');
    assert.equal(formatEngineState(2), 'Paused');
    assert.equal(formatEngineState(0), 'Stopped');
    assert.equal(formatScreenLabel('splash'), 'Startup');
    assert.equal(formatScreenLabel('wifi:pass'), 'Wi-Fi Password');
    assert.equal(formatScreenLabel('home'), 'Home');
    assert.equal(formatScreenLabel('browse'), 'Library');
    assert.equal(formatScreenLabel('tracks'), 'Tracks');
    assert.equal(formatScreenLabel('dac'), 'USB DAC');
  });

  it('formats UAC2 PCM sample rates, CS43131 HW attenuation, and async feedback', () => {
    assert.equal(UAC2_PCM_RATES.length, 8);
    assert.equal(UAC2_PCM_RATES[0], 44100);
    assert.equal(UAC2_PCM_RATES[7], 384000);
    assert.equal(formatPcmRateLabel(44100), '44.1 kHz');
    assert.equal(formatPcmRateLabel(384000), '384 kHz');
    assert.equal(formatPcmRateLabel(176400, true), '176.4k');
    assert.equal(formatPcmRateLabel(96000, true), '96k');
    assert.equal(formatAttenDb(0), '0.0 dB');
    assert.equal(formatAttenDb(48), '-24.0 dB');
    assert.equal(formatAttenDb(192), 'MUTE (-96.0 dB)');
    assert.equal(formatAsyncFeedback(361267), '5.5125');
    assert.equal(formatAsyncFeedback(3145728), '48.0000');
    assert.equal(formatDacFilterLabel(0), 'Fast');
    assert.equal(formatDacFilterLabel(1), 'Slow');
    assert.equal(formatDacFilterLabel(2), 'NOS');
    assert.equal(formatHexByte(0x33), '0x33');
    assert.equal(formatHexByte(0x0c), '0x0C');
    assert.equal(formatHexByte(undefined, 0x02), '0x02');
    assert.equal(resolveMuteToggleSteps(44, 44), 192);
    assert.equal(resolveMuteToggleSteps(192, 44), 44);
    assert.equal(resolveMuteToggleSteps(192, 192), 48);
  });

  it('decodes RGB565 pixels and blanks when backlight is off', () => {
    // Pure white = 0xFFFF (little-endian: 0xFF, 0xFF)
    const src = new Uint8Array([0xff, 0xff, 0x00, 0xf8]); // white, pure red
    const dst = new Uint8ClampedArray(8);
    decodeRgb565ToRgba(src, dst, 1);
    assert.deepEqual(Array.from(dst), [255, 255, 255, 255, 255, 0, 0, 255]);

    const dark = new Uint8ClampedArray(8);
    decodeRgb565ToRgba(src, dark, 0);
    assert.deepEqual(Array.from(dark), [8, 10, 15, 255, 8, 10, 15, 255]);
  });

  it('computes V1 static RAM percentage from ELF sections', () => {
    const usage = computeStaticRamUsage({
      file: 'v1.elf',
      text: 24000,
      data: 4096,
      bss: 153600,
      total: 181696,
    });
    assert.equal(usage.bytes, 157696);
    assert.ok(usage.percent > 0.23 && usage.percent < 0.24);
    assert.ok(usage.availPercent > 0.56 && usage.availPercent < 0.58);
    assert.ok(usage.barWidthPct >= 1.5);
  });

  it('filters assembly output and groups diagnostics by file', () => {
    const asm = 'foo:\n  ret\nbar:\n  nop\n';
    assert.match(filterAssemblyOutput(asm, 'bar'), /bar:/);
    assert.match(filterAssemblyOutput(asm, 'missing'), /No assembly lines matched/);

    const grouped = groupDiagnosticsByFile([
      { file: 'main.c', line: 10, column: 2, severity: 'error', message: 'err' },
      { file: 'main.c', line: 12, column: 1, severity: 'warning', message: 'warn' },
    ]);
    assert.deepEqual(grouped.get('main.c'), { errors: 1, warnings: 1 });
  });

  it('formats USB storage states and resolves consistent single-UDC gadget bus state', () => {
    assert.equal(formatUsbStorageState(0, 0), 'Standby · RW');
    assert.equal(formatUsbStorageState(0, 1), 'Standby · RO');
    assert.equal(formatUsbStorageState(1, 1), 'Connecting (RO)…');
    assert.equal(formatUsbStorageState(2, 1), 'Mounted · RO');
    assert.equal(formatUsbStorageState(2, 0), 'Mounted · RW');
    assert.equal(formatUsbStorageState(3, 0), 'Ejecting…');

    const msc = resolveUsbGadgetBusState({ running: true, usb_state: 2, usb_ro: 1, dac_mode: 0, dac_rate: 44100 });
    assert.equal(msc.mode, 'msc');
    assert.equal(msc.label, 'MSC · V1 U-DISK (RO)');

    const uac = resolveUsbGadgetBusState({ running: true, usb_state: 0, usb_ro: 0, dac_mode: 2, dac_rate: 384000 });
    assert.equal(uac.mode, 'uac2');
    assert.equal(uac.label, 'UAC2 · 384k');

    const adb = resolveUsbGadgetBusState({ running: true, usb_state: 0, usb_ro: 0, dac_mode: 0, dac_rate: 44100 });
    assert.equal(adb.mode, 'adb');
    assert.match(adb.label, /18d1:d002/);
  });

  it('generates MIPS32r2 cross-compile command and unpack script', () => {
    const files = [
      { name: 'v1_hw.h', language: 'h' as const, description: 'hdr', content: '#pragma once' },
      { name: 'main.c', language: 'c' as const, description: 'src', content: 'int main(void){return 0;}' },
    ];
    const cmd = buildMipsCrossCommand(files, 'gnu99', 'O2', true);
    assert.match(
      cmd,
      /mipsel-rockbox-linux-gnu-gcc -std=gnu99 -O2 -Wall -Wextra -Werror -Wshadow -fno-strict-aliasing -DPLAYER_DEVICE -DPLAYER_ALSA -D_FILE_OFFSET_BITS=64 main\.c -lasound -lpthread -lm -o build\/player\.v1/,
    );
    const relaxed = buildMipsCrossCommand(files, 'c99', 'Os', false);
    assert.doesNotMatch(relaxed, /-Werror/);
    const bundle = buildShellBundle(files);
    assert.match(bundle, /cat <<'EOF_MAIN_C' > "main\.c"/);
  });
});
