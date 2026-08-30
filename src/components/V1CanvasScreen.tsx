import React, { useEffect, useMemo, useRef, useState } from 'react';
import {
  evaluateSkinLine,
  formatTimeMMSS,
  ParsedSkin,
  PlayerEvalState,
  RockboxConfig,
  V1_LCD_HEIGHT,
  V1_LCD_WIDTH,
} from '../engine/rockboxSkin';
import { TrackItem } from '../data/v1ReferenceData';
import {
  CROSSFEED_MODES,
  CrossfeedMode,
  DAC_FILTERS,
  DacFilterId,
  EQ_PRESETS,
  EqPresetId,
  GainMode,
  hasVietnameseDiacritics,
  HID_PAYLOADS,
  HidPayloadId,
  LED_BEACON_MODES,
  LedBeaconMode,
  MSEB_PRESETS,
  MsebPresetId,
  OUTPUT_MODES,
  OutputMode,
  PlaybackSpeed,
  ReplayGainMode,
  RepeatMode,
  SleepTimerMin,
  TONE_GEN_MODES,
  ToneGenMode,
  USB_MODES,
  UsbMode,
  V1FeatureId,
} from '../engine/v1SpecEngine';
import {
  amplitudeToDb,
  computeTargetSpectrum,
  createSpectrumState,
  formatBandFrequency,
  SPECTRUM_BAND_COUNT,
  SPECTRUM_BAND_FREQS_HZ,
  SPECTRUM_MODE_LABELS,
  SpectrumMode,
  stepSpectrumBallistics,
  V1WebAudioEngine,
} from '../engine/audioSpectrum';

export type ScreenMode =
  | 'menu'
  | 'wps'
  | 'files'
  | 'queue'
  | 'favorites'
  | 'quick'
  | 'playback'
  | 'tools'
  | 'system';

export type VisualizerMode = SpectrumMode | 'off';
export type LibraryFilter = 'all' | 'hires' | 'artist';

export type SwitchActionId =
  | 'eq'
  | 'mseb'
  | 'crossfeed'
  | 'dac'
  | 'gain'
  | 'replaygain'
  | 'balance'
  | 'shuffle'
  | 'repeat'
  | 'ab'
  | 'speed'
  | 'bookmark'
  | 'sleep'
  | 'lock'
  | 'output'
  | 'usb'
  | 'usb_ro'
  | 'hid_fire'
  | 'beacon'
  | 'tone'
  | 'sysmon'
  | 'visualizer'
  | 'palette'
  | 'led'
  | 'info'
  | 'blank'
  | 'favorite';

export interface SwitchCellItem {
  id: SwitchActionId;
  label: string;
  value: string;
  sub: string;
  active: boolean;
  available: boolean;
}

export interface V1CanvasScreenProps {
  presetId: 'reload' | 'velvet' | 'mono' | 'lite';
  screen: ScreenMode;
  cfg: RockboxConfig;
  wps: ParsedSkin;
  sbs: ParsedSkin;
  tracks: TrackItem[];
  queueOrder: number[];
  queuePos: number;
  selectedRow: number;
  elapsedSec: number;
  playState: 'playing' | 'paused' | 'stopped';
  batteryPct: number;
  volumePct: number;
  backlightOn: boolean;
  backlightPwm: number;
  unblanking: boolean;
  charging: boolean;
  ledIndicatorsOn: boolean;
  shuffle: boolean;
  repeat: RepeatMode;
  eqPreset: EqPresetId;
  msebPreset: MsebPresetId;
  crossfeedMode?: CrossfeedMode;
  dacFilter: DacFilterId;
  gainMode: GainMode;
  replayGain: ReplayGainMode;
  balanceStep: -2 | 0 | 2;
  outputMode: OutputMode;
  usbMode?: UsbMode;
  usbWriteProtect?: boolean;
  hidPayload?: HidPayloadId;
  hidLastFired?: string | null;
  ledBeaconMode?: LedBeaconMode;
  toneGenMode?: ToneGenMode;
  bookmarkSec?: number | null;
  quickDrawerOpen?: boolean;
  sysMonitorOpen?: boolean;
  playbackSpeed: PlaybackSpeed;
  abLoopA: number | null;
  abLoopB: number | null;
  touchLocked: boolean;
  sleepTimer: SleepTimerMin;
  favorites: ReadonlySet<string>;
  enabledFeatures: ReadonlySet<V1FeatureId>;
  visualizerMode: VisualizerMode;
  wpsShowInfo: boolean;
  libraryFilter: LibraryFilter;
  audioEngine?: V1WebAudioEngine | null;
  liveAudioActive?: boolean;
  scale?: number;
  fillContainer?: boolean;
  onCycleVisualizerMode?: (dir?: 1 | -1) => void;
  onToggleWpsInfo?: () => void;
  onToggleQuickDrawer?: () => void;
  onToggleSysMonitor?: () => void;
  onSetLibraryFilter?: (filter: LibraryFilter) => void;
  onNavigateScreen?: (target: ScreenMode) => void;
  onSelectTrackFromFiles?: (trackIndex: number) => void;
  onSelectQueueSlot?: (slotIdx: number) => void;
  onSwitchAction?: (actionId: SwitchActionId) => void;
  onScrubProgress?: (ratio: number) => void;
  onOpenQueue?: () => void;
  onOpenWps?: () => void;
  onPlayPause?: () => void;
  onPrev?: () => void;
  onNext?: () => void;
  onWakeScreen?: () => void;
}

// Primary pixel bitmap font (EN, Korean Hangul, Japanese Kana/Kanji, Cyrillic)
// Dedicated native Vietnamese pixel bitmap font (VT323) so Vietnamese strings never split across fonts (zero lỗi font).
const FONT_PIXEL =
  '"Galmuri11", "VT323", "Fusion Pixel 12px Proportional JP", monospace';
const FONT_PIXEL_VN = '"VT323", "Galmuri11", monospace';

function pxFont(sizePx: number, bold = false): string {
  return `${bold ? 700 : 400} ${sizePx}px ${FONT_PIXEL}`;
}

function pxFontFor(text: string, sizePx: number, bold = false): string {
  if (hasVietnameseDiacritics(text)) {
    return `400 ${Math.round(sizePx * 1.26)}px ${FONT_PIXEL_VN}`;
  }
  return pxFont(sizePx, bold);
}

function fillSlantedRibbon(
  ctx: CanvasRenderingContext2D,
  x: number,
  y: number,
  w: number,
  h: number,
  slopePerRow: number,
  color: string
) {
  ctx.fillStyle = color;
  for (let r = 0; r < h; r++) {
    const rw = Math.max(0, Math.round(w - r * slopePerRow));
    ctx.fillRect(x, y + r, rw, 1);
  }
}

function fillSlantedSlash(
  ctx: CanvasRenderingContext2D,
  x: number,
  y: number,
  thickness: number,
  h: number,
  slopePerRow: number,
  color: string
) {
  ctx.fillStyle = color;
  for (let r = 0; r < h; r++) {
    const sx = Math.round(x - r * slopePerRow);
    ctx.fillRect(sx, y + r, thickness, 1);
  }
}

function fitTextWithEllipsis(
  ctx: CanvasRenderingContext2D,
  text: string,
  maxWidth: number
): string {
  if (!text || ctx.measureText(text).width <= maxWidth) return text;
  const ell = '…';
  let lo = 0;
  let hi = text.length;
  while (lo < hi) {
    const mid = Math.ceil((lo + hi) / 2);
    if (ctx.measureText(text.slice(0, mid) + ell).width <= maxWidth) {
      lo = mid;
    } else {
      hi = mid - 1;
    }
  }
  return text.slice(0, Math.max(1, lo)).trimEnd() + ell;
}

function drawScrollingText(
  ctx: CanvasRenderingContext2D,
  text: string,
  x: number,
  y: number,
  maxWidth: number,
  scrollPx: number,
  allowScroll: boolean
) {
  if (!text) return;
  const metrics = ctx.measureText(text);
  if (metrics.width <= maxWidth) {
    ctx.fillText(text, Math.round(x), Math.round(y));
    return;
  }
  if (!allowScroll) {
    ctx.fillText(fitTextWithEllipsis(ctx, text, maxWidth), Math.round(x), Math.round(y));
    return;
  }
  const gap = 38;
  const dwell = 60;
  const scrollDist = Math.ceil(metrics.width + gap);
  const totalCycle = dwell + scrollDist;
  const phase = scrollPx % totalCycle;
  const offset = phase < dwell ? 0 : Math.round(phase - dwell);
  ctx.fillText(text, Math.round(x - offset), Math.round(y));
  if (offset > 0) {
    ctx.fillText(text, Math.round(x - offset + scrollDist), Math.round(y));
  }
}

/** Crisp hardware pixel-geometric icons (zero bitmaps) */
function drawPrevIcon(ctx: CanvasRenderingContext2D, cx: number, cy: number, color: string) {
  ctx.fillStyle = color;
  ctx.fillRect(cx - 8, cy - 5, 2, 10);
  ctx.beginPath();
  ctx.moveTo(cx - 4, cy);
  ctx.lineTo(cx + 2, cy - 5);
  ctx.lineTo(cx + 2, cy + 5);
  ctx.closePath();
  ctx.fill();
  ctx.beginPath();
  ctx.moveTo(cx + 2, cy);
  ctx.lineTo(cx + 8, cy - 5);
  ctx.lineTo(cx + 8, cy + 5);
  ctx.closePath();
  ctx.fill();
}

function drawNextIcon(ctx: CanvasRenderingContext2D, cx: number, cy: number, color: string) {
  ctx.fillStyle = color;
  ctx.fillRect(cx + 6, cy - 5, 2, 10);
  ctx.beginPath();
  ctx.moveTo(cx + 4, cy);
  ctx.lineTo(cx - 2, cy - 5);
  ctx.lineTo(cx - 2, cy + 5);
  ctx.closePath();
  ctx.fill();
  ctx.beginPath();
  ctx.moveTo(cx - 2, cy);
  ctx.lineTo(cx - 8, cy - 5);
  ctx.lineTo(cx - 8, cy + 5);
  ctx.closePath();
  ctx.fill();
}

function drawPlayPauseIcon(
  ctx: CanvasRenderingContext2D,
  cx: number,
  cy: number,
  playing: boolean,
  color: string
) {
  ctx.fillStyle = color;
  if (playing) {
    ctx.fillRect(cx - 5, cy - 6, 3, 12);
    ctx.fillRect(cx + 2, cy - 6, 3, 12);
  } else {
    ctx.beginPath();
    ctx.moveTo(cx - 4, cy - 6);
    ctx.lineTo(cx + 7, cy);
    ctx.lineTo(cx - 4, cy + 6);
    ctx.closePath();
    ctx.fill();
  }
}

function drawShuffleIcon(ctx: CanvasRenderingContext2D, cx: number, cy: number, color: string) {
  ctx.strokeStyle = color;
  ctx.fillStyle = color;
  ctx.lineWidth = 1.6;
  ctx.lineCap = 'square';
  ctx.lineJoin = 'miter';
  ctx.beginPath();
  ctx.moveTo(cx - 7, cy - 4);
  ctx.lineTo(cx - 2, cy - 4);
  ctx.lineTo(cx + 2, cy + 4);
  ctx.lineTo(cx + 6, cy + 4);
  ctx.stroke();
  ctx.beginPath();
  ctx.moveTo(cx - 7, cy + 4);
  ctx.lineTo(cx - 2, cy + 4);
  ctx.lineTo(cx + 2, cy - 4);
  ctx.lineTo(cx + 6, cy - 4);
  ctx.stroke();
  ctx.beginPath();
  ctx.moveTo(cx + 5, cy - 6.5);
  ctx.lineTo(cx + 8, cy - 4);
  ctx.lineTo(cx + 5, cy - 1.5);
  ctx.fill();
  ctx.beginPath();
  ctx.moveTo(cx + 5, cy + 1.5);
  ctx.lineTo(cx + 8, cy + 4);
  ctx.lineTo(cx + 5, cy + 6.5);
  ctx.fill();
}

function drawRepeatIcon(
  ctx: CanvasRenderingContext2D,
  cx: number,
  cy: number,
  mode: RepeatMode,
  color: string
) {
  ctx.strokeStyle = color;
  ctx.fillStyle = color;
  ctx.lineWidth = 1.6;
  ctx.lineCap = 'square';
  ctx.lineJoin = 'miter';
  ctx.beginPath();
  ctx.moveTo(cx - 6.5, cy - 1);
  ctx.lineTo(cx - 6.5, cy - 4.5);
  ctx.lineTo(cx + 5.5, cy - 4.5);
  ctx.stroke();
  ctx.beginPath();
  ctx.moveTo(cx + 6.5, cy + 1);
  ctx.lineTo(cx + 6.5, cy + 4.5);
  ctx.lineTo(cx - 5.5, cy + 4.5);
  ctx.stroke();
  ctx.beginPath();
  ctx.moveTo(cx + 4, cy - 7);
  ctx.lineTo(cx + 7.5, cy - 4.5);
  ctx.lineTo(cx + 4, cy - 2);
  ctx.fill();
  ctx.beginPath();
  ctx.moveTo(cx - 4, cy + 2);
  ctx.lineTo(cx - 7.5, cy + 4.5);
  ctx.lineTo(cx - 4, cy + 7);
  ctx.fill();
  if (mode === 'one') {
    ctx.font = pxFont(7, true);
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.fillText('1', cx, cy + 0.5);
  }
}

/** Minimal zero-bitmap dual analog tape reel rendered purely via vector/integer geometry */
function drawTapeReelStage(
  ctx: CanvasRenderingContext2D,
  sx: number,
  sy: number,
  sw: number,
  _sh: number,
  angleRad: number,
  progressRatio: number,
  leftLevel: number,
  rightLevel: number,
  pal: {
    cavity: string;
    surface: string;
    hairline: string;
    gridLine: string;
    accent: string;
    secondary: string;
    fg: string;
    muted: string;
    dim: string;
  }
) {
  const cy = sy + 60;
  const leftX = sx + 66;
  const rightX = sx + sw - 66;
  const hubR = 11;

  // Dynamic tape pack radius: supply (left) shrinks, take-up (right) grows as track progresses
  const leftPackR = Math.round(28 - progressRatio * 10);
  const rightPackR = Math.round(18 + progressRatio * 10);

  // Subtle bridge cassette window outline
  ctx.strokeStyle = pal.hairline;
  ctx.lineWidth = 1;
  ctx.strokeRect(sx + 18.5, sy + 28.5, sw - 37, 62);

  // Tape path line spanning bottom tangent between reels
  ctx.strokeStyle = pal.dim;
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.moveTo(leftX, cy + leftPackR);
  ctx.lineTo(rightX, cy + rightPackR);
  ctx.stroke();

  const drawSpool = (cx: number, packR: number, rot: number) => {
    // Outer magnetic tape pack
    ctx.beginPath();
    ctx.arc(cx, cy, packR, 0, Math.PI * 2);
    ctx.fillStyle = pal.surface;
    ctx.fill();
    ctx.strokeStyle = pal.hairline;
    ctx.lineWidth = 1.2;
    ctx.stroke();

    // Subtle concentric tape groove ring
    if (packR > hubR + 5) {
      ctx.beginPath();
      ctx.arc(cx, cy, Math.round((packR + hubR) / 2), 0, Math.PI * 2);
      ctx.strokeStyle = pal.gridLine;
      ctx.lineWidth = 1;
      ctx.stroke();
    }

    // Inner precision metal reel hub
    ctx.beginPath();
    ctx.arc(cx, cy, hubR, 0, Math.PI * 2);
    ctx.fillStyle = pal.cavity;
    ctx.fill();
    ctx.strokeStyle = pal.fg;
    ctx.lineWidth = 1.2;
    ctx.stroke();

    // 3 sharp architectural spokes + 3 notch ticks rotating smoothly
    for (let k = 0; k < 3; k++) {
      const a = rot + (k * Math.PI * 2) / 3;
      const x1 = cx + Math.cos(a) * 3.5;
      const y1 = cy + Math.sin(a) * 3.5;
      const x2 = cx + Math.cos(a) * (hubR - 1.5);
      const y2 = cy + Math.sin(a) * (hubR - 1.5);
      ctx.beginPath();
      ctx.moveTo(x1, y1);
      ctx.lineTo(x2, y2);
      ctx.strokeStyle = k === 0 ? pal.secondary : pal.fg;
      ctx.lineWidth = k === 0 ? 1.8 : 1.3;
      ctx.stroke();
    }

    // Center spindle pin
    ctx.fillStyle = pal.accent;
    ctx.fillRect(Math.round(cx - 1.5), Math.round(cy - 1.5), 3, 3);
  };

  drawSpool(leftX, leftPackR, angleRad);
  drawSpool(rightX, rightPackR, angleRad * 1.04 + 0.6);

  // Center bridge counter tick mark
  ctx.fillStyle = pal.hairline;
  ctx.fillRect(sx + Math.round(sw / 2) - 10, cy - 1, 20, 1);
  ctx.fillStyle = pal.secondary;
  ctx.fillRect(
    sx + Math.round(sw / 2) - 10 + Math.round(progressRatio * 18),
    cy - 3,
    2,
    5
  );

  // Quiet segmented stereo L/R micro-VU meter along bottom of cavity (y = sy + 98..112)
  const vuY = sy + 98;
  const segCount = 14;
  const segW = 4;
  const segGap = 2;
  const halfW = segCount * (segW + segGap);

  ctx.font = pxFont(8, true);
  ctx.textBaseline = 'top';
  ctx.textAlign = 'left';
  ctx.fillStyle = pal.dim;
  ctx.fillText('L', sx + 10, vuY + 1);
  ctx.textAlign = 'right';
  ctx.fillText('R', sx + sw - 10, vuY + 1);

  const litL = Math.round(Math.min(1, leftLevel) * segCount);
  const litR = Math.round(Math.min(1, rightLevel) * segCount);

  for (let i = 0; i < segCount; i++) {
    // Left channel grows rightward from sx + 22
    const lx = sx + 22 + i * (segW + segGap);
    ctx.fillStyle =
      i < litL
        ? i >= 11
          ? pal.secondary
          : pal.accent
        : pal.gridLine;
    ctx.fillRect(lx, vuY + 2, segW, 5);

    // Right channel grows leftward from sx + sw - 22
    const rx = sx + sw - 22 - (i + 1) * (segW + segGap) + segGap;
    ctx.fillStyle =
      i < litR
        ? i >= 11
          ? pal.secondary
          : pal.accent
        : pal.gridLine;
    ctx.fillRect(rx, vuY + 2, segW, 5);
  }

  // Tiny divider between L/R meters
  if (halfW > 0) {
    ctx.fillStyle = pal.hairline;
    ctx.fillRect(sx + Math.round(sw / 2), vuY + 1, 1, 7);
  }
}

export function buildSheetItems(
  sheet: 'quick' | 'playback' | 'system',
  props: {
    eqPreset: EqPresetId;
    msebPreset: MsebPresetId;
    dacFilter: DacFilterId;
    gainMode: GainMode;
    replayGain: ReplayGainMode;
    balanceStep: -2 | 0 | 2;
    shuffle: boolean;
    repeat: RepeatMode;
    abLoopA: number | null;
    abLoopB: number | null;
    playbackSpeed: PlaybackSpeed;
    sleepTimer: SleepTimerMin;
    touchLocked: boolean;
    outputMode: OutputMode;
    visualizerMode: VisualizerMode;
    presetId: 'reload' | 'velvet' | 'mono' | 'lite';
    ledIndicatorsOn: boolean;
    wpsShowInfo: boolean;
    enabledFeatures: ReadonlySet<V1FeatureId>;
  }
): SwitchCellItem[] {
  const f = props.enabledFeatures;

  if (sheet === 'quick') {
    return [
      {
        id: 'eq',
        label: '5-BAND EQ',
        value: f.has('eq_q15') ? EQ_PRESETS[props.eqPreset].short : '—',
        sub: 'Q15 biquad',
        active: f.has('eq_q15') && props.eqPreset !== 'flat',
        available: f.has('eq_q15'),
      },
      {
        id: 'mseb',
        label: 'MSEB Q15',
        value: f.has('mseb_q15') ? MSEB_PRESETS[props.msebPreset].short : '—',
        sub: MSEB_PRESETS[props.msebPreset].note.split(' · ')[0],
        active: f.has('mseb_q15') && props.msebPreset !== 'off',
        available: f.has('mseb_q15'),
      },
      {
        id: 'dac',
        label: 'CS43131',
        value: f.has('cs43131_filters') ? DAC_FILTERS[props.dacFilter].short : 'STOCK',
        sub: 'DAC filter',
        active: f.has('cs43131_filters') && props.dacFilter !== 'fast',
        available: f.has('cs43131_filters'),
      },
      {
        id: 'gain',
        label: 'AMP GAIN',
        value: f.has('cs43131_filters')
          ? props.gainMode === 'high'
            ? 'HIGH'
            : 'LOW'
          : '—',
        sub: props.gainMode === 'high' ? '2.0 Vrms' : '1.0 Vrms',
        active: f.has('cs43131_filters') && props.gainMode === 'high',
        available: f.has('cs43131_filters'),
      },
      {
        id: 'replaygain',
        label: 'REPLAYGAIN',
        value: f.has('replaygain')
          ? props.replayGain === 'off'
            ? 'OFF'
            : props.replayGain === 'track'
            ? 'TRACK'
            : 'ALBUM'
          : '—',
        sub: 'Peak guard',
        active: f.has('replaygain') && props.replayGain !== 'off',
        available: f.has('replaygain'),
      },
      {
        id: 'balance',
        label: 'L/R BAL',
        value: f.has('cs43131_filters')
          ? props.balanceStep === 0
            ? 'CENTER'
            : props.balanceStep < 0
            ? 'L -2dB'
            : 'R +2dB'
          : '—',
        sub: 'Channel trim',
        active: f.has('cs43131_filters') && props.balanceStep !== 0,
        available: f.has('cs43131_filters'),
      },
    ];
  }

  if (sheet === 'playback') {
    const abVal =
      props.abLoopA === null
        ? 'OFF'
        : props.abLoopB === null
        ? `A ${formatTimeMMSS(props.abLoopA)}`
        : 'A↔B ON';
    const abSub =
      props.abLoopA === null
        ? 'Tap to set A'
        : props.abLoopB === null
        ? 'Tap to set B'
        : `${formatTimeMMSS(props.abLoopA)}–${formatTimeMMSS(props.abLoopB)}`;

    return [
      {
        id: 'shuffle',
        label: 'SHUFFLE',
        value: f.has('shuffle_fy') ? (props.shuffle ? 'ON' : 'OFF') : '—',
        sub: 'Fisher-Yates',
        active: f.has('shuffle_fy') && props.shuffle,
        available: f.has('shuffle_fy'),
      },
      {
        id: 'repeat',
        label: 'REPEAT',
        value: f.has('repeat_modes')
          ? props.repeat === 'off'
            ? 'OFF'
            : props.repeat === 'all'
            ? 'ALL'
            : 'ONE'
          : '—',
        sub: 'Queue wrap',
        active: f.has('repeat_modes') && props.repeat !== 'off',
        available: f.has('repeat_modes'),
      },
      {
        id: 'ab',
        label: 'A–B LOOP',
        value: f.has('ab_loop_speed') ? abVal : '—',
        sub: abSub,
        active: f.has('ab_loop_speed') && props.abLoopA !== null,
        available: f.has('ab_loop_speed'),
      },
      {
        id: 'speed',
        label: 'SPEED',
        value: f.has('ab_loop_speed') ? `${props.playbackSpeed}×` : '1.0×',
        sub: 'Rate pitch',
        active: f.has('ab_loop_speed') && props.playbackSpeed !== 1,
        available: f.has('ab_loop_speed'),
      },
      {
        id: 'sleep',
        label: 'SLEEP',
        value: f.has('sleep_timer')
          ? props.sleepTimer === 0
            ? 'OFF'
            : `${props.sleepTimer}M`
          : '—',
        sub: 'Clean off',
        active: f.has('sleep_timer') && props.sleepTimer > 0,
        available: f.has('sleep_timer'),
      },
      {
        id: 'lock',
        label: 'TOUCH LOCK',
        value: f.has('pocket_lock') ? (props.touchLocked ? 'LOCKED' : 'OPEN') : '—',
        sub: 'Keys 0x01F',
        active: f.has('pocket_lock') && props.touchLocked,
        available: f.has('pocket_lock'),
      },
    ];
  }

  const palName =
    props.presetId === 'velvet'
      ? 'GOLD'
      : props.presetId === 'mono'
      ? 'MONO'
      : 'COBALT';
  const vizName =
    props.visualizerMode === 'off'
      ? 'PURE'
      : props.visualizerMode === 'reel'
      ? 'REEL'
      : SPECTRUM_MODE_LABELS[props.visualizerMode].short;

  return [
    {
      id: 'output',
      label: 'OUTPUT',
      value: f.has('usb_dac_output') ? OUTPUT_MODES[props.outputMode].short : '3.5MM',
      sub: OUTPUT_MODES[props.outputMode].detail.split(' · ')[0],
      active: f.has('usb_dac_output') && props.outputMode !== 'po35',
      available: f.has('usb_dac_output'),
    },
    {
      id: 'visualizer',
      label: 'STAGE',
      value: f.has('spectrum_fft') ? vizName : 'PURE',
      sub:
        props.visualizerMode === 'off'
          ? '0% FFT CPU'
          : props.visualizerMode === 'reel'
          ? '0 B spools'
          : '20-band Q15',
      active: f.has('spectrum_fft') && props.visualizerMode !== 'off',
      available: f.has('spectrum_fft'),
    },
    {
      id: 'palette',
      label: 'PALETTE',
      value: f.has('palette_switcher') ? palName : 'LOCKED',
      sub: 'RGB565 LUT',
      active: f.has('palette_switcher') && props.presetId !== 'mono',
      available: f.has('palette_switcher'),
    },
    {
      id: 'led',
      label: 'SGM LED',
      value: props.ledIndicatorsOn ? 'ON' : 'OFF',
      sub: '8 > 6 > 4 > 0',
      active: props.ledIndicatorsOn,
      available: true,
    },
    {
      id: 'info',
      label: 'WPS VIEW',
      value: props.wpsShowInfo ? 'PATH' : 'DECK',
      sub: 'Signal / Viz',
      active: props.wpsShowInfo,
      available: true,
    },
    {
      id: 'blank',
      label: 'DISPLAY',
      value: 'SLEEP',
      sub: 'Async blank',
      active: false,
      available: true,
    },
  ];
}

export const V1CanvasScreen: React.FC<V1CanvasScreenProps> = ({
  presetId,
  screen,
  cfg,
  wps,
  sbs,
  tracks,
  queueOrder,
  queuePos,
  selectedRow,
  elapsedSec,
  playState,
  batteryPct,
  volumePct,
  backlightOn,
  backlightPwm,
  unblanking,
  charging,
  ledIndicatorsOn,
  shuffle,
  repeat,
  eqPreset,
  msebPreset,
  crossfeedMode = 'off',
  dacFilter,
  gainMode,
  replayGain,
  balanceStep,
  outputMode,
  usbMode = 'adb',
  usbWriteProtect = false,
  hidPayload = 'lock_pc',
  hidLastFired = null,
  ledBeaconMode = 'auto',
  toneGenMode = 'off',
  bookmarkSec = null,
  quickDrawerOpen = false,
  sysMonitorOpen = false,
  playbackSpeed,
  abLoopA,
  abLoopB,
  touchLocked,
  sleepTimer,
  favorites,
  enabledFeatures,
  visualizerMode,
  wpsShowInfo,
  libraryFilter,
  audioEngine,
  liveAudioActive = false,
  scale = 1.05,
  fillContainer = false,
  onCycleVisualizerMode,
  onToggleWpsInfo,
  onToggleQuickDrawer,
  onToggleSysMonitor,
  onSetLibraryFilter,
  onNavigateScreen,
  onSelectTrackFromFiles,
  onSelectQueueSlot,
  onSwitchAction,
  onScrubProgress,
  onOpenQueue,
  onOpenWps,
  onPlayPause,
  onPrev,
  onNext,
  onWakeScreen,
}) => {
  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const spectrumStateRef = useRef(createSpectrumState());
  const animClockRef = useRef({ lastTs: 0, scrollPx: 0 });

  const [listScrollPx, setListScrollPx] = useState(0);
  const [isScrubbing, setIsScrubbing] = useState(false);
  const [scrubPreviewRatio, setScrubPreviewRatio] = useState<number | null>(null);
  const [inspectBand, setInspectBand] = useState<number | null>(null);
  const [lockToastUntil, setLockToastUntil] = useState<number>(0);
  const [pressFlash, setPressFlash] = useState<{
    x: number;
    y: number;
    w: number;
    h: number;
  } | null>(null);

  const dragRef = useRef<{
    active: boolean;
    mode: 'none' | 'scrub' | 'list' | 'stage';
    startX: number;
    startY: number;
    startScroll: number;
    moved: boolean;
    isHorizontalSwipe: boolean;
  }>({
    active: false,
    mode: 'none',
    startX: 0,
    startY: 0,
    startScroll: 0,
    moved: false,
    isHorizontalSwipe: false,
  });

  const activeTrackIndex = queueOrder[queuePos] ?? 0;

  useEffect(() => {
    setListScrollPx(0);
    setInspectBand(null);
    animClockRef.current.scrollPx = 0;
  }, [screen, libraryFilter, activeTrackIndex]);

  const currentTrack = tracks[activeTrackIndex] ?? tracks[0];
  const nextQueueSlot =
    queuePos + 1 < queueOrder.length
      ? queuePos + 1
      : repeat === 'all'
      ? 0
      : -1;
  const nextTrack =
    nextQueueSlot >= 0 ? tracks[queueOrder[nextQueueSlot]] : undefined;

  const isReloadStyle = presetId === 'reload' || presetId === 'velvet';
  const useSlantedGeometry =
    isReloadStyle && enabledFeatures.has('reload_scanline_ui');
  const allowMarquee = enabledFeatures.has('marquee_utf8');
  const isFav = Boolean(currentTrack && favorites.has(currentTrack.id));

  const filteredFileIndices = useMemo(() => {
    const entries = tracks.map((t, idx) => ({ t, idx }));
    if (libraryFilter === 'hires') {
      return entries
        .filter(({ t }) => t.format.includes('24-bit') || t.sampleRate.includes('96'))
        .map(({ idx }) => idx);
    }
    if (libraryFilter === 'artist') {
      return [...entries]
        .sort((a, b) => a.t.artist.localeCompare(b.t.artist))
        .map(({ idx }) => idx);
    }
    return entries.map(({ idx }) => idx);
  }, [tracks, libraryFilter]);

  const favoriteTrackIndices = useMemo(
    () =>
      tracks
        .map((t, idx) => ({ t, idx }))
        .filter(({ t }) => favorites.has(t.id))
        .map(({ idx }) => idx),
    [tracks, favorites]
  );

  const sheetItems = useMemo(() => {
    if (
      screen !== 'quick' &&
      screen !== 'playback' &&
      screen !== 'tools' &&
      screen !== 'system'
    ) {
      return [];
    }
    return buildSheetItems(screen, {
      eqPreset,
      msebPreset,
      crossfeedMode,
      dacFilter,
      gainMode,
      replayGain,
      balanceStep,
      shuffle,
      repeat,
      abLoopA,
      abLoopB,
      playbackSpeed,
      bookmarkSec,
      sleepTimer,
      touchLocked,
      outputMode,
      usbMode,
      hidPayload,
      ledBeaconMode,
      toneGenMode,
      visualizerMode,
      presetId,
      ledIndicatorsOn,
      wpsShowInfo,
      enabledFeatures,
    });
  }, [
    screen,
    eqPreset,
    msebPreset,
    crossfeedMode,
    dacFilter,
    gainMode,
    replayGain,
    balanceStep,
    shuffle,
    repeat,
    abLoopA,
    abLoopB,
    playbackSpeed,
    bookmarkSec,
    sleepTimer,
    touchLocked,
    outputMode,
    usbMode,
    hidPayload,
    ledBeaconMode,
    toneGenMode,
    visualizerMode,
    presetId,
    ledIndicatorsOn,
    wpsShowInfo,
    enabledFeatures,
  ]);

  const progressRatio =
    scrubPreviewRatio !== null
      ? scrubPreviewRatio
      : Math.max(0, Math.min(1, elapsedSec / Math.max(1, currentTrack?.durationSec ?? 1)));

  const renderStateRef = useRef({
    presetId,
    screen,
    cfg,
    wps,
    sbs,
    tracks,
    filteredFileIndices,
    queueOrder,
    queuePos,
    selectedRow,
    elapsedSec,
    playState,
    batteryPct,
    volumePct,
    backlightOn,
    backlightPwm,
    unblanking,
    charging,
    ledIndicatorsOn,
    shuffle,
    repeat,
    eqPreset,
    msebPreset,
    crossfeedMode,
    dacFilter,
    gainMode,
    replayGain,
    balanceStep,
    outputMode,
    usbMode,
    usbWriteProtect,
    hidPayload,
    hidLastFired,
    ledBeaconMode,
    toneGenMode,
    bookmarkSec,
    quickDrawerOpen,
    sysMonitorOpen,
    playbackSpeed,
    abLoopA,
    abLoopB,
    touchLocked,
    sleepTimer,
    favorites,
    favoriteTrackIndices,
    enabledFeatures,
    sheetItems,
    currentTrack,
    nextTrack,
    activeTrackIndex,
    isReloadStyle,
    useSlantedGeometry,
    allowMarquee,
    isFav,
    progressRatio,
    listScrollPx,
    isScrubbing,
    pressFlash,
    visualizerMode,
    wpsShowInfo,
    libraryFilter,
    inspectBand,
    lockToastUntil,
    audioEngine,
    liveAudioActive,
  });

  renderStateRef.current = {
    presetId,
    screen,
    cfg,
    wps,
    sbs,
    tracks,
    filteredFileIndices,
    queueOrder,
    queuePos,
    selectedRow,
    elapsedSec,
    playState,
    batteryPct,
    volumePct,
    backlightOn,
    backlightPwm,
    unblanking,
    charging,
    ledIndicatorsOn,
    shuffle,
    repeat,
    eqPreset,
    msebPreset,
    crossfeedMode,
    dacFilter,
    gainMode,
    replayGain,
    balanceStep,
    outputMode,
    usbMode,
    usbWriteProtect,
    hidPayload,
    hidLastFired,
    ledBeaconMode,
    toneGenMode,
    bookmarkSec,
    quickDrawerOpen,
    sysMonitorOpen,
    playbackSpeed,
    abLoopA,
    abLoopB,
    touchLocked,
    sleepTimer,
    favorites,
    favoriteTrackIndices,
    enabledFeatures,
    sheetItems,
    currentTrack,
    nextTrack,
    activeTrackIndex,
    isReloadStyle,
    useSlantedGeometry,
    allowMarquee,
    isFav,
    progressRatio,
    listScrollPx,
    isScrubbing,
    pressFlash,
    visualizerMode,
    wpsShowInfo,
    libraryFilter,
    inspectBand,
    lockToastUntil,
    audioEngine,
    liveAudioActive,
  };

  const triggerFlash = (x: number, y: number, w: number, h: number) => {
    setPressFlash({ x, y, w, h });
    window.setTimeout(() => setPressFlash(null), 115);
  };

  useEffect(() => {
    let rafId = 0;

    const renderFrame = (ts: number) => {
      const s = renderStateRef.current;
      const clock = animClockRef.current;
      const dt = clock.lastTs === 0 ? 1 / 60 : Math.min(0.05, (ts - clock.lastTs) / 1000);
      clock.lastTs = ts;
      clock.scrollPx = (clock.scrollPx + dt * 24) % 8000;

      const fftSample = s.audioEngine?.sampleFft();
      const trackSeed =
        (s.currentTrack?.id.charCodeAt(1) ?? 1) * 13 +
        (s.currentTrack?.durationSec ?? 180);
      const { targetBands, waveform } = computeTargetSpectrum({
        timeSec: (ts / 1000) * s.playbackSpeed,
        trackSeed,
        playing: s.playState === 'playing',
        volumePct: s.outputMode === 'lineout' ? 100 : s.volumePct,
        eqPreset: s.eqPreset,
        dacFilter: s.dacFilter,
        analyserBins: fftSample?.bins ?? null,
        analyserWave: fftSample?.wave ?? null,
        sampleRateHz: fftSample?.sampleRateHz ?? 44100,
      });

      if (s.msebPreset !== 'off' && !fftSample?.bins) {
        for (let i = 0; i < SPECTRUM_BAND_COUNT; i++) {
          if (s.msebPreset === 'warm' && i <= 5) {
            targetBands[i] = Math.min(1, targetBands[i] * 1.12);
          } else if (s.msebPreset === 'crisp' && i >= 13) {
            targetBands[i] = Math.min(1, targetBands[i] * 1.18);
          } else if (s.msebPreset === 'vocal' && i >= 7 && i <= 13) {
            targetBands[i] = Math.min(1, targetBands[i] * 1.15);
          }
        }
      }

      const spec = stepSpectrumBallistics(
        spectrumStateRef.current,
        targetBands,
        waveform,
        dt
      );

      const canvas = canvasRef.current;
      if (!canvas) {
        rafId = window.requestAnimationFrame(renderFrame);
        return;
      }
      const ctx = canvas.getContext('2d');
      if (!ctx) {
        rafId = window.requestAnimationFrame(renderFrame);
        return;
      }

      ctx.setTransform(2, 0, 0, 2, 0, 0);
      ctx.imageSmoothingEnabled = false;

      if (!s.backlightOn) {
        ctx.fillStyle = '#030406';
        ctx.fillRect(0, 0, V1_LCD_WIDTH, V1_LCD_HEIGHT);
        ctx.fillStyle = '#5D6575';
        ctx.font = pxFont(10, false);
        ctx.textBaseline = 'top';
        ctx.textAlign = 'center';
        ctx.fillText('DISPLAY OFF · TAP TO WAKE', V1_LCD_WIDTH / 2, 154);
        rafId = window.requestAnimationFrame(renderFrame);
        return;
      }

      const now = new Date();
      const hh = String(now.getHours()).padStart(2, '0');
      const mm = String(now.getMinutes()).padStart(2, '0');
      const clockStr = `${hh}:${mm}`;

      const pal =
        s.presetId === 'velvet'
          ? {
              bg: '#08080B',
              cavity: '#0D0E13',
              surface: '#13151C',
              surfaceHi: '#1C1F2A',
              hairline: '#282B38',
              gridLine: 'rgba(255,255,255,0.065)',
              accent: '#EAB308',
              accentSoft: 'rgba(234, 179, 8, 0.20)',
              accentText: '#08080B',
              secondary: '#FDE047',
              peakHot: '#FB7185',
              fg: '#F7F7F5',
              muted: '#9CA3B4',
              dim: '#62687A',
              trackBg: '#252834',
            }
          : s.presetId === 'reload'
          ? {
              bg: '#050811',
              cavity: '#080D1B',
              surface: '#0C1428',
              surfaceHi: '#132142',
              hairline: '#1D2D52',
              gridLine: 'rgba(148,197,255,0.08)',
              accent: '#2563EB',
              accentSoft: 'rgba(37, 99, 235, 0.24)',
              accentText: '#FFFFFF',
              secondary: '#38BDF8',
              peakHot: '#FACC15',
              fg: '#F4F7FC',
              muted: '#98AECB',
              dim: '#5C7396',
              trackBg: '#19294B',
            }
          : {
              bg: '#030305',
              cavity: '#08080B',
              surface: '#111116',
              surfaceHi: '#1C1C23',
              hairline: '#282831',
              gridLine: 'rgba(255,255,255,0.07)',
              accent: '#ECECF0',
              accentSoft: 'rgba(236, 236, 240, 0.16)',
              accentText: '#050507',
              secondary: '#A8A8B3',
              peakHot: '#ECECF0',
              fg: '#F4F4F6',
              muted: '#9C9CA7',
              dim: '#62626E',
              trackBg: '#272730',
            };

      ctx.fillStyle = pal.bg;
      ctx.fillRect(0, 0, V1_LCD_WIDTH, V1_LCD_HEIGHT);

      const drawBattery = (x: number, y: number) => {
        ctx.strokeStyle = pal.muted;
        ctx.lineWidth = 1;
        ctx.strokeRect(x + 0.5, y + 1.5, 16, 7);
        ctx.fillStyle = pal.muted;
        ctx.fillRect(x + 17, y + 3, 2, 4);
        const fill = Math.max(2, Math.round((s.batteryPct / 100) * 12));
        ctx.fillStyle = s.charging ? '#34D399' : pal.fg;
        ctx.fillRect(x + 2, y + 3, fill, 4);
      };

      const drawSubHeader = (title: string) => {
        ctx.fillStyle = pal.surface;
        ctx.fillRect(0, 0, V1_LCD_WIDTH, 34);

        if (s.useSlantedGeometry) {
          fillSlantedRibbon(ctx, 0, 0, 144, 34, 0.3, pal.accent);
          fillSlantedSlash(ctx, 148, 0, 2, 34, 0.3, pal.secondary);
        }

        ctx.fillStyle = pal.hairline;
        ctx.fillRect(0, 34, V1_LCD_WIDTH, 1);

        ctx.textBaseline = 'top';
        ctx.textAlign = 'left';
        ctx.font = pxFont(11, true);
        ctx.fillStyle = s.useSlantedGeometry ? pal.accentText : pal.fg;
        ctx.fillText(`‹ ${title}`, 10, 11);

        ctx.textAlign = 'right';
        ctx.font = pxFont(9, false);
        ctx.fillStyle = pal.muted;
        ctx.fillText(clockStr, 203, 12);
        drawBattery(209, 11);
        return 35;
      };

      const drawMiniNowPlayingBar = () => {
        const y = V1_LCD_HEIGHT - 34;
        ctx.fillStyle = pal.surface;
        ctx.fillRect(0, y, V1_LCD_WIDTH, 34);

        ctx.fillStyle = pal.hairline;
        ctx.fillRect(0, y, V1_LCD_WIDTH, 2);
        ctx.fillStyle = pal.accent;
        ctx.fillRect(0, y, Math.round(V1_LCD_WIDTH * s.progressRatio), 2);

        ctx.save();
        ctx.beginPath();
        ctx.rect(10, y + 4, 186, 28);
        ctx.clip();
        ctx.textBaseline = 'top';
        ctx.textAlign = 'left';
        ctx.font = pxFont(11, true);
        ctx.fillStyle = pal.fg;
        ctx.fillText(fitTextWithEllipsis(ctx, s.currentTrack.title, 184), 10, y + 11);
        ctx.restore();

        ctx.textBaseline = 'top';
        ctx.textAlign = 'right';
        ctx.font = pxFont(10, true);
        ctx.fillStyle = pal.secondary;
        ctx.fillText(s.playState === 'playing' ? '▶' : '❚❚', 228, y + 11);
      };

      const drawSheetSwitcherBar = (activeSheet: 'quick' | 'playback' | 'system') => {
        const y = V1_LCD_HEIGHT - 36;
        ctx.fillStyle = pal.surface;
        ctx.fillRect(0, y, V1_LCD_WIDTH, 36);
        ctx.fillStyle = pal.hairline;
        ctx.fillRect(0, y, V1_LCD_WIDTH, 1);

        const tabs: { id: 'quick' | 'playback' | 'system'; label: string }[] = [
          { id: 'quick', label: 'AUDIO' },
          { id: 'playback', label: 'PLAY' },
          { id: 'system', label: 'SYSTEM' },
        ];
        const tw = V1_LCD_WIDTH / 3;
        tabs.forEach((tab, idx) => {
          const tx = idx * tw;
          const active = tab.id === activeSheet;
          if (active) {
            ctx.fillStyle = pal.surfaceHi;
            ctx.fillRect(tx, y + 1, tw, 35);
            ctx.fillStyle = pal.accent;
            ctx.fillRect(tx, y, tw, 2);
          }
          if (idx > 0) {
            ctx.fillStyle = pal.hairline;
            ctx.fillRect(tx, y, 1, 36);
          }
          ctx.textAlign = 'center';
          ctx.textBaseline = 'top';
          ctx.font = pxFont(9.5, active);
          ctx.fillStyle = active ? pal.fg : pal.muted;
          ctx.fillText(tab.label, Math.round(tx + tw / 2), y + 13);
        });
      };

      // ============================================================
      // 0. MAIN MENU — Hero Now Playing + 6-Tile 2x3 Lo-Fi Hub
      // ============================================================
      if (s.screen === 'menu') {
        ctx.textBaseline = 'top';
        ctx.font = pxFont(9.5, false);
        ctx.textAlign = 'left';
        ctx.fillStyle = pal.fg;
        ctx.fillText(clockStr, 10, 8);

        ctx.textAlign = 'center';
        ctx.font = pxFont(10, true);
        ctx.fillStyle = s.touchLocked ? pal.peakHot : pal.muted;
        ctx.fillText(s.touchLocked ? 'LOCKED' : 'VARIATIONS V1', 120, 8);

        drawBattery(210, 8);

        const hx = 8;
        const hy = 26;
        const hw = 224;
        const hhCard = 68;

        ctx.save();
        ctx.beginPath();
        ctx.rect(hx, hy, hw, hhCard);
        ctx.clip();

        ctx.fillStyle = pal.cavity;
        ctx.fillRect(hx, hy, hw, hhCard);

        if (s.useSlantedGeometry) {
          fillSlantedRibbon(ctx, hx, hy, 152, hhCard, 0.28, pal.accent);
          fillSlantedSlash(ctx, hx + 156, hy, 2, hhCard, 0.28, pal.secondary);
        } else {
          ctx.fillStyle = pal.accent;
          ctx.fillRect(hx, hy, 3, hhCard);
        }

        ctx.textAlign = 'left';
        ctx.font = pxFont(8.5, true);
        ctx.fillStyle = s.useSlantedGeometry ? pal.accentText : pal.muted;
        ctx.globalAlpha = 0.85;
        ctx.fillText(s.playState === 'playing' ? 'NOW PLAYING' : 'PAUSED', hx + 10, hy + 9);
        ctx.globalAlpha = 1;

        ctx.save();
        ctx.beginPath();
        ctx.rect(hx + 10, hy + 22, 134, 18);
        ctx.clip();
        ctx.font = pxFont(12, true);
        ctx.fillStyle = s.useSlantedGeometry ? pal.accentText : pal.fg;
        drawScrollingText(
          ctx,
          s.currentTrack.title,
          hx + 10,
          hy + 23,
          132,
          clock.scrollPx,
          s.allowMarquee
        );
        ctx.restore();

        ctx.font = pxFont(10, false);
        ctx.fillStyle = s.useSlantedGeometry ? pal.accentText : pal.muted;
        ctx.globalAlpha = 0.86;
        ctx.fillText(
          fitTextWithEllipsis(ctx, s.currentTrack.artist, 126),
          hx + 10,
          hy + 43
        );
        ctx.globalAlpha = 1;

        if (s.visualizerMode !== 'off') {
          for (let b = 0; b < 10; b++) {
            const val = spec.bands[b * 2];
            const bx = hx + hw - 56 + b * 5;
            const bh = Math.max(2, Math.round(val * 26));
            ctx.fillStyle = pal.secondary;
            ctx.fillRect(bx, hy + 52 - bh, 3, bh);
          }
        } else {
          ctx.textAlign = 'right';
          ctx.font = pxFont(8.5, true);
          ctx.fillStyle = pal.muted;
          ctx.fillText('PURE', hx + hw - 10, hy + 26);
          ctx.fillText('DIRECT', hx + hw - 10, hy + 38);
        }

        ctx.fillStyle = 'rgba(0,0,0,0.45)';
        ctx.fillRect(hx, hy + hhCard - 2, hw, 2);
        ctx.fillStyle = pal.secondary;
        ctx.fillRect(hx, hy + hhCard - 2, Math.round(hw * s.progressRatio), 2);

        ctx.restore();
        ctx.strokeStyle = s.selectedRow === 0 ? pal.secondary : pal.hairline;
        ctx.lineWidth = s.selectedRow === 0 ? 1.5 : 1;
        ctx.strokeRect(hx + 0.5, hy + 0.5, hw - 1, hhCard - 1);

        const tiles: {
          idx: string;
          label: string;
          sub: string;
          highlight?: boolean;
        }[] = [
          { idx: '01', label: 'Library', sub: `${s.tracks.length} files` },
          {
            idx: '02',
            label: 'Queue',
            sub: s.shuffle ? 'Shuffle On' : 'Sequential',
            highlight: s.shuffle,
          },
          {
            idx: '03',
            label: 'Favorites',
            sub: `${s.favorites.size} starred`,
            highlight: s.favorites.size > 0,
          },
          {
            idx: '04',
            label: 'Audio',
            sub: `${EQ_PRESETS[s.eqPreset].short} · ${MSEB_PRESETS[s.msebPreset].short}`,
            highlight: s.eqPreset !== 'flat' || s.msebPreset !== 'off',
          },
          {
            idx: '05',
            label: 'Playback',
            sub:
              s.abLoopA !== null
                ? 'A–B Active'
                : s.playbackSpeed !== 1
                ? `Speed ${s.playbackSpeed}×`
                : `RPT ${s.repeat.toUpperCase()}`,
            highlight: s.abLoopA !== null || s.playbackSpeed !== 1,
          },
          {
            idx: '06',
            label: 'System',
            sub: `${OUTPUT_MODES[s.outputMode].short} · ${s.gainMode === 'high' ? 'HI' : 'LO'}`,
            highlight: s.outputMode !== 'po35',
          },
        ];

        const gx = 8;
        const gy = 100;
        const cellW = 112;
        const cellH = 64;

        ctx.fillStyle = pal.surface;
        ctx.fillRect(gx, gy, cellW * 2, cellH * 3);

        tiles.forEach((tile, i) => {
          const col = i % 2;
          const row = Math.floor(i / 2);
          const tx = gx + col * cellW;
          const ty = gy + row * cellH;
          const isFocus = s.selectedRow === i + 1;

          if (isFocus) {
            ctx.fillStyle = pal.surfaceHi;
            ctx.fillRect(tx, ty, cellW, cellH);
            ctx.fillStyle = pal.accent;
            ctx.fillRect(tx, ty, cellW, 2);
          }

          ctx.textAlign = 'left';
          ctx.textBaseline = 'top';
          ctx.font = pxFont(8.5, true);
          ctx.fillStyle = tile.highlight ? pal.secondary : pal.dim;
          ctx.fillText(tile.idx, tx + 10, ty + 9);

          ctx.font = pxFont(12, true);
          ctx.fillStyle = pal.fg;
          ctx.fillText(tile.label, tx + 10, ty + 24);

          ctx.font = pxFont(9, false);
          ctx.fillStyle = pal.muted;
          ctx.fillText(fitTextWithEllipsis(ctx, tile.sub, cellW - 18), tx + 10, ty + 44);
        });

        ctx.strokeStyle = pal.hairline;
        ctx.lineWidth = 1;
        ctx.strokeRect(gx + 0.5, gy + 0.5, cellW * 2 - 1, cellH * 3 - 1);
        ctx.fillStyle = pal.hairline;
        ctx.fillRect(gx + cellW, gy, 1, cellH * 3);
        ctx.fillRect(gx, gy + cellH, cellW * 2, 1);
        ctx.fillRect(gx, gy + cellH * 2, cellW * 2, 1);

        ctx.fillStyle = pal.hairline;
        ctx.fillRect(8, 297, 224, 1);
        ctx.textAlign = 'left';
        ctx.textBaseline = 'top';
        ctx.font = pxFont(9, false);
        ctx.fillStyle = pal.muted;
        ctx.fillText(
          `${s.currentTrack.format.split(' ')[0]} ${s.currentTrack.sampleRate.replace(' kHz', 'k')} · ${s.gainMode === 'high' ? 'GAIN H' : 'GAIN L'}`,
          10,
          304
        );
        ctx.textAlign = 'right';
        ctx.fillStyle = s.outputMode === 'lineout' ? pal.secondary : pal.fg;
        ctx.fillText(
          s.outputMode === 'lineout' ? 'LO 0dB' : `VOL ${s.volumePct}%`,
          230,
          304
        );
      }

      // ============================================================
      // 1. NOW PLAYING — Clean Sophisticated Lo-Fi Pixel Deck
      // ============================================================
      if (s.screen === 'wps') {
        if (!s.isReloadStyle && s.presetId === 'lite') {
          const tokenCtx: PlayerEvalState = {
            title: s.currentTrack?.title ?? '',
            filename: s.currentTrack?.filename ?? '',
            artist: s.currentTrack?.artist ?? '',
            albumArtist: s.currentTrack?.albumArtist ?? '',
            elapsedSec: s.elapsedSec,
            durationSec: s.currentTrack?.durationSec ?? 1,
            status:
              s.playState === 'playing'
                ? 'play'
                : s.playState === 'paused'
                ? 'pause'
                : 'stop',
            batteryPct: s.batteryPct,
            clockHours: hh,
            clockMinutes: mm,
            screenTitle: 'Now Playing',
          };
          for (const vp of s.wps.viewports) {
            ctx.save();
            ctx.beginPath();
            ctx.rect(vp.x, vp.y, vp.w, vp.h);
            ctx.clip();
            ctx.fillStyle = vp.bg;
            ctx.fillRect(vp.x, vp.y, vp.w, vp.h);
            for (const pb of vp.progressBars) {
              const bx = vp.x + pb.x;
              const by = vp.y + pb.y;
              ctx.fillStyle = vp.bg;
              ctx.fillRect(bx, by, pb.w, pb.h);
              ctx.fillStyle = vp.fg;
              ctx.fillRect(bx, by, Math.round(pb.w * s.progressRatio), pb.h);
            }
            ctx.font = pxFont(vp.fontId === 2 ? 9.5 : 11.5, vp.fontId === 2);
            ctx.fillStyle = vp.fg;
            ctx.textBaseline = 'top';
            vp.lines.forEach((rawLine, lineIdx) => {
              const evalRes = evaluateSkinLine(rawLine, tokenCtx);
              const ly = vp.y + lineIdx * 20;
              if (evalRes.left) {
                ctx.textAlign = 'left';
                drawScrollingText(
                  ctx,
                  evalRes.left,
                  vp.x,
                  ly + 2,
                  vp.w,
                  clock.scrollPx,
                  evalRes.scroll && s.allowMarquee
                );
              }
              if (evalRes.center) {
                ctx.textAlign = 'center';
                ctx.fillText(evalRes.center, vp.x + vp.w / 2, ly + 2);
              }
              if (evalRes.right) {
                ctx.textAlign = 'right';
                ctx.fillText(evalRes.right, vp.x + vp.w, ly + 2);
              }
            });
            ctx.restore();
          }
        } else {
          // 1) Minimal Status Row (y=0..26)
          ctx.textBaseline = 'top';
          ctx.textAlign = 'left';
          ctx.font = pxFont(10, true);
          ctx.fillStyle = pal.fg;
          ctx.fillText('‹ MENU', 10, 8);

          const shortCodec = s.currentTrack.format.split(' ')[0];
          ctx.textAlign = 'center';
          ctx.font = pxFont(9, false);
          ctx.fillStyle = s.touchLocked
            ? pal.peakHot
            : s.playState === 'playing'
            ? pal.muted
            : pal.secondary;
          ctx.fillText(
            s.touchLocked
              ? 'LOCKED · TAP TOP'
              : s.playState === 'playing'
              ? `${shortCodec} ${s.currentTrack.sampleRate.replace(' kHz', 'k')} · ${DAC_FILTERS[s.dacFilter].short}`
              : s.playState === 'paused'
              ? 'PAUSED'
              : 'STOPPED',
            126,
            8
          );

          drawBattery(210, 8);

          // 2) CLEAN SOPHISTICATED LO-FI GRAPHIC STAGE (x=8..232, y=28..146, 224x118)
          const sx = 8;
          const sy = 28;
          const sw = 224;
          const sh = 118;

          ctx.save();
          ctx.beginPath();
          ctx.rect(sx, sy, sw, sh);
          ctx.clip();

          ctx.fillStyle = pal.cavity;
          ctx.fillRect(sx, sy, sw, sh);

          // Subtle 1px hardware phosphor scanlines across stage cavity
          ctx.fillStyle = 'rgba(255,255,255,0.02)';
          for (let scanY = sy + 20; scanY < sy + sh; scanY += 3) {
            ctx.fillRect(sx, scanY, sw, 1);
          }

          // Top stage header bar (y=28..48)
          ctx.fillStyle = pal.surface;
          ctx.fillRect(sx, sy, sw, 20);

          if (s.useSlantedGeometry) {
            fillSlantedRibbon(ctx, sx, sy, 74, 20, 0.35, pal.accent);
            fillSlantedSlash(ctx, sx + 77, sy, 2, 20, 0.35, pal.secondary);
          } else {
            ctx.fillStyle = pal.accent;
            ctx.fillRect(sx, sy, 3, 20);
          }

          const trackNum = String(s.queuePos + 1).padStart(2, '0');
          const totalNum = String(s.queueOrder.length).padStart(2, '0');
          ctx.textAlign = 'left';
          ctx.textBaseline = 'top';
          ctx.font = pxFont(9.5, true);
          ctx.fillStyle = s.useSlantedGeometry ? pal.accentText : pal.fg;
          ctx.fillText(`${trackNum}/${totalNum}`, sx + 8, sy + 5);

          ctx.textAlign = 'right';
          ctx.font = pxFont(8.5, true);
          if (s.wpsShowInfo) {
            ctx.fillStyle = pal.secondary;
            ctx.fillText('SIGNAL PATH ›', sx + sw - 7, sy + 6);
          } else if (
            s.inspectBand !== null &&
            s.visualizerMode !== 'off' &&
            s.visualizerMode !== 'reel'
          ) {
            const hz = SPECTRUM_BAND_FREQS_HZ[s.inspectBand];
            const db = amplitudeToDb(spec.bands[s.inspectBand]);
            ctx.fillStyle = pal.secondary;
            ctx.fillText(`${formatBandFrequency(hz)} · ${db.toFixed(1)}dB`, sx + sw - 7, sy + 6);
          } else {
            ctx.fillStyle = s.liveAudioActive ? pal.secondary : pal.muted;
            const modeTag =
              s.visualizerMode === 'off'
                ? 'PURE DIRECT'
                : s.visualizerMode === 'reel'
                ? 'TAPE REEL'
                : SPECTRUM_MODE_LABELS[s.visualizerMode].short;
            ctx.fillText(
              s.liveAudioActive &&
                s.visualizerMode !== 'off' &&
                s.visualizerMode !== 'reel'
                ? `FFT · ${modeTag}`
                : `${modeTag} · PATH`,
              sx + sw - 7,
              sy + 6
            );
          }

          if (s.wpsShowInfo) {
            // SIGNAL PATH ENGINEERING READOUT
            const rows: [string, string, boolean][] = [
              ['SRC', `${s.currentTrack.format} · ${s.currentTrack.sampleRate}`, false],
              [
                'DSP',
                `EQ ${EQ_PRESETS[s.eqPreset].short} · MSEB ${MSEB_PRESETS[s.msebPreset].short} · RG ${s.replayGain.toUpperCase()}`,
                s.eqPreset !== 'flat' || s.msebPreset !== 'off',
              ],
              [
                'DAC',
                `2×CS43131 ${DAC_FILTERS[s.dacFilter].short} · GAIN ${s.gainMode === 'high' ? 'HI' : 'LO'}`,
                true,
              ],
              [
                'OUT',
                `${OUTPUT_MODES[s.outputMode].short} · BAL ${s.balanceStep === 0 ? 'C' : s.balanceStep < 0 ? 'L2' : 'R2'} · ${s.playbackSpeed}×`,
                s.outputMode !== 'po35' || s.playbackSpeed !== 1,
              ],
              ['FILE', s.currentTrack.filename, false],
            ];

            rows.forEach(([k, v, hi], idx) => {
              const ry = sy + 26 + idx * 17.5;
              if (idx > 0) {
                ctx.fillStyle = pal.gridLine;
                ctx.fillRect(sx + 8, ry - 3, sw - 16, 1);
              }
              ctx.textAlign = 'left';
              ctx.font = pxFont(8.5, true);
              ctx.fillStyle = pal.dim;
              ctx.fillText(k, sx + 8, ry);

              ctx.font = pxFont(8.5, hi);
              ctx.fillStyle = hi ? pal.secondary : pal.fg;
              ctx.fillText(fitTextWithEllipsis(ctx, v, sw - 54), sx + 44, ry);
            });
          } else if (s.visualizerMode === 'reel') {
            // MINIMAL ANALOG TAPE REEL (ZERO BITMAPS)
            const leftLv =
              (spec.bands[1] + spec.bands[3] + spec.bands[6] + spec.bands[9]) / 4;
            const rightLv =
              (spec.bands[2] + spec.bands[5] + spec.bands[8] + spec.bands[12]) / 4;
            drawTapeReelStage(
              ctx,
              sx,
              sy,
              sw,
              sh,
              clock.reelAngle,
              s.progressRatio,
              leftLv,
              rightLv,
              pal
            );
          } else if (s.visualizerMode === 'off') {
            // PURE DIRECT MINIMALIST HI-FI READOUT
            ctx.textAlign = 'center';
            ctx.textBaseline = 'top';
            ctx.font = pxFont(15, true);
            ctx.fillStyle = pal.fg;
            ctx.fillText(
              `${shortCodec} ${s.currentTrack.sampleRate}`,
              sx + sw / 2,
              sy + 44
            );

            ctx.font = pxFont(9, false);
            ctx.fillStyle = pal.secondary;
            ctx.fillText(
              `CS43131 ${DAC_FILTERS[s.dacFilter].short} · GAIN ${s.gainMode === 'high' ? 'HI' : 'LO'} · ${OUTPUT_MODES[s.outputMode].short}`,
              sx + sw / 2,
              sy + 72
            );

            ctx.font = pxFont(8, false);
            ctx.fillStyle = pal.dim;
            ctx.fillText('PURE DIRECT · 0% FFT CPU', sx + sw / 2, sy + 95);
          } else {
            // ACTIVE 20-BAND PIXEL SPECTRUM ANALYZER
            const px = sx + 6;
            const py = sy + 26;
            const pw = sw - 12;
            const ph = 74;

            ctx.fillStyle = pal.gridLine;
            for (let g = 0; g <= 3; g++) {
              const gyLine = py + Math.round((g / 3) * ph);
              ctx.fillRect(px, gyLine, pw, 1);
            }
            for (let v = 1; v < 5; v++) {
              const vx = px + Math.round((v / 5) * pw);
              ctx.fillRect(vx, py, 1, ph);
            }

            const n = SPECTRUM_BAND_COUNT;
            const slotW = pw / n;

            if (s.visualizerMode === 'bars') {
              for (let i = 0; i < n; i++) {
                const amp = spec.bands[i];
                const pk = spec.peaks[i];
                const bx = Math.round(px + i * slotW + 1);
                const bw = Math.max(4, Math.floor(slotW - 2.4));
                // Quantize bar height to crisp 2px pixel steps for authentic lo-fi LCD precision
                const bh = Math.max(2, Math.round((amp * (ph - 4)) / 2) * 2);
                const isInspected = s.inspectBand === i;

                ctx.fillStyle = isInspected
                  ? pal.fg
                  : i >= 15
                  ? pal.secondary
                  : pal.accent;
                ctx.globalAlpha = isInspected ? 1 : 0.92;
                ctx.fillRect(bx, py + ph - bh, bw, bh);

                if (bh > 8) {
                  ctx.fillStyle = pal.fg;
                  ctx.globalAlpha = 0.25;
                  ctx.fillRect(bx, py + ph - bh, bw, 2);
                }
                ctx.globalAlpha = 1;

                const pkY =
                  py + ph - Math.max(4, Math.round((pk * (ph - 4)) / 2) * 2);
                ctx.fillStyle = pk > 0.82 ? pal.peakHot : pal.fg;
                ctx.fillRect(bx, pkY - 2, bw, 2);
              }
            } else if (s.visualizerMode === 'curve') {
              ctx.beginPath();
              ctx.moveTo(px, py + ph);
              for (let i = 0; i < n; i++) {
                const cx = px + (i + 0.5) * slotW;
                const cy = py + ph - Math.max(2, spec.bands[i] * (ph - 4));
                if (i === 0) ctx.lineTo(cx, cy);
                else {
                  const prevX = px + (i - 0.5) * slotW;
                  const prevY = py + ph - Math.max(2, spec.bands[i - 1] * (ph - 4));
                  const midX = (prevX + cx) / 2;
                  ctx.quadraticCurveTo(prevX, prevY, midX, (prevY + cy) / 2);
                  if (i === n - 1) ctx.lineTo(cx, cy);
                }
              }
              ctx.lineTo(px + pw, py + ph);
              ctx.closePath();
              ctx.fillStyle = pal.accentSoft;
              ctx.fill();

              ctx.beginPath();
              for (let i = 0; i < n; i++) {
                const cx = px + (i + 0.5) * slotW;
                const cy = py + ph - Math.max(2, spec.bands[i] * (ph - 4));
                if (i === 0) ctx.moveTo(cx, cy);
                else {
                  const prevX = px + (i - 0.5) * slotW;
                  const prevY = py + ph - Math.max(2, spec.bands[i - 1] * (ph - 4));
                  const midX = (prevX + cx) / 2;
                  ctx.quadraticCurveTo(prevX, prevY, midX, (prevY + cy) / 2);
                  if (i === n - 1) ctx.lineTo(cx, cy);
                }
              }
              ctx.strokeStyle = pal.secondary;
              ctx.lineWidth = 1.6;
              ctx.stroke();

              ctx.beginPath();
              for (let i = 0; i < n; i++) {
                const cx = px + (i + 0.5) * slotW;
                const cy = py + ph - Math.max(2, spec.peaks[i] * (ph - 4));
                if (i === 0) ctx.moveTo(cx, cy);
                else ctx.lineTo(cx, cy);
              }
              ctx.strokeStyle = pal.fg;
              ctx.globalAlpha = 0.45;
              ctx.lineWidth = 1;
              ctx.stroke();
              ctx.globalAlpha = 1;
            } else if (s.visualizerMode === 'scope') {
              const midY = py + ph / 2;
              ctx.fillStyle = pal.hairline;
              ctx.fillRect(px, midY, pw, 1);

              ctx.beginPath();
              for (let i = 0; i < spec.waveform.length; i++) {
                const wx = px + (i / (spec.waveform.length - 1)) * pw;
                const wy = midY - spec.waveform[i] * (ph * 0.42) * -0.7;
                if (i === 0) ctx.moveTo(wx, wy);
                else ctx.lineTo(wx, wy);
              }
              ctx.strokeStyle = pal.accent;
              ctx.globalAlpha = 0.55;
              ctx.lineWidth = 1.3;
              ctx.stroke();
              ctx.globalAlpha = 1;

              ctx.beginPath();
              for (let i = 0; i < spec.waveform.length; i++) {
                const wx = px + (i / (spec.waveform.length - 1)) * pw;
                const wy = midY - spec.waveform[i] * (ph * 0.44);
                if (i === 0) ctx.moveTo(wx, wy);
                else ctx.lineTo(wx, wy);
              }
              ctx.strokeStyle = pal.secondary;
              ctx.lineWidth = 1.7;
              ctx.stroke();
            } else {
              const rows = 14;
              const segStep = ph / rows;
              for (let i = 0; i < n; i++) {
                const litRows = Math.round(spec.bands[i] * rows);
                const pkRow = Math.min(rows - 1, Math.floor(spec.peaks[i] * rows));
                const bx = Math.round(px + i * slotW + 1);
                const bw = Math.max(4, Math.floor(slotW - 2.4));

                for (let r = 0; r < rows; r++) {
                  const ry = Math.round(py + ph - (r + 1) * segStep + 1);
                  const shSeg = Math.max(2, Math.floor(segStep - 1.8));
                  if (r < litRows) {
                    ctx.fillStyle =
                      s.inspectBand === i
                        ? pal.fg
                        : r >= 11
                        ? pal.peakHot
                        : r >= 8
                        ? pal.secondary
                        : pal.accent;
                    ctx.fillRect(bx, ry, bw, shSeg);
                  } else if (r === pkRow && spec.peaks[i] > 0.05) {
                    ctx.fillStyle = pal.fg;
                    ctx.fillRect(bx, ry, bw, shSeg);
                  } else {
                    ctx.fillStyle = pal.gridLine;
                    ctx.fillRect(bx, ry, bw, shSeg);
                  }
                }
              }
            }

            if (s.inspectBand !== null) {
              const cx = Math.round(px + (s.inspectBand + 0.5) * slotW);
              const cy = Math.round(
                py + ph - Math.max(2, spec.bands[s.inspectBand] * (ph - 4))
              );
              ctx.fillStyle = pal.fg;
              ctx.globalAlpha = 0.55;
              ctx.fillRect(cx, py, 1, ph);
              ctx.globalAlpha = 1;
              ctx.fillStyle = pal.secondary;
              ctx.fillRect(cx - 2, cy - 2, 5, 5);
            }

            const axisTicks: [string, number][] = [
              ['63', 0.08],
              ['250', 0.3],
              ['1k', 0.52],
              ['4k', 0.74],
              ['16k', 0.94],
            ];
            ctx.font = pxFont(8, false);
            ctx.fillStyle = pal.dim;
            ctx.textBaseline = 'top';
            axisTicks.forEach(([lbl, pos]) => {
              ctx.textAlign = 'center';
              ctx.fillText(lbl, px + Math.round(pw * pos), py + ph + 3);
            });
          }

          ctx.restore();
          ctx.strokeStyle = pal.hairline;
          ctx.lineWidth = 1;
          ctx.strokeRect(sx + 0.5, sy + 0.5, sw - 1, sh - 1);

          // 3) Crisp Bold Track Title (Korean/JP/VN/EN) + Regular Artist + Star (y=153..198)
          ctx.save();
          ctx.beginPath();
          ctx.rect(10, 153, 190, 22);
          ctx.clip();
          ctx.textAlign = 'left';
          ctx.textBaseline = 'top';
          ctx.fillStyle = pal.fg;
          ctx.font = pxFont(14, true);
          drawScrollingText(
            ctx,
            s.currentTrack.title,
            10,
            155,
            188,
            clock.scrollPx,
            s.allowMarquee
          );
          ctx.restore();

          if (s.enabledFeatures.has('favorites')) {
            ctx.textAlign = 'right';
            ctx.textBaseline = 'top';
            ctx.font = pxFont(14, true);
            ctx.fillStyle = s.isFav ? '#FACC15' : pal.dim;
            ctx.fillText(s.isFav ? '★' : '☆', 230, 155);
          }

          const rightFlags: string[] = [];
          if (s.abLoopA !== null) rightFlags.push(s.abLoopB !== null ? 'A–B' : 'A…');
          if (s.playbackSpeed !== 1) rightFlags.push(`${s.playbackSpeed}×`);
          const flagText = rightFlags.join(' ');
          const artistMaxW = flagText ? 168 : 218;

          ctx.save();
          ctx.beginPath();
          ctx.rect(10, 178, artistMaxW + 2, 18);
          ctx.clip();
          ctx.textAlign = 'left';
          ctx.textBaseline = 'top';
          ctx.fillStyle = pal.muted;
          ctx.font = pxFont(10.5, false);
          drawScrollingText(
            ctx,
            s.currentTrack.artist,
            10,
            180,
            artistMaxW,
            clock.scrollPx,
            s.allowMarquee
          );
          ctx.restore();

          if (flagText) {
            ctx.textAlign = 'right';
            ctx.textBaseline = 'top';
            ctx.font = pxFont(9, true);
            ctx.fillStyle = pal.secondary;
            ctx.fillText(flagText, 230, 181);
          }

          // 4) Razor Progress Rail + A–B Loop Span Markers + Playhead
          const barX = 10;
          const barW = 220;
          const trackH = s.isScrubbing ? 6 : 3;
          const barY = s.isScrubbing ? 209 : 211;
          const fillW = Math.round(barW * s.progressRatio);
          const dur = Math.max(1, s.currentTrack.durationSec);

          ctx.fillStyle = pal.trackBg;
          ctx.fillRect(barX, barY, barW, trackH);
          if (fillW > 0) {
            ctx.fillStyle = pal.accent;
            ctx.fillRect(barX, barY, fillW, trackH);
          }

          if (s.abLoopA !== null) {
            const ax = barX + Math.round((Math.min(dur, s.abLoopA) / dur) * barW);
            if (s.abLoopB !== null && s.abLoopB > s.abLoopA) {
              const bx = barX + Math.round((Math.min(dur, s.abLoopB) / dur) * barW);
              ctx.fillStyle = pal.secondary;
              ctx.fillRect(ax, barY, Math.max(2, bx - ax), trackH);
              ctx.fillRect(bx, barY - 4, 2, trackH + 7);
              ctx.font = pxFont(7.5, true);
              ctx.textAlign = 'center';
              ctx.textBaseline = 'top';
              ctx.fillText('B', bx, barY - 12);
            }
            ctx.fillStyle = pal.secondary;
            ctx.fillRect(ax, barY - 4, 2, trackH + 7);
            ctx.font = pxFont(7.5, true);
            ctx.textAlign = 'center';
            ctx.textBaseline = 'top';
            ctx.fillText('A', ax, barY - 12);
          }

          const needleX = Math.max(barX, Math.min(barX + barW - 3, barX + fillW - 1));
          ctx.fillStyle = pal.fg;
          ctx.fillRect(
            needleX,
            barY - (s.isScrubbing ? 5 : 4),
            3,
            trackH + (s.isScrubbing ? 10 : 8)
          );

          const displaySec = Math.round(s.progressRatio * dur);
          ctx.font = pxFont(9.5, false);
          ctx.textBaseline = 'top';
          ctx.textAlign = 'left';
          ctx.fillStyle = s.isScrubbing ? pal.secondary : pal.fg;
          ctx.fillText(formatTimeMMSS(displaySec), 10, 223);
          ctx.textAlign = 'right';
          ctx.fillStyle = pal.muted;
          ctx.fillText(formatTimeMMSS(dur), 230, 223);

          // 5) Crisp 5-Zone Thumb Transport Deck (y=244..288)
          const btnY = 266;

          const shfOn = s.enabledFeatures.has('shuffle_fy') && s.shuffle;
          drawShuffleIcon(ctx, 25, btnY, shfOn ? pal.secondary : pal.dim);
          if (shfOn) {
            ctx.fillStyle = pal.secondary;
            ctx.fillRect(21, btnY + 12, 8, 2);
          }

          drawPrevIcon(ctx, 70, btnY, pal.fg);

          ctx.fillStyle = pal.accent;
          ctx.fillRect(94, btnY - 17, 52, 34);
          if (s.useSlantedGeometry) {
            // Subtle crisp corner step detail on primary Play/Pause key
            ctx.fillStyle = pal.secondary;
            ctx.fillRect(94, btnY - 17, 52, 2);
          }
          drawPlayPauseIcon(ctx, 120, btnY, s.playState === 'playing', pal.accentText);

          drawNextIcon(ctx, 170, btnY, pal.fg);

          const rptOn = s.enabledFeatures.has('repeat_modes') && s.repeat !== 'off';
          drawRepeatIcon(ctx, 215, btnY, s.repeat, rptOn ? pal.secondary : pal.dim);
          if (rptOn) {
            ctx.fillStyle = pal.secondary;
            ctx.fillRect(211, btnY + 12, 8, 2);
          }

          // 6) Clean Hairline Up-Next & Output Footer (y=295..320)
          ctx.fillStyle = pal.hairline;
          ctx.fillRect(8, 295, 224, 1);

          ctx.save();
          ctx.beginPath();
          ctx.rect(10, 299, 160, 18);
          ctx.clip();
          ctx.textAlign = 'left';
          ctx.textBaseline = 'top';
          ctx.font = pxFont(9, true);
          ctx.fillStyle = pal.secondary;
          ctx.fillText('NEXT', 10, 304);
          ctx.font = pxFont(10, false);
          ctx.fillStyle = pal.fg;
          ctx.fillText(
            fitTextWithEllipsis(
              ctx,
              s.nextTrack ? `${s.nextTrack.title} ›` : 'End of queue',
              120
            ),
            46,
            303
          );
          ctx.restore();

          ctx.textAlign = 'right';
          ctx.textBaseline = 'top';
          ctx.font = pxFont(9, true);
          ctx.fillStyle = s.outputMode === 'lineout' ? pal.secondary : pal.muted;
          ctx.fillText(
            s.outputMode === 'lineout' ? 'LO 0dB' : `VOL ${s.volumePct}%`,
            230,
            304
          );
        }
      }

      // ============================================================
      // 2. LIBRARY / QUEUE / FAVORITES — Crisp Pixel Scrollable Lists
      // ============================================================
      if (s.screen === 'files' || s.screen === 'queue' || s.screen === 'favorites') {
        const headerTitle =
          s.screen === 'files'
            ? 'LIBRARY'
            : s.screen === 'queue'
            ? 'QUEUE'
            : 'FAVORITES';
        let listTop = drawSubHeader(headerTitle);

        if (s.screen === 'files') {
          const filterY = listTop;
          const filterH = 26;
          ctx.fillStyle = pal.cavity;
          ctx.fillRect(0, filterY, V1_LCD_WIDTH, filterH);
          ctx.fillStyle = pal.hairline;
          ctx.fillRect(0, filterY + filterH - 1, V1_LCD_WIDTH, 1);

          const filters: { id: LibraryFilter; label: string }[] = [
            { id: 'all', label: `ALL (${s.tracks.length})` },
            { id: 'hires', label: 'HI-RES' },
            { id: 'artist', label: 'ARTIST' },
          ];
          const fw = V1_LCD_WIDTH / 3;
          filters.forEach((flt, idx) => {
            const fx = idx * fw;
            const active = s.libraryFilter === flt.id;
            if (active) {
              ctx.fillStyle = pal.accent;
              ctx.fillRect(fx + 10, filterY + filterH - 2, fw - 20, 2);
            }
            ctx.textAlign = 'center';
            ctx.textBaseline = 'top';
            ctx.font = pxFont(8.5, active);
            ctx.fillStyle = active ? pal.fg : pal.muted;
            ctx.fillText(flt.label, Math.round(fx + fw / 2), filterY + 9);
          });
          listTop += filterH;
        }

        const listBottom = V1_LCD_HEIGHT - 34;
        const rowH = 46;

        const rowIndices: number[] =
          s.screen === 'queue'
            ? s.queueOrder
            : s.screen === 'favorites'
            ? s.favoriteTrackIndices
            : s.filteredFileIndices;

        ctx.save();
        ctx.beginPath();
        ctx.rect(0, listTop, V1_LCD_WIDTH, listBottom - listTop);
        ctx.clip();

        if (rowIndices.length === 0) {
          ctx.textAlign = 'center';
          ctx.textBaseline = 'top';
          ctx.font = pxFont(11, false);
          ctx.fillStyle = pal.muted;
          ctx.fillText('No matching tracks', V1_LCD_WIDTH / 2, listTop + 56);
        } else {
          rowIndices.forEach((trackIdx, listIdx) => {
            const tr = s.tracks[trackIdx];
            if (!tr) return;
            const ry = Math.round(listTop + listIdx * rowH - s.listScrollPx);
            if (ry + rowH < listTop || ry > listBottom) return;

            const isPlayingRow =
              s.screen === 'queue'
                ? listIdx === s.queuePos
                : trackIdx === s.activeTrackIndex;
            const isSelected = listIdx === s.selectedRow;

            if (isPlayingRow) {
              ctx.fillStyle = pal.surfaceHi;
              ctx.fillRect(0, ry, V1_LCD_WIDTH, rowH);
              ctx.fillStyle = pal.accent;
              ctx.fillRect(0, ry, 3, rowH);
            } else if (isSelected) {
              ctx.fillStyle = pal.surface;
              ctx.fillRect(0, ry, V1_LCD_WIDTH, rowH);
            }

            ctx.fillStyle = pal.hairline;
            ctx.fillRect(10, ry + rowH - 1, V1_LCD_WIDTH - 20, 1);

            ctx.textAlign = 'left';
            ctx.textBaseline = 'top';
            ctx.font = pxFont(9, isPlayingRow);
            ctx.fillStyle = isPlayingRow ? pal.secondary : pal.dim;
            ctx.fillText(
              isPlayingRow ? '▶' : String(listIdx + 1).padStart(2, '0'),
              10,
              ry + 10
            );

            ctx.save();
            ctx.beginPath();
            ctx.rect(30, ry + 6, 164, 19);
            ctx.clip();
            ctx.font = pxFont(11, isPlayingRow);
            ctx.fillStyle = pal.fg;
            drawScrollingText(
              ctx,
              tr.title,
              30,
              ry + 8,
              162,
              clock.scrollPx,
              isPlayingRow && s.allowMarquee
            );
            ctx.restore();

            ctx.font = pxFont(9.5, false);
            ctx.fillStyle = pal.muted;
            ctx.fillText(
              fitTextWithEllipsis(ctx, tr.artist, 146),
              30,
              ry + 26
            );

            ctx.textAlign = 'right';
            ctx.font = pxFont(9, false);
            ctx.fillStyle = pal.dim;
            ctx.fillText(formatTimeMMSS(tr.durationSec), 230, ry + 10);
            ctx.font = pxFont(8, tr.format.includes('24-bit'));
            ctx.fillStyle = tr.format.includes('24-bit') ? pal.secondary : pal.dim;
            ctx.fillText(tr.format.includes('24-bit') ? '24B' : 'FLAC', 230, ry + 27);
          });
        }

        ctx.restore();
        drawMiniNowPlayingBar();
      }

      // ============================================================
      // 3. THREE 2x3 HARDWARE SWITCH SHEETS (Audio / Playback / System)
      // ============================================================
      if (s.screen === 'quick' || s.screen === 'playback' || s.screen === 'system') {
        const sheetTitle =
          s.screen === 'quick'
            ? 'AUDIO DSP'
            : s.screen === 'playback'
            ? 'PLAYBACK'
            : 'SYSTEM';
        drawSubHeader(sheetTitle);

        const gx = 8;
        const gy = 43;
        const cellW = 112;
        const cellH = 77;

        ctx.fillStyle = pal.surface;
        ctx.fillRect(gx, gy, cellW * 2, cellH * 3);

        s.sheetItems.forEach((item, idx) => {
          const col = idx % 2;
          const row = Math.floor(idx / 2);
          const tx = gx + col * cellW;
          const ty = gy + row * cellH;

          if (item.active) {
            ctx.fillStyle = pal.surfaceHi;
            ctx.fillRect(tx, ty, cellW, cellH);
            ctx.fillStyle = pal.accent;
            ctx.fillRect(tx, ty, cellW, 2);
          }

          ctx.textAlign = 'left';
          ctx.textBaseline = 'top';
          ctx.font = pxFont(8.5, true);
          ctx.fillStyle = item.active ? pal.secondary : pal.muted;
          ctx.fillText(item.label, tx + 10, ty + 11);

          ctx.font = pxFont(13.5, true);
          ctx.fillStyle = item.available ? pal.fg : pal.dim;
          ctx.fillText(fitTextWithEllipsis(ctx, item.value, cellW - 18), tx + 10, ty + 30);

          ctx.font = pxFont(8.5, false);
          ctx.fillStyle = pal.dim;
          ctx.fillText(fitTextWithEllipsis(ctx, item.sub, cellW - 18), tx + 10, ty + 54);
        });

        ctx.strokeStyle = pal.hairline;
        ctx.lineWidth = 1;
        ctx.strokeRect(gx + 0.5, gy + 0.5, cellW * 2 - 1, cellH * 3 - 1);
        ctx.fillStyle = pal.hairline;
        ctx.fillRect(gx + cellW, gy, 1, cellH * 3);
        ctx.fillRect(gx, gy + cellH, cellW * 2, 1);
        ctx.fillRect(gx, gy + cellH * 2, cellW * 2, 1);

        drawSheetSwitcherBar(s.screen);
      }

      if (s.pressFlash) {
        ctx.fillStyle = 'rgba(255,255,255,0.16)';
        ctx.fillRect(s.pressFlash.x, s.pressFlash.y, s.pressFlash.w, s.pressFlash.h);
      }

      if (s.touchLocked && performance.now() < s.lockToastUntil) {
        ctx.fillStyle = 'rgba(5, 8, 17, 0.94)';
        ctx.fillRect(14, 146, 212, 30);
        ctx.strokeStyle = pal.peakHot;
        ctx.lineWidth = 1;
        ctx.strokeRect(14.5, 146.5, 211, 29);
        ctx.textAlign = 'center';
        ctx.textBaseline = 'top';
        ctx.font = pxFont(8.5, true);
        ctx.fillStyle = pal.fg;
        ctx.fillText('TOUCH LOCKED · TAP TOP TO UNLOCK', 120, 156);
      }

      if (s.unblanking) {
        ctx.fillStyle = 'rgba(5, 8, 17, 0.42)';
        ctx.fillRect(0, 0, V1_LCD_WIDTH, V1_LCD_HEIGHT);
      }

      rafId = window.requestAnimationFrame(renderFrame);
    };

    rafId = window.requestAnimationFrame(renderFrame);
    return () => window.cancelAnimationFrame(rafId);
  }, []);

  const toLcdCoords = (e: React.PointerEvent<HTMLCanvasElement>) => {
    const rect = e.currentTarget.getBoundingClientRect();
    const x = ((e.clientX - rect.left) / rect.width) * V1_LCD_WIDTH;
    const y = ((e.clientY - rect.top) / rect.height) * V1_LCD_HEIGHT;
    return { x, y };
  };

  const ratioFromX = (x: number) => Math.max(0, Math.min(1, (x - 10) / 220));

  const bandFromX = (x: number) => {
    const rel = (x - 14) / 212;
    return Math.max(0, Math.min(SPECTRUM_BAND_COUNT - 1, Math.floor(rel * SPECTRUM_BAND_COUNT)));
  };

  const maxListScroll = () => {
    const count =
      screen === 'queue'
        ? queueOrder.length
        : screen === 'favorites'
        ? favoriteTrackIndices.length
        : filteredFileIndices.length;
    const listAreaH = screen === 'files' ? V1_LCD_HEIGHT - 95 : V1_LCD_HEIGHT - 69;
    return Math.max(0, count * 46 - listAreaH);
  };

  const handlePointerDown = (e: React.PointerEvent<HTMLCanvasElement>) => {
    const { x, y } = toLcdCoords(e);
    if (!backlightOn) {
      onWakeScreen?.();
      return;
    }

    if (touchLocked) {
      if (y <= 34) {
        onSwitchAction?.('lock');
      } else {
        setLockToastUntil(performance.now() + 1400);
      }
      return;
    }

    e.currentTarget.setPointerCapture(e.pointerId);

    if (screen === 'wps' && y >= 198 && y <= 240) {
      dragRef.current = {
        active: true,
        mode: 'scrub',
        startX: x,
        startY: y,
        startScroll: 0,
        moved: false,
        isHorizontalSwipe: false,
      };
      const r = ratioFromX(x);
      setIsScrubbing(true);
      setScrubPreviewRatio(r);
      onScrubProgress?.(r);
      return;
    }

    if (screen === 'wps' && y >= 48 && y <= 146 && x >= 8 && x <= 232) {
      dragRef.current = {
        active: true,
        mode: 'stage',
        startX: x,
        startY: y,
        startScroll: 0,
        moved: false,
        isHorizontalSwipe: false,
      };
      return;
    }

    const listStartY = screen === 'files' ? 61 : 35;
    if (
      (screen === 'files' || screen === 'queue' || screen === 'favorites') &&
      y >= listStartY &&
      y <= V1_LCD_HEIGHT - 34
    ) {
      dragRef.current = {
        active: true,
        mode: 'list',
        startX: x,
        startY: y,
        startScroll: listScrollPx,
        moved: false,
        isHorizontalSwipe: false,
      };
      return;
    }

    dragRef.current = {
      active: true,
      mode: 'none',
      startX: x,
      startY: y,
      startScroll: listScrollPx,
      moved: false,
      isHorizontalSwipe: false,
    };
  };

  const handlePointerMove = (e: React.PointerEvent<HTMLCanvasElement>) => {
    if (!dragRef.current.active) return;
    const { x, y } = toLcdCoords(e);

    if (dragRef.current.mode === 'scrub') {
      const r = ratioFromX(x);
      setScrubPreviewRatio(r);
      onScrubProgress?.(r);
      dragRef.current.moved = true;
      return;
    }

    if (dragRef.current.mode === 'stage') {
      const dx = x - dragRef.current.startX;
      const dy = y - dragRef.current.startY;
      if (Math.abs(dx) > 5 || Math.abs(dy) > 5) {
        dragRef.current.moved = true;
      }
      if (
        !wpsShowInfo &&
        visualizerMode !== 'off' &&
        visualizerMode !== 'reel' &&
        Math.abs(dx) < 34
      ) {
        if (dragRef.current.moved) setInspectBand(bandFromX(x));
      } else if (Math.abs(dx) >= 34 && Math.abs(dx) > Math.abs(dy) * 1.4) {
        dragRef.current.isHorizontalSwipe = true;
        setInspectBand(null);
      }
      return;
    }

    if (dragRef.current.mode === 'list') {
      const dy = dragRef.current.startY - y;
      if (Math.abs(dy) > 5) dragRef.current.moved = true;
      const nextScroll = Math.max(0, Math.min(maxListScroll(), dragRef.current.startScroll + dy));
      setListScrollPx(nextScroll);
    }
  };

  const handlePointerUp = (e: React.PointerEvent<HTMLCanvasElement>) => {
    if (!dragRef.current.active) return;
    const { x, y } = toLcdCoords(e);
    const { mode, moved, startX, isHorizontalSwipe } = dragRef.current;
    dragRef.current.active = false;
    dragRef.current.mode = 'none';

    if (mode === 'scrub') {
      setIsScrubbing(false);
      setScrubPreviewRatio(null);
      return;
    }

    if (mode === 'stage') {
      setInspectBand(null);
      if (isHorizontalSwipe) {
        triggerFlash(8, 28, 224, 118);
        if (wpsShowInfo) {
          onToggleWpsInfo?.();
        } else {
          onCycleVisualizerMode?.(x - startX < 0 ? 1 : -1);
        }
        return;
      }
      if (!moved) {
        triggerFlash(8, 28, 224, 118);
        if (wpsShowInfo) {
          onToggleWpsInfo?.();
        } else {
          onCycleVisualizerMode?.(1);
        }
      }
      return;
    }

    if (moved) return;

    // 1. MAIN MENU
    if (screen === 'menu') {
      if (y >= 26 && y <= 94) {
        triggerFlash(8, 26, 224, 68);
        onNavigateScreen?.('wps');
        return;
      }
      if (y >= 100 && y <= 292) {
        const col = x < 120 ? 0 : 1;
        const row = Math.max(0, Math.min(2, Math.floor((y - 100) / 64)));
        const tileIdx = row * 2 + col;
        const targets: ScreenMode[] = [
          'files',
          'queue',
          'favorites',
          'quick',
          'playback',
          'system',
        ];
        triggerFlash(8 + col * 112, 100 + row * 64, 112, 64);
        onNavigateScreen?.(targets[tileIdx] ?? 'wps');
      }
      return;
    }

    // 2. NOW PLAYING
    if (screen === 'wps') {
      if (y <= 26 && x <= 84) {
        triggerFlash(0, 0, 84, 26);
        onNavigateScreen?.('menu');
        return;
      }
      if (y >= 28 && y < 48) {
        triggerFlash(8, 28, 224, 20);
        onToggleWpsInfo?.();
        return;
      }
      if (y >= 148 && y <= 188 && x >= 194) {
        triggerFlash(196, 150, 38, 34);
        onSwitchAction?.('favorite');
        return;
      }
      if (y >= 242 && y <= 292) {
        if (x < 48) {
          triggerFlash(4, 246, 44, 42);
          onSwitchAction?.('shuffle');
        } else if (x < 92) {
          triggerFlash(48, 246, 44, 42);
          onPrev?.();
        } else if (x < 148) {
          triggerFlash(94, 249, 52, 34);
          onPlayPause?.();
        } else if (x < 192) {
          triggerFlash(148, 246, 44, 42);
          onNext?.();
        } else {
          triggerFlash(192, 246, 44, 42);
          onSwitchAction?.('repeat');
        }
        return;
      }
      if (y > 292) {
        if (x < 168) {
          triggerFlash(0, 294, 168, 26);
          onOpenQueue?.();
        } else {
          triggerFlash(168, 294, 72, 26);
          onNavigateScreen?.('quick');
        }
      }
      return;
    }

    // 3. SUB-SCREEN BACK HEADER
    if (y <= 35 && x <= 146) {
      triggerFlash(0, 0, 140, 35);
      onNavigateScreen?.('menu');
      return;
    }

    // 4. LIBRARY INLINE FILTER BAR
    if (screen === 'files' && y > 35 && y <= 61) {
      const idx = Math.max(0, Math.min(2, Math.floor(x / (V1_LCD_WIDTH / 3))));
      const nextFilter: LibraryFilter = idx === 0 ? 'all' : idx === 1 ? 'hires' : 'artist';
      triggerFlash(idx * 80, 35, 80, 26);
      onSetLibraryFilter?.(nextFilter);
      return;
    }

    // 5. SWITCH SHEETS
    if (screen === 'quick' || screen === 'playback' || screen === 'system') {
      if (y >= V1_LCD_HEIGHT - 36) {
        const tabIdx = Math.max(0, Math.min(2, Math.floor(x / (V1_LCD_WIDTH / 3))));
        const tabScreens: ScreenMode[] = ['quick', 'playback', 'system'];
        triggerFlash(tabIdx * 80, V1_LCD_HEIGHT - 36, 80, 36);
        onNavigateScreen?.(tabScreens[tabIdx]);
        return;
      }
      if (y >= 43 && y <= 274) {
        const col = x < 120 ? 0 : 1;
        const row = Math.max(0, Math.min(2, Math.floor((y - 43) / 77)));
        const idx = row * 2 + col;
        const item = sheetItems[idx];
        if (item) {
          triggerFlash(8 + col * 112, 43 + row * 77, 112, 77);
          onSwitchAction?.(item.id);
        }
      }
      return;
    }

    // 6. MINI NOW PLAYING BAR ON LIST SCREENS
    if (y >= V1_LCD_HEIGHT - 34) {
      if (x >= 198) {
        triggerFlash(198, V1_LCD_HEIGHT - 34, 42, 34);
        onPlayPause?.();
      } else {
        triggerFlash(0, V1_LCD_HEIGHT - 34, 198, 34);
        onOpenWps?.();
      }
      return;
    }

    // 7. LIST ROW SELECTION
    const listTop = screen === 'files' ? 61 : 35;
    const clickedListIdx = Math.floor((y - listTop + listScrollPx) / 46);
    if (screen === 'files') {
      const trIdx = filteredFileIndices[clickedListIdx];
      if (trIdx !== undefined) {
        onSelectTrackFromFiles?.(trIdx);
      }
    } else if (screen === 'queue') {
      if (clickedListIdx >= 0 && clickedListIdx < queueOrder.length) {
        onSelectQueueSlot?.(clickedListIdx);
      }
    } else if (screen === 'favorites') {
      const trIdx = favoriteTrackIndices[clickedListIdx];
      if (trIdx !== undefined) {
        onSelectTrackFromFiles?.(trIdx);
      }
    }
  };

  return (
    <canvas
      ref={canvasRef}
      width={V1_LCD_WIDTH * 2}
      height={V1_LCD_HEIGHT * 2}
      onPointerDown={handlePointerDown}
      onPointerMove={handlePointerMove}
      onPointerUp={handlePointerUp}
      onPointerCancel={handlePointerUp}
      style={
        fillContainer
          ? { width: '100%', height: '100%', touchAction: 'none' }
          : {
              width: Math.round(V1_LCD_WIDTH * scale),
              height: Math.round(V1_LCD_HEIGHT * scale),
              touchAction: 'none',
            }
      }
      className="block cursor-pointer select-none"
      aria-label="TempoTec V1 240x320 touchscreen LCD simulator"
    />
  );
};
