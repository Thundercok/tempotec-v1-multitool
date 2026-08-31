import { DacFilterId, EQ_PRESETS, EqPresetId } from './v1SpecEngine';

export type SpectrumMode = 'bars' | 'curve' | 'scope' | 'vfd';

export const SPECTRUM_MODE_ORDER: SpectrumMode[] = ['bars', 'curve', 'scope', 'vfd'];

export const SPECTRUM_MODE_LABELS: Record<SpectrumMode, { short: string; label: string }> = {
  bars: { short: 'BARS 20B', label: '20-Band Peak Bars' },
  curve: { short: 'RTA CURVE', label: 'Logarithmic RTA' },
  scope: { short: 'SCOPE L/R', label: 'Stereo Scope' },
  vfd: { short: 'VFD LED', label: 'VFD Matrix' },
};

/** 20 ISO-like logarithmically spaced center frequencies from 32 Hz to 16 kHz */
export const SPECTRUM_BAND_FREQS_HZ: readonly number[] = [
  32, 48, 63, 90, 125, 175, 250, 355, 500, 710,
  1000, 1400, 2000, 2800, 4000, 5600, 8000, 10000, 12500, 16000,
];

export const SPECTRUM_BAND_COUNT = SPECTRUM_BAND_FREQS_HZ.length;

/** 5 EQ band centers matching V1 Q15 biquad cascade */
const EQ_CENTERS_HZ = [60, 230, 910, 3600, 12000];

export interface SpectrumFrameState {
  /** Smoothed normalized band magnitudes [0..1] */
  bands: number[];
  /** Gravity peak-hold values [0..1] */
  peaks: number[];
  /** Peak-hold downward velocity per band */
  peakVel: number[];
  /** 48-point normalized time-domain waveform [-1..1] */
  waveform: number[];
  /** Overall RMS energy [0..1] */
  rms: number;
}

export function createSpectrumState(): SpectrumFrameState {
  return {
    bands: new Array(SPECTRUM_BAND_COUNT).fill(0),
    peaks: new Array(SPECTRUM_BAND_COUNT).fill(0),
    peakVel: new Array(SPECTRUM_BAND_COUNT).fill(0),
    waveform: new Array(48).fill(0),
    rms: 0,
  };
}

export function formatBandFrequency(hz: number): string {
  if (hz >= 1000) {
    const k = hz / 1000;
    return Number.isInteger(k) ? `${k}kHz` : `${k.toFixed(1)}kHz`;
  }
  return `${hz}Hz`;
}

/** Convert normalized amplitude [0..1] to studio dBFS readout (-60.0 to 0.0 dB) */
export function amplitudeToDb(amp: number): number {
  const clamped = Math.max(0.001, Math.min(1, amp));
  const db = 20 * Math.log10(clamped);
  return Math.max(-60, Math.min(0, Number(db.toFixed(1))));
}

/**
 * Computes deterministic per-band EQ + CS43131 DAC filter linear gain multiplier.
 * Mirrors the TempoTec V1 5-band Q15 biquad cascade + CS43131 NOS/DRE filter curve.
 */
export function computeBandFilterGain(
  bandIdx: number,
  eqPreset: EqPresetId,
  dacFilter: DacFilterId
): number {
  const hz = SPECTRUM_BAND_FREQS_HZ[Math.max(0, Math.min(SPECTRUM_BAND_COUNT - 1, bandIdx))];
  const logF = Math.log2(hz);
  const gains = EQ_PRESETS[eqPreset].gainsDb;

  // Smooth Gaussian-like bell sum across the 5 Q15 EQ centers
  let totalDb = 0;
  for (let i = 0; i < EQ_CENTERS_HZ.length; i++) {
    const distOctaves = logF - Math.log2(EQ_CENTERS_HZ[i]);
    const weight = Math.exp(-(distOctaves * distOctaves) / 1.15);
    totalDb += gains[i] * weight;
  }

  // CS43131 hardware filter spectral signature
  if (dacFilter === 'nos' && hz >= 8000) {
    // Non-oversampling gentle sinc roll-off above 8 kHz (-0.5 to -2.8 dB)
    const t = Math.min(1, (logF - Math.log2(8000)) / 1.0);
    totalDb -= 0.4 + t * 2.4;
  } else if (dacFilter === 'dre') {
    // Dynamic Range Enhancement subtle headroom lift in transients/mid-highs
    totalDb += hz >= 500 && hz <= 6000 ? 0.9 : 0.3;
  }

  return Math.pow(10, totalDb / 20);
}

/**
 * Generates raw 20-band target spectrum & 48-sample waveform either from
 * a live Web Audio AnalyserNode or from a deterministic acoustic model
 * tied to track hash, elapsed time, EQ preset, DAC filter, and volume.
 */
export function computeTargetSpectrum(params: {
  timeSec: number;
  trackSeed: number;
  playing: boolean;
  volumePct: number;
  eqPreset: EqPresetId;
  dacFilter: DacFilterId;
  analyserBins?: Uint8Array | null;
  analyserWave?: Uint8Array | null;
  sampleRateHz?: number;
}): { targetBands: number[]; waveform: number[] } {
  const {
    timeSec,
    trackSeed,
    playing,
    volumePct,
    eqPreset,
    dacFilter,
    analyserBins,
    analyserWave,
    sampleRateHz = 44100,
  } = params;

  const targetBands = new Array<number>(SPECTRUM_BAND_COUNT).fill(0);
  const waveform = new Array<number>(48).fill(0);

  if (!playing || volumePct <= 0) {
    return { targetBands, waveform };
  }

  const volScale = 0.25 + (Math.max(0, Math.min(100, volumePct)) / 100) * 0.85;

  // Path A: Real Web Audio AnalyserNode FFT data
  if (analyserBins && analyserBins.length > 0) {
    const nyquist = sampleRateHz / 2;
    const binHz = nyquist / analyserBins.length;
    for (let i = 0; i < SPECTRUM_BAND_COUNT; i++) {
      const fCenter = SPECTRUM_BAND_FREQS_HZ[i];
      const fLow = i === 0 ? 20 : Math.sqrt(SPECTRUM_BAND_FREQS_HZ[i - 1] * fCenter);
      const fHigh =
        i === SPECTRUM_BAND_COUNT - 1
          ? nyquist
          : Math.sqrt(fCenter * SPECTRUM_BAND_FREQS_HZ[i + 1]);
      const b0 = Math.max(0, Math.floor(fLow / binHz));
      const b1 = Math.min(analyserBins.length - 1, Math.max(b0, Math.ceil(fHigh / binHz)));
      let peak = 0;
      let sum = 0;
      let cnt = 0;
      for (let b = b0; b <= b1; b++) {
        const v = analyserBins[b] / 255;
        if (v > peak) peak = v;
        sum += v;
        cnt++;
      }
      const raw = cnt > 0 ? peak * 0.65 + (sum / cnt) * 0.35 : 0;
      const gain = computeBandFilterGain(i, eqPreset, dacFilter);
      targetBands[i] = Math.max(0, Math.min(1, raw * gain * volScale));
    }

    if (analyserWave && analyserWave.length > 0) {
      const step = analyserWave.length / waveform.length;
      for (let i = 0; i < waveform.length; i++) {
        const idx = Math.min(analyserWave.length - 1, Math.floor(i * step));
        waveform[i] = ((analyserWave[idx] - 128) / 128) * volScale;
      }
    }
    return { targetBands, waveform };
  }

  // Path B: Physically modeled musical pink-tilt + beat/harmonic synthesizer
  const bpm = 86 + (trackSeed % 42); // 86..127 BPM per track
  const beatPhase = (timeSec * (bpm / 60)) % 1;
  const kickEnv = Math.exp(-beatPhase * 6.5);
  const snarePhase = (timeSec * (bpm / 60) + 0.5) % 1;
  const snareEnv = Math.exp(-snarePhase * 8.5);
  const hatEnv = Math.exp(-((timeSec * (bpm / 60) * 2) % 1) * 10);

  for (let i = 0; i < SPECTRUM_BAND_COUNT; i++) {
    const norm = i / (SPECTRUM_BAND_COUNT - 1);
    const seedPhase = ((trackSeed * 17 + i * 31) % 360) * (Math.PI / 180);

    // Pink-noise spectral tilt (richer bass/low-mids, natural air roll-off)
    const baseTilt = 0.62 - norm * 0.28;

    // Rhythmic sub-bass & kick pulse (bands 0..4)
    const bassPulse = i <= 4 ? kickEnv * (0.48 - i * 0.06) : 0;

    // Vocal/melodic harmonic swell (bands 5..14)
    const melodicA = Math.abs(Math.sin(timeSec * (1.7 + (i % 5) * 0.43) + seedPhase));
    const melodicB = Math.abs(Math.cos(timeSec * (3.1 + i * 0.21) - seedPhase * 0.7));
    const midEnergy = i >= 4 && i <= 15 ? (melodicA * 0.55 + melodicB * 0.45) * 0.44 + snareEnv * 0.18 : 0;

    // Cymbal / high-hat air transients (bands 13..19)
    const airEnergy =
      i >= 13
        ? hatEnv * 0.26 + Math.abs(Math.sin(timeSec * 9.4 + i * 1.9 + seedPhase)) * 0.16
        : 0;

    const filterGain = computeBandFilterGain(i, eqPreset, dacFilter);
    const raw = (baseTilt * 0.42 + bassPulse + midEnergy + airEnergy) * filterGain * volScale;
    targetBands[i] = Math.max(0.03, Math.min(0.98, raw));
  }

  // Synthesize matching composite waveform from active bass/mid/high energy
  const subE = targetBands[1];
  const midE = targetBands[9];
  const hiE = targetBands[16];
  for (let i = 0; i < waveform.length; i++) {
    const t = (i / waveform.length) * Math.PI * 2;
    const s =
      Math.sin(t * 2 + timeSec * 14) * subE * 0.52 +
      Math.sin(t * 5 - timeSec * 23 + trackSeed) * midE * 0.34 +
      Math.sin(t * 11 + timeSec * 37) * hiE * 0.18;
    waveform[i] = Math.max(-0.96, Math.min(0.96, s));
  }

  return { targetBands, waveform };
}

/**
 * Advances spectrum ballistics (fast attack, smooth exponential decay, gravity peak-hold)
 * for silky 60 fps canvas animation (matches fixed-point Q15 ballistics in C99).
 */
export function stepSpectrumBallistics(
  state: SpectrumFrameState,
  targetBands: readonly number[],
  waveform: readonly number[],
  dtSec: number
): SpectrumFrameState {
  const dt = Math.max(0.004, Math.min(0.05, dtSec));
  const attackAlpha = 1 - Math.exp(-dt * 28);
  const decayAlpha = 1 - Math.exp(-dt * 7.5);
  const gravity = 2.4;

  let energySum = 0;
  for (let i = 0; i < SPECTRUM_BAND_COUNT; i++) {
    const tgt = targetBands[i] ?? 0;
    const cur = state.bands[i];
    const next =
      tgt > cur
        ? cur + (tgt - cur) * attackAlpha
        : cur + (tgt - cur) * decayAlpha;
    state.bands[i] = Math.max(0, Math.min(1, next));
    energySum += state.bands[i] * state.bands[i];

    // Gravity peak hold
    if (state.bands[i] >= state.peaks[i]) {
      state.peaks[i] = state.bands[i];
      state.peakVel[i] = 0;
    } else {
      state.peakVel[i] += gravity * dt;
      state.peaks[i] = Math.max(state.bands[i], state.peaks[i] - state.peakVel[i] * dt);
    }
  }

  for (let i = 0; i < state.waveform.length; i++) {
    const tgtW = waveform[i] ?? 0;
    state.waveform[i] += (tgtW - state.waveform[i]) * 0.45;
  }

  state.rms = Math.sqrt(energySum / SPECTRUM_BAND_COUNT);
  return state;
}

/**
 * Lightweight browser Web Audio API engine that either:
 * 1) Plays a clean, pleasant harmonic ambient/lo-fi synth progression (so users can hear
 *    real audio driving a real FFT AnalyserNode when they click "Audio On"), or
 * 2) Plays a user-uploaded local audio file through the same AnalyserNode + 5-band Biquad EQ!
 */
export class V1WebAudioEngine {
  private ctx: AudioContext | null = null;
  private analyser: AnalyserNode | null = null;
  private masterGain: GainNode | null = null;
  private eqNodes: BiquadFilterNode[] = [];
  private mediaEl: HTMLAudioElement | null = null;
  private mediaSrc: MediaElementAudioSourceNode | null = null;
  private mediaUrl: string | null = null;
  private synthTimer: number | null = null;
  private synthStep = 0;
  private freqBuf: Uint8Array<ArrayBuffer> | null = null;
  private waveBuf: Uint8Array<ArrayBuffer> | null = null;
  private active = false;
  private mode: 'off' | 'synth' | 'file' = 'off';

  private ensureContext() {
    if (this.ctx) return;
    const AudioCtx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
    const ctx = new AudioCtx();
    const analyser = ctx.createAnalyser();
    analyser.fftSize = 512;
    analyser.smoothingTimeConstant = 0.72;

    const masterGain = ctx.createGain();
    masterGain.gain.value = 0.25;

    // 5-Band EQ chain matching V1 Q15 centers
    const eqNodes = EQ_CENTERS_HZ.map((freq, idx) => {
      const f = ctx.createBiquadFilter();
      f.type = idx === 0 ? 'lowshelf' : idx === 4 ? 'highshelf' : 'peaking';
      f.frequency.value = freq;
      f.Q.value = 1.1;
      f.gain.value = 0;
      return f;
    });

    for (let i = 0; i < eqNodes.length - 1; i++) {
      eqNodes[i].connect(eqNodes[i + 1]);
    }
    eqNodes[eqNodes.length - 1].connect(masterGain);
    masterGain.connect(analyser);
    analyser.connect(ctx.destination);

    this.ctx = ctx;
    this.analyser = analyser;
    this.masterGain = masterGain;
    this.eqNodes = eqNodes;
    this.freqBuf = new Uint8Array(new ArrayBuffer(analyser.frequencyBinCount));
    this.waveBuf = new Uint8Array(new ArrayBuffer(analyser.fftSize));
  }

  public setEqAndVolume(eqPreset: EqPresetId, volumePct: number) {
    if (!this.ctx || !this.masterGain) return;
    const gains = EQ_PRESETS[eqPreset].gainsDb;
    const now = this.ctx.currentTime;
    this.eqNodes.forEach((node, i) => {
      node.gain.setTargetAtTime(gains[i] * 1.4, now, 0.04);
    });
    const linearVol = (Math.max(0, Math.min(100, volumePct)) / 100) * 0.35;
    this.masterGain.gain.setTargetAtTime(linearVol, now, 0.04);
  }

  public startSynth(eqPreset: EqPresetId, volumePct: number) {
    this.stopFile();
    this.ensureContext();
    if (!this.ctx) return;
    if (this.ctx.state === 'suspended') {
      void this.ctx.resume();
    }
    this.setEqAndVolume(eqPreset, volumePct);
    this.active = true;
    this.mode = 'synth';

    if (this.synthTimer !== null) {
      window.clearInterval(this.synthTimer);
    }

    // Warm Rhodes-like Jazz/Persona chord progression + tight sub kick + brushed hat
    const chords = [
      [146.83, 220.0, 261.63, 329.63, 392.0], // Dm9
      [196.0, 246.94, 293.66, 349.23, 440.0], // G13
      [130.81, 196.0, 246.94, 293.66, 329.63], // Cmaj9
      [110.0, 164.81, 196.0, 246.94, 293.66], // Am11
    ];

    const triggerStep = () => {
      if (!this.ctx || !this.active || this.mode !== 'synth') return;
      const now = this.ctx.currentTime;
      const step = this.synthStep % 16;
      const chord = chords[Math.floor(this.synthStep / 16) % chords.length];
      const inputNode = this.eqNodes[0];

      // Kick on 0, 6, 8, 14
      if (step === 0 || step === 6 || step === 8 || step === 14) {
        const osc = this.ctx.createOscillator();
        const g = this.ctx.createGain();
        osc.type = 'sine';
        osc.frequency.setValueAtTime(118, now);
        osc.frequency.exponentialRampToValueAtTime(42, now + 0.14);
        g.gain.setValueAtTime(0.55, now);
        g.gain.exponentialRampToValueAtTime(0.001, now + 0.24);
        osc.connect(g);
        g.connect(inputNode);
        osc.start(now);
        osc.stop(now + 0.25);
      }

      // Warm electric piano chord swell on beat 0 & 10
      if (step === 0 || step === 10) {
        chord.forEach((freq, idx) => {
          if (!this.ctx) return;
          const osc = this.ctx.createOscillator();
          const g = this.ctx.createGain();
          osc.type = idx === 0 ? 'triangle' : 'sine';
          osc.frequency.setValueAtTime(freq, now);
          g.gain.setValueAtTime(0.001, now);
          g.gain.linearRampToValueAtTime(0.11 / (idx * 0.25 + 1), now + 0.03);
          g.gain.exponentialRampToValueAtTime(0.001, now + 1.1);
          osc.connect(g);
          g.connect(inputNode);
          osc.start(now);
          osc.stop(now + 1.15);
        });
      }

      // Crisp hi-hat tick on off-beats
      if (step % 2 === 1) {
        const bufSize = Math.floor(this.ctx.sampleRate * 0.045);
        const buf = this.ctx.createBuffer(1, bufSize, this.ctx.sampleRate);
        const data = buf.getChannelData(0);
        for (let i = 0; i < bufSize; i++) {
          data[i] = (Math.random() * 2 - 1) * Math.exp(-i / (bufSize * 0.28));
        }
        const src = this.ctx.createBufferSource();
        src.buffer = buf;
        const hp = this.ctx.createBiquadFilter();
        hp.type = 'highpass';
        hp.frequency.value = 6200;
        const g = this.ctx.createGain();
        g.gain.setValueAtTime(step % 4 === 3 ? 0.18 : 0.09, now);
        src.connect(hp);
        hp.connect(g);
        g.connect(inputNode);
        src.start(now);
      }

      // Melodic upper lead shimmer
      if (step === 4 || step === 12 || step === 15) {
        const note = chord[(step + this.synthStep) % chord.length] * 2;
        const osc = this.ctx.createOscillator();
        const g = this.ctx.createGain();
        osc.type = 'triangle';
        osc.frequency.setValueAtTime(note, now);
        g.gain.setValueAtTime(0.001, now);
        g.gain.linearRampToValueAtTime(0.09, now + 0.015);
        g.gain.exponentialRampToValueAtTime(0.001, now + 0.34);
        osc.connect(g);
        g.connect(inputNode);
        osc.start(now);
        osc.stop(now + 0.36);
      }

      this.synthStep++;
    };

    triggerStep();
    this.synthTimer = window.setInterval(triggerStep, 165);
  }

  public async loadLocalAudioFile(
    file: File,
    eqPreset: EqPresetId,
    volumePct: number
  ): Promise<void> {
    this.stopSynth();
    this.ensureContext();
    if (!this.ctx) return;
    if (this.ctx.state === 'suspended') {
      await this.ctx.resume();
    }
    this.setEqAndVolume(eqPreset, volumePct);

    if (this.mediaUrl) {
      URL.revokeObjectURL(this.mediaUrl);
    }
    this.mediaUrl = URL.createObjectURL(file);

    if (!this.mediaEl) {
      const el = new Audio();
      el.crossOrigin = 'anonymous';
      el.loop = true;
      const src = this.ctx.createMediaElementSource(el);
      src.connect(this.eqNodes[0]);
      this.mediaEl = el;
      this.mediaSrc = src;
    }

    this.mediaEl.src = this.mediaUrl;
    this.active = true;
    this.mode = 'file';
    await this.mediaEl.play();
  }

  public setPlaying(playing: boolean) {
    if (this.mode === 'file' && this.mediaEl) {
      if (playing) {
        void this.mediaEl.play();
      } else {
        this.mediaEl.pause();
      }
    }
    this.active = playing && this.mode !== 'off';
  }

  private stopSynth() {
    if (this.synthTimer !== null) {
      window.clearInterval(this.synthTimer);
      this.synthTimer = null;
    }
  }

  private stopFile() {
    if (this.mediaEl) {
      this.mediaEl.pause();
    }
  }

  public stop() {
    this.stopSynth();
    this.stopFile();
    this.active = false;
    this.mode = 'off';
  }

  public getMode(): 'off' | 'synth' | 'file' {
    return this.mode;
  }

  public sampleFft(): {
    bins: Uint8Array | null;
    wave: Uint8Array | null;
    sampleRateHz: number;
  } {
    if (!this.active || !this.analyser || !this.freqBuf || !this.waveBuf || !this.ctx) {
      return { bins: null, wave: null, sampleRateHz: 44100 };
    }
    this.analyser.getByteFrequencyData(this.freqBuf);
    this.analyser.getByteTimeDomainData(this.waveBuf);
    return {
      bins: this.freqBuf,
      wave: this.waveBuf,
      sampleRateHz: this.ctx.sampleRate,
    };
  }

  public dispose() {
    this.stop();
    if (this.mediaUrl) {
      URL.revokeObjectURL(this.mediaUrl);
      this.mediaUrl = null;
    }
    if (this.mediaSrc) {
      this.mediaSrc.disconnect();
      this.mediaSrc = null;
    }
    if (this.ctx) {
      void this.ctx.close();
      this.ctx = null;
    }
  }
}
