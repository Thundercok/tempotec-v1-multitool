export const SPECTRUM_BANDS = 20;

export const BAND_FREQUENCIES_HZ: readonly number[] = [
  32, 45, 63, 90, 125, 180, 250, 355, 500, 710,
  1000, 1400, 2000, 2800, 4000, 5600, 8000, 11200, 14000, 16000,
];

export interface SpectrumState {
  bars: number[];
  peaks: number[];
  peakHoldMs: number[];
  peakVel: number[];
}

export interface SpectrumInput {
  active: boolean;
  paused: boolean;
  volume: number; // 0..20
  elapsedMs: number;
  timeMs: number;
}

export function createSpectrumState(bands = SPECTRUM_BANDS): SpectrumState {
  return {
    bars: Array<number>(bands).fill(0),
    peaks: Array<number>(bands).fill(0),
    peakHoldMs: Array<number>(bands).fill(0),
    peakVel: Array<number>(bands).fill(0),
  };
}

/**
 * Generates realistic 20-band logarithmic musical spectrum levels (0..1)
 * driven by playback state, elapsed track time, and hardware volume.
 */
export function generateTargetSpectrum(
  input: SpectrumInput,
  bands = SPECTRUM_BANDS,
): number[] {
  const out = Array<number>(bands).fill(0);
  if (!input.active && !input.paused) return out;

  const volGain = Math.max(0.2, Math.min(1, input.volume / 20));
  const t = (input.elapsedMs > 0 ? input.elapsedMs : input.timeMs) / 1000;

  if (input.paused) {
    for (let i = 0; i < bands; i++) {
      const ripple = 0.03 + 0.025 * Math.sin(t * 1.4 + i * 0.45);
      out[i] = Math.max(0.015, ripple * volGain);
    }
    return out;
  }

  // Simulated 124 BPM beat pulse + harmonic envelopes across sub-bass, mid, presence, air
  const beatPhase = (t * 2.066) % 1;
  const kick = Math.exp(-beatPhase * 6.5);
  const snarePhase = ((t * 2.066) + 0.5) % 1;
  const snare = Math.exp(-snarePhase * 8.0) * 0.65;

  for (let i = 0; i < bands; i++) {
    const norm = i / Math.max(1, bands - 1);
    // Bass shelf (0..4), Vocal/instrument mids (5..13), Treble shimmer (14..19)
    const bassEnv = Math.exp(-Math.pow((norm - 0.12) / 0.16, 2)) * (0.55 + 0.45 * kick);
    const midEnv =
      Math.exp(-Math.pow((norm - 0.46) / 0.24, 2)) *
      (0.42 + 0.36 * Math.abs(Math.sin(t * 2.9 + i * 0.62)) + 0.22 * snare);
    const highEnv =
      Math.exp(-Math.pow((norm - 0.82) / 0.18, 2)) *
      (0.24 + 0.42 * Math.abs(Math.sin(t * 5.7 + i * 1.13)) * Math.abs(Math.cos(t * 1.7 - i * 0.3)));
    const harmonic = 0.08 * Math.sin(t * 7.2 + i * 0.9) + 0.08;

    const raw = (bassEnv + midEnv * 0.85 + highEnv * 0.72 + harmonic) * volGain;
    out[i] = Math.max(0.03, Math.min(0.98, raw));
  }
  return out;
}

const PEAK_HOLD_DURATION_MS = 160;
const PEAK_GRAVITY_PER_SEC2 = 4.2;

/**
 * Steps bar levels with crisp attack / smooth exponential decay,
 * and updates peak caps with brief hold + smooth gravity-accelerated falloff.
 */
export function stepSpectrumDecay(
  prev: SpectrumState,
  targets: readonly number[],
  dtMs: number,
): SpectrumState {
  const dt = Math.max(1, Math.min(100, dtMs));
  const dtSec = dt / 1000;
  const n = prev.bars.length;

  const bars = new Array<number>(n);
  const peaks = new Array<number>(n);
  const peakHoldMs = new Array<number>(n);
  const peakVel = new Array<number>(n);

  const attackAlpha = 1 - Math.exp(-dtSec * 26);
  const decayAlpha = 1 - Math.exp(-dtSec * 7.5);

  for (let i = 0; i < n; i++) {
    const target = Math.max(0, Math.min(1, targets[i] ?? 0));
    const curBar = prev.bars[i] ?? 0;

    let nextBar: number;
    if (target >= curBar) {
      nextBar = curBar + (target - curBar) * attackAlpha;
    } else {
      nextBar = curBar + (target - curBar) * decayAlpha;
    }
    if (nextBar < 0.002) nextBar = 0;
    bars[i] = nextBar;

    let nextPeak = prev.peaks[i] ?? 0;
    let nextHold = prev.peakHoldMs[i] ?? 0;
    let nextVel = prev.peakVel[i] ?? 0;

    if (nextBar >= nextPeak) {
      nextPeak = nextBar;
      nextHold = PEAK_HOLD_DURATION_MS;
      nextVel = 0;
    } else if (nextHold > 0) {
      nextHold = Math.max(0, nextHold - dt);
    } else {
      const baseVel = nextVel === 0 ? 0.32 : nextVel;
      nextVel = Math.min(2.8, baseVel + PEAK_GRAVITY_PER_SEC2 * dtSec);
      nextPeak = Math.max(nextBar, nextPeak - nextVel * dtSec);
      if (nextPeak < 0.002) nextPeak = 0;
    }

    peaks[i] = nextPeak;
    peakHoldMs[i] = nextHold;
    peakVel[i] = nextVel;
  }

  return { bars, peaks, peakHoldMs, peakVel };
}

export function getPeakCapColor(peakLevel: number): string {
  if (peakLevel >= 0.82) return '#FB7185';
  if (peakLevel >= 0.58) return '#FBBF24';
  if (peakLevel >= 0.32) return '#38BDF8';
  return '#60A5FA';
}

export function formatBandFreqLabel(hz: number): string {
  return hz >= 1000 ? `${hz % 1000 === 0 ? hz / 1000 : (hz / 1000).toFixed(1)}k` : `${hz}`;
}
