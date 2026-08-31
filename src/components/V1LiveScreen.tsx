import { useCallback, useEffect, useRef, useState } from 'react';
import {
  ArrowDown,
  ArrowLeft,
  ArrowUp,
  Camera,
  Hammer,
  MoreHorizontal,
  Play,
  Power,
  RotateCcw,
  Volume1,
  Volume2,
} from 'lucide-react';

interface SimStatus {
  running: boolean;
  building: boolean;
  buildOk: boolean;
  buildDurationMs: number;
  buildLog: string;
  width: number;
  height: number;
  frame: number;
  screen: string;
  dir: string;
  cursor: string;
  now: string;
  vol: number;
  state: number;
  elapsed: number;
  length: number;
  rate: number;
  menu: number;
  favs: number;
  queue: number;
  bl_on: number;
  bl_level: number;
}

type SimAction =
  | 'PLAYPAUSE'
  | 'PLAY_HOLD'
  | 'NEXT'
  | 'PREV'
  | 'BACK'
  | 'POWER'
  | 'VOL_UP'
  | 'VOL_DOWN';

function fmtMs(ms: number): string {
  const totalSec = Math.floor(ms / 1000);
  const m = Math.floor(totalSec / 60);
  const s = totalSec % 60;
  return `${m}:${String(s).padStart(2, '0')}`;
}

function drawRgb565ToCanvas(ctx: CanvasRenderingContext2D, bytes: Uint8Array, blOn: number) {
  const w = 240;
  const h = 320;
  const img = ctx.createImageData(w, h);
  const dst = img.data;

  if (!blOn) {
    for (let i = 0; i < dst.length; i += 4) {
      dst[i] = 8;
      dst[i + 1] = 10;
      dst[i + 2] = 14;
      dst[i + 3] = 255;
    }
    ctx.putImageData(img, 0, 0);
    return;
  }

  for (let i = 0, p = 0; i < bytes.length; i += 2, p += 4) {
    const v = bytes[i] | (bytes[i + 1] << 8);
    const r5 = (v >> 11) & 0x1f;
    const g6 = (v >> 5) & 0x3f;
    const b5 = v & 0x1f;
    dst[p] = (r5 << 3) | (r5 >> 2);
    dst[p + 1] = (g6 << 2) | (g6 >> 4);
    dst[p + 2] = (b5 << 3) | (b5 >> 2);
    dst[p + 3] = 255;
  }
  ctx.putImageData(img, 0, 0);
}

export function V1LiveScreen() {
  const [status, setStatus] = useState<SimStatus | null>(null);
  const [scale, setScale] = useState<1 | 2>(2);
  const [busyAction, setBusyAction] = useState<string | null>(null);
  const [errorMsg, setErrorMsg] = useState<string | null>(null);

  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const lastFrameRef = useRef<number>(-1);
  const lastRawRef = useRef<Uint8Array | null>(null);
  const lastBlRef = useRef<number>(1);
  const holdTimerRef = useRef<number | null>(null);
  const holdCountRef = useRef<number>(0);

  const fetchFrame = useCallback(async (blOn: number, force = false) => {
    try {
      const resp = await fetch('/api/sim/frame', { cache: 'no-store' });
      if (!resp.ok) return;
      const seq = Number(resp.headers.get('X-Frame-Seq') || '0');
      if (!force && seq === lastFrameRef.current && blOn === lastBlRef.current) return;
      const buf = new Uint8Array(await resp.arrayBuffer());
      if (buf.length !== 240 * 320 * 2) return;
      lastFrameRef.current = seq;
      lastRawRef.current = buf;
      lastBlRef.current = blOn;
      const ctx = canvasRef.current?.getContext('2d');
      if (ctx) drawRgb565ToCanvas(ctx, buf, blOn);
    } catch {
      // transient poll error ignored
    }
  }, []);

  const pollStatus = useCallback(async () => {
    try {
      const resp = await fetch('/api/sim/status', { cache: 'no-store' });
      if (!resp.ok) return;
      const st = (await resp.json()) as SimStatus;
      setStatus(st);
      setErrorMsg(null);
      if (st.running && (st.frame !== lastFrameRef.current || st.bl_on !== lastBlRef.current)) {
        if (st.frame === lastFrameRef.current && lastRawRef.current) {
          lastBlRef.current = st.bl_on;
          const ctx = canvasRef.current?.getContext('2d');
          if (ctx) drawRgb565ToCanvas(ctx, lastRawRef.current, st.bl_on);
        } else {
          await fetchFrame(st.bl_on);
        }
      }
    } catch {
      setErrorMsg('Cannot reach /api/sim/status');
    }
  }, [fetchFrame]);

  useEffect(() => {
    void pollStatus();
    const id = window.setInterval(() => {
      void pollStatus();
    }, 180);
    return () => window.clearInterval(id);
  }, [pollStatus]);

  const sendKey = useCallback(
    async (action: SimAction, repeat = 0) => {
      try {
        const resp = await fetch('/api/sim/key', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ action, repeat }),
        });
        if (!resp.ok) return;
        const st = (await resp.json()) as SimStatus;
        setStatus(st);
        await fetchFrame(st.bl_on, true);
      } catch {
        setErrorMsg('Failed to send button press');
      }
    },
    [fetchFrame],
  );

  const startHold = (action: 'NEXT' | 'PREV') => {
    holdCountRef.current = 0;
    void sendKey(action, 0);
    if (holdTimerRef.current !== null) window.clearInterval(holdTimerRef.current);
    holdTimerRef.current = window.setInterval(() => {
      holdCountRef.current += 1;
      void sendKey(action, holdCountRef.current);
    }, 140);
  };

  const stopHold = () => {
    if (holdTimerRef.current !== null) {
      window.clearInterval(holdTimerRef.current);
      holdTimerRef.current = null;
    }
    holdCountRef.current = 0;
  };

  useEffect(() => {
    return () => stopHold();
  }, []);

  // Keyboard navigation for the live V1 screen
  useEffect(() => {
    let repeatCounter = 0;
    const onKeyDown = (e: KeyboardEvent) => {
      const tag = (e.target as HTMLElement | null)?.tagName;
      if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return;

      if (e.repeat) repeatCounter += 1;
      else repeatCounter = 0;

      if (e.key === 'ArrowDown' || e.key === 's' || e.key === 'S') {
        e.preventDefault();
        void sendKey('NEXT', repeatCounter);
      } else if (e.key === 'ArrowUp' || e.key === 'w' || e.key === 'W') {
        e.preventDefault();
        void sendKey('PREV', repeatCounter);
      } else if (e.key === 'Enter' || e.key === ' ') {
        e.preventDefault();
        void sendKey('PLAYPAUSE', 0);
      } else if (e.key === 'h' || e.key === 'H' || e.key === 'm' || e.key === 'M') {
        e.preventDefault();
        void sendKey('PLAY_HOLD', 0);
      } else if (e.key === 'Escape' || e.key === 'Backspace') {
        e.preventDefault();
        void sendKey('BACK', 0);
      } else if (e.key === 'p' || e.key === 'P') {
        e.preventDefault();
        void sendKey('POWER', 0);
      } else if (e.key === '=' || e.key === '+') {
        e.preventDefault();
        void sendKey('VOL_UP', 0);
      } else if (e.key === '-' || e.key === '_') {
        e.preventDefault();
        void sendKey('VOL_DOWN', 0);
      }
    };
    const onKeyUp = () => {
      repeatCounter = 0;
    };
    window.addEventListener('keydown', onKeyDown);
    window.addEventListener('keyup', onKeyUp);
    return () => {
      window.removeEventListener('keydown', onKeyDown);
      window.removeEventListener('keyup', onKeyUp);
    };
  }, [sendKey]);

  const handleRebuild = async () => {
    setBusyAction('rebuild');
    try {
      const resp = await fetch('/api/sim/rebuild', { method: 'POST' });
      const st = (await resp.json()) as SimStatus;
      setStatus(st);
      lastFrameRef.current = -1;
      if (st.running) await fetchFrame(st.bl_on, true);
    } finally {
      setBusyAction(null);
    }
  };

  const handleReset = async () => {
    setBusyAction('reset');
    try {
      const resp = await fetch('/api/sim/reset', { method: 'POST' });
      const st = (await resp.json()) as SimStatus;
      setStatus(st);
      lastFrameRef.current = -1;
      if (st.running) await fetchFrame(st.bl_on, true);
    } finally {
      setBusyAction(null);
    }
  };

  const handleScreenshot = () => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    const url = canvas.toDataURL('image/png');
    const a = document.createElement('a');
    a.href = url;
    a.download = `v1-${status?.screen || 'screen'}.png`;
    document.body.appendChild(a);
    a.click();
    a.remove();
  };

  const stateLabel =
    status?.state === 1 ? 'PLAYING' : status?.state === 2 ? 'PAUSED' : 'STOPPED';

  return (
    <div className="flex-1 flex flex-col lg:flex-row min-h-0 overflow-hidden bg-[#0B0C10]">
      {/* Center Stage: Real 240x320 C Player Framebuffer + Hardware Buttons */}
      <main className="flex-1 flex flex-col items-center justify-center p-4 overflow-auto min-h-0">
        <div className="flex flex-col sm:flex-row items-center gap-5">
          {/* Hardware Bezel + Real RGB565 Canvas */}
          <div className="flex flex-col items-center">
            <div className="bg-[#12151E] border-2 border-[#262C3D] p-3 shadow-2xl">
              <div className="flex items-center justify-between text-[10px] text-[#7D889E] mb-2 tracking-wider">
                <span>TEMPOTEC V1 · 240×320 RGB565</span>
                <span className={status?.bl_on ? 'text-[#34D399]' : 'text-[#F59E0B]'}>
                  {status?.bl_on ? `BL ${status.bl_level}` : 'SCREEN OFF'}
                </span>
              </div>

              <div className="relative bg-black border border-[#2D354A] overflow-hidden">
                <canvas
                  ref={canvasRef}
                  width={240}
                  height={320}
                  className={`block pixelated-canvas ${
                    scale === 2 ? 'w-[360px] h-[480px] sm:w-[480px] sm:h-[640px]' : 'w-[240px] h-[320px]'
                  }`}
                />
                {(!status || status.building) && (
                  <div className="absolute inset-0 bg-[#0B0C10]/90 flex flex-col items-center justify-center text-xs text-[#93C5FD] gap-2 p-4 text-center">
                    <Hammer className="w-5 h-5 animate-pulse" />
                    <span>Compiling player/src/*.c...</span>
                  </div>
                )}
              </div>

              <div className="mt-2 flex items-center justify-between gap-2 text-[10px] text-[#8E98AD]">
                <span>{status?.running ? `LIVE · FRAME #${status.frame}` : 'OFFLINE'}</span>
                <div className="flex items-center gap-1">
                  <button
                    type="button"
                    onClick={() => setScale(1)}
                    className={`px-1.5 py-0.5 border ${
                      scale === 1
                        ? 'bg-[#2563EB] border-[#2563EB] text-white font-bold'
                        : 'bg-[#171B26] border-[#2A3042] text-[#9AA4B8]'
                    }`}
                  >
                    1×
                  </button>
                  <button
                    type="button"
                    onClick={() => setScale(2)}
                    className={`px-1.5 py-0.5 border ${
                      scale === 2
                        ? 'bg-[#2563EB] border-[#2563EB] text-white font-bold'
                        : 'bg-[#171B26] border-[#2A3042] text-[#9AA4B8]'
                    }`}
                  >
                    2×
                  </button>
                  <button
                    type="button"
                    onClick={handleScreenshot}
                    className="px-1.5 py-0.5 bg-[#171B26] hover:bg-[#222838] border border-[#2A3042] text-[#D7DFEE] flex items-center gap-1"
                    title="Save 240x320 PNG screenshot"
                  >
                    <Camera className="w-3 h-3" />
                    <span>PNG</span>
                  </button>
                </div>
              </div>
            </div>
          </div>

          {/* Physical V1 Hardware Buttons */}
          <div className="w-56 bg-[#10131C] border border-[#222634] p-3 flex flex-col gap-2">
            <div className="text-[10px] font-bold tracking-wider text-[#8E98AD] uppercase border-b border-[#222634] pb-1.5">
              V1 Physical Keys
            </div>

            <div className="grid grid-cols-2 gap-1.5">
              <button
                type="button"
                onClick={() => void sendKey('VOL_UP')}
                className="flex items-center justify-center gap-1.5 py-2 bg-[#161B28] hover:bg-[#1F273B] active:bg-[#2563EB] border border-[#2A3248] text-xs font-bold"
              >
                <Volume2 className="w-3.5 h-3.5" />
                <span>VOL +</span>
              </button>
              <button
                type="button"
                onClick={() => void sendKey('VOL_DOWN')}
                className="flex items-center justify-center gap-1.5 py-2 bg-[#161B28] hover:bg-[#1F273B] active:bg-[#2563EB] border border-[#2A3248] text-xs font-bold"
              >
                <Volume1 className="w-3.5 h-3.5" />
                <span>VOL −</span>
              </button>
            </div>

            <button
              type="button"
              onMouseDown={() => startHold('PREV')}
              onMouseUp={stopHold}
              onMouseLeave={stopHold}
              onTouchStart={(e) => {
                e.preventDefault();
                startHold('PREV');
              }}
              onTouchEnd={stopHold}
              className="flex items-center justify-between px-3 py-2.5 bg-[#161B28] hover:bg-[#1F273B] active:bg-[#2563EB] border border-[#2A3248] text-xs font-bold"
            >
              <span className="flex items-center gap-2">
                <ArrowUp className="w-4 h-4 text-[#60A5FA]" />
                PREV / UP
              </span>
              <span className="text-[10px] text-[#78839B]">↑</span>
            </button>

            <button
              type="button"
              onClick={() => void sendKey('PLAYPAUSE')}
              className="flex items-center justify-between px-3 py-3 bg-[#2563EB] hover:bg-[#1D4ED8] active:bg-[#1E40AF] text-white text-xs font-bold"
            >
              <span className="flex items-center gap-2">
                <Play className="w-4 h-4 fill-current" />
                PLAY / OK
              </span>
              <span className="text-[10px] text-[#BFDBFE]">Enter</span>
            </button>

            <button
              type="button"
              onMouseDown={() => startHold('NEXT')}
              onMouseUp={stopHold}
              onMouseLeave={stopHold}
              onTouchStart={(e) => {
                e.preventDefault();
                startHold('NEXT');
              }}
              onTouchEnd={stopHold}
              className="flex items-center justify-between px-3 py-2.5 bg-[#161B28] hover:bg-[#1F273B] active:bg-[#2563EB] border border-[#2A3248] text-xs font-bold"
            >
              <span className="flex items-center gap-2">
                <ArrowDown className="w-4 h-4 text-[#60A5FA]" />
                NEXT / DOWN
              </span>
              <span className="text-[10px] text-[#78839B]">↓</span>
            </button>

            <button
              type="button"
              onClick={() => void sendKey('PLAY_HOLD')}
              className="flex items-center justify-between px-3 py-2 bg-[#1A2236] hover:bg-[#24304D] border border-[#314166] text-[#93C5FD] text-xs font-bold"
              title="Hold Play 0.7s (Options, Shuffle, Queue, Delete)"
            >
              <span className="flex items-center gap-2">
                <MoreHorizontal className="w-4 h-4" />
                HOLD PLAY
              </span>
              <span className="text-[10px] text-[#6B85B8]">H</span>
            </button>

            <div className="grid grid-cols-2 gap-1.5 pt-1 border-t border-[#222634]">
              <button
                type="button"
                onClick={() => void sendKey('BACK')}
                className="flex items-center justify-center gap-1.5 py-2 bg-[#161B28] hover:bg-[#1F273B] border border-[#2A3248] text-xs font-bold"
              >
                <ArrowLeft className="w-3.5 h-3.5" />
                <span>BACK</span>
              </button>
              <button
                type="button"
                onClick={() => void sendKey('POWER')}
                className="flex items-center justify-center gap-1.5 py-2 bg-[#1F171A] hover:bg-[#311E24] border border-[#472933] text-[#FCA5A5] text-xs font-bold"
                title="Short press: Screen Off / On (Key Lock test)"
              >
                <Power className="w-3.5 h-3.5" />
                <span>PWR</span>
              </button>
            </div>

            <div className="text-[10px] text-[#6E7990] leading-relaxed pt-1">
              Keyboard: <span className="text-[#B6C0D4]">↑/↓</span> move ·{' '}
              <span className="text-[#B6C0D4]">Enter</span> select ·{' '}
              <span className="text-[#B6C0D4]">H</span> hold play ·{' '}
              <span className="text-[#B6C0D4]">Esc</span> back ·{' '}
              <span className="text-[#B6C0D4]">P</span> screen off
            </div>
          </div>
        </div>
      </main>

      {/* Right Panel: Real C Engine State + Rebuild player/ Controls */}
      <aside className="h-[34%] lg:h-full lg:w-[360px] xl:w-[400px] shrink-0 border-t lg:border-t-0 lg:border-l border-[#222634] bg-[#0D0F15] flex flex-col min-h-0">
        <div className="h-9 shrink-0 px-3 border-b border-[#222634] bg-[#10131C] flex items-center justify-between gap-2">
          <span className="text-[11px] font-bold tracking-wider uppercase text-[#C8D1E3]">
            player/src Live C Host
          </span>
          <div className="flex items-center gap-1.5">
            <button
              type="button"
              onClick={() => void handleRebuild()}
              disabled={busyAction !== null}
              className="flex items-center gap-1 px-2 py-1 bg-[#2563EB] hover:bg-[#1D4ED8] disabled:opacity-60 text-white text-[11px] font-bold"
              title="Recompile player/src/*.c with GCC and restart screen"
            >
              <Hammer className="w-3 h-3" />
              <span>{busyAction === 'rebuild' ? 'BUILDING...' : 'REBUILD'}</span>
            </button>
            <button
              type="button"
              onClick={() => void handleReset()}
              disabled={busyAction !== null}
              className="flex items-center gap-1 px-2 py-1 bg-[#161924] hover:bg-[#222738] border border-[#2A3042] text-[#C8D1E3] text-[11px]"
              title="Reset saved state (queue, recent, last folder) and restart"
            >
              <RotateCcw className="w-3 h-3" />
              <span>RESET</span>
            </button>
          </div>
        </div>

        <div className="flex-1 overflow-y-auto p-3 space-y-3 text-xs select-text">
          {errorMsg && (
            <div className="p-2 bg-[#2A1419] border border-[#5B2330] text-[#FCA5A5] text-[11px]">
              {errorMsg}
            </div>
          )}

          {/* Live Telemetry from player_sim */}
          <div className="grid grid-cols-2 gap-1.5 text-[11px]">
            <div className="bg-[#121622] border border-[#22283A] p-2">
              <div className="text-[10px] text-[#78839B]">SCREEN</div>
              <div className="font-bold text-white mt-0.5 truncate">{status?.screen || '—'}</div>
            </div>
            <div className="bg-[#121622] border border-[#22283A] p-2">
              <div className="text-[10px] text-[#78839B]">ENGINE / VOL</div>
              <div className="font-bold text-[#60A5FA] mt-0.5">
                {stateLabel} · {status?.vol ?? 0}/20
              </div>
            </div>
            <div className="bg-[#121622] border border-[#22283A] p-2">
              <div className="text-[10px] text-[#78839B]">TIME / RATE</div>
              <div className="font-bold text-[#34D399] mt-0.5">
                {fmtMs(status?.elapsed ?? 0)} / {fmtMs(status?.length ?? 0)}
                {status?.rate ? ` · ${(status.rate / 1000).toFixed(1)}k` : ''}
              </div>
            </div>
            <div className="bg-[#121622] border border-[#22283A] p-2">
              <div className="text-[10px] text-[#78839B]">QUEUE / FAVS</div>
              <div className="font-bold text-[#FBBF24] mt-0.5">
                Q:{status?.queue ?? 0} · FAV:{status?.favs ?? 0}
              </div>
            </div>
          </div>

          <div className="bg-[#121622] border border-[#22283A] p-2 text-[11px] space-y-1">
            <div>
              <span className="text-[#78839B]">CURSOR: </span>
              <span className="text-white break-all">{status?.cursor || '—'}</span>
            </div>
            <div>
              <span className="text-[#78839B]">TRACK: </span>
              <span className="text-[#93C5FD] break-all">
                {status?.now ? status.now.split('/').slice(-2).join('/') : 'none'}
              </span>
            </div>
          </div>

          {/* GCC Build Log */}
          <div className="bg-[#090B10] border border-[#1E2333] p-2.5">
            <div className="flex items-center justify-between text-[10px] uppercase tracking-wider text-[#78839B] mb-1.5">
              <span>GCC Build Output (player/src/*.c)</span>
              {status && (
                <span className={status.buildOk ? 'text-[#34D399]' : 'text-[#F87171]'}>
                  {status.buildOk ? `OK · ${status.buildDurationMs}ms` : 'BUILD FAILED'}
                </span>
              )}
            </div>
            <pre className="text-[11px] leading-relaxed whitespace-pre-wrap break-words font-code-mono text-[#B7C4DC]">
              {status?.buildLog || 'Waiting for initial GCC build...'}
            </pre>
          </div>
        </div>
      </aside>
    </div>
  );
}
