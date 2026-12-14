import { describe, it } from 'node:test';
import assert from 'node:assert/strict';
import {
  buildMipsCrossCommand,
  buildShellBundle,
  computeStaticRamUsage,
  countCompilerSeverities,
  decodeRgb565ToRgba,
  filterAssemblyOutput,
  filterCompilerDiagnostics,
  filterCompilerLogLines,
  filterIrPresets,
  formatAsyncFeedback,
  formatAttenDb,
  formatBytes,
  formatDacFilterLabel,
  formatDurationMs,
  formatEngineState,
  formatHexByte,
  formatIrCarrierSummary,
  formatOledAccentLabel,
  formatPcmRateLabel,
  formatReplayGainLabel,
  formatScreenLabel,
  formatSigGenSummary,
  formatTotpCode,
  formatUsbStorageState,
  getCompileBuildSteps,
  groupDiagnosticsByFile,
  IR_REMOTE_PRESETS,
  OLED_ACCENT_OPTIONS,
  parseCompilerLogLines,
  resolveCompileBadgeState,
  resolveCompileProgress,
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
    assert.equal(formatScreenLabel('genres'), 'Genres');
    assert.equal(formatScreenLabel('playlists'), 'Playlists');
    assert.equal(formatScreenLabel('badusb'), 'BadUSB (HID)');
    assert.equal(formatScreenLabel('modem'), 'Audio Modem');
    assert.equal(formatScreenLabel('ir'), 'IR Blaster');
    assert.equal(formatScreenLabel('siggen'), 'SigGen Lab');
    assert.equal(formatScreenLabel('vault'), '2FA Vault & QR');
    assert.equal(formatScreenLabel('usbnet'), 'USB Net & Drop');
    assert.equal(formatScreenLabel('hex'), 'Hex / SHA-256');
    assert.equal(formatScreenLabel('cue'), 'CUE Album');
    assert.equal(formatScreenLabel('autoeq'), 'AutoEQ');
    assert.equal(IR_REMOTE_PRESETS.length, 24);
    assert.equal(filterIrPresets(1).length, 14);
    assert.equal(filterIrPresets(2).length, 10);
    assert.equal(filterIrPresets(2, '5583').length, 3);
    assert.equal(filterIrPresets(0, 'rc5')[0]?.name, 'Philips Power');
    assert.equal(formatIrCarrierSummary(0, 48000), '19 kHz L/-R → 38 kHz NEC · 48k PCM');
    assert.equal(formatIrCarrierSummary(14, 96000), '19 kHz L/-R → 38 kHz NEC16 · 96k PCM');
    assert.equal(formatIrCarrierSummary(8, 48000), '20 kHz L/-R → 40 kHz SIRC12 · 48k PCM');
    assert.equal(formatIrCarrierSummary(13, 48000), '18 kHz L/-R → 36 kHz RC5 · 48k PCM');
    assert.equal(formatIrCarrierSummary(24, 48000), '19 kHz L/-R → 38 kHz /card/ir .ir #1 · 48k PCM');
    assert.equal(formatTotpCode(81804), '081 804');
    assert.equal(formatTotpCode(287082), '287 082');
    assert.equal(formatSigGenSummary(3, 1000, 1, 2), '20Hz–20kHz Log Sweep · L=-R Inv · -3 dBFS');
    assert.equal(formatSigGenSummary(0, 1000, 0, 1), 'Sine · 1 kHz · L=R In-Phase · -6 dBFS');
    assert.equal(formatReplayGainLabel(0), 'Off');
    assert.equal(formatReplayGainLabel(1), 'Track');
    assert.equal(formatReplayGainLabel(2), 'Album');
    assert.equal(OLED_ACCENT_OPTIONS.length, 3);
    assert.equal(formatOledAccentLabel(0), 'Ice Blue');
    assert.equal(formatOledAccentLabel(1), 'Amber Pager');
    assert.equal(formatOledAccentLabel(2), 'Monochrome');
    assert.equal(formatOledAccentLabel(undefined), 'Ice Blue');
  });

  it('resolves compilation status badge states cleanly across active builds', () => {
    assert.deepEqual(resolveCompileBadgeState(true, null), {
      state: 'building',
      label: 'Building…',
      detail: 'GCC active',
    });
    assert.deepEqual(resolveCompileBadgeState(true, { ok: true, exitCode: 0, durationMs: 420 }), {
      state: 'building',
      label: 'Building…',
      detail: 'GCC active',
    });
    assert.deepEqual(resolveCompileBadgeState(false, { ok: true, exitCode: 0, durationMs: 315 }), {
      state: 'ok',
      label: 'Build OK',
      detail: '315 ms',
    });
    assert.deepEqual(resolveCompileBadgeState(false, { ok: false, exitCode: 1, durationMs: 92 }), {
      state: 'error',
      label: 'Exit 1',
      detail: '92 ms',
    });
    assert.deepEqual(resolveCompileBadgeState(false, null), {
      state: 'idle',
      label: 'Ready',
      detail: 'Idle',
    });

    assert.equal(getCompileBuildSteps('link').length, 4);
    assert.equal(getCompileBuildSteps('compile').length, 3);
    assert.equal(getCompileBuildSteps('asm').length, 3);

    const p0 = resolveCompileProgress(0, 'link');
    const p1 = resolveCompileProgress(200, 'link');
    const p2 = resolveCompileProgress(420, 'link');
    const p3 = resolveCompileProgress(900, 'link');
    assert.equal(p0.stepIndex, 1);
    assert.equal(p0.totalSteps, 4);
    assert.equal(p1.stepIndex, 2);
    assert.equal(p2.stepIndex, 3);
    assert.equal(p3.stepIndex, 4);
    assert.ok(p0.percent < p1.percent && p1.percent < p2.percent && p2.percent < p3.percent);
    assert.ok(p3.percent <= 96);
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

    const net = resolveUsbGadgetBusState({
      running: true,
      usb_state: 0,
      usb_ro: 0,
      usbnet_active: 1,
      usbnet_http: 1,
      dac_mode: 0,
      dac_rate: 44100,
    });
    assert.equal(net.mode, 'usbnet');
    assert.equal(net.label, 'USB Net · RNDIS + HTTP');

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

  it('parses, counts, and filters compiler output log lines and diagnostics', () => {
    const stderr = [
      'player_check.c:18:5: warning: unused variable "unused_flag" [-Wunused-variable]',
      'player_check.c:22:10: error: "missing_sym" undeclared (first use in this function)',
      'player_check.c:22:10: note: each undeclared identifier is reported only once',
      'collect2: error: ld returned 1 exit status',
    ].join('\n');
    const lines = parseCompilerLogLines(stderr, '', '0 errors, 0 warnings.');
    assert.equal(lines.length, 4);
    assert.equal(lines[0].severity, 'warning');
    assert.equal(lines[1].severity, 'error');
    assert.equal(lines[2].severity, 'note');
    assert.equal(lines[3].severity, 'error');

    const diags = [
      { file: 'player_check.c', line: 18, column: 5, severity: 'warning' as const, message: 'unused variable' },
      { file: 'player_check.c', line: 22, column: 10, severity: 'error' as const, message: 'missing_sym undeclared' },
      { file: 'player_check.c', line: 22, column: 10, severity: 'note' as const, message: 'reported only once' },
    ];
    assert.deepEqual(countCompilerSeverities(diags, lines), {
      all: 4,
      error: 2,
      warning: 1,
      note: 1,
    });
    assert.equal(filterCompilerDiagnostics(diags, 'error', '').length, 1);
    assert.equal(filterCompilerDiagnostics(diags, 'warning', 'unused').length, 1);
    assert.equal(filterCompilerDiagnostics(diags, 'warning', 'missing_sym').length, 0);

    assert.equal(filterCompilerLogLines(lines, 'error', '').length, 2);
    assert.equal(filterCompilerLogLines(lines, 'all', 'unused_flag').length, 1);
    assert.equal(filterCompilerLogLines(lines, 'note', 'undeclared').length, 1);

    const fallbackLines = parseCompilerLogLines('', '', '0 errors, 0 warnings. Build OK.');
    assert.equal(fallbackLines.length, 1);
    assert.equal(fallbackLines[0].severity, 'info');
    assert.deepEqual(countCompilerSeverities([], fallbackLines), {
      all: 1,
      error: 0,
      warning: 0,
      note: 0,
    });
  });

  it('formats 4-mode SigGen routing and computes IR TV-B-Gone sweep scope counts', async () => {
    const mod = await import('./workbench');
    assert.equal(mod.SIGGEN_ROUTES.length, 4);
    assert.match(mod.formatSigGenSummary(0, 1000, 0, 1), /L=R In-Phase/);
    assert.match(mod.formatSigGenSummary(3, 1000, 1, 2), /20Hz–20kHz Log Sweep · L=-R Inv · -3 dBFS/);
    assert.match(mod.formatSigGenSummary(0, 440, 2, 0), /Left Only · -12 dBFS/);
    assert.match(mod.formatSigGenSummary(1, 3000, 3, 1), /Right Only · -6 dBFS/);
    const [allScope, tvScope, projScope] = mod.IR_SWEEP_SCOPES;
    assert.equal(allScope.count, tvScope.count + projScope.count);
    assert.ok(tvScope.count >= 6 && projScope.count >= 5);
  });
});


