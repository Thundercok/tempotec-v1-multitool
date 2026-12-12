import { useEffect, useRef, useState } from 'react';
import {
  BAND_FREQUENCIES_HZ,
  createSpectrumState,
  formatBandFreqLabel,
  generateTargetSpectrum,
  getPeakCapColor,
  SPECTRUM_BANDS,
  stepSpectrumDecay,
} from '../utils/audioSpectrum20';

import { formatPcmRateLabel } from '../utils/workbench';

interface AudioSpectrumCanvasProps {
  engineState: number; // 0 stopped, 1 playing, 2 paused
  volume: number; // 0..20
  elapsedMs: number;
  sampleRateHz: number;
  dacActive?: boolean;
}

export function AudioSpectrumCanvas({
  engineState,
  volume,
  elapsedMs,
  sampleRateHz,
  dacActive = false,
}: AudioSpectrumCanvasProps) {
  const [testSignal, setTestSignal] = useState<boolean>(true);
  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const containerRef = useRef<HTMLDivElement | null>(null);

  const livePropsRef = useRef({
    engineState,
    volume,
    elapsedMs,
    testSignal,
  });
  livePropsRef.current = { engineState, volume, elapsedMs, testSignal };

  const spectrumRef = useRef(createSpectrumState(SPECTRUM_BANDS));

  useEffect(() => {
    const canvas = canvasRef.current;
    const container = containerRef.current;
    if (!canvas || !container) return;

    let width = container.clientWidth || 280;
    let height = 118;

    const resize = () => {
      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      width = Math.max(200, Math.floor(container.clientWidth));
      height = 118;
      canvas.width = Math.floor(width * dpr);
      canvas.height = Math.floor(height * dpr);
      canvas.style.width = `${width}px`;
      canvas.style.height = `${height}px`;
      const ctx = canvas.getContext('2d');
      if (ctx) ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    };

    resize();
    const ro = new ResizeObserver(resize);
    ro.observe(container);

    let rafId = 0;
    let lastTs = performance.now();

    const draw = (now: number) => {
      const dtMs = Math.min(60, Math.max(8, now - lastTs));
      lastTs = now;

      const { engineState: st, volume: vol, elapsedMs: el, testSignal: demo } =
        livePropsRef.current;
      const isActive = st === 1 || demo;
      const isPaused = st === 2 && !demo;

      const targets = generateTargetSpectrum(
        {
          active: isActive,
          paused: isPaused,
          volume: vol > 0 ? vol : 12,
          elapsedMs: st === 1 ? el : 0,
          timeMs: now,
        },
        SPECTRUM_BANDS,
      );

      const nextState = stepSpectrumDecay(spectrumRef.current, targets, dtMs);
      spectrumRef.current = nextState;

      const ctx = canvas.getContext('2d');
      if (ctx) {
        const padLeft = 4;
        const padRight = 4;
        const padTop = 8;
        const padBottom = 18;
        const plotW = width - padLeft - padRight;
        const plotH = height - padTop - padBottom;

        ctx.clearRect(0, 0, width, height);
        ctx.fillStyle = '#05070B';
        ctx.fillRect(0, 0, width, height);

        // Subtle horizontal dB reference lines
        ctx.strokeStyle = '#151D2C';
        ctx.lineWidth = 1;
        for (const frac of [0.25, 0.5, 0.75]) {
          const gy = Math.round(padTop + plotH * frac) + 0.5;
          ctx.beginPath();
          ctx.moveTo(padLeft, gy);
          ctx.lineTo(width - padRight, gy);
          ctx.stroke();
        }

        const gap = 3;
        const barW = Math.max(4, (plotW - gap * (SPECTRUM_BANDS - 1)) / SPECTRUM_BANDS);

        // Responsive vertical color gradient shared across plot height
        const grad = ctx.createLinearGradient(0, padTop + plotH, 0, padTop);
        grad.addColorStop(0.0, '#1D4ED8');
        grad.addColorStop(0.32, '#0EA5E9');
        grad.addColorStop(0.62, '#22C55E');
        grad.addColorStop(0.84, '#F59E0B');
        grad.addColorStop(1.0, '#F43F5E');

        for (let i = 0; i < SPECTRUM_BANDS; i++) {
          const x = padLeft + i * (barW + gap);
          const barLevel = nextState.bars[i];
          const peakLevel = nextState.peaks[i];

          // Faint unlit segment track
          ctx.fillStyle = '#111723';
          ctx.fillRect(x, padTop, barW, plotH);

          // Active gradient bar
          const bh = Math.max(0, barLevel * plotH);
          if (bh > 0.5) {
            ctx.fillStyle = grad;
            ctx.fillRect(x, padTop + plotH - bh, barW, bh);

            // Crisp segmented LED notch lines every 5px for audio-meter texture
            ctx.fillStyle = 'rgba(9, 12, 18, 0.42)';
            for (let sy = padTop + plotH - 5; sy > padTop + plotH - bh; sy -= 5) {
              ctx.fillRect(x, sy, barW, 1);
            }
          }

          // Floating peak-decay falloff cap
          if (peakLevel > 0.015) {
            const py = padTop + plotH - peakLevel * plotH;
            ctx.fillStyle = getPeakCapColor(peakLevel);
            ctx.fillRect(x, Math.max(padTop, py - 2), barW, 2.5);
          }
        }

        // Compact frequency axis labels
        ctx.fillStyle = '#64748B';
        ctx.font = '9px "JetBrains Mono", monospace';
        ctx.textAlign = 'center';
        const labelIndices = [0, 4, 9, 14, 19];
        for (const idx of labelIndices) {
          const x = padLeft + idx * (barW + gap) + barW / 2;
          ctx.fillText(formatBandFreqLabel(BAND_FREQUENCIES_HZ[idx]), x, height - 4);
        }
      }

      rafId = window.requestAnimationFrame(draw);
    };

    rafId = window.requestAnimationFrame(draw);
    return () => {
      window.cancelAnimationFrame(rafId);
      ro.disconnect();
    };
  }, []);

  const livePlaying = engineState === 1;

  return (
    <div className="pt-3 border-t border-[#1E2738] space-y-2">
      <div className="flex items-center justify-between gap-2">
        <div className="min-w-0">
          <h3 className="text-xs font-semibold text-[#E2E8F0]">20-Band Audio Spectrum</h3>
          <p
            data-testid="audio-spectrum-subtitle"
            className={`font-code text-[10px] truncate ${
              livePlaying && dacActive ? 'text-[#FFD400]' : 'text-[#64748B]'
            }`}
          >
            {livePlaying
              ? `${dacActive ? 'UAC2 PCM' : 'Live PCM'} · ${formatPcmRateLabel(sampleRateHz || 44100)}`
              : testSignal
                ? 'Demo tone · Peak-decay hold'
                : 'Idle · Play a track or enable tone'}
          </p>
        </div>
        <button
          type="button"
          onClick={() => {
            if (!livePlaying) setTestSignal((v) => !v);
          }}
          aria-pressed={livePlaying ? true : testSignal}
          className={`px-2 py-1 rounded-md border text-[11px] font-medium transition-colors whitespace-nowrap shrink-0 ${
            livePlaying
              ? 'bg-[#1C1603] border-[#FFD400]/75 text-[#FFD400] shadow-[0_0_10px_rgba(255,212,0,0.22)] cursor-default'
              : testSignal
                ? 'bg-[#0C193A] border-[#2563EB] text-[#93C5FD]'
                : 'bg-[#070A10] hover:bg-[#111622] border-[#1A2232] text-[#94A3B8] hover:text-white'
          }`}
        >
          {livePlaying ? 'Live' : testSignal ? 'Tone On' : 'Tone Off'}
        </button>
      </div>

      <div
        ref={containerRef}
        className="w-full rounded-lg border border-[#1A2232] bg-[#05070B] overflow-hidden"
      >
        <canvas
          ref={canvasRef}
          data-testid="audio-spectrum-canvas"
          data-bands={SPECTRUM_BANDS}
          data-active={livePlaying || testSignal ? 'true' : 'false'}
          className="block w-full"
        />
      </div>
    </div>
  );
}
