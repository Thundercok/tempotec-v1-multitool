export type SubGhzModulation = 'AM650' | 'AM270' | 'FM238' | 'FM476';

export interface SubGhzPresetBand {
  freqMhz: number;
  label: string;
  region: string;
}

export interface SubGhzHopEvent {
  id: string;
  tick: number;
  freqMhz: number;
  rssiDbm: number;
  modulation: SubGhzModulation;
  label: string;
}

export interface SubGhzRawCapture {
  id: string;
  name: string;
  freqMhz: number;
  modulation: SubGhzModulation;
  peakRssiDbm: number;
  pulsesUs: number[]; // positive = carrier HIGH µs, negative = carrier LOW µs
  recordedAt: string;
}

export interface SubGhzScannerState {
  scanning: boolean;
  hopMode: boolean;
  hopIndex: number;
  centerFreqMhz: number;
  modulation: SubGhzModulation;
  thresholdDbm: number;
  noiseFloorDbm: number;
  peakRssiDbm: number;
  tick: number;
  spectrumBins: number[]; // 64 bins in dBm (-110..-25)
  waterfallRows: number[][]; // newest first, up to 28 rows
  hopLog: SubGhzHopEvent[];
  recording: boolean;
  recordingPulsesUs: number[];
  recordingPeakDbm: number;
  captures: SubGhzRawCapture[];
  playingCaptureId: string | null;
  playbackCursor: number;
}

export const SUBGHZ_ISM_BANDS: readonly SubGhzPresetBand[] = [
  { freqMhz: 315.0, label: '315.00 MHz', region: 'NA / Garage / TPMS' },
  { freqMhz: 433.92, label: '433.92 MHz', region: 'ISM / Keyfob / Sensors' },
  { freqMhz: 868.35, label: '868.35 MHz', region: 'EU SRD / Metering' },
  { freqMhz: 915.0, label: '915.00 MHz', region: 'US ISM / LoRa / Telemetry' },
];

export const SPECTRUM_BINS = 64;
const WATERFALL_DEPTH = 26;

export function createSeededRawCaptures(): SubGhzRawCapture[] {
  return [
    {
      id: 'cap-433-keyfob',
      name: 'Rolling OOK Burst',
      freqMhz: 433.92,
      modulation: 'AM650',
      peakRssiDbm: -51.4,
      pulsesUs: [
        420, -420, 420, -420, 840, -420, 420, -840, 840, -420, 420, -420,
        840, -840, 420, -420, 420, -840, 840, -420, 420, -420, 1260, -2400,
      ],
      recordedAt: 'Preset',
    },
    {
      id: 'cap-315-gate',
      name: 'Fixed Code Gate Frame',
      freqMhz: 315.0,
      modulation: 'AM270',
      peakRssiDbm: -58.2,
      pulsesUs: [
        350, -700, 700, -350, 350, -700, 350, -700, 700, -350, 700, -350,
        350, -700, 700, -350, 350, -700, 350, -1800,
      ],
      recordedAt: 'Preset',
    },
    {
      id: 'cap-868-weather',
      name: 'FSK Telemetry Beacon',
      freqMhz: 868.35,
      modulation: 'FM238',
      peakRssiDbm: -63.8,
      pulsesUs: [
        240, -240, 240, -240, 480, -240, 240, -480, 240, -240, 480, -480,
        240, -240, 480, -240, 240, -480, 240, -1600,
      ],
      recordedAt: 'Preset',
    },
  ];
}

export function createInitialSubGhzState(): SubGhzScannerState {
  const baseBins = Array<number>(SPECTRUM_BINS).fill(-98);
  return {
    scanning: true,
    hopMode: true,
    hopIndex: 1,
    centerFreqMhz: 433.92,
    modulation: 'AM650',
    thresholdDbm: -72,
    noiseFloorDbm: -98,
    peakRssiDbm: -95,
    tick: 0,
    spectrumBins: baseBins,
    waterfallRows: [baseBins],
    hopLog: [],
    recording: false,
    recordingPulsesUs: [],
    recordingPeakDbm: -110,
    captures: createSeededRawCaptures(),
    playingCaptureId: null,
    playbackCursor: 0,
  };
}

function deterministicNoise(seed: number): number {
  const x = Math.sin(seed * 12.9898 + 78.233) * 43758.5453;
  return x - Math.floor(x);
}

/**
 * Steps one simulated RF sweep tick:
 * - Advances frequency hopping across ISM channels when hopMode is enabled
 * - Synthesizes 64-bin RF spectrum with realistic carrier bursts & sidebands
 * - Logs hop detections exceeding thresholdDbm
 * - Captures raw µs pulse timings when recording is active
 */
export function stepSubGhzSweep(state: SubGhzScannerState): SubGhzScannerState {
  const nextTick = state.tick + 1;
  let hopIndex = state.hopIndex;
  let centerFreqMhz = state.centerFreqMhz;

  if (state.hopMode && nextTick % 3 === 0) {
    hopIndex = (hopIndex + 1) % SUBGHZ_ISM_BANDS.length;
    centerFreqMhz = SUBGHZ_ISM_BANDS[hopIndex].freqMhz;
  }

  // Deterministic burst scheduling so carrier hits happen regularly on 433.92, 315, 868.35, 915
  const burstSlot = (nextTick + hopIndex * 2) % 5;
  const hasBurst = burstSlot === 0 || burstSlot === 2;
  const burstBin = 24 + ((nextTick * 7 + hopIndex * 11) % 18);
  const burstPeakDbm = hasBurst
    ? -46 - Math.round(deterministicNoise(nextTick * 3.1 + centerFreqMhz) * 20)
    : -92;

  const bins = new Array<number>(SPECTRUM_BINS);
  let maxDbm = -110;
  for (let i = 0; i < SPECTRUM_BINS; i++) {
    const jitter = (deterministicNoise(nextTick * 67 + i * 13.7) - 0.5) * 6.5;
    let val = state.noiseFloorDbm + jitter;
    if (hasBurst) {
      const dist = Math.abs(i - burstBin);
      const lobe = Math.exp(-Math.pow(dist / 2.6, 2)) * (burstPeakDbm - state.noiseFloorDbm);
      val += lobe;
    }
    const clamped = Math.max(-110, Math.min(-25, Number(val.toFixed(1))));
    bins[i] = clamped;
    if (clamped > maxDbm) maxDbm = clamped;
  }

  const nextWaterfall = [bins, ...state.waterfallRows].slice(0, WATERFALL_DEPTH);
  let nextHopLog = state.hopLog;
  if (maxDbm >= state.thresholdDbm) {
    const band = SUBGHZ_ISM_BANDS.find((b) => Math.abs(b.freqMhz - centerFreqMhz) < 0.05);
    const ev: SubGhzHopEvent = {
      id: `hop-${nextTick}`,
      tick: nextTick,
      freqMhz: centerFreqMhz,
      rssiDbm: maxDbm,
      modulation: state.modulation,
      label: band ? band.region : 'ISM Carrier',
    };
    nextHopLog = [ev, ...state.hopLog].slice(0, 16);
  }

  let recordingPulsesUs = state.recordingPulsesUs;
  let recordingPeakDbm = state.recordingPeakDbm;
  if (state.recording) {
    const onDur = hasBurst ? 380 + ((nextTick * 90) % 480) : 220;
    const offDur = -(hasBurst ? 360 + ((nextTick * 70) % 520) : 950);
    recordingPulsesUs = [...state.recordingPulsesUs, onDur, offDur].slice(-64);
    recordingPeakDbm = Math.max(recordingPeakDbm, maxDbm);
  }

  return {
    ...state,
    tick: nextTick,
    hopIndex,
    centerFreqMhz,
    peakRssiDbm: maxDbm,
    spectrumBins: bins,
    waterfallRows: nextWaterfall,
    hopLog: nextHopLog,
    recordingPulsesUs,
    recordingPeakDbm,
  };
}

export function finishRawRecording(state: SubGhzScannerState): SubGhzScannerState {
  if (!state.recording) return state;
  const pulses =
    state.recordingPulsesUs.length >= 4
      ? state.recordingPulsesUs
      : [400, -400, 800, -400, 400, -1200];
  const newCapture: SubGhzRawCapture = {
    id: `cap-raw-${state.tick}-${state.captures.length + 1}`,
    name: `RAW Capture #${state.captures.length + 1}`,
    freqMhz: state.centerFreqMhz,
    modulation: state.modulation,
    peakRssiDbm: state.recordingPeakDbm > -110 ? state.recordingPeakDbm : state.peakRssiDbm,
    pulsesUs: pulses,
    recordedAt: `Tick #${state.tick}`,
  };
  return {
    ...state,
    recording: false,
    recordingPulsesUs: [],
    recordingPeakDbm: -110,
    captures: [newCapture, ...state.captures].slice(0, 10),
  };
}

export function stepRawPlaybackState(state: SubGhzScannerState): SubGhzScannerState {
  if (!state.playingCaptureId) return state;
  const cap = state.captures.find((c) => c.id === state.playingCaptureId);
  if (!cap || cap.pulsesUs.length === 0) {
    return { ...state, playingCaptureId: null, playbackCursor: 0 };
  }
  const nextCursor = state.playbackCursor + 1;
  if (nextCursor >= cap.pulsesUs.length) {
    return { ...state, playingCaptureId: null, playbackCursor: 0 };
  }
  return { ...state, playbackCursor: nextCursor };
}

export function formatSubFile(capture: SubGhzRawCapture): string {
  const freqHz = Math.round(capture.freqMhz * 1_000_000);
  const presetMap: Record<SubGhzModulation, string> = {
    AM650: 'FuriHalSubGhzPresetOok650Async',
    AM270: 'FuriHalSubGhzPresetOok270Async',
    FM238: 'FuriHalSubGhzPreset2FSKDev238Async',
    FM476: 'FuriHalSubGhzPreset2FSKDev476Async',
  };
  return [
    'Filetype: Flipper SubGhz RAW File',
    'Version: 1',
    `# Simulated V1 RF Workbench Capture: ${capture.name}`,
    `Frequency: ${freqHz}`,
    `Preset: ${presetMap[capture.modulation]}`,
    'Protocol: RAW',
    `RAW_Data: ${capture.pulsesUs.join(' ')}`,
    '',
  ].join('\n');
}
