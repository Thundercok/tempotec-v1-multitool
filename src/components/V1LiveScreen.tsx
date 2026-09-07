import { useCallback, useEffect, useRef, useState } from 'react';
import {
  ArrowDown,
  ArrowLeft,
  ArrowUp,
  BatteryCharging,
  Camera,
  Cpu,
  Disc3,
  HardDrive,
  Monitor,
  MoreHorizontal,
  Play,
  Power,
  RotateCcw,
  Usb,
  Volume1,
  Volume2,
  VolumeX,
} from 'lucide-react';
import {
  decodeRgb565ToRgba,
  formatAsyncFeedback,
  formatAttenDb,
  formatDacFilterLabel,
  formatDurationMs,
  formatEngineState,
  formatHexByte,
  formatOledAccentLabel,
  formatPcmRateLabel,
  formatPracticeSpeed,
  formatScreenLabel,
  formatUsbStorageState,
  OLED_ACCENT_OPTIONS,
  resolveMuteToggleSteps,
  resolveUsbGadgetBusState,
  UAC2_PCM_RATES,
  type OledAccentId,
  type SimAction,
  type SimStatus,
} from '../utils/workbench';
import { AudioSpectrumCanvas } from './AudioSpectrumCanvas';
import { V1PlaybackDeck } from './V1PlaybackDeck';
import { V1ToolkitPanels } from './V1ToolkitPanels';

interface V1LiveScreenProps {
  rebuildNonce: number;
  onBusyChange: (busy: boolean) => void;
}

interface ChassisLedState {
  active: boolean;
  label: string;
  coreColor: string;
  haloColor: string;
}

function resolveChassisLed(status: SimStatus | null): ChassisLedState {
  if (!status || !status.running) {
    return {
      active: false,
      label: 'Offline',
      coreColor: '#1E2430',
      haloColor: 'transparent',
    };
  }
  if (status.charging) {
    return {
      active: true,
      label: `Charging · ${status.batt_pct ?? 84}%`,
      coreColor: '#F87171',
      haloColor: 'rgba(248, 113, 113, 0.68)',
    };
  }
  if (status.screen === 'splash') {
    return {
      active: true,
      label: 'Booting',
      coreColor: '#FBBF24',
      haloColor: 'rgba(251, 191, 36, 0.55)',
    };
  }
  if (status.usb_state === 2) {
    if (status.iso_mounted) {
      return {
        active: true,
        label: 'ISO · RO',
        coreColor: '#FFD400',
        haloColor: 'rgba(255, 212, 0, 0.7)',
      };
    }
    return {
      active: true,
      label: status.usb_ro ? 'MSC · RO' : 'MSC · RW',
      coreColor: '#38BDF8',
      haloColor: 'rgba(56, 189, 248, 0.65)',
    };
  }
  if (status.usb_state === 1 || status.usb_state === 3) {
    return {
      active: true,
      label: status.iso_mounted ? 'ISO · Sync' : 'MSC · Sync',
      coreColor: status.iso_mounted ? '#FFD400' : '#38BDF8',
      haloColor: status.iso_mounted ? 'rgba(255, 212, 0, 0.52)' : 'rgba(56, 189, 248, 0.5)',
    };
  }
  if (status.dac_mode === 2) {
    const sim = status.dac_simulated !== 0;
    return {
      active: true,
      label: `${sim ? 'DAC SIM' : 'UAC2'} · ${formatPcmRateLabel(status.dac_rate ?? 44100, true)}`,
      coreColor: '#FFD400',
      haloColor: 'rgba(255, 212, 0, 0.72)',
    };
  }
  if (status.state === 1) {
    return {
      active: true,
      label: 'Playing',
      coreColor: '#34D399',
      haloColor: 'rgba(52, 211, 153, 0.65)',
    };
  }
  if (status.state === 2) {
    return {
      active: true,
      label: 'Paused',
      coreColor: '#FBBF24',
      haloColor: 'rgba(251, 191, 36, 0.5)',
    };
  }
  if (status.bl_on) {
    return {
      active: true,
      label: 'Active',
      coreColor: '#34D399',
      haloColor: 'rgba(52, 211, 153, 0.55)',
    };
  }
  return {
    active: false,
    label: 'Standby',
    coreColor: '#1E2430',
    haloColor: 'transparent',
  };
}

export function V1LiveScreen({ rebuildNonce, onBusyChange }: V1LiveScreenProps) {
  const [status, setStatus] = useState<SimStatus | null>(null);
  const [scale, setScale] = useState<1 | 2>(2);
  const [frameMode, setFrameMode] = useState<'chassis' | 'lcd'>('chassis');
  const [busyAction, setBusyAction] = useState<'rebuild' | 'reset' | null>(null);
  const [errorMsg, setErrorMsg] = useState<string | null>(null);
  const [chassisImgFailed, setChassisImgFailed] = useState<boolean>(false);
  const [activeKey, setActiveKey] = useState<SimAction | null>(null);
  const [dragVolSteps, setDragVolSteps] = useState<number | null>(null);
  const [nameDraft, setNameDraft] = useState<string>('');
  const [nameDirty, setNameDirty] = useState<boolean>(false);
  const [inspectorTab, setInspectorTab] = useState<'playback' | 'tools' | 'usb' | 'system'>('playback');

  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const imageDataRef = useRef<ImageData | null>(null);
  const lastFrameRef = useRef<number>(-1);
  const lastRawRef = useRef<Uint8Array | null>(null);
  const lastBlRef = useRef<number>(1);
  const frameInFlightRef = useRef<boolean>(false);
  const pendingFrameRef = useRef<{ blOn: number; force: boolean } | null>(null);
  const holdTimerRef = useRef<number | null>(null);
  const holdCountRef = useRef<number>(0);
  const activeKeyTimerRef = useRef<number | null>(null);
  const handledRebuildNonceRef = useRef<number>(rebuildNonce);
  const pollInFlightRef = useRef<boolean>(false);
  const actionEpochRef = useRef<number>(0);
  const lastUnmutedStepsRef = useRef<number>(48);

  const paintCanvas = useCallback((bytes: Uint8Array, blOn: number) => {
    const ctx = canvasRef.current?.getContext('2d');
    if (!ctx) return;
    if (!imageDataRef.current) {
      imageDataRef.current = ctx.createImageData(240, 320);
    }
    decodeRgb565ToRgba(bytes, imageDataRef.current.data, blOn);
    ctx.putImageData(imageDataRef.current, 0, 0);
  }, []);

  useEffect(() => {
    if (lastRawRef.current) {
      imageDataRef.current = null;
      paintCanvas(lastRawRef.current, lastBlRef.current);
    }
  }, [frameMode, paintCanvas]);

  const fetchFrame = useCallback(
    async (blOn: number, force = false) => {
      if (frameInFlightRef.current) {
        pendingFrameRef.current = {
          blOn,
          force: force || Boolean(pendingFrameRef.current?.force),
        };
        return;
      }
      frameInFlightRef.current = true;
      let curBlOn = blOn;
      let curForce = force;
      try {
        while (true) {
          pendingFrameRef.current = null;
          try {
            const resp = await fetch('/api/sim/frame', { cache: 'no-store' });
            if (resp.ok) {
              const seq = Number(resp.headers.get('X-Frame-Seq') || '0');
              if (curForce || seq !== lastFrameRef.current || curBlOn !== lastBlRef.current) {
                const buf = new Uint8Array(await resp.arrayBuffer());
                if (buf.length === 240 * 320 * 2) {
                  lastFrameRef.current = seq;
                  lastRawRef.current = buf;
                  lastBlRef.current = curBlOn;
                  paintCanvas(buf, curBlOn);
                }
              }
            }
          } catch {
            // transient poll error ignored
          }
          const next = pendingFrameRef.current as { blOn: number; force: boolean } | null;
          if (!next) break;
          curBlOn = next.blOn;
          curForce = next.force;
        }
      } finally {
        frameInFlightRef.current = false;
      }
    },
    [paintCanvas],
  );

  const pollStatus = useCallback(async () => {
    if (pollInFlightRef.current) return;
    pollInFlightRef.current = true;
    const epoch = actionEpochRef.current;
    try {
      const resp = await fetch('/api/sim/status', { cache: 'no-store' });
      if (!resp.ok || epoch !== actionEpochRef.current) return;
      const st = (await resp.json()) as SimStatus;
      if (epoch !== actionEpochRef.current) return;
      setStatus(st);
      setErrorMsg(null);
      if (st.running && (st.frame !== lastFrameRef.current || st.bl_on !== lastBlRef.current)) {
        if (st.frame === lastFrameRef.current && lastRawRef.current) {
          lastBlRef.current = st.bl_on;
          paintCanvas(lastRawRef.current, st.bl_on);
        } else {
          await fetchFrame(st.bl_on);
        }
      }
    } catch {
      setErrorMsg('Unable to reach simulator backend (/api/sim/status).');
    } finally {
      pollInFlightRef.current = false;
    }
  }, [fetchFrame, paintCanvas]);

  useEffect(() => {
    let timerId: number | null = null;
    let cancelled = false;

    const schedule = () => {
      if (cancelled) return;
      const delay = document.visibilityState === 'hidden' ? 600 : 150;
      timerId = window.setTimeout(() => {
        void pollStatus().finally(schedule);
      }, delay);
    };

    const onVisibilityChange = () => {
      if (document.visibilityState === 'visible') {
        if (timerId !== null) window.clearTimeout(timerId);
        void pollStatus().finally(schedule);
      }
    };

    void pollStatus().finally(schedule);
    document.addEventListener('visibilitychange', onVisibilityChange);
    return () => {
      cancelled = true;
      if (timerId !== null) window.clearTimeout(timerId);
      document.removeEventListener('visibilitychange', onVisibilityChange);
    };
  }, [pollStatus]);

  const pulseActiveKey = useCallback((action: SimAction) => {
    setActiveKey(action);
    if (activeKeyTimerRef.current !== null) {
      window.clearTimeout(activeKeyTimerRef.current);
    }
    activeKeyTimerRef.current = window.setTimeout(() => {
      setActiveKey(null);
      activeKeyTimerRef.current = null;
    }, 240);
  }, []);

  const sendKey = useCallback(
    async (action: SimAction, repeat = 0) => {
      pulseActiveKey(action);
      actionEpochRef.current += 1;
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
        setErrorMsg('Failed to dispatch key event.');
      }
    },
    [fetchFrame, pulseActiveKey],
  );

  const startHold = (action: 'NEXT' | 'PREV') => {
    holdCountRef.current = 0;
    void sendKey(action, 0);
    if (holdTimerRef.current !== null) window.clearInterval(holdTimerRef.current);
    holdTimerRef.current = window.setInterval(() => {
      holdCountRef.current += 1;
      void sendKey(action, holdCountRef.current);
    }, 85);
  };

  const stopHold = () => {
    if (holdTimerRef.current !== null) {
      window.clearInterval(holdTimerRef.current);
      holdTimerRef.current = null;
    }
    holdCountRef.current = 0;
  };

  useEffect(
    () => () => {
      stopHold();
      if (activeKeyTimerRef.current !== null) {
        window.clearTimeout(activeKeyTimerRef.current);
      }
    },
    [],
  );

  const openQuickTool = useCallback(
    async (
      tool:
        | 'ir'
        | 'wifiradar'
        | 'netdiag'
        | 'serial'
        | 'iso'
        | 'modem'
        | 'siggen'
        | 'vault'
        | 'hex',
    ) => {
      setInspectorTab('tools');
      actionEpochRef.current += 1;
      try {
        const resp = await fetch('/api/sim/tool', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ tool }),
        });
        if (!resp.ok) return;
        const st = (await resp.json()) as SimStatus;
        setStatus(st);
        setErrorMsg(null);
        await fetchFrame(st.bl_on, true);
      } catch {
        setErrorMsg('Failed to switch V1 hardware tool.');
      }
    },
    [fetchFrame],
  );

  useEffect(() => {
    let repeatCounter = 0;
    const toolHotkeys: Record<
      string,
      'ir' | 'wifiradar' | 'netdiag' | 'serial' | 'iso' | 'modem' | 'siggen' | 'vault' | 'hex'
    > = {
      '1': 'ir',
      '2': 'wifiradar',
      '3': 'netdiag',
      '4': 'serial',
      '5': 'iso',
      '6': 'modem',
      '7': 'siggen',
      '8': 'vault',
      '9': 'hex',
    };
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.ctrlKey || e.metaKey || e.altKey) return;
      const tag = (e.target as HTMLElement | null)?.tagName;
      if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return;

      const quickTool = toolHotkeys[e.key];
      if (quickTool) {
        e.preventDefault();
        void openQuickTool(quickTool);
        return;
      }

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
  }, [openQuickTool, sendKey]);

  const handleRebuild = useCallback(async () => {
    actionEpochRef.current += 1;
    setBusyAction('rebuild');
    onBusyChange(true);
    try {
      const resp = await fetch('/api/sim/rebuild', { method: 'POST' });
      const st = (await resp.json()) as SimStatus;
      setStatus(st);
      lastFrameRef.current = -1;
      if (st.running) await fetchFrame(st.bl_on, true);
    } finally {
      setBusyAction(null);
      onBusyChange(false);
    }
  }, [fetchFrame, onBusyChange]);

  useEffect(() => {
    if (rebuildNonce !== handledRebuildNonceRef.current) {
      handledRebuildNonceRef.current = rebuildNonce;
      void handleRebuild();
    }
  }, [rebuildNonce, handleRebuild]);

  const handleReset = async () => {
    actionEpochRef.current += 1;
    setBusyAction('reset');
    onBusyChange(true);
    try {
      const resp = await fetch('/api/sim/reset', { method: 'POST' });
      const st = (await resp.json()) as SimStatus;
      setStatus(st);
      lastFrameRef.current = -1;
      if (st.running) await fetchFrame(st.bl_on, true);
    } finally {
      setBusyAction(null);
      onBusyChange(false);
    }
  };

  const handleToggleSplash = async () => {
    actionEpochRef.current += 1;
    try {
      const resp = await fetch('/api/sim/splash', { method: 'POST' });
      if (!resp.ok) return;
      const st = (await resp.json()) as SimStatus;
      setStatus(st);
      await fetchFrame(st.bl_on, true);
    } catch {
      setErrorMsg('Failed to toggle startup screen.');
    }
  };

  const handleToggleCharge = async () => {
    actionEpochRef.current += 1;
    try {
      const resp = await fetch('/api/sim/charge', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({}),
      });
      if (!resp.ok) return;
      const st = (await resp.json()) as SimStatus;
      setStatus(st);
      await fetchFrame(st.bl_on, true);
    } catch {
      setErrorMsg('Failed to toggle charging indicator.');
    }
  };

  const sendDac = useCallback(
    async (payload: {
      open?: boolean;
      stream?: boolean;
      toggle?: boolean;
      rate?: number;
      volSteps?: number;
      filter?: number;
      gain?: number;
    }) => {
      actionEpochRef.current += 1;
      try {
        const resp = await fetch('/api/sim/dac', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify(payload),
        });
        if (!resp.ok) return;
        const st = (await resp.json()) as SimStatus;
        setStatus(st);
        setErrorMsg(null);
        await fetchFrame(st.bl_on, true);
      } catch {
        setErrorMsg('Failed to update UAC2 USB DAC engine.');
      }
    },
    [fetchFrame],
  );

  const sendUsb = useCallback(
    async (payload: { action?: 'connect' | 'eject' | 'toggle'; readOnly?: boolean }) => {
      actionEpochRef.current += 1;
      try {
        const resp = await fetch('/api/sim/usb', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify(payload),
        });
        if (!resp.ok) return;
        const st = (await resp.json()) as SimStatus;
        setStatus(st);
        setErrorMsg(null);
        await fetchFrame(st.bl_on, true);
      } catch {
        setErrorMsg('Failed to update USB mass storage gadget.');
      }
    },
    [fetchFrame],
  );

  const handleToolStatusUpdate = useCallback(
    async (st: SimStatus) => {
      actionEpochRef.current += 1;
      setStatus(st);
      setErrorMsg(null);
      await fetchFrame(st.bl_on, true);
    },
    [fetchFrame],
  );

  const sendIdentity = useCallback(
    async (payload: { deviceName?: string; accent?: OledAccentId }) => {
      actionEpochRef.current += 1;
      try {
        const resp = await fetch('/api/sim/identity', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify(payload),
        });
        if (!resp.ok) return;
        const st = (await resp.json()) as SimStatus;
        setStatus(st);
        if (payload.deviceName !== undefined) {
          setNameDirty(false);
          setNameDraft(st.device_name || payload.deviceName);
        }
        setErrorMsg(null);
        await fetchFrame(st.bl_on, true);
      } catch {
        setErrorMsg('Failed to update V1 device identity.');
      }
    },
    [fetchFrame],
  );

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

  const deviceName = status?.device_name || 'THUNDERCOCK';
  const trackLabel = status?.now ? status.now.split('/').slice(-2).join('/') : 'None';
  const chassisLed = resolveChassisLed(status);
  const backlightActive = Boolean(status?.running && status?.bl_on);
  const dacScreenActive = status?.screen === 'dac';
  const dacStreaming = status?.dac_mode === 2;
  const dacMuted = status?.dac_mode === 3;
  const dacLive = dacStreaming || dacMuted;
  const dacSimulated = status?.dac_simulated !== 0;
  const dacHwI2c = Boolean(status?.dac_hw_i2c);
  const dacRealStream = dacStreaming && !dacSimulated;
  const dacRate = status?.dac_rate ?? 44100;
  const serverDacVolSteps = status?.dac_vol_steps ?? 48;
  const dacVolSteps = dragVolSteps ?? serverDacVolSteps;
  const dacVolMuted = dacVolSteps >= 192;
  const dacFilter = status?.dac_filter ?? 0;
  const dacGain = status?.dac_gain ?? 0;
  const dacFbQ16 = status?.dac_fb_q16 ?? 361267;
  const dacPackets = status?.dac_packets ?? 0;
  const dacClkReg = status?.dac_clk_reg ?? 0x02;
  const dacSigReg = status?.dac_sig_reg ?? 0x0c;
  const usbState = status?.usb_state ?? 0;
  const usbMounted = usbState === 2;
  const usbBusy = usbState === 1 || usbState === 3;
  const usbActive = usbState !== 0;
  const usbRo = Boolean(status?.usb_ro);
  const isoMounted = Boolean(status?.iso_mounted && usbActive);
  const usbScreenActive = status?.screen === 'usb';
  const toolScreenActive =
    status?.screen === 'modem' ||
    status?.screen === 'ir' ||
    status?.screen === 'siggen' ||
    status?.screen === 'netdiag' ||
    status?.screen === 'wifi:radar' ||
    status?.screen === 'serial' ||
    status?.screen === 'iso' ||
    status?.screen === 'vault' ||
    status?.screen === 'hex';
  const playbackScreenActive =
    status?.screen === 'now' ||
    status?.screen === 'smart' ||
    status?.screen === 'cue' ||
    status?.screen === 'autoeq';
  const usbBus = resolveUsbGadgetBusState(status);
  const dacAudioActive = Boolean(status?.running && !usbActive && (status?.state === 1 || dacRealStream));
  const isCharging = Boolean(status?.charging);
  const battPct = status?.batt_pct ?? 84;
  const goldHighlight = Boolean(
    activeKey || dacScreenActive || dacLive || usbScreenActive || usbActive || toolScreenActive,
  );

  const activeAccent: OledAccentId =
    status?.accent === 1 ? 1 : status?.accent === 2 ? 2 : 0;

  useEffect(() => {
    if (!nameDirty && status?.device_name) {
      setNameDraft(status.device_name);
    }
  }, [nameDirty, status?.device_name]);

  // Auto-sync right inspector tab when LCD enters USB/DAC, Hardware Tools, or Playback Lab screens
  useEffect(() => {
    const scr = status?.screen;
    if (scr === 'usb' || scr === 'dac') {
      setInspectorTab('usb');
    } else if (
      scr === 'ir' ||
      scr === 'wifi:radar' ||
      scr === 'netdiag' ||
      scr === 'serial' ||
      scr === 'iso' ||
      scr === 'modem' ||
      scr === 'siggen' ||
      scr === 'vault' ||
      scr === 'hex'
    ) {
      setInspectorTab('tools');
    } else if (scr === 'smart' || scr === 'cue' || scr === 'autoeq') {
      setInspectorTab('playback');
    }
  }, [status?.screen]);

  useEffect(() => {
    if (serverDacVolSteps < 192) {
      lastUnmutedStepsRef.current = serverDacVolSteps;
    }
  }, [serverDacVolSteps]);

  const handleToggleDacMute = () => {
    const nextSteps = resolveMuteToggleSteps(dacVolSteps, lastUnmutedStepsRef.current);
    setDragVolSteps(null);
    void sendDac({ volSteps: nextSteps });
  };

  const spectrumEngineState = dacRealStream ? 1 : (status?.state ?? 0);
  const spectrumRateHz = dacRealStream ? dacRate : (status?.rate ?? 44100);
  const spectrumVolume = dacRealStream
    ? Math.max(1, Math.round(((192 - dacVolSteps) / 192) * 20))
    : (status?.vol ?? 12);

  const chassisBtnClass = (key: SimAction) =>
    activeKey === key
      ? 'bg-[#FFD400]/45 ring-1 ring-[#FFD400] shadow-[0_0_16px_rgba(255,212,0,0.85)]'
      : 'hover:bg-[#FFD400]/22 active:bg-[#FFD400]/45';

  const hwKeyClass = (key: SimAction, extra = '') =>
    activeKey === key
      ? `border-[#FFD400] bg-[#1F1803] text-[#FFD400] shadow-[0_0_20px_rgba(255,212,0,0.52)] ${extra}`
      : `bg-[#05070B] hover:bg-[#0C1018] hover:border-[#FFD400]/75 hover:shadow-[0_0_14px_rgba(255,212,0,0.18)] active:border-[#FFD400] active:bg-[#1F1803] active:text-[#FFD400] active:shadow-[0_0_20px_rgba(255,212,0,0.52)] border-[#1F293B] text-[#F1F5F9] ${extra}`;

  return (
    <div className="flex-1 flex flex-col lg:flex-row min-h-0 min-w-0 overflow-y-auto lg:overflow-hidden bg-black">
      {/* Primary Focal Stage: Real TempoTec V1 Hardware Shell + Physical Controls & Audio Meter */}
      <section
        aria-label="Live V1 Hardware Display"
        className="flex-1 min-w-0 flex flex-col items-center justify-start lg:justify-center px-3 py-3.5 sm:px-6 sm:py-5 lg:px-8 lg:overflow-y-auto bg-black"
      >
        <div className="w-full max-w-[680px] flex flex-col md:flex-row items-center md:items-start justify-center gap-5 sm:gap-7 lg:gap-10">
          {/* Real TempoTec V1 Hardware Unit + Utility Bar */}
          <div className="w-full max-w-[356px] flex flex-col items-center gap-3">
            <div className="flex items-center justify-between w-full px-0.5 text-xs text-[#94A3B8]">
              <span className="font-code text-[11px] flex items-center gap-2 text-[#E2E8F0] min-w-0">
                <span
                  data-testid="device-name-badge"
                  className="border-l-2 border-[#FFD400] bg-[#171203] px-1.5 py-0.5 text-[10px] font-semibold tracking-[0.12em] text-[#FFD400] shadow-[0_0_10px_rgba(255,212,0,0.22)] truncate max-w-[140px]"
                >
                  {deviceName}
                </span>
                <span className={isCharging ? 'text-[#FFD400] drop-shadow-[0_0_8px_rgba(255,212,0,0.6)] shrink-0' : 'text-[#CBD5E1] shrink-0'}>
                  {battPct}%{isCharging ? ' ⚡' : ''}
                </span>
              </span>
              <span className="font-code text-[11px] flex items-center gap-1.5 shrink-0">
                <span className="relative inline-flex h-2 w-2 items-center justify-center">
                  {backlightActive && (
                    <span
                      aria-hidden="true"
                      className="v1-led-halo absolute inset-[-2px] rounded-full bg-[#FFD400]/55"
                    />
                  )}
                  <span
                    aria-hidden="true"
                    data-testid="backlight-status-led"
                    data-active={backlightActive ? 'true' : 'false'}
                    className={`relative block h-2 w-2 rounded-full ${
                      backlightActive ? 'bg-[#FFD400] v1-led-pulse' : 'bg-[#64748B]'
                    }`}
                  />
                </span>
                <span className={backlightActive ? 'text-[#FFD400] font-medium drop-shadow-[0_0_8px_rgba(255,212,0,0.35)]' : 'text-[#64748B]'}>
                  {backlightActive ? `BL ${status?.bl_level ?? 80}%` : 'Screen Off'}
                </span>
              </span>
            </div>

            {frameMode === 'chassis' ? (
              /* TempoTec V1 Real Cutout Chassis: 352px width yields exact 240x320 (1:1) native ST7789 aperture */
              <div
                data-testid="v1-chassis-frame"
                className={`group/device relative select-none transition-[width] duration-200 ${
                  scale === 2
                    ? 'w-[min(352px,92vw)]'
                    : 'w-[min(252px,70vw)]'
                }`}
                style={{ aspectRatio: '272 / 563' }}
              >
                <div className="relative h-full w-full drop-shadow-[0_24px_48px_rgba(0,0,0,0.85)]">
                  {!chassisImgFailed ? (
                    <img
                      src="/assets/v1-hardware-cutout.png"
                      alt="TempoTec V1 hardware chassis"
                      draggable={false}
                      referrerPolicy="no-referrer"
                      data-testid="v1-hardware-chassis-img"
                      onError={() => setChassisImgFailed(true)}
                      className="pointer-events-none block h-full w-full object-contain"
                    />
                  ) : (
                    <div className="h-full w-full rounded-[26px] border-2 border-[#2A3346] bg-gradient-to-b from-[#171B24] via-[#0B0D12] to-[#080A0E]" />
                  )}

                  {/* Distinctive Machined LCD Aperture Border (always visible even on jet-black UI) */}
                  <div
                    data-testid="v1-screen-aperture"
                    className={`absolute rounded-[3px] transition-all duration-150 ${
                      goldHighlight
                        ? 'border border-[#FFD400]/75 shadow-[0_0_12px_rgba(255,212,0,0.28)]'
                        : backlightActive
                          ? 'border border-[#2A3852]/85 shadow-[0_0_0_1px_rgba(255,212,0,0.12)]'
                          : 'border border-[#334155]/55 shadow-[0_0_0_1px_rgba(71,85,105,0.14)]'
                    }`}
                    style={{
                      left: '15.8%',
                      top: '6.35%',
                      width: '68.4%',
                      height: '44.0%',
                    }}
                  >
                    {/* Precision 4-corner viewport registration brackets */}
                    <span
                      aria-hidden="true"
                      className={`pointer-events-none absolute -top-[2px] -left-[2px] w-2 h-2 border-t-2 border-l-2 rounded-tl-[2px] transition-colors duration-150 ${
                        backlightActive ? 'border-[#FFD400]/85' : 'border-[#64748B]/55'
                      }`}
                    />
                    <span
                      aria-hidden="true"
                      className={`pointer-events-none absolute -top-[2px] -right-[2px] w-2 h-2 border-t-2 border-r-2 rounded-tr-[2px] transition-colors duration-150 ${
                        backlightActive ? 'border-[#FFD400]/85' : 'border-[#64748B]/55'
                      }`}
                    />
                    <span
                      aria-hidden="true"
                      className={`pointer-events-none absolute -bottom-[2px] -left-[2px] w-2 h-2 border-b-2 border-l-2 rounded-bl-[2px] transition-colors duration-150 ${
                        backlightActive ? 'border-[#FFD400]/85' : 'border-[#64748B]/55'
                      }`}
                    />
                    <span
                      aria-hidden="true"
                      className={`pointer-events-none absolute -bottom-[2px] -right-[2px] w-2 h-2 border-b-2 border-r-2 rounded-br-[2px] transition-colors duration-150 ${
                        backlightActive ? 'border-[#FFD400]/85' : 'border-[#64748B]/55'
                      }`}
                    />

                    <div className="relative h-full w-full overflow-hidden bg-black rounded-[2px] flex items-center justify-center">
                      <canvas
                        ref={canvasRef}
                        width={240}
                        height={320}
                        data-testid="v1-framebuffer-canvas"
                        data-screen={status?.screen || ''}
                        data-frame={status?.frame ?? 0}
                        data-backlight={status?.bl_on ?? 1}
                        data-charging={status?.charging ?? 0}
                        onClick={() => {
                          if (status?.running && !status.bl_on) {
                            void sendKey('POWER');
                          }
                        }}
                        title={status?.running && !status.bl_on ? 'Click to wake screen' : undefined}
                        style={{ aspectRatio: '240 / 320' }}
                        className={`block max-h-full max-w-full h-full w-auto pixelated-canvas ${
                          status?.running && !status.bl_on ? 'cursor-pointer' : ''
                        }`}
                      />
                      {(!status || status.building || busyAction === 'rebuild') && (
                        <div className="absolute inset-0 bg-[#0B0E14]/92 flex flex-col items-center justify-center text-xs text-[#CBD5E1] gap-1.5 p-3 text-center">
                          <span className="font-medium">Compiling player/src/*.c</span>
                          <span className="text-[#64748B]">Waiting for RGB565 frame…</span>
                        </div>
                      )}
                    </div>
                  </div>

                  {/* Physical Bottom-Left SGM31324 RGB LED Indicator Slit */}
                  <div
                    title={`Chassis LED: ${chassisLed.label}`}
                    aria-label={`Chassis LED: ${chassisLed.label}`}
                    data-testid="v1-chassis-led"
                    data-active={chassisLed.active ? 'true' : 'false'}
                    data-charging={isCharging ? 'true' : 'false'}
                    className="pointer-events-none absolute flex items-center justify-center"
                    style={{
                      left: '10.6%',
                      top: '81.6%',
                      width: '11.5%',
                      height: '8.4%',
                    }}
                  >
                    {chassisLed.active && (
                      <span
                        aria-hidden="true"
                        className="v1-led-halo absolute h-[62%] w-[46%] rounded-full blur-[5px]"
                        style={{ backgroundColor: chassisLed.haloColor }}
                      />
                    )}
                    <span
                      aria-hidden="true"
                      className={`relative block h-[46%] w-[15%] rounded-full transition-colors duration-200 ${
                        chassisLed.active ? 'v1-led-pulse' : ''
                      }`}
                      style={{
                        backgroundColor: chassisLed.coreColor,
                        boxShadow: chassisLed.active
                          ? `0 0 10px 2px ${chassisLed.haloColor}`
                          : 'none',
                      }}
                    />
                  </div>

                  {/* Clickable Physical Left Chassis Buttons: Vol+ / Vol- */}
                  <button
                    type="button"
                    onClick={() => void sendKey('VOL_UP')}
                    aria-label="Chassis Volume Up"
                    title="Volume +"
                    className={`absolute rounded-l-sm transition-all duration-150 ${chassisBtnClass('VOL_UP')}`}
                    style={{ left: '-1.5%', top: '15.2%', width: '6.5%', height: '9.4%' }}
                  />
                  <button
                    type="button"
                    onClick={() => void sendKey('VOL_DOWN')}
                    aria-label="Chassis Volume Down"
                    title="Volume −"
                    className={`absolute rounded-l-sm transition-all duration-150 ${chassisBtnClass('VOL_DOWN')}`}
                    style={{ left: '-1.5%', top: '25.8%', width: '6.5%', height: '9.4%' }}
                  />

                  {/* Clickable Physical Right Chassis Buttons: Power / Prev / Play / Next */}
                  <button
                    type="button"
                    onClick={() => void sendKey('POWER')}
                    aria-label="Chassis Power"
                    title="Power / Back"
                    className={`absolute rounded-r-sm transition-all duration-150 ${chassisBtnClass('POWER')}`}
                    style={{ left: '95.0%', top: '15.0%', width: '6.5%', height: '9.4%' }}
                  />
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
                    aria-label="Chassis Previous"
                    title="Prev / Up"
                    className={`absolute rounded-r-sm transition-all duration-150 ${chassisBtnClass('PREV')}`}
                    style={{ left: '95.0%', top: '25.8%', width: '6.5%', height: '9.4%' }}
                  />
                  <button
                    type="button"
                    onClick={() => void sendKey('PLAYPAUSE')}
                    aria-label="Chassis Play or Confirm"
                    title="Play / OK"
                    className={`absolute rounded-r-sm transition-all duration-150 ${chassisBtnClass('PLAYPAUSE')}`}
                    style={{ left: '95.0%', top: '36.8%', width: '6.5%', height: '9.4%' }}
                  />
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
                    aria-label="Chassis Next"
                    title="Next / Down"
                    className={`absolute rounded-r-sm transition-all duration-150 ${chassisBtnClass('NEXT')}`}
                    style={{ left: '95.0%', top: '47.5%', width: '6.5%', height: '9.4%' }}
                  />
                </div>
              </div>
            ) : (
              /* Compact ST7789 LCD-Only Mode: exact 240×320 (3:4) bezel for smaller screens */
              <div
                data-testid="v1-lcd-only-frame"
                className={`relative select-none transition-[width] duration-200 p-2 rounded-[6px] bg-[#04060A] border ${
                  goldHighlight
                    ? 'border-[#FFD400]/75 shadow-[0_0_16px_rgba(255,212,0,0.22)]'
                    : backlightActive
                      ? 'border-[#253249]'
                      : 'border-[#1E293B]'
                } ${
                  scale === 2
                    ? 'w-[min(258px,88vw)] sm:w-[298px] xl:w-[320px]'
                    : 'w-[min(208px,68vw)] sm:w-[240px]'
                }`}
              >
                <span
                  aria-hidden="true"
                  className={`pointer-events-none absolute -top-[2px] -left-[2px] w-2.5 h-2.5 border-t-2 border-l-2 rounded-tl-[2px] ${
                    backlightActive ? 'border-[#FFD400]/85' : 'border-[#64748B]/55'
                  }`}
                />
                <span
                  aria-hidden="true"
                  className={`pointer-events-none absolute -top-[2px] -right-[2px] w-2.5 h-2.5 border-t-2 border-r-2 rounded-tr-[2px] ${
                    backlightActive ? 'border-[#FFD400]/85' : 'border-[#64748B]/55'
                  }`}
                />
                <span
                  aria-hidden="true"
                  className={`pointer-events-none absolute -bottom-[2px] -left-[2px] w-2.5 h-2.5 border-b-2 border-l-2 rounded-bl-[2px] ${
                    backlightActive ? 'border-[#FFD400]/85' : 'border-[#64748B]/55'
                  }`}
                />
                <span
                  aria-hidden="true"
                  className={`pointer-events-none absolute -bottom-[2px] -right-[2px] w-2.5 h-2.5 border-b-2 border-r-2 rounded-br-[2px] ${
                    backlightActive ? 'border-[#FFD400]/85' : 'border-[#64748B]/55'
                  }`}
                />
                <div
                  data-testid="v1-screen-aperture"
                  className="relative w-full overflow-hidden bg-black rounded-[2px]"
                  style={{ aspectRatio: '240 / 320' }}
                >
                  <canvas
                    ref={canvasRef}
                    width={240}
                    height={320}
                    data-testid="v1-framebuffer-canvas"
                    data-screen={status?.screen || ''}
                    data-frame={status?.frame ?? 0}
                    data-backlight={status?.bl_on ?? 1}
                    data-charging={status?.charging ?? 0}
                    onClick={() => {
                      if (status?.running && !status.bl_on) {
                        void sendKey('POWER');
                      }
                    }}
                    title={status?.running && !status.bl_on ? 'Click to wake screen' : undefined}
                    style={{ aspectRatio: '240 / 320' }}
                    className={`block h-full w-full pixelated-canvas ${
                      status?.running && !status.bl_on ? 'cursor-pointer' : ''
                    }`}
                  />
                  {(!status || status.building || busyAction === 'rebuild') && (
                    <div className="absolute inset-0 bg-[#0B0E14]/92 flex flex-col items-center justify-center text-xs text-[#CBD5E1] gap-1.5 p-3 text-center">
                      <span className="font-medium">Compiling player/src/*.c</span>
                      <span className="text-[#64748B]">Waiting for RGB565 frame…</span>
                    </div>
                  )}
                </div>
                <div className="mt-1.5 flex items-center justify-between font-code text-[10px] text-[#64748B] px-0.5">
                  <span>ST7789 · 240×320</span>
                  <span className="text-[#94A3B8]">3:4 RGB565</span>
                </div>
              </div>
            )}

            {/* Single-Row Utility Controls Directly Under Chassis / LCD */}
            <div className="flex items-center justify-center gap-1.5 w-full">
              <div
                role="group"
                aria-label="Display zoom"
                className="flex items-center p-0.5 bg-[#07090D] border border-[#1A2232] rounded-md shrink-0"
              >
                <button
                  type="button"
                  onClick={() => setScale(1)}
                  aria-pressed={scale === 1}
                  className={`px-1.5 py-1 text-[11px] rounded transition-colors whitespace-nowrap shrink-0 ${
                    scale === 1
                      ? 'bg-[#171303] text-[#FFD400] font-medium shadow-[inset_0_-1px_0_#FFD400]'
                      : 'text-[#94A3B8] hover:text-white'
                  }`}
                >
                  1×
                </button>
                <button
                  type="button"
                  onClick={() => setScale(2)}
                  aria-pressed={scale === 2}
                  className={`px-1.5 py-1 text-[11px] rounded transition-colors whitespace-nowrap shrink-0 ${
                    scale === 2
                      ? 'bg-[#171303] text-[#FFD400] font-medium shadow-[inset_0_-1px_0_#FFD400]'
                      : 'text-[#94A3B8] hover:text-white'
                  }`}
                >
                  2×
                </button>
              </div>

              <button
                type="button"
                data-testid="sim-frame-toggle"
                aria-pressed={frameMode === 'lcd'}
                onClick={() => setFrameMode((m) => (m === 'chassis' ? 'lcd' : 'chassis'))}
                title={
                  frameMode === 'chassis'
                    ? 'Switch to compact ST7789 240×320 LCD-only frame'
                    : 'Switch back to full TempoTec V1 hardware chassis'
                }
                className={`flex items-center gap-1 px-2 py-1.5 rounded-md border text-[11px] transition-all whitespace-nowrap shrink-0 ${
                  frameMode === 'lcd'
                    ? 'bg-[#1C1603] border-[#FFD400] text-[#FFD400] font-medium'
                    : 'bg-[#07090D] hover:bg-[#111622] border-[#1D2638] hover:border-[#FFD400]/50 text-[#CBD5E1] hover:text-white'
                }`}
              >
                <Monitor className="w-3.5 h-3.5 shrink-0" aria-hidden="true" />
                <span>{frameMode === 'lcd' ? 'LCD' : 'Frame'}</span>
              </button>

              <button
                type="button"
                onClick={() => void handleToggleCharge()}
                aria-pressed={isCharging}
                data-testid="toggle-charge-btn"
                className={`flex items-center gap-1 px-2 py-1.5 rounded-md border text-[11px] transition-all whitespace-nowrap shrink-0 ${
                  isCharging
                    ? 'bg-[#1C1603] border-[#FFD400] text-[#FFD400] font-medium shadow-[0_0_12px_rgba(255,212,0,0.34)]'
                    : 'bg-[#07090D] hover:bg-[#111622] border-[#1D2638] hover:border-[#FFD400]/50 text-[#CBD5E1] hover:text-white'
                }`}
              >
                <BatteryCharging className="w-3.5 h-3.5 shrink-0" aria-hidden="true" />
                <span>{isCharging ? 'Chg On' : 'Charge'}</span>
              </button>

              <button
                type="button"
                onClick={() => void handleToggleSplash()}
                aria-pressed={status?.screen === 'splash'}
                className={`px-2 py-1.5 rounded-md border text-[11px] transition-all whitespace-nowrap shrink-0 ${
                  status?.screen === 'splash'
                    ? 'bg-[#1C1603] border-[#FFD400] text-[#FFD400] font-medium shadow-[0_0_12px_rgba(255,212,0,0.34)]'
                    : 'bg-[#07090D] hover:bg-[#111622] border-[#1D2638] hover:border-[#FFD400]/50 text-[#CBD5E1] hover:text-white'
                }`}
              >
                {status?.screen === 'splash' ? 'Exit' : 'Startup'}
              </button>

              <button
                type="button"
                onClick={handleScreenshot}
                className="flex items-center gap-1 px-2 py-1.5 rounded-md bg-[#07090D] hover:bg-[#111622] border border-[#1D2638] hover:border-[#FFD400]/50 text-[11px] text-[#CBD5E1] hover:text-white transition-colors whitespace-nowrap shrink-0"
                aria-label="Save screen PNG"
              >
                <Camera className="w-3.5 h-3.5 shrink-0" aria-hidden="true" />
                <span>PNG</span>
              </button>
            </div>
          </div>

          {/* Right Companion Column: Physical Side-Keys + 20-Band Audio Spectrum */}
          <div className="w-full max-w-[348px] md:w-[292px] flex flex-col gap-2 sm:gap-2.5 md:pt-7">
            <div className="flex items-center justify-between pb-2 border-b border-[#1E293B]">
              <h2 className="flex items-center gap-2 text-xs font-bold uppercase tracking-[0.12em] text-white">
                <span
                  aria-hidden="true"
                  className="inline-block h-3.5 w-[3px] bg-[#FFD400] shadow-[0_0_8px_rgba(255,212,0,0.85)]"
                />
                <span>Physical Controls</span>
              </h2>
              <span className="flex items-center gap-1.5 border border-[#FFD400]/45 bg-[#171203] px-2 py-0.5 text-[10px] font-semibold tracking-wide text-[#FFD400] shadow-[0_0_10px_rgba(255,212,0,0.2)]">
                <span
                  aria-hidden="true"
                  className="inline-block h-1.5 w-1.5 rounded-full bg-[#FFD400] shadow-[0_0_6px_rgba(255,212,0,0.9)]"
                />
                <span>KEYPAD LIVE</span>
              </span>
            </div>

            <div className="grid grid-cols-2 gap-2">
              <button
                type="button"
                aria-label="Volume Up"
                onClick={() => void sendKey('VOL_UP')}
                className={`flex items-center justify-center gap-1.5 h-10 rounded-lg border text-[13px] font-semibold tracking-[0.01em] transition-all whitespace-nowrap ${hwKeyClass('VOL_UP')}`}
              >
                <Volume2
                  className={`w-4 h-4 ${activeKey === 'VOL_UP' ? 'text-[#FFD400]' : 'text-[#FFD400]/80'}`}
                  aria-hidden="true"
                />
                <span>Vol +</span>
              </button>
              <button
                type="button"
                aria-label="Volume Down"
                onClick={() => void sendKey('VOL_DOWN')}
                className={`flex items-center justify-center gap-1.5 h-10 rounded-lg border text-[13px] font-semibold tracking-[0.01em] transition-all whitespace-nowrap ${hwKeyClass('VOL_DOWN')}`}
              >
                <Volume1
                  className={`w-4 h-4 ${activeKey === 'VOL_DOWN' ? 'text-[#FFD400]' : 'text-[#FFD400]/80'}`}
                  aria-hidden="true"
                />
                <span>Vol −</span>
              </button>
            </div>

            <button
              type="button"
              aria-label="Previous or Up"
              onMouseDown={() => startHold('PREV')}
              onMouseUp={stopHold}
              onMouseLeave={stopHold}
              onTouchStart={(e) => {
                e.preventDefault();
                startHold('PREV');
              }}
              onTouchEnd={stopHold}
              className={`flex items-center justify-between px-3.5 h-11 rounded-lg border text-[13px] font-semibold tracking-[0.01em] transition-all ${hwKeyClass('PREV')}`}
            >
              <span className="flex items-center gap-2.5">
                <ArrowUp
                  className={`w-4 h-4 ${activeKey === 'PREV' ? 'text-[#FFD400]' : 'text-[#38BDF8]'}`}
                  aria-hidden="true"
                />
                <span>Prev / Up</span>
              </span>
              <span className="font-code text-[10px] font-semibold px-1.5 py-0.5 border border-[#FFD400]/35 bg-[#120E02] text-[#FFD400]">
                ↑
              </span>
            </button>

            <button
              type="button"
              aria-label="Play or Confirm"
              onClick={() => void sendKey('PLAYPAUSE')}
              className={`relative overflow-hidden flex items-center justify-between px-3.5 h-12 rounded-lg border text-[13px] font-bold tracking-[0.02em] transition-all ${
                activeKey === 'PLAYPAUSE'
                  ? 'bg-[#261D03] border-[#FFD400] text-[#FFD400] shadow-[0_0_24px_rgba(255,212,0,0.62)]'
                  : 'bg-[#0C193A] hover:bg-[#13265A] border-[#FFD400] text-white shadow-[0_0_18px_rgba(255,212,0,0.3)] hover:shadow-[0_0_24px_rgba(255,212,0,0.48)] active:bg-[#261D03] active:text-[#FFD400]'
              }`}
            >
              <span
                aria-hidden="true"
                className="pointer-events-none absolute inset-y-0 left-0 w-[4px] bg-[#FFD400] shadow-[0_0_12px_rgba(255,212,0,0.95)]"
              />
              <span className="flex items-center gap-2.5 pl-1">
                <Play className="w-4 h-4 fill-current text-[#FFD400] drop-shadow-[0_0_6px_rgba(255,212,0,0.8)]" aria-hidden="true" />
                <span>Play / OK</span>
              </span>
              <span className="font-code text-[10px] font-bold px-1.5 py-0.5 border border-[#FFD400]/65 bg-[#1C1603] text-[#FFD400]">
                ENTER
              </span>
            </button>

            <button
              type="button"
              aria-label="Next or Down"
              onMouseDown={() => startHold('NEXT')}
              onMouseUp={stopHold}
              onMouseLeave={stopHold}
              onTouchStart={(e) => {
                e.preventDefault();
                startHold('NEXT');
              }}
              onTouchEnd={stopHold}
              className={`flex items-center justify-between px-3.5 h-11 rounded-lg border text-[13px] font-semibold tracking-[0.01em] transition-all ${hwKeyClass('NEXT')}`}
            >
              <span className="flex items-center gap-2.5">
                <ArrowDown
                  className={`w-4 h-4 ${activeKey === 'NEXT' ? 'text-[#FFD400]' : 'text-[#38BDF8]'}`}
                  aria-hidden="true"
                />
                <span>Next / Down</span>
              </span>
              <span className="font-code text-[10px] font-semibold px-1.5 py-0.5 border border-[#FFD400]/35 bg-[#120E02] text-[#FFD400]">
                ↓
              </span>
            </button>

            <button
              type="button"
              aria-label="Hold Play for Options"
              onClick={() => void sendKey('PLAY_HOLD')}
              className={`flex items-center justify-between px-3.5 h-10 rounded-lg border text-[13px] font-semibold tracking-[0.01em] transition-all ${
                activeKey === 'PLAY_HOLD'
                  ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400] shadow-[0_0_18px_rgba(255,212,0,0.48)]'
                  : 'bg-[#070B13] hover:bg-[#10182B] border-[#1F2E4A] hover:border-[#FFD400]/75 text-[#DBEAFE] hover:text-white'
              }`}
            >
              <span className="flex items-center gap-2.5">
                <MoreHorizontal
                  className={`w-4 h-4 ${activeKey === 'PLAY_HOLD' ? 'text-[#FFD400]' : 'text-[#38BDF8]'}`}
                  aria-hidden="true"
                />
                <span>Hold Play (Options)</span>
              </span>
              <span className="font-code text-[10px] font-semibold px-1.5 py-0.5 border border-[#FFD400]/35 bg-[#120E02] text-[#FFD400]">
                H
              </span>
            </button>

            <div className="grid grid-cols-2 gap-2 pt-1.5 border-t border-[#1E293B]">
              <button
                type="button"
                aria-label="Back"
                onClick={() => void sendKey('BACK')}
                className={`flex items-center justify-center gap-1.5 h-10 rounded-lg border text-[13px] font-semibold transition-all whitespace-nowrap ${hwKeyClass('BACK')}`}
              >
                <ArrowLeft
                  className={`w-3.5 h-3.5 ${activeKey === 'BACK' ? 'text-[#FFD400]' : 'text-[#CBD5E1]'}`}
                  aria-hidden="true"
                />
                <span>Back</span>
              </button>
              <button
                type="button"
                aria-label="Power Screen Toggle"
                onClick={() => void sendKey('POWER')}
                className={`flex items-center justify-center gap-1.5 h-10 rounded-lg border text-[13px] font-semibold transition-all whitespace-nowrap ${
                  activeKey === 'POWER'
                    ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400] shadow-[0_0_18px_rgba(255,212,0,0.48)]'
                    : 'bg-[#120A0D] hover:bg-[#1E1016] border-[#3C2029] hover:border-[#FFD400]/70 text-[#FCA5A5]'
                }`}
              >
                <Power className="w-3.5 h-3.5" aria-hidden="true" />
                <span>Power</span>
              </button>
            </div>

            {/* 20-Band Audio Spectrum Visualizer (synced to local playback OR live UAC2 USB DAC stream) */}
            <AudioSpectrumCanvas
              engineState={spectrumEngineState}
              volume={spectrumVolume}
              elapsedMs={dacRealStream ? dacPackets * 12 : (status?.elapsed ?? 0)}
              sampleRateHz={spectrumRateHz}
              dacActive={dacRealStream}
            />
          </div>
        </div>
      </section>

      {/* Right Inspector: Fast Zero-Scroll 3-Tab Hardware Console */}
      <aside
        aria-label="C Engine State and Build Output"
        className="w-full lg:w-[372px] xl:w-[404px] shrink-0 border-t lg:border-t-0 lg:border-l border-[#1A2232] bg-[#06070A] flex flex-col min-h-0"
      >
        {/* Top Header */}
        <div className="px-3.5 sm:px-4 py-2.5 border-b border-[#1A2232] flex items-center justify-between gap-3">
          <div className="min-w-0">
            <h2 className="text-sm font-semibold text-[#F1F5F9] leading-tight">V1 Control Deck</h2>
            <p className="text-[11px] text-[#64748B] truncate">Native player/src/*.c · Keys 1–9</p>
          </div>
          <button
            type="button"
            onClick={() => void handleReset()}
            disabled={busyAction !== null}
            className="flex items-center gap-1.5 px-2.5 py-1 rounded-md bg-[#0B0E14] hover:bg-[#131926] disabled:opacity-50 border border-[#1E2738] hover:border-[#FFD400]/50 text-[11px] font-medium text-[#CBD5E1] transition-colors whitespace-nowrap shrink-0"
          >
            <RotateCcw className="w-3 h-3" aria-hidden="true" />
            <span>{busyAction === 'reset' ? 'Resetting…' : 'Reset'}</span>
          </button>
        </div>

        {/* Pinned 1-Line Live Telemetry Strip (Always visible across all tabs) */}
        <div className="px-3.5 sm:px-4 py-2 border-b border-[#141C2B] bg-[#040508] flex items-center justify-between gap-2 text-[11px]">
          <div className="flex items-center gap-1.5 min-w-0">
            <span
              data-testid="sim-screen-label"
              className={`font-semibold truncate ${
                dacScreenActive || usbScreenActive || toolScreenActive
                  ? 'text-[#FFD400]'
                  : 'text-[#F1F5F9]'
              }`}
            >
              {formatScreenLabel(status?.screen)}
            </span>
            <span className="text-[#334155]">·</span>
            <span
              data-testid="host-runtime-engine"
              className={`font-code truncate ${
                isoMounted
                  ? 'text-[#FFD400] font-semibold'
                  : usbActive
                    ? 'text-[#38BDF8] font-semibold'
                    : dacLive
                      ? 'text-[#FFD400] font-semibold'
                      : 'text-[#94A3B8]'
              }`}
            >
              {isoMounted
                ? `ISO (RO)`
                : usbActive
                  ? `MSC (${usbRo ? 'RO' : 'RW'})`
                  : dacLive
                    ? `${dacSimulated ? (dacMuted ? 'DAC Sim Muted' : 'DAC Sim') : (dacMuted ? 'UAC2 Muted' : 'UAC2')} · ${formatAttenDb(dacVolSteps)}`
                    : `${formatEngineState(status?.state)} · ${status?.vol ?? 0}/20`}
            </span>
            {(status?.speed_pct ?? 100) !== 100 && (
              <span
                data-testid="telemetry-speed-badge"
                className="font-code text-[10px] font-bold px-1 py-0.5 rounded border border-[#FFD400]/65 bg-[#1F1803] text-[#FFD400] shrink-0"
              >
                {formatPracticeSpeed(status?.speed_pct)}
              </span>
            )}
          </div>
          <button
            type="button"
            data-testid="tools-udc-badge"
            onClick={() => setInspectorTab('usb')}
            title="Jump to USB Storage & USB DAC tab"
            className={`font-code text-[10px] font-semibold px-1.5 py-0.5 rounded border whitespace-nowrap shrink-0 transition-colors ${
              usbBus.mode === 'iso'
                ? 'border-[#FFD400]/75 bg-[#1D1703] text-[#FFD400]'
                : usbBus.mode === 'msc'
                  ? 'border-[#38BDF8]/70 bg-[#071826] text-[#38BDF8]'
                  : usbBus.mode === 'uac2'
                    ? 'border-[#FFD400]/75 bg-[#1D1703] text-[#FFD400]'
                    : 'border-[#1E293B] bg-[#0B0E14] text-[#94A3B8] hover:border-[#FFD400]/50 hover:text-white'
            }`}
          >
            {usbBus.mode === 'iso'
              ? 'UDC: ISO (RO)'
              : usbBus.mode === 'msc'
                ? 'UDC: MSC'
                : usbBus.mode === 'uac2'
                  ? 'UDC: UAC2'
                  : usbBus.mode === 'adb'
                    ? 'UDC: ADB'
                    : 'UDC: OFF'}
          </button>
        </div>

        {/* Scientific 4-Tab Switcher (Single-Line, Zero Ambiguity) */}
        <div
          role="tablist"
          aria-label="V1 Control Deck Sections"
          className="px-3.5 sm:px-4 pt-2.5 pb-2 border-b border-[#1A2232] grid grid-cols-4 gap-1 bg-[#06070A]"
        >
          {(
            [
              {
                id: 'playback' as const,
                label: 'Playback',
                testId: 'inspector-tab-playback',
                isLive: playbackScreenActive || status?.state === 1,
              },
              {
                id: 'tools' as const,
                label: 'Tools',
                testId: 'inspector-tab-tools',
                isLive: toolScreenActive,
              },
              {
                id: 'usb' as const,
                label: 'USB & DAC',
                testId: 'inspector-tab-usb',
                isLive: usbActive || dacLive || usbScreenActive || dacScreenActive,
              },
              {
                id: 'system' as const,
                label: 'System',
                testId: 'inspector-tab-system',
                isLive: false,
              },
            ] as const
          ).map((tab) => {
            const selected = inspectorTab === tab.id;
            return (
              <button
                key={tab.id}
                type="button"
                role="tab"
                data-testid={tab.testId}
                aria-selected={selected}
                onClick={() => setInspectorTab(tab.id)}
                className={`h-7 px-1 rounded border text-[10px] font-semibold flex items-center justify-center transition-colors whitespace-nowrap ${
                  selected
                    ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                    : tab.isLive
                      ? 'border-[#38BDF8]/45 bg-[#07111D] text-[#E2E8F0] hover:border-[#FFD400]/55 hover:text-white'
                      : 'border-[#1C2537] bg-[#080B12] text-[#94A3B8] hover:border-[#FFD400]/45 hover:text-white'
                }`}
              >
                <span>{tab.label}</span>
              </button>
            );
          })}
        </div>

        {/* Active Tab Viewport */}
        <div className="flex-1 overflow-y-auto px-4 py-3 space-y-3.5">
          {errorMsg && (
            <div
              role="alert"
              className="p-2.5 rounded-lg bg-[#2A1419] border border-[#5B2330] text-xs text-[#FCA5A5]"
            >
              {errorMsg}
            </div>
          )}

          {/* TAB 1: Playback & Audio Practice Deck */}
          {inspectorTab === 'playback' && (
            <section
              role="tabpanel"
              aria-label="Music Playback and Practice Deck"
              data-testid="v1-playback-section"
            >
              <V1PlaybackDeck
                status={status}
                onStatusUpdate={handleToolStatusUpdate}
                onError={setErrorMsg}
              />
            </section>
          )}

          {/* TAB 2: 3x3 Physical-Layer Hardware Field Lab */}
          {inspectorTab === 'tools' && (
            <section
              role="tabpanel"
              aria-label="V1 Hardware Tools"
              data-testid="v1-tools-section"
              className="space-y-3.5"
            >
              <V1ToolkitPanels
                status={status}
                onStatusUpdate={handleToolStatusUpdate}
                onError={setErrorMsg}
              />
            </section>
          )}

          {/* TAB 2: USB Storage (MSC) & USB DAC (UAC2) */}
          {inspectorTab === 'usb' && (
            <section
              role="tabpanel"
              aria-label="USB Storage and DAC Controls"
              data-testid="v1-usb-section"
              className="space-y-3.5"
            >
              {/* USB Mass Storage (MSC · V1 U-DISK via configfs lun.0) */}
              <div
                data-testid="usb-storage-tool"
                className={`p-3 rounded-lg border space-y-2 transition-all ${
                  isoMounted
                    ? 'bg-[#090803] border-[#FFD400]/70 shadow-[0_0_16px_rgba(255,212,0,0.16)]'
                    : usbActive
                      ? 'bg-[#05101A] border-[#38BDF8]/70 shadow-[0_0_16px_rgba(56,189,248,0.16)]'
                      : 'bg-[#070A10] border-[#1A2233]'
                }`}
              >
                <div className="flex items-center justify-between gap-2">
                  <div className="flex items-center gap-2 min-w-0">
                    {isoMounted ? (
                      <Disc3 className="w-4 h-4 shrink-0 text-[#FFD400]" aria-hidden="true" />
                    ) : (
                      <HardDrive
                        className={`w-4 h-4 shrink-0 ${
                          usbActive ? 'text-[#38BDF8]' : 'text-[#94A3B8]'
                        }`}
                        aria-hidden="true"
                      />
                    )}
                    <span className="text-xs font-bold uppercase tracking-[0.08em] text-white truncate">
                      {isoMounted ? 'Rescue ISO · Read-Only' : 'USB Storage · MSC'}
                    </span>
                  </div>
                  <span
                    data-testid="usb-storage-state-badge"
                    className={`font-code text-[10px] font-semibold px-1.5 py-0.5 rounded border whitespace-nowrap shrink-0 ${
                      isoMounted
                        ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                        : usbMounted
                          ? 'border-[#38BDF8] bg-[#092133] text-[#38BDF8]'
                          : usbBusy
                            ? 'border-[#FFD400]/70 bg-[#1D1703] text-[#FFD400]'
                            : 'border-[#1E293B] bg-[#0B0E14] text-[#94A3B8]'
                    }`}
                  >
                    {isoMounted
                      ? (status?.iso_cdrom ? 'CDROM · RO' : 'IMG · RO')
                      : formatUsbStorageState(usbState, status?.usb_ro)}
                  </span>
                </div>

                <div className="flex items-center justify-between gap-2 text-[10px] font-code text-[#94A3B8]">
                  <span className="truncate">
                    {isoMounted ? status?.iso_active_name || 'Rescue Image' : '22e1:0101 · V1 U-DISK'}
                  </span>
                  <span data-testid="usb-lun-ro-readout" className="shrink-0">
                    {isoMounted
                      ? `ro=1 · cdrom=${status?.iso_cdrom ? 1 : 0}`
                      : `/dev/mmcblk0 · lun.0/ro=${usbRo ? 1 : 0}`}
                  </span>
                </div>

                <div
                  role="group"
                  aria-label="USB storage access mode"
                  className="grid grid-cols-2 gap-1"
                >
                  <button
                    type="button"
                    data-testid="usb-ro-btn"
                    aria-pressed={usbRo}
                    disabled={usbActive}
                    title={usbActive ? 'Eject USB storage before changing RO/RW mode' : 'Export microSD read-only (lun.0/ro=1)'}
                    onClick={() => void sendUsb({ readOnly: true })}
                    className={`h-7 px-2 rounded border font-code text-[10px] font-semibold transition-all whitespace-nowrap disabled:opacity-50 disabled:cursor-not-allowed ${
                      usbRo
                        ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                        : 'border-[#1C2537] bg-[#06090F] text-[#94A3B8] hover:border-[#FFD400]/55 hover:text-white'
                    }`}
                  >
                    Read-Only (ro=1)
                  </button>
                  <button
                    type="button"
                    data-testid="usb-rw-btn"
                    aria-pressed={!usbRo}
                    disabled={usbActive}
                    title={usbActive ? 'Eject USB storage before changing RO/RW mode' : 'Export microSD read/write (lun.0/ro=0)'}
                    onClick={() => void sendUsb({ readOnly: false })}
                    className={`h-7 px-2 rounded border font-code text-[10px] font-semibold transition-all whitespace-nowrap disabled:opacity-50 disabled:cursor-not-allowed ${
                      !usbRo
                        ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                        : 'border-[#1C2537] bg-[#06090F] text-[#94A3B8] hover:border-[#FFD400]/55 hover:text-white'
                    }`}
                  >
                    Read/Write (ro=0)
                  </button>
                </div>

                <button
                  type="button"
                  data-testid="usb-storage-toggle"
                  aria-pressed={usbActive}
                  disabled={usbBusy}
                  onClick={() => void sendUsb({ action: usbActive ? 'eject' : 'connect' })}
                  className={`w-full h-8 rounded border text-[11px] font-bold tracking-wide transition-all disabled:opacity-60 ${
                    isoMounted
                      ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400] hover:bg-[#2A2104]'
                      : usbActive
                        ? 'border-[#38BDF8] bg-[#0A2538] text-[#38BDF8] hover:bg-[#0D3048] shadow-[0_0_14px_rgba(56,189,248,0.28)]'
                        : 'border-[#FFD400]/60 bg-[#0C152B] hover:bg-[#132245] text-white hover:border-[#FFD400]'
                  }`}
                >
                  {usbState === 1
                    ? (isoMounted ? 'Mounting Rescue ISO…' : 'Connecting microSD…')
                    : usbState === 2
                      ? (isoMounted ? 'Eject Rescue ISO' : 'Eject USB Storage')
                      : usbState === 3
                        ? 'Ejecting & Remounting…'
                        : 'Mount USB Storage'}
                </button>
              </div>

              {/* Interactive UAC2 Async USB DAC Suite (drives real C99 v1_dac.c engine) */}
              <div
                data-testid="usb-dac-suite"
                className="pt-3 border-t border-[#151D2B] space-y-2.5"
              >
                <div className="flex items-center justify-between gap-2">
                  <div className="flex items-center gap-2 min-w-0">
                    <Usb
                      className={`w-4 h-4 shrink-0 ${dacLive ? 'text-[#FFD400] drop-shadow-[0_0_8px_rgba(255,212,0,0.75)]' : 'text-[#38BDF8]'}`}
                      aria-hidden="true"
                    />
                    <h4 className="text-xs font-bold uppercase tracking-[0.08em] text-white truncate">
                      {dacSimulated ? 'USB DAC · Simulated' : 'USB DAC · UAC2'}
                    </h4>
                  </div>
                  <div className="flex items-center gap-1.5 shrink-0">
                    <button
                      type="button"
                      onClick={() => void sendDac({ open: true })}
                      aria-label="Open USB DAC screen on LCD"
                      className="px-2 py-1 rounded border border-[#1E293B] bg-[#070A10] hover:border-[#FFD400]/65 text-[11px] font-medium text-[#CBD5E1] hover:text-white transition-colors"
                    >
                      LCD
                    </button>
                    <button
                      type="button"
                      data-testid="uac2-stream-toggle"
                      aria-pressed={dacLive}
                      onClick={() => void sendDac({ toggle: true, open: true })}
                      className={`px-2.5 py-1 rounded border text-[11px] font-bold tracking-wide transition-all ${
                        dacLive
                          ? 'border-[#FFD400] bg-[#211A03] text-[#FFD400] shadow-[0_0_16px_rgba(255,212,0,0.42)]'
                          : 'border-[#FFD400]/55 bg-[#0C152B] hover:bg-[#132245] text-white hover:border-[#FFD400]'
                      }`}
                    >
                      {dacSimulated
                        ? (dacStreaming ? 'SIM ACTIVE' : dacMuted ? 'SIM MUTED' : 'Sim UAC2')
                        : (dacStreaming ? 'UAC2 LIVE' : dacMuted ? 'MUTED' : 'Start UAC2')}
                    </button>
                  </div>
                </div>

                {/* UAC2 Telemetry */}
                <div
                  className={`p-2.5 rounded-lg border space-y-1.5 transition-all ${
                    dacLive
                      ? 'bg-[#090803] border-[#FFD400]/65 shadow-[0_0_16px_rgba(255,212,0,0.14)]'
                      : 'bg-[#070A10] border-[#1A2233]'
                  }`}
                >
                  <div className="flex items-center justify-between text-[11px] font-code">
                    <span className="flex items-center gap-1.5 text-[#CBD5E1]">
                      <Cpu className="w-3.5 h-3.5 text-[#FFD400]" aria-hidden="true" />
                      <span>CS43131 0x30/0x33</span>
                    </span>
                    <span
                      data-testid="uac2-active-rate"
                      className={dacLive ? 'text-[#FFD400] font-bold' : 'text-[#38BDF8] font-semibold'}
                    >
                      32-bit · {formatPcmRateLabel(dacRate)}
                    </span>
                  </div>
                  {dacSimulated && (
                    <div
                      data-testid="uac2-sim-notice"
                      className="text-[10px] font-code text-[#FBBF24] bg-[#171203] border border-[#FFD400]/30 rounded px-2 py-1"
                    >
                      Simulated dry-run: no uac_sa gadget bound; {dacHwI2c ? 'raw I2C armed' : 'CS43131 I2C read-only'}.
                    </div>
                  )}
                  <div className="flex items-center justify-between text-[10px] font-code text-[#94A3B8]">
                    <span data-testid="uac2-async-fb">
                      Async FB {formatAsyncFeedback(dacFbQ16)} samp/µF
                    </span>
                    <span>
                      {dacLive ? `${dacPackets.toLocaleString()} µF` : 'Standby'}
                    </span>
                  </div>
                  <div className="flex items-center justify-between text-[10px] font-code text-[#64748B] pt-1 border-t border-[#151C2A]">
                    <span data-testid="uac2-clk-sig-regs">
                      CLK {formatHexByte(dacClkReg, 0x02)} · SIG {formatHexByte(dacSigReg, 0x0c)}
                    </span>
                    <span>
                      {dacRate % 44100 === 0 ? '22.5792 MHz' : '24.5760 MHz'}
                    </span>
                  </div>
                </div>

                {/* 44.1 kHz – 384 kHz PCM Sample Rate Selector */}
                <div className="space-y-1">
                  <div className="flex items-center justify-between text-[11px]">
                    <span className="font-semibold text-[#CBD5E1]">PCM Sample Rate</span>
                    <span className="font-code text-[10px] text-[#94A3B8]">44.1k – 384k</span>
                  </div>
                  <div
                    role="group"
                    aria-label="PCM sample rate"
                    className="grid grid-cols-4 gap-1"
                  >
                    {UAC2_PCM_RATES.map((hz) => {
                      const selected = dacRate === hz;
                      return (
                        <button
                          key={hz}
                          type="button"
                          aria-pressed={selected}
                          onClick={() => void sendDac({ rate: hz })}
                          className={`h-7 rounded border font-code text-[10px] font-semibold transition-all ${
                            selected
                              ? 'border-[#FFD400] bg-[#211A03] text-[#FFD400] shadow-[0_0_12px_rgba(255,212,0,0.38)]'
                              : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:border-[#FFD400]/60 hover:text-white'
                          }`}
                        >
                          {formatPcmRateLabel(hz, true)}
                        </button>
                      );
                    })}
                  </div>
                </div>

                {/* Dual CS43131 Lockstep Hardware Passthrough Volume */}
                <div className="space-y-1.5">
                  <div className="flex items-center justify-between text-[11px]">
                    <label htmlFor="cs43131-hw-vol" className="font-semibold text-[#CBD5E1]">
                      CS43131 HW Passthrough Vol
                    </label>
                    <span
                      data-testid="uac2-hw-vol-readout"
                      className="font-code font-bold text-[#FFD400]"
                    >
                      {formatAttenDb(dacVolSteps)}
                    </span>
                  </div>
                  <div className="flex items-center gap-1.5">
                    <button
                      type="button"
                      data-testid="uac2-mute-toggle"
                      aria-label={dacVolMuted ? 'Unmute CS43131 hardware volume' : 'Mute CS43131 hardware volume'}
                      aria-pressed={dacVolMuted}
                      onClick={handleToggleDacMute}
                      className={`flex items-center gap-1 px-2 h-7 rounded border font-code text-[10px] font-semibold transition-all whitespace-nowrap shrink-0 ${
                        dacVolMuted
                          ? 'border-[#FFD400] bg-[#211A03] text-[#FFD400]'
                          : 'border-[#1E293B] bg-[#070A10] hover:border-[#FFD400]/70 text-[#E2E8F0] hover:text-[#FFD400]'
                      }`}
                    >
                      <VolumeX className="w-3 h-3" aria-hidden="true" />
                      <span>{dacVolMuted ? 'Unmute' : 'Mute'}</span>
                    </button>
                    <button
                      type="button"
                      aria-label="Decrease CS43131 volume by 0.5 dB"
                      onClick={() => {
                        setDragVolSteps(null);
                        void sendDac({ volSteps: Math.min(192, dacVolSteps + 1) });
                      }}
                      className="px-2 h-7 rounded border border-[#1E293B] bg-[#070A10] hover:border-[#FFD400]/70 font-code text-[10px] font-semibold text-[#E2E8F0] hover:text-[#FFD400] shrink-0"
                    >
                      −0.5
                    </button>
                    <input
                      id="cs43131-hw-vol"
                      type="range"
                      min={0}
                      max={192}
                      step={1}
                      value={192 - dacVolSteps}
                      onChange={(e) => {
                        const nextSteps = 192 - Number(e.target.value);
                        setDragVolSteps(nextSteps);
                        void sendDac({ volSteps: nextSteps });
                      }}
                      onPointerUp={() => setDragVolSteps(null)}
                      onBlur={() => setDragVolSteps(null)}
                      aria-label="Dual CS43131 hardware passthrough volume"
                      className="flex-1 min-w-[60px] accent-[#FFD400] cursor-pointer h-1.5"
                    />
                    <button
                      type="button"
                      aria-label="Increase CS43131 volume by 0.5 dB"
                      onClick={() => {
                        setDragVolSteps(null);
                        void sendDac({ volSteps: Math.max(0, dacVolSteps - 1) });
                      }}
                      className="px-2 h-7 rounded border border-[#1E293B] bg-[#070A10] hover:border-[#FFD400]/70 font-code text-[10px] font-semibold text-[#E2E8F0] hover:text-[#FFD400] shrink-0"
                    >
                      +0.5
                    </button>
                  </div>
                  <div className="flex items-center justify-between gap-2 text-[10px] font-code text-[#94A3B8]">
                    <span>
                      REG 0x040004/05: 0x{dacVolSteps.toString(16).toUpperCase().padStart(2, '0')}
                    </span>
                    <div className="flex items-center gap-1">
                      {([0, 1, 2] as const).map((f) => (
                        <button
                          key={f}
                          type="button"
                          aria-pressed={dacFilter === f}
                          onClick={() => void sendDac({ filter: f })}
                          className={`px-1.5 py-0.5 rounded border text-[10px] font-semibold transition-colors ${
                            dacFilter === f
                              ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                              : 'border-[#1C2537] bg-[#06090F] text-[#94A3B8] hover:text-white'
                          }`}
                        >
                          {formatDacFilterLabel(f)}
                        </button>
                      ))}
                      <button
                        type="button"
                        aria-pressed={dacGain === 1}
                        onClick={() => void sendDac({ gain: dacGain === 1 ? 0 : 1 })}
                        className={`px-1.5 py-0.5 rounded border text-[10px] font-semibold transition-colors ${
                          dacGain === 1
                            ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                            : 'border-[#1C2537] bg-[#06090F] text-[#94A3B8] hover:text-white'
                        }`}
                      >
                        {dacGain === 1 ? '2.0V' : '1.0V'}
                      </button>
                    </div>
                  </div>
                </div>
              </div>
            </section>
          )}

          {/* TAB 4: System Identity, Engine Metrics, Hardware Status LEDs & GCC Build Log */}
          {inspectorTab === 'system' && (
            <section
              role="tabpanel"
              aria-label="System Identity and Diagnostics"
              data-testid="v1-runtime-section"
              className="space-y-4"
            >
              {/* On-Device Identity & Hardware OLED Colorway Switcher */}
              <div
                data-testid="device-identity-card"
                className="pb-3 border-b border-[#151D2B] space-y-2"
              >
                <div className="flex items-center justify-between text-[11px]">
                  <span className="font-bold uppercase tracking-[0.07em] text-white">
                    Identity &amp; OLED Accent
                  </span>
                  <span
                    data-testid="oled-accent-active-label"
                    className="font-code text-[10px] text-[#94A3B8]"
                  >
                    {formatOledAccentLabel(activeAccent)}
                  </span>
                </div>

                <div
                  role="group"
                  aria-label="OLED accent colorway"
                  className="grid grid-cols-3 gap-1.5"
                >
                  {OLED_ACCENT_OPTIONS.map((opt) => {
                    const selected = activeAccent === opt.id;
                    return (
                      <button
                        key={opt.id}
                        type="button"
                        data-testid={`oled-accent-${opt.id}`}
                        aria-pressed={selected}
                        onClick={() => void sendIdentity({ accent: opt.id })}
                        className={`flex items-center justify-center gap-1.5 h-7 px-1.5 rounded border text-[10px] font-semibold transition-all whitespace-nowrap ${
                          selected
                            ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                            : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:border-[#FFD400]/55 hover:text-white'
                        }`}
                      >
                        <span
                          aria-hidden="true"
                          className="inline-block h-2 w-2 rounded-full shrink-0"
                          style={{ backgroundColor: opt.swatch }}
                        />
                        <span>{opt.label}</span>
                      </button>
                    );
                  })}
                </div>

                <form
                  className="flex items-center gap-1.5"
                  onSubmit={(e) => {
                    e.preventDefault();
                    const cleaned = (nameDirty ? nameDraft : deviceName).trim();
                    if (cleaned) void sendIdentity({ deviceName: cleaned });
                  }}
                >
                  <input
                    type="text"
                    maxLength={20}
                    value={nameDirty ? nameDraft : deviceName}
                    onChange={(e) => {
                      setNameDirty(true);
                      setNameDraft(e.target.value);
                    }}
                    aria-label="Device name"
                    data-testid="device-name-input"
                    placeholder="THUNDERCOCK"
                    className="flex-1 min-w-0 h-7 px-2 rounded border border-[#1C2537] bg-[#05070B] font-code text-[11px] text-[#F1F5F9] placeholder-[#475569] focus:outline-none focus:border-[#FFD400]/75"
                  />
                  <button
                    type="submit"
                    data-testid="device-name-save"
                    disabled={!(nameDirty ? nameDraft : deviceName).trim()}
                    className="h-7 px-2.5 rounded border border-[#1E293B] bg-[#0B101B] hover:border-[#FFD400]/75 hover:text-[#FFD400] disabled:opacity-50 text-[11px] font-semibold text-[#E2E8F0] transition-colors whitespace-nowrap shrink-0"
                  >
                    Save
                  </button>
                </form>
              </div>

              {/* Unboxed Key-Value Metrics */}
              <dl className="divide-y divide-[#1A2233] text-xs">
                <div className="py-1.5 flex items-center justify-between gap-4">
                  <dt className="text-[#94A3B8]">Cursor</dt>
                  <dd
                    className="font-code text-[#CBD5E1] truncate max-w-[210px]"
                    title={status?.cursor || ''}
                  >
                    {status?.cursor || '—'}
                  </dd>
                </div>
                <div className="py-1.5 flex items-center justify-between gap-4">
                  <dt className="text-[#94A3B8]">Position</dt>
                  <dd className="font-code text-[#CBD5E1] truncate max-w-[210px]">
                    {isoMounted ? (
                      <>ISO RO · {status?.iso_active_name || 'image'}</>
                    ) : usbActive ? (
                      <>V1 U-DISK · /dev/mmcblk0</>
                    ) : dacLive ? (
                      <>
                        {formatPcmRateLabel(dacRate)} · Async Lock
                      </>
                    ) : (
                      <>
                        {formatDurationMs(status?.elapsed ?? 0)} / {formatDurationMs(status?.length ?? 0)}
                        {status?.rate ? ` · ${(status.rate / 1000).toFixed(1)} kHz` : ''}
                      </>
                    )}
                  </dd>
                </div>
                <div className="py-1.5 flex items-center justify-between gap-4">
                  <dt className="text-[#94A3B8]">Queue · Favourites</dt>
                  <dd className="font-code text-[#CBD5E1]">
                    {status?.queue ?? 0} queued · {status?.favs ?? 0} favs
                  </dd>
                </div>
                <div className="py-1.5 flex items-center justify-between gap-4">
                  <dt className="text-[#94A3B8]">Track</dt>
                  <dd className="font-code text-[#93C5FD] truncate max-w-[210px]" title={trackLabel}>
                    {trackLabel}
                  </dd>
                </div>
              </dl>

              {/* Hardware Status LED Indicators */}
              <div className="pt-3 border-t border-[#1E2738] space-y-2">
                <h3 className="text-xs font-bold uppercase tracking-[0.08em] text-[#E2E8F0]">
                  Hardware Status LEDs
                </h3>
                <dl className="divide-y divide-[#1A2233] text-xs">
                  <div className="py-1.5 flex items-center justify-between gap-3">
                    <dt className="text-[#94A3B8]">USB-C UDC Gadget</dt>
                    <dd
                      className="font-code flex items-center gap-2 text-[#E2E8F0] min-w-0"
                      data-testid="usb-gadget-status"
                    >
                      <span className="relative inline-flex h-2.5 w-2.5 items-center justify-center shrink-0">
                        {usbBus.mode !== 'offline' && (
                          <span
                            aria-hidden="true"
                            className={`v1-led-halo absolute inset-[-2px] rounded-full ${
                              usbBus.mode === 'iso'
                                ? 'bg-[#FFD400]/65'
                                : usbBus.mode === 'msc'
                                  ? 'bg-[#38BDF8]/55'
                                  : usbBus.mode === 'uac2'
                                    ? 'bg-[#FFD400]/65'
                                    : 'bg-[#3B82F6]/35'
                            }`}
                          />
                        )}
                        <span
                          aria-hidden="true"
                          className={`relative block h-2 w-2 rounded-full ${
                            usbBus.mode === 'iso'
                              ? 'bg-[#FFD400] v1-led-pulse'
                              : usbBus.mode === 'msc'
                                ? 'bg-[#38BDF8] v1-led-pulse'
                                : usbBus.mode === 'uac2'
                                  ? 'bg-[#FFD400] v1-led-pulse'
                                  : usbBus.mode === 'adb'
                                    ? 'bg-[#3B82F6]'
                                    : 'bg-[#334155]'
                          }`}
                        />
                      </span>
                      <span
                        className={`truncate ${
                          usbBus.mode === 'iso' || usbBus.mode === 'uac2'
                            ? 'text-[#FFD400] font-semibold'
                            : usbBus.mode === 'msc'
                              ? 'text-[#38BDF8] font-semibold'
                              : ''
                        }`}
                      >
                        {usbBus.label}
                      </span>
                    </dd>
                  </div>
                  <div className="py-1.5 flex items-center justify-between gap-3">
                    <dt className="text-[#94A3B8]">AXP2101 / CW2015</dt>
                    <dd
                      className="font-code flex items-center gap-2 text-[#E2E8F0]"
                      data-testid="charger-status-text"
                    >
                      <span className="relative inline-flex h-2.5 w-2.5 items-center justify-center">
                        {isCharging && (
                          <span
                            aria-hidden="true"
                            className="v1-led-halo absolute inset-[-2px] rounded-full bg-[#F87171]/55"
                          />
                        )}
                        <span
                          aria-hidden="true"
                          className={`relative block h-2 w-2 rounded-full ${
                            isCharging ? 'bg-[#F87171] v1-led-pulse' : 'bg-[#334155]'
                          }`}
                        />
                      </span>
                      <span>{isCharging ? `Charging · ${battPct}%` : `Battery · ${battPct}%`}</span>
                    </dd>
                  </div>
                  <div className="py-1.5 flex items-center justify-between gap-3">
                    <dt className="text-[#94A3B8]">SGM31324 Chassis LED</dt>
                    <dd className="font-code flex items-center gap-2 text-[#E2E8F0]">
                      <span className="relative inline-flex h-2.5 w-2.5 items-center justify-center">
                        {chassisLed.active && (
                          <span
                            aria-hidden="true"
                            className="v1-led-halo absolute inset-[-2px] rounded-full"
                            style={{ backgroundColor: chassisLed.haloColor }}
                          />
                        )}
                        <span
                          aria-hidden="true"
                          className={`relative block h-2 w-2 rounded-full ${
                            chassisLed.active ? 'v1-led-pulse' : ''
                          }`}
                          style={{ backgroundColor: chassisLed.coreColor }}
                        />
                      </span>
                      <span
                        className={
                          dacStreaming
                            ? 'text-[#FFD400] font-semibold'
                            : usbActive
                              ? 'text-[#38BDF8] font-semibold'
                              : ''
                        }
                      >
                        {chassisLed.label}
                      </span>
                    </dd>
                  </div>
                  <div className="py-1.5 flex items-center justify-between gap-3">
                    <dt className="text-[#94A3B8]">ST7789 Backlight</dt>
                    <dd className="font-code flex items-center gap-2 text-[#E2E8F0]">
                      <span className="relative inline-flex h-2.5 w-2.5 items-center justify-center">
                        {backlightActive && (
                          <span
                            aria-hidden="true"
                            className="v1-led-halo absolute inset-[-2px] rounded-full bg-[#3B82F6]/45"
                          />
                        )}
                        <span
                          aria-hidden="true"
                          className={`relative block h-2 w-2 rounded-full ${
                            backlightActive ? 'bg-[#3B82F6] v1-led-pulse' : 'bg-[#334155]'
                          }`}
                        />
                      </span>
                      <span>{backlightActive ? `${status?.bl_level ?? 80}% On` : 'Off'}</span>
                    </dd>
                  </div>
                  <div className="py-1.5 flex items-center justify-between gap-3">
                    <dt className="text-[#94A3B8]">Dual CS43131 Rail</dt>
                    <dd
                      className="font-code flex items-center gap-2 text-[#E2E8F0]"
                      data-testid="audio-rail-status"
                    >
                      <span className="relative inline-flex h-2.5 w-2.5 items-center justify-center">
                        {(dacAudioActive || dacScreenActive || dacLive) && !usbActive && (
                          <span
                            aria-hidden="true"
                            className={`v1-led-halo absolute inset-[-2px] rounded-full ${
                              dacLive || dacScreenActive ? 'bg-[#FFD400]/65' : 'bg-[#22C55E]/45'
                            }`}
                          />
                        )}
                        <span
                          aria-hidden="true"
                          className={`relative block h-2 w-2 rounded-full ${
                            usbActive
                              ? 'bg-[#334155]'
                              : dacLive || dacScreenActive
                                ? 'bg-[#FFD400] v1-led-pulse'
                                : dacAudioActive
                                  ? 'bg-[#22C55E] v1-led-pulse'
                                  : 'bg-[#334155]'
                          }`}
                        />
                      </span>
                      <span
                        className={
                          usbActive
                            ? 'text-[#64748B]'
                            : dacLive || dacScreenActive
                              ? 'text-[#FFD400] font-semibold'
                              : ''
                        }
                      >
                        {usbActive
                          ? 'Suspended (MSC)'
                          : dacStreaming
                            ? `${dacSimulated ? 'DAC Sim' : 'UAC2'} · ${formatPcmRateLabel(dacRate, true)}`
                            : dacMuted
                              ? (dacSimulated ? 'DAC Sim · Muted' : 'UAC2 · Muted')
                              : dacScreenActive
                                ? (dacSimulated ? 'USB DAC · Dry-run' : 'USB DAC · Standby')
                                : dacAudioActive
                                  ? 'Streaming'
                                  : 'Idle'}
                      </span>
                    </dd>
                  </div>
                </dl>
              </div>

              {/* GCC Build Output */}
              <div className="pt-3 border-t border-[#1E2738] space-y-2">
                <div className="flex items-center justify-between text-xs">
                  <h3 className="font-semibold text-[#CBD5E1]">GCC Build Log</h3>
                  {status && (
                    <span
                      className={`font-code text-[11px] ${
                        status.buildOk ? 'text-[#22C55E]' : 'text-[#EF4444]'
                      }`}
                    >
                      {status.buildOk ? `OK · ${status.buildDurationMs} ms` : 'Failed'}
                    </span>
                  )}
                </div>
                <pre className="p-2.5 rounded-lg bg-[#0B0E14] border border-[#1A2233] font-code text-[11px] leading-relaxed whitespace-pre-wrap break-words text-[#94A3B8]">
                  {status?.buildLog || 'Starting incremental GCC build…'}
                </pre>
              </div>
            </section>
          )}
        </div>
      </aside>
    </div>
  );
}
