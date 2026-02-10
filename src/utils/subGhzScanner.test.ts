import test from 'node:test';
import assert from 'node:assert/strict';
import {
  createInitialSubGhzState,
  finishRawRecording,
  formatSubFile,
  SPECTRUM_BINS,
  stepRawPlaybackState,
  stepSubGhzSweep,
} from './subGhzScanner';

test('frequency hopping cycles through ISM bands and logs threshold crossings', () => {
  let state = createInitialSubGhzState();
  const seenFreqs = new Set<number>([state.centerFreqMhz]);

  for (let i = 0; i < 15; i++) {
    state = stepSubGhzSweep(state);
    seenFreqs.add(state.centerFreqMhz);
    assert.equal(state.spectrumBins.length, SPECTRUM_BINS);
  }

  assert.ok(seenFreqs.size >= 3, 'hop mode should sweep multiple ISM bands');
  assert.ok(state.hopLog.length > 0, 'carrier bursts should trigger hop detections');
  assert.ok(state.waterfallRows.length > 1);
});

test('raw recording saves pulse timings and playback steps cleanly to completion', () => {
  let state = createInitialSubGhzState();
  const initialCount = state.captures.length;
  state = { ...state, recording: true };

  for (let i = 0; i < 5; i++) {
    state = stepSubGhzSweep(state);
  }
  assert.equal(state.recordingPulsesUs.length, 10);

  state = finishRawRecording(state);
  assert.equal(state.recording, false);
  assert.equal(state.captures.length, initialCount + 1);

  const saved = state.captures[0];
  state = { ...state, playingCaptureId: saved.id, playbackCursor: 0 };
  for (let i = 0; i < saved.pulsesUs.length; i++) {
    state = stepRawPlaybackState(state);
  }
  assert.equal(state.playingCaptureId, null);
  assert.equal(state.playbackCursor, 0);

  const subText = formatSubFile(saved);
  assert.ok(subText.includes('Filetype: Flipper SubGhz RAW File'));
  assert.ok(subText.includes('RAW_Data:'));
});
