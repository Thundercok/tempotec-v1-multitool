import test from 'node:test';
import assert from 'node:assert/strict';
import {
  chooseSgm31324LedPattern,
  createPowerHoldState,
  estimateMemoryBudget,
  evaluateSkinLine,
  formatRgb565,
  getRockboxRowHeight,
  hexToRgb565,
  parseCfg,
  parseSkin,
  POWER_HOLD_BUTTON,
  POWER_HOLD_OFF_TICKS,
  POWER_HOLD_POWEROFF_TICKS,
  powerHoldFilter,
  validateSkin,
} from './rockboxSkin';
import { generateStandaloneCTheme, generateLlmReferenceSpec } from './cCodegen';
import { calculateFeatureBudget, V1FeatureId } from './v1SpecEngine';
import {
  V1_MONO_CFG,
  V1_MONO_SBS,
  V1_MONO_WPS,
} from '../data/v1ReferenceData';

test('hexToRgb565 packs TempoTec Mono palette accurately', () => {
  assert.equal(hexToRgb565('#000000'), 0x0000);
  assert.equal(hexToRgb565('#FFFFFF'), 0xffff);
  // #1E6A8C -> R=30 (3), G=106 (26), B=140 (17) => (3<<11)|(26<<5)|17 = 0x1B51
  assert.equal(formatRgb565('#1E6A8C'), '0x1B51');
  assert.equal(formatRgb565('EDEDED'), '0xEF7D');
});

test('parseCfg extracts Mono colors, icons, padding (~11 rows/screen), and 4000-entry dir buffer', () => {
  const cfg = parseCfg(V1_MONO_CFG);
  assert.equal(cfg.foregroundColor, '#EDEDED');
  assert.equal(cfg.backgroundColor, '#000000');
  assert.equal(cfg.selectorStartColor, '#1E6A8C');
  assert.equal(cfg.selectorTextColor, '#FFFFFF');
  assert.equal(cfg.scrollbarWidth, 4);
  assert.equal(cfg.listPadding, 4);
  assert.equal(cfg.showIcons, true);
  assert.equal(cfg.maxFilesInDir, 4000);
  assert.equal(cfg.albumArt, 'off');
  assert.equal(cfg.tagcacheRam, false);

  // Exact Rockbox v1-lite.cfg claim: list padding 4 -> 26px/row -> 11 rows in 297px UI viewport
  assert.equal(getRockboxRowHeight(cfg.listPadding), 26);
  assert.equal(Math.floor(297 / getRockboxRowHeight(cfg.listPadding)), 11);
});

test('parseSkin parses v1-mono.wps viewports and progress bar cleanly', () => {
  const parsed = parseSkin(V1_MONO_WPS, 'wps');
  assert.equal(parsed.disableStatusBar, true);
  assert.equal(parsed.viewports.length, 5);
  assert.equal(parsed.viewports[0].y, 8);
  assert.equal(parsed.viewports[3].progressBars.length, 1);
  assert.equal(parsed.viewports[3].progressBars[0].w, 216);
  assert.equal(parsed.viewports[3].progressBars[0].h, 3);
  assert.equal(parsed.bitmapRefs, 0);
});

test('parseSkin parses v1-mono.sbs strip, hairline divider, and default UI viewport', () => {
  const parsed = parseSkin(V1_MONO_SBS, 'sbs');
  assert.equal(parsed.fonts[2], '12-Adobe-Helvetica-Bold.fnt');
  assert.equal(parsed.viewports[0].h, 22);
  assert.equal(parsed.viewports[0].rects[0].color, '#2A2A2A');
  if (!parsed.uiViewport) {
    assert.fail('Expected uiViewport to be parsed');
  }
  assert.equal(parsed.uiViewport.label, '-');
  assert.equal(parsed.uiViewport.y, 23);
  assert.equal(parsed.uiViewport.h, 297);
});

test('validateSkin passes v1-mono without errors and catches terminal.sbs / named %Vi bugs', () => {
  const monoCfg = parseCfg(V1_MONO_CFG);
  const wpsDiags = validateSkin(V1_MONO_WPS, 'wps', monoCfg);
  const sbsDiags = validateSkin(V1_MONO_SBS, 'sbs', monoCfg);
  assert.equal(wpsDiags.filter((d) => d.severity === 'error').length, 0);
  assert.equal(sbsDiags.filter((d) => d.severity === 'error').length, 0);

  // Exact terminal.sbs bug from rockbox/README.md: missing label -> 5 args instead of 6
  const brokenTerminalSbs = `%V(0,0,240,22,1)\n%Vi(0,32,240,-,1)`;
  const brokenDiags = validateSkin(brokenTerminalSbs, 'sbs', monoCfg);
  assert.ok(brokenDiags.some((d) => d.code === 'CHECKWPS_VI_ARGS'));

  // Named %Vi without %VI(name)
  const namedUnboundSbs = `%V(0,0,240,22,1)\n%Vi(mainlist,0,23,240,297,1)`;
  const namedDiags = validateSkin(namedUnboundSbs, 'sbs', monoCfg);
  assert.ok(namedDiags.some((d) => d.code === 'SBS_NAMED_VI_UNBOUND'));

  // Album art warning when enabled
  const artCfg = parseCfg(`${V1_MONO_CFG}\nalbum art: prefer embedded`);
  const artDiags = validateSkin(V1_MONO_WPS, 'wps', artCfg);
  assert.ok(artDiags.some((d) => d.code === 'V1_ALBUM_ART'));
});

test('evaluateSkinLine evaluates Mono status strip and paused conditional accurately', () => {
  const playing = evaluateSkinLine('%al%cH:%cM%ac%?mp<||paused||>%ar%bl%%', {
    title: 'Đưa Nhau Đi Trốn',
    artist: 'Đen Vâu',
    filename: 'DenVau.flac',
    screenTitle: 'Music',
    status: 'play',
    elapsedSec: 65,
    durationSec: 241,
    clockHours: '19',
    clockMinutes: '24',
    batteryPct: 92,
  });
  assert.equal(playing.left, '19:24');
  assert.equal(playing.center, '');
  assert.equal(playing.right, '92%');

  const paused = evaluateSkinLine('%al%cH:%cM%ac%?mp<||paused||>%ar%bl%%', {
    title: 'Đưa Nhau Đi Trốn',
    artist: 'Đen Vâu',
    filename: 'DenVau.flac',
    screenTitle: 'Music',
    status: 'pause',
    elapsedSec: 65,
    durationSec: 241,
    clockHours: '19',
    clockMinutes: '24',
    batteryPct: 92,
  });
  assert.equal(paused.center, 'paused');

  const titleFallback = evaluateSkinLine('%s%?it<%it|%fn>', {
    title: '',
    artist: '',
    filename: 'Toby Fox - Snowy.flac',
    screenTitle: 'Music',
    status: 'play',
    elapsedSec: 0,
    durationSec: 104,
    clockHours: '19',
    clockMinutes: '24',
    batteryPct: 100,
  });
  assert.equal(titleFallback.scroll, true);
  assert.equal(titleFallback.left, 'Toby Fox - Snowy.flac');
});

test('chooseSgm31324LedPattern matches led-tempotecv1.c priority verbatim', () => {
  // Playing wins over charging!
  assert.equal(chooseSgm31324LedPattern(true, 'playing', true).patternName, 'LED_GREEN');
  assert.equal(chooseSgm31324LedPattern(true, 'playing', true).patternCode, 8);
  // Charging wins over paused!
  assert.equal(chooseSgm31324LedPattern(true, 'paused', true).patternName, 'LED_RED_BLINK');
  assert.equal(chooseSgm31324LedPattern(true, 'paused', true).patternCode, 6);
  // Charging STILL blinks red when LED indicators is off!
  assert.equal(chooseSgm31324LedPattern(true, 'playing', false).patternName, 'LED_RED_BLINK');
  // Paused on battery -> orange (4); Stopped on battery -> off (0)
  assert.equal(chooseSgm31324LedPattern(false, 'paused', true).patternName, 'LED_ORANGE');
  assert.equal(chooseSgm31324LedPattern(false, 'stopped', true).patternName, 'LED_OFF');
});

test('powerHoldFilter matches power-hold.c 1s screen off / 3s power off / short pulse', () => {
  let st = createPowerHoldState();

  // Short press: hidden while down, pulses on release, then releases next tick
  let r = powerHoldFilter(st, POWER_HOLD_BUTTON, 1000);
  st = r.nextState;
  assert.equal(r.reportedButtons, 0);
  assert.equal(st.event, 'POWER_HOLD_NONE');

  r = powerHoldFilter(st, 0, 1020);
  st = r.nextState;
  assert.equal(r.reportedButtons, POWER_HOLD_BUTTON);
  assert.equal(st.phase, 'PH_PULSE');

  r = powerHoldFilter(st, 0, 1021);
  st = r.nextState;
  assert.equal(r.reportedButtons, 0);
  assert.equal(st.phase, 'PH_IDLE');

  // Hold 1 s (100 ticks) -> POWER_HOLD_SCREEN_OFF; hold 3 s (300 ticks) -> POWER_HOLD_POWER_OFF
  r = powerHoldFilter(st, POWER_HOLD_BUTTON, 2000);
  st = r.nextState;
  r = powerHoldFilter(st, POWER_HOLD_BUTTON, 2000 + POWER_HOLD_OFF_TICKS);
  st = r.nextState;
  assert.equal(st.event, 'POWER_HOLD_SCREEN_OFF');
  assert.equal(r.reportedButtons, 0);

  r = powerHoldFilter(st, POWER_HOLD_BUTTON, 2000 + POWER_HOLD_POWEROFF_TICKS);
  st = r.nextState;
  assert.equal(st.event, 'POWER_HOLD_POWER_OFF');
  assert.equal(st.phase, 'PH_DONE');
});

test('estimateMemoryBudget matches exact TempoTec V1 byte formulas', () => {
  const cfg = parseCfg(V1_MONO_CFG);
  const wps = parseSkin(V1_MONO_WPS, 'wps');
  const sbs = parseSkin(V1_MONO_SBS, 'sbs');
  const budget = estimateMemoryBudget(cfg, wps, sbs);

  assert.equal(budget.framebufferSingleBytes, 153600);
  assert.equal(budget.framebufferDoubleBytes, 307200);
  assert.equal(budget.dirBufferBytes, 4000 * 92); // 368,000 B
  assert.equal(budget.bitmapEstimateBytes, 0);
  assert.equal(budget.albumArtBufferBytes, 0);
  assert.equal(budget.audioBufferRemainingBytes, 5 * 1024 * 1024 - 368000);
});

test('C codegen emits valid RGB565 defines and BACKLIGHT_ASYNC_BLANK atomic guard', () => {
  const cfg = parseCfg(V1_MONO_CFG);
  const wps = parseSkin(V1_MONO_WPS, 'wps');
  const sbs = parseSkin(V1_MONO_SBS, 'sbs');
  const cCode = generateStandaloneCTheme('v1-mono', cfg, wps, sbs);

  assert.ok(cCode.includes('#define COL_SEL_START       0x1B51u'));
  assert.ok(cCode.includes('#define V1_ROW_H            (18 + 2 * V1_LIST_PADDING)'));
  assert.ok(cCode.includes('static uint16_t s_backbuf[V1_LCD_W * V1_LCD_H];'));
  assert.ok(cCode.includes('__atomic_load_n(&lcd_unblanking, __ATOMIC_SEQ_CST)'));
  assert.ok(cCode.includes('FB_ACTIVATE_NOW'));

  const enabled = new Set<V1FeatureId>(['shuffle_fy', 'marquee_utf8']);
  const budget = calculateFeatureBudget(enabled, cfg.maxFilesInDir, false);
  const spec = generateLlmReferenceSpec(
    'v1-mono',
    V1_MONO_WPS,
    V1_MONO_SBS,
    V1_MONO_CFG,
    cCode,
    budget,
    enabled
  );
  assert.ok(spec.includes('MODEL_NUMBER 134'));
  assert.ok(spec.includes('HIBY_NO_BALANCED_OUT'));
  assert.ok(spec.includes('18-Fixed.fnt'));
  assert.ok(spec.includes('%Vi(-,0,26,240,294,1)'));
});

