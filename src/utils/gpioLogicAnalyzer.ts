export type PinDirection = 'IN' | 'OUT';
export type LogicLevel = 0 | 1;
export type TriggerEdge = 'RISING' | 'FALLING' | 'ANY';
export type StimulusPatternId = 'i2c3-dac-probe' | 'st7789-burst' | 'power-wake' | 'pwm-sweep';

export interface GpioPinConfig {
  id: string;
  port: string;
  signal: string;
  bus: string;
  direction: PinDirection;
  activeLow: boolean;
  level: LogicLevel;
  color: string;
  toggleCount: number;
  notes: string;
}

export interface ChannelStats {
  edges: number;
  highSamples: number;
  dutyPct: number;
  estFreqKhz: number;
}

export interface DecodedBusEvent {
  sampleIndex: number;
  timeUs: number;
  bus: 'I2C3' | 'ST7789' | 'GPIO';
  summary: string;
}

export interface LogicAnalyzerState {
  bufferSize: number;
  sampleRateKhz: number;
  running: boolean;
  armedSingle: boolean;
  triggered: boolean;
  triggerChannel: string;
  triggerEdge: TriggerEdge;
  sampleCounter: number;
  buffers: Record<string, LogicLevel[]>;
  stimulusQueue: Array<Partial<Record<string, LogicLevel>>>;
  activeStimulus: StimulusPatternId | null;
}

export const ANALYZER_BUFFER_SIZE = 128;

export function createInitialGpioPins(): GpioPinConfig[] {
  return [
    {
      id: 'PC31',
      port: 'PC31',
      signal: 'KEY_POWER',
      bus: 'GPIO Wake',
      direction: 'IN',
      activeLow: true,
      level: 1,
      color: '#F59E0B',
      toggleCount: 0,
      notes: 'Active-low wake button (keyboard_gpio_add.ko)',
    },
    {
      id: 'PC28',
      port: 'PC28',
      signal: 'KEY_PREV',
      bus: 'GPIO Wake',
      direction: 'IN',
      activeLow: false,
      level: 0,
      color: '#38BDF8',
      toggleCount: 0,
      notes: 'Active-high previous/up key (keyboard_gpio_add.ko)',
    },
    {
      id: 'PB17',
      port: 'PB17',
      signal: 'LCD_DC',
      bus: 'ST7789 8080',
      direction: 'OUT',
      activeLow: false,
      level: 1,
      color: '#60A5FA',
      toggleCount: 0,
      notes: 'ST7789 Data (1) / Command (0) select line',
    },
    {
      id: 'PB18',
      port: 'PB18',
      signal: 'LCD_WR',
      bus: 'ST7789 8080',
      direction: 'OUT',
      activeLow: true,
      level: 1,
      color: '#818CF8',
      toggleCount: 0,
      notes: 'ST7789 8-bit parallel write strobe (active-low)',
    },
    {
      id: 'PC08',
      port: 'PC08',
      signal: 'I2C3_SCL',
      bus: 'Dual CS43131',
      direction: 'OUT',
      activeLow: false,
      level: 1,
      color: '#34D399',
      toggleCount: 0,
      notes: 'Bit-banged I2C3 clock to CS43131 0x30 / 0x33',
    },
    {
      id: 'PC09',
      port: 'PC09',
      signal: 'I2C3_SDA',
      bus: 'Dual CS43131',
      direction: 'OUT',
      activeLow: false,
      level: 1,
      color: '#2DD4BF',
      toggleCount: 0,
      notes: 'I2C3 data line (24-bit reg + 0x00 pad framing)',
    },
    {
      id: 'PA12',
      port: 'PA12',
      signal: 'BL_PWM',
      bus: 'Backlight',
      direction: 'OUT',
      activeLow: false,
      level: 1,
      color: '#FBBF24',
      toggleCount: 0,
      notes: 'LCD backlight PWM drive (80% default brightness)',
    },
    {
      id: 'PB04',
      port: 'PB04',
      signal: 'SGM_LED',
      bus: 'SGM31324',
      direction: 'OUT',
      activeLow: false,
      level: 1,
      color: '#22C55E',
      toggleCount: 0,
      notes: 'Chassis status RGB LED slit enable / pulse',
    },
  ];
}

export function isPinLogicallyActive(pin: Pick<GpioPinConfig, 'level' | 'activeLow'>): boolean {
  return pin.activeLow ? pin.level === 0 : pin.level === 1;
}

export function toggleGpioPin(pins: GpioPinConfig[], pinId: string): GpioPinConfig[] {
  return pins.map((pin) =>
    pin.id === pinId
      ? {
          ...pin,
          level: pin.level === 1 ? 0 : 1,
          toggleCount: pin.toggleCount + 1,
        }
      : pin,
  );
}

export function toggleGpioDirection(pins: GpioPinConfig[], pinId: string): GpioPinConfig[] {
  return pins.map((pin) =>
    pin.id === pinId
      ? {
          ...pin,
          direction: pin.direction === 'IN' ? 'OUT' : 'IN',
        }
      : pin,
  );
}

export function createInitialAnalyzerState(
  pins: GpioPinConfig[],
  bufferSize = ANALYZER_BUFFER_SIZE,
): LogicAnalyzerState {
  const buffers: Record<string, LogicLevel[]> = {};
  for (const pin of pins) {
    buffers[pin.id] = Array<LogicLevel>(bufferSize).fill(pin.level);
  }
  return {
    bufferSize,
    sampleRateKhz: 1000,
    running: true,
    armedSingle: false,
    triggered: false,
    triggerChannel: 'PC08',
    triggerEdge: 'FALLING',
    sampleCounter: 0,
    buffers,
    stimulusQueue: [],
    activeStimulus: null,
  };
}

export function checkEdgeTrigger(
  prev: LogicLevel,
  next: LogicLevel,
  edge: TriggerEdge,
): boolean {
  if (prev === next) return false;
  if (edge === 'RISING') return prev === 0 && next === 1;
  if (edge === 'FALLING') return prev === 1 && next === 0;
  return true;
}

function pushI2cByte(
  frames: Array<Partial<Record<string, LogicLevel>>>,
  byteVal: number,
  ackLow: boolean,
) {
  for (let bit = 7; bit >= 0; bit--) {
    const sda: LogicLevel = ((byteVal >> bit) & 1) as LogicLevel;
    frames.push({ PC08: 0, PC09: sda });
    frames.push({ PC08: 1, PC09: sda });
    frames.push({ PC08: 0, PC09: sda });
  }
  const ackBit: LogicLevel = ackLow ? 0 : 1;
  frames.push({ PC08: 0, PC09: ackBit });
  frames.push({ PC08: 1, PC09: ackBit });
  frames.push({ PC08: 0, PC09: ackBit });
}

export function generateStimulusFrames(
  patternId: StimulusPatternId,
): Array<Partial<Record<string, LogicLevel>>> {
  const frames: Array<Partial<Record<string, LogicLevel>>> = [];

  if (patternId === 'i2c3-dac-probe') {
    // Idle bus HIGH
    frames.push({ PC08: 1, PC09: 1, PB04: 1 });
    frames.push({ PC08: 1, PC09: 1, PB04: 1 });
    // START condition: SDA falls while SCL high
    frames.push({ PC08: 1, PC09: 0, PB04: 1 });
    frames.push({ PC08: 0, PC09: 0, PB04: 1 });
    // Address 0x30 << 1 = 0x60 (Left CS43131 write reg addr)
    pushI2cByte(frames, 0x60, true);
    // Reg byte 0x01 (DEVID_AB high byte)
    pushI2cByte(frames, 0x01, true);
    // STOP condition: SDA rises while SCL high
    frames.push({ PC08: 0, PC09: 0, PB04: 1 });
    frames.push({ PC08: 1, PC09: 0, PB04: 1 });
    frames.push({ PC08: 1, PC09: 1, PB04: 1 });
    frames.push({ PC08: 1, PC09: 1, PB04: 1 });
    // START for Right CS43131 (0x33 << 1 = 0x66)
    frames.push({ PC08: 1, PC09: 0, PB04: 1 });
    frames.push({ PC08: 0, PC09: 0, PB04: 1 });
    pushI2cByte(frames, 0x66, true);
    // STOP
    frames.push({ PC08: 0, PC09: 0, PB04: 1 });
    frames.push({ PC08: 1, PC09: 0, PB04: 1 });
    frames.push({ PC08: 1, PC09: 1, PB04: 1 });
    return frames;
  }

  if (patternId === 'st7789-burst') {
    // ST7789 8080 8-bit RAMWR command (DC=0) followed by pixel writes (DC=1)
    frames.push({ PB17: 1, PB18: 1, PA12: 1 });
    // Command byte 0x2C (RAMWR): DC low, WR low-high strobe
    for (let i = 0; i < 3; i++) {
      frames.push({ PB17: 0, PB18: 1, PA12: 1 });
      frames.push({ PB17: 0, PB18: 0, PA12: 1 });
      frames.push({ PB17: 0, PB18: 1, PA12: 1 });
    }
    // 14 RGB565 pixel byte write strobes with DC high
    for (let i = 0; i < 14; i++) {
      frames.push({ PB17: 1, PB18: 0, PA12: 1 });
      frames.push({ PB17: 1, PB18: 1, PA12: 1 });
    }
    frames.push({ PB17: 1, PB18: 1, PA12: 1 });
    return frames;
  }

  if (patternId === 'power-wake') {
    // Sleep state: BL_PWM off, SGM_LED off, KEY_POWER high (released)
    for (let i = 0; i < 6; i++) {
      frames.push({ PC31: 1, PA12: 0, PB04: 0 });
    }
    // KEY_POWER pressed (active-low -> 0) for 10 samples
    for (let i = 0; i < 10; i++) {
      frames.push({ PC31: 0, PA12: i >= 4 ? 1 : 0, PB04: i >= 6 ? 1 : 0 });
    }
    // KEY_POWER released (1), backlight PWM ramps up & LED turns on
    for (let i = 0; i < 20; i++) {
      frames.push({ PC31: 1, PA12: i % 5 === 4 ? 0 : 1, PB04: 1 });
    }
    return frames;
  }

  // 'pwm-sweep': 80% duty cycle on PA12 (BL_PWM) + LED heartbeat on PB04
  for (let cycle = 0; cycle < 8; cycle++) {
    for (let step = 0; step < 5; step++) {
      frames.push({
        PA12: step < 4 ? 1 : 0,
        PB04: cycle % 2 === 0 ? 1 : 0,
      });
    }
  }
  return frames;
}

export function stepAnalyzerSample(
  state: LogicAnalyzerState,
  pins: GpioPinConfig[],
): { state: LogicAnalyzerState; pins: GpioPinConfig[] } {
  let nextPins = pins;
  let nextQueue = state.stimulusQueue;
  let nextStimulus = state.activeStimulus;

  if (nextQueue.length > 0) {
    const [frame, ...rest] = nextQueue;
    nextQueue = rest;
    if (rest.length === 0) nextStimulus = null;
    nextPins = pins.map((pin) => {
      const override = frame[pin.id];
      if (override === undefined || override === pin.level) return pin;
      return {
        ...pin,
        level: override,
        toggleCount: pin.toggleCount + 1,
      };
    });
  }

  const nextBuffers: Record<string, LogicLevel[]> = {};
  let triggerHit = false;

  for (const pin of nextPins) {
    const prevBuf = state.buffers[pin.id] ?? Array<LogicLevel>(state.bufferSize).fill(pin.level);
    const prevVal = prevBuf[prevBuf.length - 1] ?? pin.level;
    if (pin.id === state.triggerChannel) {
      if (checkEdgeTrigger(prevVal, pin.level, state.triggerEdge)) {
        triggerHit = true;
      }
    }
    nextBuffers[pin.id] = [...prevBuf.slice(1), pin.level];
  }

  const stopAfterSingle = state.armedSingle && triggerHit;

  return {
    pins: nextPins,
    state: {
      ...state,
      buffers: nextBuffers,
      sampleCounter: state.sampleCounter + 1,
      stimulusQueue: nextQueue,
      activeStimulus: nextStimulus,
      triggered: triggerHit ? true : state.triggered,
      armedSingle: stopAfterSingle ? false : state.armedSingle,
      running: stopAfterSingle ? false : state.running,
    },
  };
}

export function computeChannelStats(
  samples: readonly LogicLevel[],
  sampleRateKhz: number,
): ChannelStats {
  if (samples.length === 0) {
    return { edges: 0, highSamples: 0, dutyPct: 0, estFreqKhz: 0 };
  }
  let edges = 0;
  let highSamples = 0;
  for (let i = 0; i < samples.length; i++) {
    if (samples[i] === 1) highSamples++;
    if (i > 0 && samples[i] !== samples[i - 1]) edges++;
  }
  const dutyPct = Math.round((highSamples / samples.length) * 100);
  // Each full square-wave cycle has 2 edges across samples.length / sampleRateKhz ms
  const estFreqKhz =
    edges >= 2 && sampleRateKhz > 0
      ? Number((((edges / 2) * sampleRateKhz) / samples.length).toFixed(1))
      : 0;
  return { edges, highSamples, dutyPct, estFreqKhz };
}

export function decodeBusEvents(
  buffers: Record<string, readonly LogicLevel[]>,
  sampleRateKhz: number,
): DecodedBusEvent[] {
  const events: DecodedBusEvent[] = [];
  const scl = buffers.PC08 ?? [];
  const sda = buffers.PC09 ?? [];
  const dc = buffers.PB17 ?? [];
  const wr = buffers.PB18 ?? [];
  const pwr = buffers.PC31 ?? [];
  const usPerSample = sampleRateKhz > 0 ? 1000 / sampleRateKhz : 1;

  // Decode I2C3 START / STOP + 8-bit bytes on PC08 (SCL) / PC09 (SDA)
  let inI2c = false;
  let bits: number[] = [];
  for (let i = 1; i < Math.min(scl.length, sda.length); i++) {
    // START: SDA falls while SCL high
    if (scl[i] === 1 && scl[i - 1] === 1 && sda[i - 1] === 1 && sda[i] === 0) {
      inI2c = true;
      bits = [];
      events.push({
        sampleIndex: i,
        timeUs: Number((i * usPerSample).toFixed(1)),
        bus: 'I2C3',
        summary: 'START condition (SDA↓ while SCL=1)',
      });
    } else if (scl[i] === 1 && scl[i - 1] === 1 && sda[i - 1] === 0 && sda[i] === 1) {
      if (inI2c) {
        events.push({
          sampleIndex: i,
          timeUs: Number((i * usPerSample).toFixed(1)),
          bus: 'I2C3',
          summary: 'STOP condition (SDA↑ while SCL=1)',
        });
      }
      inI2c = false;
      bits = [];
    } else if (inI2c && scl[i - 1] === 0 && scl[i] === 1) {
      bits.push(sda[i]);
      if (bits.length === 9) {
        let val = 0;
        for (let b = 0; b < 8; b++) val = (val << 1) | bits[b];
        const ack = bits[8] === 0 ? 'ACK' : 'NACK';
        const addr7 = val >> 1;
        const known =
          addr7 === 0x30
            ? ' [CS43131 Left 0x30]'
            : addr7 === 0x33
              ? ' [CS43131 Right 0x33]'
              : '';
        events.push({
          sampleIndex: i,
          timeUs: Number((i * usPerSample).toFixed(1)),
          bus: 'I2C3',
          summary: `BYTE 0x${val.toString(16).toUpperCase().padStart(2, '0')} ${ack}${known}`,
        });
        bits = [];
      }
    }
  }

  // Decode ST7789 8080 write strobe bursts (PB18 rising edge latches PB17 DC)
  let cmdStrobes = 0;
  let dataStrobes = 0;
  let burstStart = -1;
  for (let i = 1; i < Math.min(dc.length, wr.length); i++) {
    if (wr[i - 1] === 0 && wr[i] === 1) {
      if (burstStart < 0) burstStart = i;
      if (dc[i] === 0) cmdStrobes++;
      else dataStrobes++;
    }
  }
  if (cmdStrobes > 0 || dataStrobes > 0) {
    events.push({
      sampleIndex: burstStart,
      timeUs: Number((burstStart * usPerSample).toFixed(1)),
      bus: 'ST7789',
      summary: `8080 Burst: ${cmdStrobes} CMD strobe${cmdStrobes === 1 ? '' : 's'}, ${dataStrobes} DATA write${dataStrobes === 1 ? '' : 's'}`,
    });
  }

  // Decode KEY_POWER active-low edges on PC31
  for (let i = 1; i < pwr.length; i++) {
    if (pwr[i - 1] === 1 && pwr[i] === 0) {
      events.push({
        sampleIndex: i,
        timeUs: Number((i * usPerSample).toFixed(1)),
        bus: 'GPIO',
        summary: 'PC31 KEY_POWER asserted (active-low wake IRQ)',
      });
    }
  }

  return events.sort((a, b) => a.sampleIndex - b.sampleIndex).slice(-14);
}

export function exportCaptureCsv(
  pins: readonly GpioPinConfig[],
  buffers: Record<string, readonly LogicLevel[]>,
  sampleRateKhz: number,
): string {
  const len = pins.length > 0 ? (buffers[pins[0].id]?.length ?? 0) : 0;
  const usPerSample = sampleRateKhz > 0 ? 1000 / sampleRateKhz : 1;
  const header = ['sample', 'time_us', ...pins.map((p) => `${p.port}_${p.signal}`)].join(',');
  const rows: string[] = [header];
  for (let i = 0; i < len; i++) {
    const t = (i * usPerSample).toFixed(2);
    const vals = pins.map((p) => String(buffers[p.id]?.[i] ?? 0));
    rows.push([String(i), t, ...vals].join(','));
  }
  return rows.join('\n');
}
