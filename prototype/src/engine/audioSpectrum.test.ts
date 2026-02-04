import test from 'node:test';
import assert from 'node:assert/strict';
import {
  amplitudeToDb,
  computeBandFilterGain,
  computeTargetSpectrum,
  createSpectrumState,
  formatBandFrequency,
  SPECTRUM_BAND_COUNT,
  stepSpectrumBallistics,
} from './audioSpectrum.ts';

test('SPECTRUM_BAND_COUNT is 20 ISO logarithmic bands with clean formatting', () => {
  assert.equal(SPECTRUM_BAND_COUNT, 20);
  assert.equal(formatBandFrequency(63), '63Hz');
  assert.equal(formatBandFrequency(1000), '1kHz');
  assert.equal(formatBandFrequency(12500), '12.5kHz');
  assert.equal(amplitudeToDb(1), 0);
  assert.ok(amplitudeToDb(0.5) < -5.5 && amplitudeToDb(0.5) > -6.5);
});

test('computeBandFilterGain reflects 5-band Q15 EQ and CS43131 NOS high-frequency roll-off', () => {
  const flatSub = computeBandFilterGain(2, 'flat', 'fast'); // 63 Hz
  const bassSub = computeBandFilterGain(2, 'bass', 'fast'); // +4 dB at 60 Hz
  assert.ok(Math.abs(flatSub - 1) < 0.01);
  assert.ok(bassSub > flatSub * 1.45, 'Bass preset should boost 63 Hz band');

  const fast16k = computeBandFilterGain(19, 'flat', 'fast');
  const nos16k = computeBandFilterGain(19, 'flat', 'nos');
  assert.ok(nos16k < fast16k * 0.8, 'CS43131 NOS mode should attenuate 16 kHz roll-off');
});

test('computeTargetSpectrum produces silent zeros when paused and active bands when playing', () => {
  const paused = computeTargetSpectrum({
    timeSec: 1.5,
    trackSeed: 42,
    playing: false,
    volumePct: 64,
    eqPreset: 'vshape',
    dacFilter: 'nos',
  });
  assert.ok(paused.targetBands.every((v) => v === 0));

  const active = computeTargetSpectrum({
    timeSec: 1.5,
    trackSeed: 42,
    playing: true,
    volumePct: 64,
    eqPreset: 'vshape',
    dacFilter: 'nos',
  });
  assert.equal(active.targetBands.length, SPECTRUM_BAND_COUNT);
  assert.ok(active.targetBands.some((v) => v > 0.25));
  assert.ok(active.targetBands.every((v) => v >= 0 && v <= 1));
});

test('computeTargetSpectrum maps real FFT Uint8Array bins cleanly into 20 bands', () => {
  const fakeBins = new Uint8Array(256);
  fakeBins.fill(200);
  const fakeWave = new Uint8Array(512);
  fakeWave.fill(192);
  const res = computeTargetSpectrum({
    timeSec: 0,
    trackSeed: 1,
    playing: true,
    volumePct: 80,
    eqPreset: 'flat',
    dacFilter: 'fast',
    analyserBins: fakeBins,
    analyserWave: fakeWave,
    sampleRateHz: 48000,
  });
  assert.ok(res.targetBands.every((v) => v > 0.5 && v <= 1));
  assert.ok(res.waveform.every((w) => w > 0.2));
});

test('stepSpectrumBallistics tracks fast attack and gravity-driven peak hold decay', () => {
  const st = createSpectrumState();
  const impulse = new Array(SPECTRUM_BAND_COUNT).fill(0.9);
  const wave = new Array(48).fill(0.3);

  for (let i = 0; i < 8; i++) {
    stepSpectrumBallistics(st, impulse, wave, 1 / 60);
  }
  assert.ok(st.bands[0] > 0.75);
  assert.ok(st.peaks[0] >= st.bands[0]);

  const silence = new Array(SPECTRUM_BAND_COUNT).fill(0);
  const peakAtTop = st.peaks[0];
  for (let i = 0; i < 20; i++) {
    stepSpectrumBallistics(st, silence, new Array(48).fill(0), 1 / 60);
  }
  assert.ok(st.bands[0] < peakAtTop * 0.4, 'Band decays rapidly on silence');
  assert.ok(st.peaks[0] >= st.bands[0], 'Peak cap stays at or above bar');
  assert.ok(st.peaks[0] < peakAtTop, 'Peak cap falls with gravity');
});
