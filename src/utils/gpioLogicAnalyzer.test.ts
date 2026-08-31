import test from 'node:test';
import assert from 'node:assert/strict';
import {
  checkEdgeTrigger,
  computeChannelStats,
  createInitialAnalyzerState,
  createInitialGpioPins,
  decodeBusEvents,
  exportCaptureCsv,
  generateStimulusFrames,
  isPinLogicallyActive,
  stepAnalyzerSample,
  toggleGpioDirection,
  toggleGpioPin,
} from './gpioLogicAnalyzer';

test('initializes 8 real TempoTec V1 X1600E GPIO pins and toggles levels/directions', () => {
  const pins = createInitialGpioPins();
  assert.equal(pins.length, 8);
  const pwr = pins.find((p) => p.id === 'PC31');
  assert.ok(pwr);
  assert.equal(pwr.activeLow, true);
  assert.equal(pwr.level, 1);
  assert.equal(isPinLogicallyActive(pwr), false);

  const toggled = toggleGpioPin(pins, 'PC31');
  const pwrAfter = toggled.find((p) => p.id === 'PC31');
  assert.ok(pwrAfter);
  assert.equal(pwrAfter.level, 0);
  assert.equal(pwrAfter.toggleCount, 1);
  assert.equal(isPinLogicallyActive(pwrAfter), true);

  const flippedDir = toggleGpioDirection(toggled, 'PC28');
  assert.equal(flippedDir.find((p) => p.id === 'PC28')?.direction, 'OUT');
});

test('edge trigger detection handles rising, falling, and any edges accurately', () => {
  assert.equal(checkEdgeTrigger(0, 1, 'RISING'), true);
  assert.equal(checkEdgeTrigger(1, 0, 'RISING'), false);
  assert.equal(checkEdgeTrigger(1, 0, 'FALLING'), true);
  assert.equal(checkEdgeTrigger(0, 1, 'FALLING'), false);
  assert.equal(checkEdgeTrigger(0, 1, 'ANY'), true);
  assert.equal(checkEdgeTrigger(1, 0, 'ANY'), true);
  assert.equal(checkEdgeTrigger(1, 1, 'ANY'), false);
});

test('single trigger halts capture when matching edge arrives on trigger channel', () => {
  let pins = createInitialGpioPins();
  let state = createInitialAnalyzerState(pins, 16);
  state = { ...state, triggerChannel: 'PC28', triggerEdge: 'RISING', armedSingle: true, running: true };

  // Step without edge: remains running and armed
  let step1 = stepAnalyzerSample(state, pins);
  assert.equal(step1.state.running, true);
  assert.equal(step1.state.armedSingle, true);

  // Toggle PC28 LOW -> HIGH: rising edge fires single trigger and pauses capture
  pins = toggleGpioPin(step1.pins, 'PC28');
  const step2 = stepAnalyzerSample(step1.state, pins);
  assert.equal(step2.state.triggered, true);
  assert.equal(step2.state.armedSingle, false);
  assert.equal(step2.state.running, false);
  assert.equal(step2.state.buffers.PC28[15], 1);
});

test('I2C3 DAC probe stimulus decodes CS43131 0x30 and 0x33 frames and exports CSV', () => {
  let pins = createInitialGpioPins();
  let state = createInitialAnalyzerState(pins, 128);
  const frames = generateStimulusFrames('i2c3-dac-probe');
  state = { ...state, stimulusQueue: frames, activeStimulus: 'i2c3-dac-probe' };

  for (let i = 0; i < frames.length; i++) {
    const res = stepAnalyzerSample(state, pins);
    state = res.state;
    pins = res.pins;
  }

  const events = decodeBusEvents(state.buffers, state.sampleRateKhz);
  assert.ok(events.some((e) => e.bus === 'I2C3' && e.summary.includes('CS43131 Left 0x30')));
  assert.ok(events.some((e) => e.bus === 'I2C3' && e.summary.includes('CS43131 Right 0x33')));

  const sclStats = computeChannelStats(state.buffers.PC08, state.sampleRateKhz);
  assert.ok(sclStats.edges > 20);
  assert.ok(sclStats.estFreqKhz > 0);

  const csv = exportCaptureCsv(pins, state.buffers, state.sampleRateKhz);
  const lines = csv.split('\n');
  assert.equal(lines.length, 129);
  assert.ok(lines[0].startsWith('sample,time_us,PC31_KEY_POWER'));
});
