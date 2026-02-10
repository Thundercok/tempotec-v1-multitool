import test from 'node:test';
import assert from 'node:assert/strict';
import {
  createSpectrumState,
  formatBandFreqLabel,
  generateTargetSpectrum,
  getPeakCapColor,
  SPECTRUM_BANDS,
  stepSpectrumDecay,
} from './audioSpectrum20';

test('generates 20 bounded spectrum bands when active and zeros when stopped', () => {
  const stopped = generateTargetSpectrum({
    active: false,
    paused: false,
    volume: 14,
    elapsedMs: 0,
    timeMs: 1000,
  });
  assert.equal(stopped.length, SPECTRUM_BANDS);
  assert.ok(stopped.every((v) => v === 0));

  const playing = generateTargetSpectrum({
    active: true,
    paused: false,
    volume: 16,
    elapsedMs: 12450,
    timeMs: 12450,
  });
  assert.equal(playing.length, 20);
  assert.ok(playing.every((v) => v >= 0.03 && v <= 0.98));
});

test('peak caps hold briefly then fall smoothly with gravity after signal drops', () => {
  let state = createSpectrumState(20);
  const impulse = Array<number>(20).fill(0.9);
  for (let i = 0; i < 6; i++) {
    state = stepSpectrumDecay(state, impulse, 16);
  }
  const peakHigh = state.peaks[0];
  assert.ok(peakHigh > 0.75, 'peak should rise near impulse');

  const zeros = Array<number>(20).fill(0);
  // During hold window (~100ms), peak remains held while bar decays
  const duringHold = stepSpectrumDecay(state, zeros, 80);
  assert.equal(duringHold.peaks[0], peakHigh);
  assert.ok(duringHold.bars[0] < state.bars[0]);

  // After hold window expires, peak accelerates downward smoothly
  let afterHold = duringHold;
  for (let i = 0; i < 18; i++) {
    afterHold = stepSpectrumDecay(afterHold, zeros, 32);
  }
  assert.ok(afterHold.peaks[0] < peakHigh * 0.5, 'peak should decay smoothly after hold');
  assert.ok(afterHold.peaks[0] >= afterHold.bars[0], 'peak never falls below bar');
});

test('maps responsive peak colors and frequency labels cleanly', () => {
  assert.equal(getPeakCapColor(0.9), '#FB7185');
  assert.equal(getPeakCapColor(0.65), '#FBBF24');
  assert.equal(getPeakCapColor(0.4), '#38BDF8');
  assert.equal(formatBandFreqLabel(63), '63');
  assert.equal(formatBandFreqLabel(16000), '16k');
});
