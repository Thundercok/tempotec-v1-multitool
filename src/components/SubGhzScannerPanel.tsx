import { useEffect, useRef, useState } from 'react';
import {
  Circle,
  Download,
  Pause,
  Play,
  Radio,
  Square,
} from 'lucide-react';
import {
  createInitialSubGhzState,
  finishRawRecording,
  formatSubFile,
  SPECTRUM_BINS,
  stepRawPlaybackState,
  stepSubGhzSweep,
  SUBGHZ_ISM_BANDS,
  type SubGhzModulation,
  type SubGhzRawCapture,
  type SubGhzScannerState,
} from '../utils/subGhzScanner';

const MODULATIONS: readonly SubGhzModulation[] = ['AM650', 'AM270', 'FM238', 'FM476'];

function dbmToHeatColor(dbm: number): string {
  const norm = Math.max(0, Math.min(1, (dbm + 108) / 72));
  if (norm < 0.25) return `rgb(11, 18, ${Math.round(32 + norm * 180)})`;
  if (norm < 0.55) return `rgb(14, ${Math.round(90 + (norm - 0.25) * 320)}, 210)`;
  if (norm < 0.8) return `rgb(${Math.round(40 + (norm - 0.55) * 820)}, 195, 110)`;
  return `rgb(248, ${Math.round(180 - (norm - 0.8) * 520)}, 90)`;
}

export function SubGhzScannerPanel() {
  const [rf, setRf] = useState<SubGhzScannerState>(() => createInitialSubGhzState());
  const spectrumCanvasRef = useRef<HTMLCanvasElement | null>(null);
  const rfRef = useRef(rf);
  rfRef.current = rf;

  // Sweep timer (frequency hopping + RSSI waterfall)
  useEffect(() => {
    if (!rf.scanning) return;
    const id = window.setInterval(() => {
      setRf((prev) => (prev.scanning ? stepSubGhzSweep(prev) : prev));
    }, 210);
    return () => window.clearInterval(id);
  }, [rf.scanning]);

  // Raw capture TX playback stepper
  useEffect(() => {
    if (!rf.playingCaptureId) return;
    const id = window.setInterval(() => {
      setRf((prev) => stepRawPlaybackState(prev));
    }, 110);
    return () => window.clearInterval(id);
  }, [rf.playingCaptureId]);

  // Paint RF spectrum + waterfall onto canvas whenever state ticks
  useEffect(() => {
    const canvas = spectrumCanvasRef.current;
    if (!canvas) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;

    const W = canvas.width;
    const H = canvas.height;
    const specH = 128;
    const wfTop = specH + 10;
    const wfH = H - wfTop;

    ctx.fillStyle = '#090C12';
    ctx.fillRect(0, 0, W, H);

    // Spectrum gridlines (-100, -80, -60, -40 dBm)
    ctx.strokeStyle = '#151D2C';
    ctx.lineWidth = 1;
    for (const dbm of [-100, -80, -60, -40]) {
      const y = Math.round(specH - ((dbm + 110) / 85) * specH) + 0.5;
      ctx.beginPath();
      ctx.moveTo(0, y);
      ctx.lineTo(W, y);
      ctx.stroke();
    }

    // Squelch threshold line
    const threshY = Math.round(specH - ((rf.thresholdDbm + 110) / 85) * specH) + 0.5;
    ctx.strokeStyle = 'rgba(245, 158, 11, 0.72)';
    ctx.setLineDash([4, 4]);
    ctx.beginPath();
    ctx.moveTo(0, threshY);
    ctx.lineTo(W, threshY);
    ctx.stroke();
    ctx.setLineDash([]);

    // Spectrum curve + subtle fill
    const stepX = W / Math.max(1, SPECTRUM_BINS - 1);
    ctx.beginPath();
    for (let i = 0; i < rf.spectrumBins.length; i++) {
      const x = i * stepX;
      const y = specH - ((rf.spectrumBins[i] + 110) / 85) * specH;
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    }
    ctx.strokeStyle = '#38BDF8';
    ctx.lineWidth = 2;
    ctx.stroke();

    ctx.lineTo(W, specH);
    ctx.lineTo(0, specH);
    ctx.closePath();
    const fillGrad = ctx.createLinearGradient(0, 0, 0, specH);
    fillGrad.addColorStop(0, 'rgba(56, 189, 248, 0.28)');
    fillGrad.addColorStop(1, 'rgba(56, 189, 248, 0.02)');
    ctx.fillStyle = fillGrad;
    ctx.fill();

    // Waterfall rows
    const rowH = Math.max(3, Math.floor(wfH / Math.max(1, rf.waterfallRows.length)));
    const binW = W / SPECTRUM_BINS;
    for (let r = 0; r < rf.waterfallRows.length; r++) {
      const row = rf.waterfallRows[r];
      const y = wfTop + r * rowH;
      if (y >= H) break;
      for (let b = 0; b < row.length; b++) {
        ctx.fillStyle = dbmToHeatColor(row[b]);
        ctx.fillRect(b * binW, y, Math.ceil(binW), rowH);
      }
    }
  }, [rf.spectrumBins, rf.waterfallRows, rf.thresholdDbm]);

  const handleToggleRecord = () => {
    setRf((prev) => {
      if (prev.recording) {
        return finishRawRecording(prev);
      }
      return {
        ...prev,
        scanning: true,
        recording: true,
        recordingPulsesUs: [],
        recordingPeakDbm: -110,
      };
    });
  };

  const handleTogglePlayback = (captureId: string) => {
    setRf((prev) => {
      if (prev.playingCaptureId === captureId) {
        return { ...prev, playingCaptureId: null, playbackCursor: 0 };
      }
      const cap = prev.captures.find((c) => c.id === captureId);
      return {
        ...prev,
        centerFreqMhz: cap ? cap.freqMhz : prev.centerFreqMhz,
        modulation: cap ? cap.modulation : prev.modulation,
        hopMode: false,
        playingCaptureId: captureId,
        playbackCursor: 0,
      };
    });
  };

  const handleDownloadSub = (capture: SubGhzRawCapture) => {
    const content = formatSubFile(capture);
    const blob = new Blob([content], { type: 'text/plain;charset=utf-8' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = `${capture.name.toLowerCase().replace(/[^a-z0-9]+/g, '_')}.sub`;
    document.body.appendChild(a);
    a.click();
    a.remove();
    URL.revokeObjectURL(url);
  };

  const activePlayback = rf.captures.find((c) => c.id === rf.playingCaptureId) ?? null;

  return (
    <div className="flex-1 flex flex-col lg:flex-row min-h-0 overflow-y-auto lg:overflow-hidden bg-[#0B0E14]">
      {/* Left Control Column: Band Selector, Modulation & Raw Capture Library */}
      <aside
        aria-label="Sub-GHz Controls and Raw Captures"
        className="lg:w-[372px] xl:w-[396px] shrink-0 border-b lg:border-b-0 lg:border-r border-[#1E2738] bg-[#0F131D] flex flex-col min-h-0"
      >
        <div className="px-5 py-3.5 border-b border-[#1E2738] space-y-1">
          <div className="flex items-center justify-between gap-2">
            <h1 className="text-sm font-semibold text-[#F1F5F9]">Sub-GHz RF Scanner</h1>
            <span className="font-code text-[11px] flex items-center gap-2 text-[#CBD5E1]">
              <span className="relative inline-flex h-2.5 w-2.5 items-center justify-center">
                {(rf.scanning || rf.recording || Boolean(activePlayback)) && (
                  <span
                    aria-hidden="true"
                    className={`v1-led-halo absolute inset-[-2px] rounded-full ${
                      rf.recording || activePlayback ? 'bg-[#F87171]/50' : 'bg-[#38BDF8]/45'
                    }`}
                  />
                )}
                <span
                  aria-hidden="true"
                  data-testid="subghz-status-led"
                  data-active={rf.scanning || rf.recording || activePlayback ? 'true' : 'false'}
                  className={`relative block h-2 w-2 rounded-full ${
                    rf.recording || activePlayback
                      ? 'bg-[#F87171] v1-led-pulse'
                      : rf.scanning
                        ? 'bg-[#38BDF8] v1-led-pulse'
                        : 'bg-[#64748B]'
                  }`}
                />
              </span>
              <span>
                {activePlayback
                  ? 'TX Replay'
                  : rf.recording
                    ? 'Recording'
                    : rf.scanning
                      ? rf.hopMode
                        ? 'Hopping'
                        : 'Scanning'
                      : 'Paused'}
              </span>
            </span>
          </div>
          <p className="text-[11px] text-[#64748B]">
            Simulated RF workbench · V1 requires external CC1101 over USB/SPI for real Sub-GHz.
          </p>
        </div>

        <div className="p-5 space-y-4 border-b border-[#1E2738]">
          {/* ISM Band Presets */}
          <div className="space-y-2">
            <div className="flex items-center justify-between text-xs">
              <span className="font-medium text-[#CBD5E1]">ISM Band Tuning</span>
              <button
                type="button"
                aria-pressed={rf.hopMode}
                data-testid="subghz-hop-toggle"
                onClick={() => setRf((prev) => ({ ...prev, hopMode: !prev.hopMode }))}
                className={`px-2.5 py-1 rounded-md border text-[11px] font-medium transition-colors whitespace-nowrap ${
                  rf.hopMode
                    ? 'bg-[#172554] border-[#2563EB] text-[#93C5FD]'
                    : 'bg-[#111622] border-[#243044] text-[#94A3B8] hover:text-white'
                }`}
              >
                {rf.hopMode ? 'Hop Mode: On' : 'Hop Mode: Off'}
              </button>
            </div>
            <div className="grid grid-cols-2 gap-2">
              {SUBGHZ_ISM_BANDS.map((band, idx) => {
                const selected = Math.abs(rf.centerFreqMhz - band.freqMhz) < 0.05;
                return (
                  <button
                    key={band.freqMhz}
                    type="button"
                    onClick={() =>
                      setRf((prev) => ({
                        ...prev,
                        hopMode: false,
                        hopIndex: idx,
                        centerFreqMhz: band.freqMhz,
                      }))
                    }
                    className={`px-3 py-2 rounded-lg border text-left transition-colors ${
                      selected
                        ? 'bg-[#172554] border-[#2563EB] text-white'
                        : 'bg-[#111622] hover:bg-[#182133] border-[#1E2738] text-[#E2E8F0]'
                    }`}
                  >
                    <div className="font-code text-xs font-semibold">{band.label}</div>
                    <div className="text-[10px] text-[#94A3B8] truncate">{band.region}</div>
                  </button>
                );
              })}
            </div>
          </div>

          {/* Modulation & Squelch Threshold */}
          <div className="grid grid-cols-2 gap-3 text-xs">
            <label className="space-y-1 text-[#94A3B8]">
              <span>Modulation</span>
              <select
                aria-label="RF modulation"
                value={rf.modulation}
                onChange={(e) =>
                  setRf((prev) => ({
                    ...prev,
                    modulation: e.target.value as SubGhzModulation,
                  }))
                }
                className="w-full bg-[#0B0E14] border border-[#243044] rounded-md px-2.5 py-1.5 font-code text-xs text-[#F1F5F9]"
              >
                {MODULATIONS.map((m) => (
                  <option key={m} value={m}>
                    {m}
                  </option>
                ))}
              </select>
            </label>

            <label className="space-y-1 text-[#94A3B8]">
              <span className="flex justify-between">
                <span>Squelch</span>
                <span className="font-code text-[#FBBF24]">{rf.thresholdDbm} dBm</span>
              </span>
              <input
                type="range"
                aria-label="RSSI squelch threshold"
                min={-95}
                max={-45}
                step={1}
                value={rf.thresholdDbm}
                onChange={(e) =>
                  setRf((prev) => ({ ...prev, thresholdDbm: Number(e.target.value) }))
                }
                className="w-full accent-[#3B82F6]"
              />
            </label>
          </div>
        </div>

        {/* Saved Raw Captures + Replay Controls */}
        <div className="flex-1 overflow-y-auto px-5 py-4 space-y-3">
          <div className="flex items-center justify-between">
            <h2 className="text-xs font-semibold text-[#CBD5E1]">
              Raw Captures ({rf.captures.length})
            </h2>
            <span className="font-code text-[11px] text-[#64748B]">.sub OOK/FSK timing</span>
          </div>

          <div className="divide-y divide-[#1A2233] border border-[#1E2738] rounded-lg bg-[#0B0E14]">
            {rf.captures.map((cap) => {
              const isPlaying = rf.playingCaptureId === cap.id;
              return (
                <div key={cap.id} className="p-3 space-y-2">
                  <div className="flex items-center justify-between gap-2">
                    <div className="min-w-0">
                      <div className="text-xs font-medium text-[#F1F5F9] truncate">{cap.name}</div>
                      <div className="font-code text-[10px] text-[#94A3B8]">
                        {cap.freqMhz.toFixed(2)} MHz · {cap.modulation} · {cap.pulsesUs.length} pulses
                      </div>
                    </div>
                    <div className="flex items-center gap-1.5 shrink-0">
                      <button
                        type="button"
                        data-testid={`play-capture-${cap.id}`}
                        onClick={() => handleTogglePlayback(cap.id)}
                        className={`flex items-center gap-1 px-2.5 py-1.5 rounded-md border text-xs font-medium transition-colors whitespace-nowrap ${
                          isPlaying
                            ? 'bg-[#2A1619] border-[#DC2626] text-[#FCA5A5]'
                            : 'bg-[#161D2D] hover:bg-[#1E273D] border-[#243044] text-[#CBD5E1] hover:text-white'
                        }`}
                      >
                        {isPlaying ? (
                          <>
                            <Square className="w-3 h-3 fill-current" aria-hidden="true" />
                            <span>Stop</span>
                          </>
                        ) : (
                          <>
                            <Play className="w-3 h-3 fill-current" aria-hidden="true" />
                            <span>Replay</span>
                          </>
                        )}
                      </button>
                      <button
                        type="button"
                        aria-label={`Download ${cap.name} .sub file`}
                        onClick={() => handleDownloadSub(cap)}
                        className="p-1.5 rounded-md bg-[#161D2D] hover:bg-[#1E273D] border border-[#243044] text-[#94A3B8] hover:text-white transition-colors"
                      >
                        <Download className="w-3.5 h-3.5" aria-hidden="true" />
                      </button>
                    </div>
                  </div>

                  {/* Mini RAW OOK Pulse Strip */}
                  <div className="h-5 flex items-end gap-[2px] bg-[#0F131D] rounded px-1.5 py-1 overflow-hidden">
                    {cap.pulsesUs.slice(0, 24).map((p, idx) => {
                      const high = p > 0;
                      const activeStep = isPlaying && idx === rf.playbackCursor;
                      const pastStep = isPlaying && idx < rf.playbackCursor;
                      return (
                        <span
                          key={idx}
                          className="flex-1 rounded-[1px] transition-colors"
                          style={{
                            height: high ? '100%' : '22%',
                            backgroundColor: activeStep
                              ? '#F87171'
                              : pastStep
                                ? '#38BDF8'
                                : high
                                  ? '#2563EB'
                                  : '#1E293B',
                          }}
                        />
                      );
                    })}
                  </div>
                </div>
              );
            })}
          </div>
        </div>
      </aside>

      {/* Main Stage: Live RF Spectrum, Waterfall, TX Replay Bar & Hopping Log */}
      <section
        aria-label="Sub-GHz RF Spectrum and Hopping Analysis"
        className="flex-1 flex flex-col min-w-0 min-h-0 overflow-hidden"
      >
        {/* Top Instrument Action Ribbon */}
        <div className="px-5 py-3 border-b border-[#1E2738] bg-[#0F131D]/70 flex flex-wrap items-center justify-between gap-3">
          <div className="flex flex-wrap items-center gap-2">
            <button
              type="button"
              onClick={() => setRf((prev) => ({ ...prev, scanning: !prev.scanning }))}
              className={`flex items-center gap-1.5 px-3 py-1.5 rounded-md text-xs font-medium transition-colors whitespace-nowrap shrink-0 ${
                rf.scanning
                  ? 'bg-[#161D2D] hover:bg-[#1E273D] border border-[#243044] text-[#F1F5F9]'
                  : 'bg-[#2563EB] hover:bg-[#1D4ED8] text-white'
              }`}
            >
              {rf.scanning ? (
                <>
                  <Pause className="w-3.5 h-3.5" aria-hidden="true" />
                  <span>Pause Scan</span>
                </>
              ) : (
                <>
                  <Play className="w-3.5 h-3.5" aria-hidden="true" />
                  <span>Resume Scan</span>
                </>
              )}
            </button>

            <button
              type="button"
              data-testid="subghz-record-btn"
              onClick={handleToggleRecord}
              aria-pressed={rf.recording}
              className={`flex items-center gap-1.5 px-3 py-1.5 rounded-md border text-xs font-medium transition-colors whitespace-nowrap shrink-0 ${
                rf.recording
                  ? 'bg-[#2A1619] border-[#DC2626] text-[#FCA5A5]'
                  : 'bg-[#161D2D] hover:bg-[#1E273D] border-[#243044] text-[#CBD5E1]'
              }`}
            >
              <Circle
                className={`w-3 h-3 ${rf.recording ? 'fill-[#F87171] text-[#F87171]' : 'text-[#F87171]'}`}
                aria-hidden="true"
              />
              <span>{rf.recording ? `Stop Rec (${rf.recordingPulsesUs.length})` : 'Record RAW'}</span>
            </button>
          </div>

          <div className="font-code flex items-center gap-4 text-xs">
            <span className="text-[#F1F5F9] font-semibold" data-testid="subghz-freq-readout">
              {rf.centerFreqMhz.toFixed(2)} MHz
            </span>
            <span className="text-[#64748B]">·</span>
            <span
              className={rf.peakRssiDbm >= rf.thresholdDbm ? 'text-[#34D399]' : 'text-[#94A3B8]'}
            >
              Peak {rf.peakRssiDbm.toFixed(1)} dBm
            </span>
          </div>
        </div>

        <div className="flex-1 overflow-auto p-5 space-y-5">
          {/* Active Raw Capture TX Playback Banner */}
          {activePlayback && (
            <div
              data-testid="subghz-playback-banner"
              className="px-4 py-3 rounded-lg border border-[#7F1D1D] bg-[#1F1215] flex flex-wrap items-center justify-between gap-3 text-xs"
            >
              <div className="flex items-center gap-2.5">
                <Radio className="w-4 h-4 text-[#F87171]" aria-hidden="true" />
                <span className="font-medium text-[#FCA5A5]">
                  Simulated RAW Replay: {activePlayback.name}
                </span>
                <span className="font-code text-[#94A3B8]">
                  {activePlayback.freqMhz.toFixed(2)} MHz · Pulse {rf.playbackCursor + 1}/
                  {activePlayback.pulsesUs.length} ({activePlayback.pulsesUs[rf.playbackCursor]} µs)
                </span>
              </div>
              <button
                type="button"
                onClick={() => handleTogglePlayback(activePlayback.id)}
                className="px-2.5 py-1 rounded bg-[#2A1619] border border-[#991B1B] text-[#FCA5A5] text-xs font-medium"
              >
                Stop Replay
              </button>
            </div>
          )}

          {/* RF Spectrum & Waterfall Display */}
          <div className="border border-[#1E2738] rounded-lg bg-[#0D111A] overflow-hidden">
            <div className="px-4 py-2.5 border-b border-[#1E2738] flex flex-wrap items-center justify-between gap-2 text-xs">
              <span className="font-semibold text-[#CBD5E1]">
                Spectrum Analyzer &amp; RSSI Waterfall
              </span>
              <span className="font-code text-[11px] text-[#64748B]">
                Span ±250 kHz · {rf.modulation} · Threshold {rf.thresholdDbm} dBm
              </span>
            </div>
            <canvas
              ref={spectrumCanvasRef}
              width={760}
              height={244}
              data-testid="subghz-spectrum-canvas"
              className="block w-full h-[244px]"
            />
          </div>

          {/* Frequency Hopping Detection Log */}
          <div className="border border-[#1E2738] rounded-lg bg-[#0F131D] overflow-hidden">
            <div className="px-4 py-2.5 border-b border-[#1E2738] flex items-center justify-between text-xs">
              <h2 className="font-semibold text-[#CBD5E1]">Frequency Hopping Detections</h2>
              <span className="font-code text-[11px] text-[#64748B]">
                {rf.hopLog.length} carrier hit{rf.hopLog.length === 1 ? '' : 's'} above{' '}
                {rf.thresholdDbm} dBm
              </span>
            </div>

            {rf.hopLog.length === 0 ? (
              <div className="px-4 py-5 text-xs text-[#64748B]">
                Listening across ISM bands for carriers exceeding {rf.thresholdDbm} dBm…
              </div>
            ) : (
              <div className="overflow-x-auto">
                <table className="w-full text-left border-collapse text-xs">
                  <thead>
                    <tr className="border-b border-[#1A2233] text-[#64748B]">
                      <th className="py-2 px-4 font-medium w-24">Tick</th>
                      <th className="py-2 px-4 font-medium w-28">Frequency</th>
                      <th className="py-2 px-4 font-medium w-24">Peak RSSI</th>
                      <th className="py-2 px-4 font-medium w-20">Mod</th>
                      <th className="py-2 px-4 font-medium">Band Classification</th>
                    </tr>
                  </thead>
                  <tbody className="divide-y divide-[#171F30] font-code">
                    {rf.hopLog.slice(0, 8).map((ev) => (
                      <tr key={ev.id} className="hover:bg-[#141B29]">
                        <td className="py-2 px-4 text-[#94A3B8]">#{ev.tick}</td>
                        <td className="py-2 px-4 text-[#38BDF8]">{ev.freqMhz.toFixed(2)} MHz</td>
                        <td className="py-2 px-4 text-[#34D399]">{ev.rssiDbm.toFixed(1)} dBm</td>
                        <td className="py-2 px-4 text-[#CBD5E1]">{ev.modulation}</td>
                        <td className="py-2 px-4 font-sans text-[#E2E8F0]">{ev.label}</td>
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
  );
}
