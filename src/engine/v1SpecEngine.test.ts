import test from 'node:test';
import assert from 'node:assert/strict';
import {
  advancePlaybackTime,
  calculateFeatureBudget,
  clampBookmarkSec,
  createPlaybackQueue,
  FEATURE_PARITY_AUDIT,
  formatUsbGadgetCommand,
  hasVietnameseDiacritics,
  stepQueuePosition,
  V1_FEATURE_CATALOG,
  V1FeatureId,
} from './v1SpecEngine';
import {
  generateLlmReferenceSpec,
  generateStandaloneCTheme,
} from './cCodegen';
import { parseCfg, parseSkin } from './rockboxSkin';
import {
  V1_RELOAD_CFG,
  V1_RELOAD_SBS,
  V1_RELOAD_WPS,
} from '../data/v1ReferenceData';

test('createPlaybackQueue performs valid Fisher-Yates permutation pinning current track to slot 0', () => {
  const n = 11;
  const current = 4;
  const q1 = createPlaybackQueue(n, current, true, 0x51a7f3);
  const q2 = createPlaybackQueue(n, current, true, 0x51a7f3);

  assert.deepEqual(q1, q2, 'Shuffle must be deterministic for the same seed');
  assert.equal(q1.length, n);
  assert.equal(q1[0], current, 'Active track must stay pinned at queue slot 0');

  const sorted = [...q1].sort((a, b) => a - b);
  assert.deepEqual(
    sorted,
    Array.from({ length: n }, (_, i) => i),
    'Every track index must appear exactly once'
  );

  // Sequential mode returns identity order
  const seq = createPlaybackQueue(n, current, false, 0x51a7f3);
  assert.deepEqual(seq, Array.from({ length: n }, (_, i) => i));
});

test('stepQueuePosition respects repeat off, all, and one for auto-advance and manual skip', () => {
  // Auto-advance with repeat=one stays on same slot
  assert.deepEqual(stepQueuePosition(11, 3, 1, 'one', true), {
    nextPos: 3,
    stopped: false,
  });

  // Manual skip with repeat=one advances normally and wraps cleanly
  assert.deepEqual(stepQueuePosition(11, 10, 1, 'one', false), {
    nextPos: 0,
    stopped: false,
  });

  // Repeat all wraps forward and backward
  assert.deepEqual(stepQueuePosition(11, 10, 1, 'all', true), {
    nextPos: 0,
    stopped: false,
  });
  assert.deepEqual(stepQueuePosition(11, 0, -1, 'all', false), {
    nextPos: 10,
    stopped: false,
  });

  // Repeat off stops at end of queue
  assert.deepEqual(stepQueuePosition(11, 10, 1, 'off', true), {
    nextPos: 10,
    stopped: true,
  });
});

test('advancePlaybackTime handles A-B looping, playback speed step, and track completion', () => {
  // Normal advance
  assert.deepEqual(
    advancePlaybackTime({
      elapsedSec: 30,
      stepSec: 1.5,
      durationSec: 200,
      abLoopA: null,
      abLoopB: null,
    }),
    { nextSec: 31.5, trackFinished: false }
  );

  // Hitting B wraps cleanly back to A without finishing track
  assert.deepEqual(
    advancePlaybackTime({
      elapsedSec: 49.5,
      stepSec: 1.0,
      durationSec: 200,
      abLoopA: 20,
      abLoopB: 50,
    }),
    { nextSec: 20, trackFinished: false }
  );

  // A set without B advances normally
  assert.deepEqual(
    advancePlaybackTime({
      elapsedSec: 49.5,
      stepSec: 1.0,
      durationSec: 200,
      abLoopA: 20,
      abLoopB: null,
    }),
    { nextSec: 50.5, trackFinished: false }
  );

  // Reaching duration triggers trackFinished
  assert.deepEqual(
    advancePlaybackTime({
      elapsedSec: 199.5,
      stepSec: 1.0,
      durationSec: 200,
      abLoopA: null,
      abLoopB: null,
    }),
    { nextSec: 200, trackFinished: true }
  );
});

test('calculateFeatureBudget keeps full default parity ridiculously light (< 24 KB static overhead)', () => {
  const minimal = new Set<V1FeatureId>(['marquee_utf8']);
  const defaultFullParity = new Set<V1FeatureId>(
    V1_FEATURE_CATALOG.filter((f) => f.defaultEnabled).map((f) => f.id)
  );
  const allModules = new Set<V1FeatureId>(V1_FEATURE_CATALOG.map((f) => f.id));

  const minBudget = calculateFeatureBudget(minimal, 4000, false);
  const parityBudget = calculateFeatureBudget(defaultFullParity, 4000, false);
  const fullBudget = calculateFeatureBudget(allModules, 4000, false);

  assert.equal(minBudget.framebufferSingleBytes, 153600);
  assert.equal(minBudget.safeFor64Mb, true);
  assert.equal(parityBudget.safeFor64Mb, true);
  assert.equal(fullBudget.safeFor64Mb, true);
  assert.ok(
    parityBudget.featureOverheadBytes < 24 * 1024,
    `Expected default full parity under 24 KB, got ${parityBudget.featureOverheadBytes} B`
  );
  assert.ok(
    fullBudget.audioBufferRemainingBytes > 4.5 * 1024 * 1024,
    'Even full audiophile spec leaves > 4.5 MiB contiguous audio buffer'
  );
  assert.ok(
    FEATURE_PARITY_AUDIT.length >= 8,
    'Feature parity audit should cover core HiByOS & Musix capabilities'
  );
});

test('generateStandaloneCTheme & generateLlmReferenceSpec reflect toggled features cleanly', () => {
  const cfg = parseCfg(V1_RELOAD_CFG);
  const wps = parseSkin(V1_RELOAD_WPS, 'wps');
  const sbs = parseSkin(V1_RELOAD_SBS, 'sbs');

  const enabled = new Set<V1FeatureId>([
    'shuffle_fy',
    'eq_q15',
    'reload_scanline_ui',
    'quick_menu',
  ]);
  const cWith = generateStandaloneCTheme('v1-reload', cfg, wps, sbs, enabled);
  assert.match(cWith, /void v1_shuffle_fy/);
  assert.match(cWith, /void v1_biquad_q15_block/);
  assert.match(cWith, /fb_fill_slanted_rect/);
  assert.match(cWith, /__atomic_load_n\(&lcd_unblanking/);

  const cMinimal = generateStandaloneCTheme(
    'v1-mono',
    cfg,
    wps,
    sbs,
    new Set<V1FeatureId>()
  );
  assert.doesNotMatch(cMinimal, /void v1_shuffle_fy/);
  assert.doesNotMatch(cMinimal, /void v1_biquad_q15_block/);

  const budget = calculateFeatureBudget(enabled, 4000, false);
  const md = generateLlmReferenceSpec(
    'v1-reload',
    V1_RELOAD_WPS,
    V1_RELOAD_SBS,
    V1_RELOAD_CFG,
    cWith,
    budget,
    enabled
  );
  assert.match(md, /Fisher-Yates Shuffle/);
  assert.match(md, /Omit \*\*Short 2 s Linear Crossfade\*\*/);
  assert.match(md, /HIBY_NO_BALANCED_OUT/);
});

test('hasVietnameseDiacritics, clampBookmarkSec, and formatUsbGadgetCommand work accurately', () => {
  assert.equal(hasVietnameseDiacritics('Đưa Nhau Đi Trốn'), true);
  assert.equal(hasVietnameseDiacritics('Khánh Ly / Trịnh Công Sơn'), true);
  assert.equal(hasVietnameseDiacritics('밤편지 (Through the Night)'), false);
  assert.equal(hasVietnameseDiacritics('坂本龍一 (Ryuichi Sakamoto)'), false);
  assert.equal(hasVietnameseDiacritics('Snowy'), false);

  assert.equal(clampBookmarkSec(123.7, 250), 123);
  assert.equal(clampBookmarkSec(-10, 250), 0);
  assert.equal(clampBookmarkSec(999, 250), 249);

  assert.match(formatUsbGadgetCommand('msc', false), /g_mass_storage.*ro=0/);
  assert.match(formatUsbGadgetCommand('msc', true), /g_mass_storage.*ro=1/);
  assert.match(formatUsbGadgetCommand('hid', false), /g_hid/);
  assert.match(formatUsbGadgetCommand('dac', false), /g_audio/);
});

