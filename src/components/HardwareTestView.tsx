import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  Activity,
  Download,
  Pause,
  Play,
  Radio,
  RotateCcw,
  Zap,
} from 'lucide-react';
import { SubGhzScannerPanel } from './SubGhzScannerPanel';
import {
  ANALYZER_BUFFER_SIZE,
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
  type GpioPinConfig,
  type LogicAnalyzerState,
  type LogicLevel,
  type StimulusPatternId,
  type TriggerEdge,
} from '../utils/gpioLogicAnalyzer';

interface HardwareTestViewProps {
  captureToggleNonce: number;
  onRunningChange: (running: boolean) => void;
}

const SAMPLE_RATES_KHZ = [100, 1000, 4000] as const;

const STIMULUS_PRESETS: ReadonlyArray<{
  id: StimulusPatternId;
  label: string;
  desc: string;
}> = [
  { id: 'i2c3-dac-probe', label: 'I2C3 DAC Probe', desc: '0x30 & 0x33 CS43131 ID' },
  { id: 'st7789-burst', label: 'ST7789 Burst', desc: '8080 CMD + RGB565' },
  { id: 'power-wake', label: 'Power Wake', desc: 'PC31 IRQ -> BL_PWM' },
  { id: 'pwm-sweep', label: 'BL PWM 80%', desc: 'PA12 + SGM_LED pulse' },
];

function buildDigitalPath(
  samples: readonly LogicLevel[],
  width: number,
  topY: number,
  rowHeight: number,
): string {
  if (samples.length === 0) return '';
  const highY = topY + 7;
  const lowY = topY + rowHeight - 7;
  const stepX = width / Math.max(1, samples.length - 1);
  let d = `M 0 ${samples[0] === 1 ? highY : lowY}`;
  for (let i = 1; i < samples.length; i++) {
    const x = i * stepX;
    const prevY = samples[i - 1] === 1 ? highY : lowY;
    const nextY = samples[i] === 1 ? highY : lowY;
    d += ` L ${x.toFixed(1)} ${prevY}`;
    if (nextY !== prevY) {
      d += ` L ${x.toFixed(1)} ${nextY}`;
    }
  }
  return d;
}

export function HardwareTestView({
  captureToggleNonce,
  onRunningChange,
}: HardwareTestViewProps) {
  const [toolTab, setToolTab] = useState<'gpio' | 'subghz'>('gpio');
  const [pins, setPins] = useState<GpioPinConfig[]>(() => createInitialGpioPins());
  const [analyzer, setAnalyzer] = useState<LogicAnalyzerState>(() =>
    createInitialAnalyzerState(createInitialGpioPins(), ANALYZER_BUFFER_SIZE),
  );
  const [hoverSample, setHoverSample] = useState<number | null>(null);

  const pinsRef = useRef<GpioPinConfig[]>(pins);
  pinsRef.current = pins;
  const handledToggleNonceRef = useRef<number>(captureToggleNonce);

  useEffect(() => {
    onRunningChange(analyzer.running);
  }, [analyzer.running, onRunningChange]);

  useEffect(() => {
    if (captureToggleNonce !== handledToggleNonceRef.current) {
      handledToggleNonceRef.current = captureToggleNonce;
      setAnalyzer((prev) => ({
        ...prev,
        running: !prev.running,
        armedSingle: false,
      }));
    }
  }, [captureToggleNonce]);

  useEffect(() => {
    if (!analyzer.running) return;
    const tickMs = analyzer.sampleRateKhz === 4000 ? 60 : analyzer.sampleRateKhz === 1000 ? 90 : 140;
    const id = window.setInterval(() => {
      setAnalyzer((prev) => {
        if (!prev.running) return prev;
        const { state: nextState, pins: nextPins } = stepAnalyzerSample(prev, pinsRef.current);
        if (nextPins !== pinsRef.current) {
          pinsRef.current = nextPins;
          setPins(nextPins);
        }
        return nextState;
      });
    }, tickMs);
    return () => window.clearInterval(id);
  }, [analyzer.running, analyzer.sampleRateKhz]);

  const handleTogglePin = useCallback((pinId: string) => {
    const updatedPins = toggleGpioPin(pinsRef.current, pinId);
    pinsRef.current = updatedPins;
    setPins(updatedPins);
    // Record an immediate sample so manual toggles appear crisply even when paused
    setAnalyzer((prev) => {
      const { state } = stepAnalyzerSample(prev, updatedPins);
      return state;
    });
  }, []);

  const handleToggleDirection = useCallback((pinId: string) => {
    const updatedPins = toggleGpioDirection(pinsRef.current, pinId);
    pinsRef.current = updatedPins;
    setPins(updatedPins);
  }, []);

  const handleRunStimulus = useCallback((patternId: StimulusPatternId) => {
    const frames = generateStimulusFrames(patternId);
    const defaultTrigger =
      patternId === 'i2c3-dac-probe'
        ? { ch: 'PC09', edge: 'FALLING' as TriggerEdge }
        : patternId === 'st7789-burst'
          ? { ch: 'PB18', edge: 'FALLING' as TriggerEdge }
          : patternId === 'power-wake'
            ? { ch: 'PC31', edge: 'FALLING' as TriggerEdge }
            : { ch: 'PA12', edge: 'RISING' as TriggerEdge };

    setAnalyzer((prev) => ({
      ...prev,
      running: true,
      armedSingle: false,
      triggered: false,
      triggerChannel: defaultTrigger.ch,
      triggerEdge: defaultTrigger.edge,
      stimulusQueue: frames,
      activeStimulus: patternId,
    }));
  }, []);

  const handleArmSingle = useCallback(() => {
    setAnalyzer((prev) => ({
      ...prev,
      running: true,
      armedSingle: true,
      triggered: false,
    }));
  }, []);

  const handleClearTrace = useCallback(() => {
    setAnalyzer((prev) => ({
      ...createInitialAnalyzerState(pinsRef.current, prev.bufferSize),
      sampleRateKhz: prev.sampleRateKhz,
      triggerChannel: prev.triggerChannel,
      triggerEdge: prev.triggerEdge,
      running: prev.running,
    }));
    setHoverSample(null);
  }, []);

  const handleExportCsv = useCallback(() => {
    const csv = exportCaptureCsv(pins, analyzer.buffers, analyzer.sampleRateKhz);
    const blob = new Blob([csv], { type: 'text/csv;charset=utf-8' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = `v1-logic-capture-${analyzer.sampleRateKhz}khz.csv`;
    document.body.appendChild(a);
    a.click();
    a.remove();
    URL.revokeObjectURL(url);
  }, [pins, analyzer.buffers, analyzer.sampleRateKhz]);

  const channelStats = useMemo(() => {
    const map: Record<string, ReturnType<typeof computeChannelStats>> = {};
    for (const pin of pins) {
      map[pin.id] = computeChannelStats(analyzer.buffers[pin.id] ?? [], analyzer.sampleRateKhz);
    }
    return map;
  }, [pins, analyzer.buffers, analyzer.sampleRateKhz]);

  const decodedEvents = useMemo(
    () => decodeBusEvents(analyzer.buffers, analyzer.sampleRateKhz),
    [analyzer.buffers, analyzer.sampleRateKhz],
  );

  const activePinCount = pins.filter((p) => isPinLogicallyActive(p)).length;
  const svgWidth = 760;
  const rowHeight = 42;
  const svgHeight = pins.length * rowHeight;
  const usPerSample = 1000 / analyzer.sampleRateKhz;

  const handleWavePointerMove = (e: React.MouseEvent<SVGSVGElement>) => {
    const rect = e.currentTarget.getBoundingClientRect();
    if (rect.width <= 0) return;
    const ratio = Math.max(0, Math.min(1, (e.clientX - rect.left) / rect.width));
    const idx = Math.round(ratio * (analyzer.bufferSize - 1));
    setHoverSample(idx);
  };

  return (
    <div className="flex-1 flex flex-col min-h-0 overflow-hidden bg-[#0B0E14]">
      {/* Hardware Test Bench Mode Switcher */}
      <div className="px-4 sm:px-5 py-2 border-b border-[#1E2738] bg-[#0B0E14] flex flex-wrap items-center justify-between gap-3 shrink-0">
        <div
          role="tablist"
          aria-label="Hardware testing tools"
          className="inline-flex items-center gap-1 p-1 rounded-lg bg-[#0F131D] border border-[#1E2738]"
        >
          <button
            type="button"
            role="tab"
            aria-selected={toolTab === 'gpio'}
            onClick={() => setToolTab('gpio')}
            className={`flex items-center gap-1.5 px-3 py-1.5 rounded-md text-xs font-medium transition-colors whitespace-nowrap shrink-0 ${
              toolTab === 'gpio'
                ? 'bg-[#1E293B] text-white'
                : 'text-[#94A3B8] hover:text-white'
            }`}
          >
            <Activity className="w-3.5 h-3.5" aria-hidden="true" />
            <span>GPIO &amp; Logic Analyzer</span>
          </button>
          <button
            type="button"
            role="tab"
            aria-selected={toolTab === 'subghz'}
            onClick={() => setToolTab('subghz')}
            className={`flex items-center gap-1.5 px-3 py-1.5 rounded-md text-xs font-medium transition-colors whitespace-nowrap shrink-0 ${
              toolTab === 'subghz'
                ? 'bg-[#1E293B] text-white'
                : 'text-[#94A3B8] hover:text-white'
            }`}
          >
            <Radio className="w-3.5 h-3.5" aria-hidden="true" />
            <span>Sub-GHz RF Scanner</span>
          </button>
        </div>
        <span className="font-code text-[11px] text-[#64748B] hidden sm:inline">
          {toolTab === 'gpio'
            ? 'Ingenic X1600E · 8-Channel Digital Probe'
            : 'ISM 315 / 433.92 / 868.35 / 915 MHz · Hopping & RAW Replay'}
        </span>
      </div>

      {toolTab === 'subghz' ? (
        <SubGhzScannerPanel />
      ) : (
        <div className="flex-1 flex flex-col lg:flex-row min-h-0 overflow-y-auto lg:overflow-hidden bg-[#0B0E14]">
      {/* Left Control Column: Interactive Ingenic X1600E GPIO Bank */}
      <aside
        aria-label="X1600E GPIO Pin Controls"
        className="lg:w-[372px] xl:w-[396px] shrink-0 border-b lg:border-b-0 lg:border-r border-[#1E2738] bg-[#0F131D] flex flex-col min-h-0"
      >
        <div className="px-5 py-3.5 border-b border-[#1E2738] flex items-center justify-between gap-3">
          <div>
            <h1 className="text-sm font-semibold text-[#F1F5F9]">X1600E GPIO Bank</h1>
            <p className="text-xs text-[#64748B]">
              {activePinCount}/{pins.length} pins active · Confirmed V1 bus lines
            </p>
          </div>
          <span className="font-code text-[11px] flex items-center gap-2 text-[#CBD5E1]">
            <span className="relative inline-flex h-2.5 w-2.5 items-center justify-center">
              {analyzer.running && (
                <span
                  aria-hidden="true"
                  className="v1-led-halo absolute inset-[-2px] rounded-full bg-[#22C55E]/45"
                />
              )}
              <span
                aria-hidden="true"
                data-testid="analyzer-run-led"
                data-active={analyzer.running ? 'true' : 'false'}
                className={`relative block h-2 w-2 rounded-full ${
                  analyzer.running ? 'bg-[#22C55E] v1-led-pulse' : 'bg-[#64748B]'
                }`}
              />
            </span>
            <span>{analyzer.running ? 'Sampling' : 'Paused'}</span>
          </span>
        </div>

        <div className="flex-1 overflow-y-auto divide-y divide-[#1A2233]">
          {pins.map((pin) => {
            const active = isPinLogicallyActive(pin);
            return (
              <div
                key={pin.id}
                className="px-5 py-3 flex items-center justify-between gap-3 hover:bg-[#131927]/70 transition-colors"
              >
                <div className="min-w-0 flex items-center gap-3">
                  {/* Hardware Status LED with smooth pulse keyframe when active */}
                  <span
                    className="relative inline-flex h-3 w-3 shrink-0 items-center justify-center"
                    title={`${pin.port} ${pin.signal}: ${active ? 'Active' : 'Idle'}`}
                  >
                    {active && (
                      <span
                        aria-hidden="true"
                        className="v1-led-halo absolute inset-[-3px] rounded-full"
                        style={{ backgroundColor: `${pin.color}66` }}
                      />
                    )}
                    <span
                      aria-hidden="true"
                      data-testid={`gpio-led-${pin.id}`}
                      data-active={active ? 'true' : 'false'}
                      className={`relative block h-2.5 w-2.5 rounded-full transition-colors duration-200 ${
                        active ? 'v1-led-pulse' : ''
                      }`}
                      style={{
                        backgroundColor: active ? pin.color : '#263044',
                        boxShadow: active ? `0 0 8px 1px ${pin.color}88` : 'none',
                      }}
                    />
                  </span>

                  <div className="min-w-0">
                    <div className="flex items-center gap-2 text-xs">
                      <span className="font-code font-semibold text-[#F1F5F9]">{pin.port}</span>
                      <span className="font-code text-[#93C5FD] truncate">{pin.signal}</span>
                    </div>
                    <div className="text-[11px] text-[#64748B] truncate">
                      {pin.bus} · {pin.activeLow ? 'Active-Low' : 'Active-High'} · {active ? 'Active' : 'Idle'}
                    </div>
                  </div>
                </div>

                <div className="flex items-center gap-1.5 shrink-0">
                  <button
                    type="button"
                    aria-label={`Toggle ${pin.port} direction (${pin.direction})`}
                    onClick={() => handleToggleDirection(pin.id)}
                    className="h-9 px-2.5 rounded-md border border-[#243044] bg-[#0B0E14] hover:bg-[#161D2D] font-code text-[11px] text-[#94A3B8] hover:text-white transition-colors whitespace-nowrap"
                  >
                    {pin.direction}
                  </button>
                  <button
                    type="button"
                    aria-label={`Toggle ${pin.port} ${pin.signal} level`}
                    aria-pressed={pin.level === 1}
                    data-testid={`gpio-toggle-${pin.id}`}
                    onClick={() => handleTogglePin(pin.id)}
                    className={`h-9 min-w-[66px] px-2.5 rounded-md border font-code text-xs font-semibold transition-colors whitespace-nowrap ${
                      pin.level === 1
                        ? 'bg-[#13261E] border-[#1D6B48] text-[#4ADE80] hover:bg-[#183327]'
                        : 'bg-[#161B26] border-[#29354B] text-[#94A3B8] hover:text-white hover:bg-[#1D2536]'
                    }`}
                  >
                    {pin.level === 1 ? 'HIGH 1' : 'LOW 0'}
                  </button>
                </div>
              </div>
            );
          })}
        </div>

        {/* Bus Stimulus Pattern Generators */}
        <div className="px-5 py-4 border-t border-[#1E2738] bg-[#0B0E14]/60 space-y-2.5">
          <div className="flex items-center justify-between">
            <h2 className="text-xs font-semibold text-[#CBD5E1]">Hardware Bus Stimulus</h2>
            <span className="font-code text-[11px] text-[#64748B]">
              {analyzer.activeStimulus ? 'Injecting…' : 'Manual'}
            </span>
          </div>
          <div className="grid grid-cols-2 gap-2">
            {STIMULUS_PRESETS.map((preset) => {
              const isActive = analyzer.activeStimulus === preset.id;
              return (
                <button
                  key={preset.id}
                  type="button"
                  onClick={() => handleRunStimulus(preset.id)}
                  className={`flex flex-col items-start px-3 py-2 rounded-lg border text-left transition-colors ${
                    isActive
                      ? 'bg-[#172554] border-[#2563EB] text-white'
                      : 'bg-[#111622] hover:bg-[#182133] border-[#1E2738] text-[#E2E8F0]'
                  }`}
                >
                  <span className="text-xs font-medium whitespace-nowrap">{preset.label}</span>
                  <span className="font-code text-[10px] text-[#94A3B8] truncate w-full">
                    {preset.desc}
                  </span>
                </button>
              );
            })}
          </div>
        </div>
      </aside>

      {/* Main Stage: 8-Channel Digital Logic Analyzer & Protocol Decoder */}
      <section
        aria-label="Logic Analyzer Waveform Display"
        className="flex-1 flex flex-col min-w-0 min-h-0 overflow-hidden"
      >
        {/* Instrument Control Ribbon */}
        <div className="px-5 py-3 border-b border-[#1E2738] bg-[#0F131D]/70 flex flex-wrap items-center justify-between gap-3">
          <div className="flex flex-wrap items-center gap-2">
            <button
              type="button"
              onClick={() =>
                setAnalyzer((prev) => ({
                  ...prev,
                  running: !prev.running,
                  armedSingle: false,
                }))
              }
              className={`flex items-center gap-1.5 px-3 py-1.5 rounded-md text-xs font-medium transition-colors whitespace-nowrap shrink-0 ${
                analyzer.running
                  ? 'bg-[#161D2D] hover:bg-[#1E273D] border border-[#243044] text-[#F1F5F9]'
                  : 'bg-[#2563EB] hover:bg-[#1D4ED8] text-white'
              }`}
            >
              {analyzer.running ? (
                <>
                  <Pause className="w-3.5 h-3.5" aria-hidden="true" />
                  <span>Pause</span>
                </>
              ) : (
                <>
                  <Play className="w-3.5 h-3.5" aria-hidden="true" />
                  <span>Run</span>
                </>
              )}
            </button>

            <button
              type="button"
              onClick={handleArmSingle}
              aria-pressed={analyzer.armedSingle}
              className={`flex items-center gap-1.5 px-3 py-1.5 rounded-md border text-xs font-medium transition-colors whitespace-nowrap shrink-0 ${
                analyzer.armedSingle
                  ? 'bg-[#2A200E] border-[#D97706] text-[#FBBF24]'
                  : 'bg-[#161D2D] hover:bg-[#1E273D] border-[#243044] text-[#CBD5E1]'
              }`}
            >
              <Zap className="w-3.5 h-3.5" aria-hidden="true" />
              <span>{analyzer.armedSingle ? 'Armed…' : 'Single Trigger'}</span>
            </button>

            <button
              type="button"
              onClick={handleClearTrace}
              className="flex items-center gap-1.5 px-2.5 py-1.5 rounded-md bg-[#161D2D] hover:bg-[#1E273D] border border-[#243044] text-xs text-[#CBD5E1] transition-colors whitespace-nowrap shrink-0"
            >
              <RotateCcw className="w-3.5 h-3.5" aria-hidden="true" />
              <span>Clear</span>
            </button>
          </div>

          <div className="flex flex-wrap items-center gap-3 text-xs">
            <label className="flex items-center gap-1.5 text-[#94A3B8]">
              <span>Rate</span>
              <select
                aria-label="Sample rate"
                value={analyzer.sampleRateKhz}
                onChange={(e) =>
                  setAnalyzer((prev) => ({
                    ...prev,
                    sampleRateKhz: Number(e.target.value),
                  }))
                }
                className="bg-[#0B0E14] border border-[#243044] rounded-md px-2 py-1 font-code text-xs text-[#F1F5F9]"
              >
                {SAMPLE_RATES_KHZ.map((r) => (
                  <option key={r} value={r}>
                    {r >= 1000 ? `${r / 1000} MHz` : `${r} kHz`}
                  </option>
                ))}
              </select>
            </label>

            <label className="flex items-center gap-1.5 text-[#94A3B8]">
              <span>Trigger</span>
              <select
                aria-label="Trigger channel"
                value={analyzer.triggerChannel}
                onChange={(e) =>
                  setAnalyzer((prev) => ({ ...prev, triggerChannel: e.target.value }))
                }
                className="bg-[#0B0E14] border border-[#243044] rounded-md px-2 py-1 font-code text-xs text-[#F1F5F9]"
              >
                {pins.map((p) => (
                  <option key={p.id} value={p.id}>
                    {p.port}
                  </option>
                ))}
              </select>
            </label>

            <select
              aria-label="Trigger edge"
              value={analyzer.triggerEdge}
              onChange={(e) =>
                setAnalyzer((prev) => ({
                  ...prev,
                  triggerEdge: e.target.value as TriggerEdge,
                }))
              }
              className="bg-[#0B0E14] border border-[#243044] rounded-md px-2 py-1 font-code text-xs text-[#F1F5F9]"
            >
              <option value="RISING">Rising ↑</option>
              <option value="FALLING">Falling ↓</option>
              <option value="ANY">Any ↕</option>
            </select>

            <button
              type="button"
              onClick={handleExportCsv}
              className="flex items-center gap-1.5 px-2.5 py-1.5 rounded-md bg-[#161D2D] hover:bg-[#1E273D] border border-[#243044] text-xs text-[#CBD5E1] transition-colors whitespace-nowrap shrink-0"
            >
              <Download className="w-3.5 h-3.5" aria-hidden="true" />
              <span>CSV</span>
            </button>
          </div>
        </div>

        {/* Multi-Channel Timing Diagram */}
        <div className="flex-1 overflow-auto p-5 space-y-5">
          <div className="border border-[#1E2738] rounded-lg bg-[#0D111A] overflow-hidden">
            <div className="px-4 py-2.5 border-b border-[#1E2738] flex flex-wrap items-center justify-between gap-2 text-xs">
              <div className="flex items-center gap-2 text-[#CBD5E1]">
                <Activity className="w-3.5 h-3.5 text-[#3B82F6]" aria-hidden="true" />
                <span className="font-semibold">8-Channel Digital Capture</span>
                <span className="text-[#64748B]">·</span>
                <span className="font-code text-[#94A3B8]">
                  {analyzer.bufferSize} samples ({(analyzer.bufferSize * usPerSample).toFixed(0)} µs window)
                </span>
              </div>
              <div className="font-code text-[11px] text-[#94A3B8]">
                {hoverSample !== null
                  ? `Cursor: #${hoverSample} (${(hoverSample * usPerSample).toFixed(1)} µs)`
                  : analyzer.triggered
                    ? `Triggered on ${analyzer.triggerChannel} (${analyzer.triggerEdge})`
                    : `Samples: ${analyzer.sampleCounter}`}
              </div>
            </div>

            <div className="flex min-w-[680px]">
              {/* Channel Labels & Live Stats Column */}
              <div className="w-[188px] shrink-0 border-r border-[#1E2738] divide-y divide-[#171F30] bg-[#0F131D]">
                {pins.map((pin) => {
                  const stats = channelStats[pin.id];
                  const isTrigger = analyzer.triggerChannel === pin.id;
                  const cursorVal =
                    hoverSample !== null ? analyzer.buffers[pin.id]?.[hoverSample] : pin.level;
                  return (
                    <div
                      key={pin.id}
                      className="h-[42px] px-3 flex items-center justify-between gap-2 text-[11px]"
                    >
                      <div className="min-w-0">
                        <div className="flex items-center gap-1.5 font-code">
                          <span
                            className="inline-block w-1.5 h-3 rounded-xs shrink-0"
                            style={{ backgroundColor: pin.color }}
                          />
                          <span className="text-[#F1F5F9] font-semibold">{pin.port}</span>
                          {isTrigger && <span className="text-[#F59E0B]">T</span>}
                        </div>
                        <div className="font-code text-[10px] text-[#64748B] truncate">
                          {stats.dutyPct}% · {stats.edges}e
                          {stats.estFreqKhz > 0 ? ` · ${stats.estFreqKhz}k` : ''}
                        </div>
                      </div>
                      <span
                        className={`font-code text-xs font-semibold ${
                          cursorVal === 1 ? 'text-[#4ADE80]' : 'text-[#64748B]'
                        }`}
                      >
                        {cursorVal}
                      </span>
                    </div>
                  );
                })}
              </div>

              {/* Digital Timing SVG Canvas */}
              <div className="flex-1 bg-[#090C12] relative">
                <svg
                  viewBox={`0 0 ${svgWidth} ${svgHeight}`}
                  preserveAspectRatio="none"
                  data-testid="logic-analyzer-svg"
                  onMouseMove={handleWavePointerMove}
                  onMouseLeave={() => setHoverSample(null)}
                  className="block w-full cursor-crosshair"
                  style={{ height: `${svgHeight}px` }}
                >
                  {/* Vertical Time Gridlines */}
                  {Array.from({ length: 8 }, (_, idx) => {
                    const x = ((idx + 1) / 8) * svgWidth;
                    return (
                      <line
                        key={idx}
                        x1={x}
                        y1={0}
                        x2={x}
                        y2={svgHeight}
                        stroke="#151D2C"
                        strokeWidth={1}
                      />
                    );
                  })}

                  {/* Horizontal Channel Dividers + Digital Traces */}
                  {pins.map((pin, rowIdx) => {
                    const topY = rowIdx * rowHeight;
                    const samples = analyzer.buffers[pin.id] ?? [];
                    const d = buildDigitalPath(samples, svgWidth, topY, rowHeight);
                    return (
                      <g key={pin.id}>
                        {rowIdx > 0 && (
                          <line
                            x1={0}
                            y1={topY}
                            x2={svgWidth}
                            y2={topY}
                            stroke="#171F30"
                            strokeWidth={1}
                          />
                        )}
                        <path
                          d={d}
                          fill="none"
                          stroke={pin.color}
                          strokeWidth={1.75}
                          strokeLinejoin="miter"
                          vectorEffect="non-scaling-stroke"
                        />
                      </g>
                    );
                  })}

                  {/* Hover Crosshair Probe Line */}
                  {hoverSample !== null && (
                    <line
                      x1={(hoverSample / Math.max(1, analyzer.bufferSize - 1)) * svgWidth}
                      y1={0}
                      x2={(hoverSample / Math.max(1, analyzer.bufferSize - 1)) * svgWidth}
                      y2={svgHeight}
                      stroke="#E2E8F0"
                      strokeOpacity={0.55}
                      strokeWidth={1}
                      strokeDasharray="3 3"
                    />
                  )}
                </svg>
              </div>
            </div>
          </div>

          {/* Protocol & Bus Event Decoder Table */}
          <div className="border border-[#1E2738] rounded-lg bg-[#0F131D] overflow-hidden">
            <div className="px-4 py-2.5 border-b border-[#1E2738] flex items-center justify-between text-xs">
              <h2 className="font-semibold text-[#CBD5E1]">Decoded Bus Events</h2>
              <span className="font-code text-[11px] text-[#64748B]">
                I2C3 (PC08/PC09) · ST7789 (PB17/PB18) · GPIO IRQ (PC31)
              </span>
            </div>

            {decodedEvents.length === 0 ? (
              <div className="px-4 py-5 text-xs text-[#64748B]">
                No bus transitions decoded in the current window. Toggle a GPIO pin or trigger{' '}
                <span className="text-[#CBD5E1]">I2C3 DAC Probe</span> /{' '}
                <span className="text-[#CBD5E1]">ST7789 Burst</span> on the left to inspect live
                protocol frames.
              </div>
            ) : (
              <div className="overflow-x-auto">
                <table className="w-full text-left border-collapse text-xs">
                  <thead>
                    <tr className="border-b border-[#1A2233] text-[#64748B]">
                      <th className="py-2 px-4 font-medium w-24">Time (µs)</th>
                      <th className="py-2 px-4 font-medium w-24">Bus</th>
                      <th className="py-2 px-4 font-medium">Decoded Frame / Event</th>
                    </tr>
                  </thead>
                  <tbody className="divide-y divide-[#171F30] font-code">
                    {decodedEvents.map((ev, idx) => (
                      <tr key={`${ev.sampleIndex}-${ev.bus}-${idx}`} className="hover:bg-[#141B29]">
                        <td className="py-2 px-4 text-[#94A3B8]">{ev.timeUs.toFixed(1)}</td>
                        <td className="py-2 px-4 text-[#93C5FD]">{ev.bus}</td>
                        <td className="py-2 px-4 text-[#E2E8F0]">{ev.summary}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            )}
          </div>
        </div>
      </section>
        </div>
      )}
    </div>
  );
}
