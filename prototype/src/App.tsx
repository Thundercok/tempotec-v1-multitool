import React, { useEffect, useMemo, useRef, useState } from 'react';
import {
  Check,
  Copy,
  Download,
  Lock,
  Minus,
  Pause,
  Play,
  Plus,
  Repeat,
  Repeat1,
  Shuffle,
  SkipBack,
  SkipForward,
  Star,
  Unlock,
  Upload,
  Volume2,
  VolumeX,
} from 'lucide-react';
import {
  DEMO_TRACKS,
  HARDWARE_SPECS,
  PATCH_RECORDS,
  THEME_PRESETS,
  ThemePreset,
} from './data/v1ReferenceData';
import { formatTimeMMSS, parseCfg, parseSkin } from './engine/rockboxSkin';
import {
  advancePlaybackTime,
  calculateFeatureBudget,
  createPlaybackQueue,
  DAC_FILTERS,
  DacFilterId,
  EQ_PRESETS,
  EqPresetId,
  FEATURE_PARITY_AUDIT,
  GainMode,
  getLockedFeatureIds,
  MSEB_PRESETS,
  MsebPresetId,
  OUTPUT_MODES,
  OutputMode,
  PlaybackSpeed,
  ReplayGainMode,
  RepeatMode,
  SleepTimerMin,
  SPEC_PROFILE_PRESETS,
  SpecProfilePreset,
  stepQueuePosition,
  V1_FEATURE_CATALOG,
  V1FeatureCategory,
  V1FeatureId,
} from './engine/v1SpecEngine';
import {
  generateLlmReferenceSpec,
  generateStandaloneCTheme,
} from './engine/cCodegen';
import { V1WebAudioEngine } from './engine/audioSpectrum';
import {
  LibraryFilter,
  ScreenMode,
  SwitchActionId,
  VisualizerMode,
} from './components/V1CanvasScreen';
import { V1HardwareDevice } from './components/V1HardwareDevice';

type AppTab = 'prototype' | 'spec' | 'export';

const EQ_ORDER: EqPresetId[] = ['flat', 'vshape', 'vocal', 'bass'];
const MSEB_ORDER: MsebPresetId[] = ['off', 'warm', 'crisp', 'vocal'];
const DAC_ORDER: DacFilterId[] = ['fast', 'nos', 'dre'];
const RG_ORDER: ReplayGainMode[] = ['off', 'track', 'album'];
const BAL_ORDER: (-2 | 0 | 2)[] = [0, -2, 2];
const OUT_ORDER: OutputMode[] = ['po35', 'lineout', 'usbdac'];
const SPEED_ORDER: PlaybackSpeed[] = [0.75, 1, 1.25, 1.5];
const REPEAT_ORDER: RepeatMode[] = ['off', 'all', 'one'];
const SLEEP_ORDER: SleepTimerMin[] = [0, 15, 30, 60];
const VIZ_ORDER: VisualizerMode[] = ['bars', 'curve', 'scope', 'vfd', 'reel', 'off'];
const PALETTE_ORDER: ('reload' | 'velvet' | 'mono')[] = ['reload', 'velvet', 'mono'];

const PALETTE_CHOICES: {
  id: 'reload' | 'velvet' | 'mono';
  label: string;
  swatch: string;
}[] = [
  { id: 'reload', label: 'Cobalt', swatch: '#2563EB' },
  { id: 'velvet', label: 'Gold', swatch: '#EAB308' },
  { id: 'mono', label: 'Mono', swatch: '#E5E7EB' },
];

const SCREENS: { id: ScreenMode; label: string }[] = [
  { id: 'menu', label: 'Menu' },
  { id: 'wps', label: 'Now Playing' },
  { id: 'files', label: 'Library' },
  { id: 'quick', label: 'Audio' },
  { id: 'playback', label: 'Playback' },
  { id: 'system', label: 'System' },
];

const VISUALIZER_TABS: { id: VisualizerMode; label: string }[] = [
  { id: 'bars', label: 'Bars' },
  { id: 'curve', label: 'RTA' },
  { id: 'scope', label: 'Scope' },
  { id: 'vfd', label: 'VFD' },
  { id: 'reel', label: 'Reel' },
  { id: 'off', label: 'Pure' },
];

const MENU_TARGETS: ScreenMode[] = [
  'wps',
  'files',
  'queue',
  'favorites',
  'quick',
  'playback',
  'system',
];

const CATEGORY_LABELS: Record<V1FeatureCategory, string> = {
  playback: 'Playback & Queue',
  audio: 'Audio & CS43131 DSP',
  ui: 'Ultra-Light Lo-Fi UI & Visualizer',
  hardware: 'Locked V1 Hardware Invariants',
};

interface StudioAccent {
  text: string;
  solidBg: string;
  solidText: string;
  border: string;
  glow: string;
}

function getStudioAccent(presetId: ThemePreset['id']): StudioAccent {
  if (presetId === 'velvet') {
    return {
      text: '#FACC15',
      solidBg: '#EAB308',
      solidText: '#0B0C10',
      border: '#EAB308',
      glow: 'rgba(234, 179, 8, 0.12)',
    };
  }
  if (presetId === 'mono') {
    return {
      text: '#F1F5F9',
      solidBg: '#E5E7EB',
      solidText: '#0B0C10',
      border: '#E5E7EB',
      glow: 'rgba(229, 231, 235, 0.08)',
    };
  }
  return {
    text: '#60A5FA',
    solidBg: '#2563EB',
    solidText: '#F8FAFC',
    border: '#3B82F6',
    glow: 'rgba(37, 99, 235, 0.16)',
  };
}

export function App() {
  const [appTab, setAppTab] = useState<AppTab>('prototype');
  const [exportTab, setExportTab] = useState<'prompt' | 'c'>('prompt');
  const [copiedPrompt, setCopiedPrompt] = useState(false);

  const [activePreset, setActivePreset] = useState<ThemePreset>(THEME_PRESETS[0]);
  const [enabledFeatures, setEnabledFeatures] = useState<Set<V1FeatureId>>(
    () => new Set(V1_FEATURE_CATALOG.filter((f) => f.defaultEnabled).map((f) => f.id))
  );

  // Live V1 player state — Full HiByOS & Sonix/Musix parity (starts on Korean Hangul track)
  const [screen, setScreen] = useState<ScreenMode>('wps');
  const [visualizerMode, setVisualizerMode] = useState<VisualizerMode>('bars');
  const [wpsShowInfo, setWpsShowInfo] = useState<boolean>(false);
  const [libraryFilter, setLibraryFilter] = useState<LibraryFilter>('all');

  const [shuffle, setShuffle] = useState<boolean>(true);
  const [shuffleSeed, setShuffleSeed] = useState<number>(0x51a7f3);
  const [repeat, setRepeat] = useState<RepeatMode>('all');
  const [eqPreset, setEqPreset] = useState<EqPresetId>('vshape');
  const [msebPreset, setMsebPreset] = useState<MsebPresetId>('warm');
  const [dacFilter, setDacFilter] = useState<DacFilterId>('nos');
  const [gainMode, setGainMode] = useState<GainMode>('low');
  const [replayGain, setReplayGain] = useState<ReplayGainMode>('track');
  const [balanceStep, setBalanceStep] = useState<-2 | 0 | 2>(0);
  const [outputMode, setOutputMode] = useState<OutputMode>('po35');
  const [playbackSpeed, setPlaybackSpeed] = useState<PlaybackSpeed>(1);
  const [abLoopA, setAbLoopA] = useState<number | null>(null);
  const [abLoopB, setAbLoopB] = useState<number | null>(null);
  const [touchLocked, setTouchLocked] = useState<boolean>(false);
  const [ledIndicatorsOn, setLedIndicatorsOn] = useState<boolean>(true);
  const [sleepTimer, setSleepTimer] = useState<SleepTimerMin>(0);
  const [favorites, setFavorites] = useState<Set<string>>(
    () => new Set(['t2', 't3', 't4', 't6', 't10'])
  );

  const [queueOrder, setQueueOrder] = useState<number[]>(() =>
    createPlaybackQueue(DEMO_TRACKS.length, 2, true, 0x51a7f3)
  );
  const [queuePos, setQueuePos] = useState<number>(0);
  const [selectedRow, setSelectedRow] = useState<number>(0);
  const [elapsedSec, setElapsedSec] = useState<number>(76);
  const [playState, setPlayState] = useState<'playing' | 'paused' | 'stopped'>(
    'playing'
  );
  const [volumePct, setVolumePct] = useState<number>(64);
  const [backlightOn, setBacklightOn] = useState<boolean>(true);
  const [unblanking, setUnblanking] = useState<boolean>(false);
  const [screenZoomed, setScreenZoomed] = useState<boolean>(false);

  // Real-time Web Audio FFT engine (optional sound synth or local audio file)
  const audioEngineRef = useRef<V1WebAudioEngine | null>(null);
  const fileInputRef = useRef<HTMLInputElement | null>(null);
  const [audioSourceMode, setAudioSourceMode] = useState<'off' | 'synth' | 'file'>('off');
  const [loadedFileName, setLoadedFileName] = useState<string | null>(null);

  if (!audioEngineRef.current && typeof window !== 'undefined') {
    audioEngineRef.current = new V1WebAudioEngine();
  }

  useEffect(() => {
    return () => {
      audioEngineRef.current?.dispose();
    };
  }, []);

  useEffect(() => {
    audioEngineRef.current?.setEqAndVolume(
      eqPreset,
      outputMode === 'lineout' ? 100 : volumePct
    );
  }, [eqPreset, volumePct, outputMode]);

  useEffect(() => {
    audioEngineRef.current?.setPlaying(playState === 'playing');
  }, [playState]);

  const accent = useMemo(() => getStudioAccent(activePreset.id), [activePreset.id]);

  const activeTrackIdx = queueOrder[queuePos] ?? 0;
  const activeTrack = DEMO_TRACKS[activeTrackIdx] ?? DEMO_TRACKS[0];
  const isCurrentFav = Boolean(activeTrack && favorites.has(activeTrack.id));

  // Playback timer with A–B Loop & Playback Speed support
  useEffect(() => {
    if (playState !== 'playing') return;
    const id = window.setInterval(() => {
      setElapsedSec((prev) => {
        const res = advancePlaybackTime({
          elapsedSec: prev,
          stepSec: 0.25 * playbackSpeed,
          durationSec: activeTrack.durationSec,
          abLoopA,
          abLoopB,
        });
        if (!res.trackFinished) return res.nextSec;

        const step = stepQueuePosition(
          queueOrder.length,
          queuePos,
          1,
          enabledFeatures.has('repeat_modes') ? repeat : 'off',
          true
        );
        setAbLoopA(null);
        setAbLoopB(null);
        if (step.stopped) {
          setPlayState('stopped');
          return activeTrack.durationSec;
        }
        setQueuePos(step.nextPos);
        return 0;
      });
    }, 250);
    return () => window.clearInterval(id);
  }, [
    playState,
    playbackSpeed,
    abLoopA,
    abLoopB,
    activeTrack.durationSec,
    queueOrder.length,
    queuePos,
    repeat,
    enabledFeatures,
  ]);

  const parsedCfg = useMemo(() => parseCfg(activePreset.cfg), [activePreset.cfg]);
  const parsedWps = useMemo(
    () =>
      parseSkin(
        activePreset.wps,
        'wps',
        parsedCfg.foregroundColor,
        parsedCfg.backgroundColor
      ),
    [activePreset.wps, parsedCfg.foregroundColor, parsedCfg.backgroundColor]
  );
  const parsedSbs = useMemo(
    () =>
      parseSkin(
        activePreset.sbs,
        'sbs',
        parsedCfg.foregroundColor,
        parsedCfg.backgroundColor
      ),
    [activePreset.sbs, parsedCfg.foregroundColor, parsedCfg.backgroundColor]
  );

  const budget = useMemo(
    () => calculateFeatureBudget(enabledFeatures, parsedCfg.maxFilesInDir, false),
    [enabledFeatures, parsedCfg.maxFilesInDir]
  );

  const generatedC = useMemo(
    () =>
      generateStandaloneCTheme(
        activePreset.name,
        parsedCfg,
        parsedWps,
        parsedSbs,
        enabledFeatures
      ),
    [activePreset.name, parsedCfg, parsedWps, parsedSbs, enabledFeatures]
  );

  const generatedSpecMd = useMemo(
    () =>
      generateLlmReferenceSpec(
        activePreset.name,
        activePreset.wps,
        activePreset.sbs,
        activePreset.cfg,
        generatedC,
        budget,
        enabledFeatures
      ),
    [activePreset, generatedC, budget, enabledFeatures]
  );

  const handleToggleLiveSynth = () => {
    const engine = audioEngineRef.current;
    if (!engine) return;
    if (audioSourceMode !== 'off') {
      engine.stop();
      setAudioSourceMode('off');
      setLoadedFileName(null);
      return;
    }
    engine.startSynth(eqPreset, volumePct);
    setAudioSourceMode('synth');
    setLoadedFileName(null);
    if (playState !== 'playing') setPlayState('playing');
    if (visualizerMode === 'off') setVisualizerMode('bars');
  };

  const handleLoadAudioFile = async (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (!file || !audioEngineRef.current) return;
    try {
      await audioEngineRef.current.loadLocalAudioFile(file, eqPreset, volumePct);
      setAudioSourceMode('file');
      setLoadedFileName(file.name.replace(/\.[^.]+$/, ''));
      setPlayState('playing');
      setWpsShowInfo(false);
      if (visualizerMode === 'off') setVisualizerMode('bars');
      setScreen('wps');
    } catch {
      setAudioSourceMode('off');
    }
    e.target.value = '';
  };

  const handleCycleVisualizerMode = (dir: 1 | -1 = 1) => {
    setWpsShowInfo(false);
    setVisualizerMode((cur) => {
      const idx = VIZ_ORDER.indexOf(cur);
      return VIZ_ORDER[(idx + dir + VIZ_ORDER.length) % VIZ_ORDER.length];
    });
  };

  const handleSelectPalette = (id: 'reload' | 'velvet' | 'mono') => {
    const found = THEME_PRESETS.find((p) => p.id === id);
    if (found) setActivePreset(found);
  };

  const handleCyclePalette = () => {
    if (!enabledFeatures.has('palette_switcher')) return;
    const curIdx = PALETTE_ORDER.indexOf(
      activePreset.id === 'velvet' || activePreset.id === 'mono'
        ? activePreset.id
        : 'reload'
    );
    handleSelectPalette(PALETTE_ORDER[(curIdx + 1) % PALETTE_ORDER.length]);
  };

  const handleToggleFeature = (id: V1FeatureId) => {
    if (getLockedFeatureIds().includes(id)) return;
    setEnabledFeatures((prev) => {
      const next = new Set(prev);
      if (next.has(id)) next.delete(id);
      else next.add(id);
      return next;
    });
  };

  const handleApplyProfile = (profile: SpecProfilePreset) => {
    setEnabledFeatures(new Set(profile.features));
    handleSelectPalette(profile.themeId);
    if (!profile.features.includes('shuffle_fy')) {
      setShuffle(false);
      setQueueOrder(createPlaybackQueue(DEMO_TRACKS.length, activeTrackIdx, false, shuffleSeed));
      setQueuePos(activeTrackIdx);
    }
  };

  const handleToggleShuffle = () => {
    if (!enabledFeatures.has('shuffle_fy')) return;
    const nextShuffle = !shuffle;
    const nextSeed = nextShuffle ? (shuffleSeed + 0x1337) >>> 0 : shuffleSeed;
    setShuffle(nextShuffle);
    setShuffleSeed(nextSeed);
    setQueueOrder(createPlaybackQueue(DEMO_TRACKS.length, activeTrackIdx, nextShuffle, nextSeed));
    setQueuePos(nextShuffle ? 0 : activeTrackIdx);
  };

  const handleCycleRepeat = () => {
    if (!enabledFeatures.has('repeat_modes')) return;
    setRepeat((r) => REPEAT_ORDER[(REPEAT_ORDER.indexOf(r) + 1) % REPEAT_ORDER.length]);
  };

  const handleCycleEq = () => {
    if (!enabledFeatures.has('eq_q15')) return;
    setEqPreset((e) => EQ_ORDER[(EQ_ORDER.indexOf(e) + 1) % EQ_ORDER.length]);
  };

  const handleCycleMseb = () => {
    if (!enabledFeatures.has('mseb_q15')) return;
    setMsebPreset((m) => MSEB_ORDER[(MSEB_ORDER.indexOf(m) + 1) % MSEB_ORDER.length]);
  };

  const handleCycleDac = () => {
    if (!enabledFeatures.has('cs43131_filters')) return;
    setDacFilter((d) => DAC_ORDER[(DAC_ORDER.indexOf(d) + 1) % DAC_ORDER.length]);
  };

  const handleToggleGain = () => {
    if (!enabledFeatures.has('cs43131_filters')) return;
    setGainMode((g) => (g === 'low' ? 'high' : 'low'));
  };

  const handleCycleReplayGain = () => {
    if (!enabledFeatures.has('replaygain')) return;
    setReplayGain((r) => RG_ORDER[(RG_ORDER.indexOf(r) + 1) % RG_ORDER.length]);
  };

  const handleCycleBalance = () => {
    if (!enabledFeatures.has('cs43131_filters')) return;
    setBalanceStep((b) => BAL_ORDER[(BAL_ORDER.indexOf(b) + 1) % BAL_ORDER.length]);
  };

  const handleCycleOutput = () => {
    if (!enabledFeatures.has('usb_dac_output')) return;
    setOutputMode((o) => OUT_ORDER[(OUT_ORDER.indexOf(o) + 1) % OUT_ORDER.length]);
  };

  const handleCycleSpeed = () => {
    if (!enabledFeatures.has('ab_loop_speed')) return;
    setPlaybackSpeed((s) => SPEED_ORDER[(SPEED_ORDER.indexOf(s) + 1) % SPEED_ORDER.length]);
  };

  const handleStepAbLoop = () => {
    if (!enabledFeatures.has('ab_loop_speed')) return;
    const dur = activeTrack.durationSec;
    if (abLoopA === null) {
      const pointA = Math.max(0, Math.min(dur - 8, Math.floor(elapsedSec)));
      setAbLoopA(pointA);
      setAbLoopB(null);
    } else if (abLoopB === null) {
      const candidateB = Math.floor(elapsedSec);
      const pointB =
        candidateB > abLoopA + 4
          ? Math.min(dur, candidateB)
          : Math.min(dur, abLoopA + 16);
      setAbLoopB(pointB);
      setElapsedSec(abLoopA);
    } else {
      setAbLoopA(null);
      setAbLoopB(null);
    }
  };

  const handleCycleSleep = () => {
    if (!enabledFeatures.has('sleep_timer')) return;
    setSleepTimer((s) => SLEEP_ORDER[(SLEEP_ORDER.indexOf(s) + 1) % SLEEP_ORDER.length]);
  };

  const handleToggleFavorite = () => {
    if (!enabledFeatures.has('favorites') || !activeTrack) return;
    setFavorites((prev) => {
      const next = new Set(prev);
      if (next.has(activeTrack.id)) next.delete(activeTrack.id);
      else next.add(activeTrack.id);
      return next;
    });
  };

  const handleToggleBacklight = () => {
    if (backlightOn) {
      setBacklightOn(false);
    } else {
      setBacklightOn(true);
      setUnblanking(true);
      window.setTimeout(() => setUnblanking(false), 260);
    }
  };

  const handleSwitchAction = (id: SwitchActionId) => {
    if (id === 'eq') handleCycleEq();
    else if (id === 'mseb') handleCycleMseb();
    else if (id === 'dac') handleCycleDac();
    else if (id === 'gain') handleToggleGain();
    else if (id === 'replaygain') handleCycleReplayGain();
    else if (id === 'balance') handleCycleBalance();
    else if (id === 'shuffle') handleToggleShuffle();
    else if (id === 'repeat') handleCycleRepeat();
    else if (id === 'ab') handleStepAbLoop();
    else if (id === 'speed') handleCycleSpeed();
    else if (id === 'sleep') handleCycleSleep();
    else if (id === 'lock') setTouchLocked((l) => !l);
    else if (id === 'output') handleCycleOutput();
    else if (id === 'visualizer') handleCycleVisualizerMode(1);
    else if (id === 'palette') handleCyclePalette();
    else if (id === 'led') setLedIndicatorsOn((v) => !v);
    else if (id === 'info') {
      setWpsShowInfo((v) => !v);
      setScreen('wps');
    } else if (id === 'blank') handleToggleBacklight();
    else if (id === 'favorite') handleToggleFavorite();
  };

  const handleNavigateScreen = (target: ScreenMode) => {
    setScreen(target);
    setSelectedRow(0);
  };

  const handlePrev = () => {
    if (screen === 'wps' || touchLocked) {
      const step = stepQueuePosition(queueOrder.length, queuePos, -1, repeat, false);
      setQueuePos(step.nextPos);
      setElapsedSec(0);
      setAbLoopA(null);
      setAbLoopB(null);
      return;
    }
    setSelectedRow((r) => Math.max(0, r - 1));
  };

  const handleNext = () => {
    if (screen === 'wps' || touchLocked) {
      const step = stepQueuePosition(queueOrder.length, queuePos, 1, repeat, false);
      setQueuePos(step.nextPos);
      setElapsedSec(0);
      setAbLoopA(null);
      setAbLoopB(null);
      if (playState === 'stopped') setPlayState('playing');
      return;
    }
    const maxRows =
      screen === 'menu'
        ? MENU_TARGETS.length
        : screen === 'quick' || screen === 'playback' || screen === 'system'
        ? 6
        : screen === 'favorites'
        ? Math.max(1, favorites.size)
        : DEMO_TRACKS.length;
    setSelectedRow((r) => Math.min(maxRows - 1, r + 1));
  };

  const handleHardwarePlayOrConfirm = () => {
    if (touchLocked) {
      setPlayState((s) => (s === 'playing' ? 'paused' : 'playing'));
      return;
    }
    if (screen === 'menu') {
      const target = MENU_TARGETS[selectedRow] ?? 'wps';
      handleNavigateScreen(target);
      return;
    }
    if (screen === 'quick') {
      const ids: SwitchActionId[] = ['eq', 'mseb', 'dac', 'gain', 'replaygain', 'balance'];
      if (ids[selectedRow]) handleSwitchAction(ids[selectedRow]);
      return;
    }
    if (screen === 'playback') {
      const ids: SwitchActionId[] = ['shuffle', 'repeat', 'ab', 'speed', 'sleep', 'lock'];
      if (ids[selectedRow]) handleSwitchAction(ids[selectedRow]);
      return;
    }
    if (screen === 'system') {
      const ids: SwitchActionId[] = ['output', 'visualizer', 'palette', 'led', 'info', 'blank'];
      if (ids[selectedRow]) handleSwitchAction(ids[selectedRow]);
      return;
    }
    setPlayState((s) => (s === 'playing' ? 'paused' : 'playing'));
  };

  const handleShortPower = () => {
    if (!backlightOn) {
      handleToggleBacklight();
      return;
    }
    handleNavigateScreen(screen === 'menu' ? 'wps' : 'menu');
  };

  const handleSelectTrackFromFiles = (trackIndex: number) => {
    const useShuffle = shuffle && enabledFeatures.has('shuffle_fy');
    setQueueOrder(createPlaybackQueue(DEMO_TRACKS.length, trackIndex, useShuffle, shuffleSeed));
    setQueuePos(useShuffle ? 0 : trackIndex);
    setElapsedSec(0);
    setAbLoopA(null);
    setAbLoopB(null);
    setPlayState('playing');
    setScreen('wps');
  };

  const handleSelectQueueSlot = (slotIdx: number) => {
    setQueuePos(slotIdx);
    setElapsedSec(0);
    setAbLoopA(null);
    setAbLoopB(null);
    setPlayState('playing');
    setScreen('wps');
  };

  const handleCopyPrompt = (content = generatedSpecMd) => {
    navigator.clipboard?.writeText(content);
    setCopiedPrompt(true);
    window.setTimeout(() => setCopiedPrompt(false), 1800);
  };

  const handleDownloadFile = (filename: string, content: string) => {
    const blob = new Blob([content], { type: 'text/plain;charset=utf-8' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = filename;
    a.click();
    URL.revokeObjectURL(url);
  };

  const remainMib = (budget.audioBufferRemainingBytes / (1024 * 1024)).toFixed(2);
  const featKb = (budget.featureOverheadBytes / 1024).toFixed(1);
  const audioFreePct = Math.round(
    (budget.audioBufferRemainingBytes / budget.audioBufferTotalBytes) * 100
  );
  const eqGains = EQ_PRESETS[eqPreset].gainsDb;
  const abLabel =
    abLoopA === null
      ? 'A–B Off'
      : abLoopB === null
      ? `A ${formatTimeMMSS(abLoopA)}`
      : `${formatTimeMMSS(abLoopA)}–${formatTimeMMSS(abLoopB)}`;

  return (
    <div
      className="min-h-screen overflow-x-clip bg-[#0B0C10] text-[#EEF1F7]"
      data-palette={activePreset.id}
      data-screen={screen}
      data-visualizer={wpsShowInfo ? 'path' : visualizerMode}
    >
      <input
        ref={fileInputRef}
        type="file"
        accept="audio/*"
        onChange={handleLoadAudioFile}
        className="hidden"
      />

      {/* Strict 3-Zone Lo-Fi Dark Studio Top Bar */}
      <header className="sticky top-0 z-30 border-b border-[#222634] bg-[#0B0C10]/95 backdrop-blur-sm">
        <div className="mx-auto flex h-[54px] max-w-[1380px] items-center justify-between gap-2 px-4 sm:gap-8 sm:px-10">
          <button
            type="button"
            onClick={() => setAppTab('prototype')}
            className="shrink-0 whitespace-nowrap text-[13px] font-bold tracking-tight text-[#EEF1F7] sm:text-[14px]"
          >
            TempoTec V1
          </button>

          <nav
            aria-label="Workspace views"
            className="flex h-full items-center gap-4 sm:gap-9"
          >
            {(
              [
                ['prototype', 'Studio'],
                ['spec', 'Audit & Spec'],
                ['export', 'Export'],
              ] as const
            ).map(([id, label]) => (
              <button
                key={id}
                type="button"
                onClick={() => setAppTab(id)}
                className={`relative flex h-full shrink-0 items-center whitespace-nowrap text-[12px] transition-colors sm:text-[13px] ${
                  appTab === id
                    ? 'font-bold text-[#EEF1F7]'
                    : 'font-normal text-[#848CA0] hover:text-[#EEF1F7]'
                }`}
              >
                <span>
                  {id === 'spec' ? (
                    <>
                      <span className="hidden sm:inline">Audit &amp; </span>Spec
                    </>
                  ) : (
                    label
                  )}
                </span>
                {appTab === id && (
                  <span
                    className="absolute inset-x-0 bottom-0 h-[2px]"
                    style={{ backgroundColor: accent.border }}
                  />
                )}
              </button>
            ))}
          </nav>

          <button
            type="button"
            onClick={() => handleCopyPrompt()}
            className="inline-flex shrink-0 items-center gap-1.5 whitespace-nowrap px-2.5 py-1.5 text-[11px] font-bold transition-opacity hover:opacity-90 sm:px-3.5"
            style={{
              backgroundColor: accent.solidBg,
              color: accent.solidText,
            }}
          >
            {copiedPrompt ? (
              <>
                <Check className="h-3.5 w-3.5" />
                <span>Copied</span>
              </>
            ) : (
              <>
                <Copy className="h-3.5 w-3.5" />
                <span>
                  Copy<span className="hidden sm:inline"> Spec</span>
                </span>
              </>
            )}
          </button>
        </div>
      </header>

      {/* ============================================================
          TAB 1: STUDIO — Deep Midnight Charcoal Hardware Bench
      ============================================================ */}
      {appTab === 'prototype' && (
        <main className="mx-auto grid min-h-[calc(100vh-54px)] max-w-[1380px] grid-cols-1 items-center gap-10 px-5 py-8 sm:px-10 lg:grid-cols-[minmax(400px,45%)_1fr] lg:gap-16 lg:py-10">
          {/* Left: Real Alpha-Cutout TempoTec Variations V1 floating in Midnight Studio */}
          <section className="relative flex flex-col items-center justify-center">
            <div
              aria-hidden="true"
              className="pointer-events-none absolute h-[480px] w-[420px] rounded-full blur-3xl transition-colors duration-300"
              style={{
                background: `radial-gradient(circle, ${accent.glow} 0%, rgba(11,12,16,0) 70%)`,
              }}
            />

            <V1HardwareDevice
              presetId={activePreset.id}
              screen={screen}
              cfg={parsedCfg}
              wps={parsedWps}
              sbs={parsedSbs}
              tracks={DEMO_TRACKS}
              queueOrder={queueOrder}
              queuePos={queuePos}
              selectedRow={selectedRow}
              elapsedSec={elapsedSec}
              playState={playState}
              batteryPct={84}
              volumePct={volumePct}
              backlightOn={backlightOn}
              backlightPwm={92}
              unblanking={unblanking}
              charging={false}
              ledIndicatorsOn={ledIndicatorsOn}
              shuffle={shuffle}
              repeat={repeat}
              eqPreset={eqPreset}
              msebPreset={msebPreset}
              dacFilter={dacFilter}
              gainMode={gainMode}
              replayGain={replayGain}
              balanceStep={balanceStep}
              outputMode={outputMode}
              playbackSpeed={playbackSpeed}
              abLoopA={abLoopA}
              abLoopB={abLoopB}
              touchLocked={touchLocked}
              sleepTimer={sleepTimer}
              favorites={favorites}
              enabledFeatures={enabledFeatures}
              visualizerMode={visualizerMode}
              wpsShowInfo={wpsShowInfo}
              libraryFilter={libraryFilter}
              audioEngine={audioEngineRef.current}
              liveAudioActive={audioSourceMode !== 'off'}
              onCycleVisualizerMode={handleCycleVisualizerMode}
              onToggleWpsInfo={() => setWpsShowInfo((v) => !v)}
              onSetLibraryFilter={setLibraryFilter}
              onShortPower={handleShortPower}
              onPlayPause={handleHardwarePlayOrConfirm}
              onPrev={handlePrev}
              onNext={handleNext}
              onVolUp={() => setVolumePct((v) => Math.min(100, v + 4))}
              onVolDown={() => setVolumePct((v) => Math.max(0, v - 4))}
              onNavigateScreen={handleNavigateScreen}
              onSelectTrackFromFiles={handleSelectTrackFromFiles}
              onSelectQueueSlot={handleSelectQueueSlot}
              onSwitchAction={handleSwitchAction}
              onScrubProgress={(ratio) =>
                setElapsedSec(Math.round(ratio * activeTrack.durationSec))
              }
              onOpenQueue={() => handleNavigateScreen('queue')}
              onOpenWps={() => handleNavigateScreen('wps')}
              onWakeScreen={handleToggleBacklight}
              zoomed={screenZoomed}
            />

            {/* Screen Index Tabs + Inspection Scale */}
            <div className="relative mt-6 flex flex-wrap items-center justify-center gap-x-4 gap-y-2 border-t border-[#222634] pt-3.5 sm:gap-5">
              {SCREENS.map((s) => {
                const isActive =
                  screen === s.id ||
                  ((screen === 'queue' || screen === 'favorites') && s.id === 'menu');
                return (
                  <button
                    key={s.id}
                    type="button"
                    onClick={() => handleNavigateScreen(s.id)}
                    className={`whitespace-nowrap pb-1 text-[12px] transition-colors ${
                      isActive
                        ? 'border-b-[2px] font-bold text-[#EEF1F7]'
                        : 'font-normal text-[#848CA0] hover:text-[#EEF1F7]'
                    }`}
                    style={isActive ? { borderColor: accent.border } : undefined}
                  >
                    {s.label}
                  </button>
                );
              })}

              <span className="hidden h-3 w-px bg-[#2A3042] sm:inline-block" />

              <button
                type="button"
                onClick={() => setScreenZoomed((z) => !z)}
                aria-pressed={screenZoomed}
                className="hidden whitespace-nowrap pb-1 text-[11px] font-normal text-[#848CA0] transition-colors hover:text-[#EEF1F7] sm:inline-flex"
              >
                {screenZoomed ? '1.2×' : '1×'}
              </button>
            </div>
            <p className="relative mt-2 text-center text-[11px] font-normal text-[#6C7488]">
              Swipe or tap stage for Spectrum / Tape Reel · Tap header for Path
            </p>
          </section>

          {/* Right: Unboxed Dark Hairline Hardware Console */}
          <section className="mx-auto w-full max-w-[560px] lg:mx-0">
            <div className="pb-5">
              <div className="text-[11px] font-normal text-[#848CA0]">
                Ingenic X1600 · ST7789 240×320 · 2× CS43131 · 64 MB
              </div>
              <h1 className="mt-2 text-[24px] font-bold leading-[1.2] tracking-tight text-[#EEF1F7] sm:text-[28px]">
                Variations V1 Light OS
              </h1>
              <p className="mt-2 text-[12.5px] font-normal leading-relaxed text-[#9DA5B8]">
                Zero-bitmap C99 firmware with a singular CJK/KR/VN pixel font, 20-band FFT, analog tape reel, Q15 MSEB, EQ, and CS43131 controls in {featKb} KB.
              </p>
            </div>

            {/* Active Track + Dark Hardware Transport Strip */}
            <div className="border-t border-[#222634] py-4">
              <div className="mb-3.5 flex items-baseline justify-between gap-4">
                <div className="min-w-0">
                  <div className="truncate text-[14px] font-bold text-[#EEF1F7]">
                    {loadedFileName ?? activeTrack.title}
                  </div>
                  <div className="mt-0.5 truncate text-[12px] font-normal text-[#848CA0]">
                    {loadedFileName
                      ? 'Local Audio · Live Web Audio FFT'
                      : activeTrack.artist}
                  </div>
                </div>
                <span className="shrink-0 text-[11px] font-normal tabular-nums text-[#848CA0]">
                  {activeTrack.format} · {activeTrack.sampleRate}
                </span>
              </div>

              <div className="grid grid-cols-6 gap-1.5">
                <button
                  type="button"
                  onClick={handlePrev}
                  aria-label="Previous"
                  className="flex h-9 items-center justify-center border border-[#262C3D] bg-[#11131A] text-[#EEF1F7] transition-colors hover:border-[#4A536D]"
                >
                  <SkipBack className="h-3.5 w-3.5" />
                </button>
                <button
                  type="button"
                  onClick={() =>
                    setPlayState((s) => (s === 'playing' ? 'paused' : 'playing'))
                  }
                  aria-label={playState === 'playing' ? 'Pause' : 'Play'}
                  className="flex h-9 items-center justify-center transition-opacity hover:opacity-90"
                  style={{
                    backgroundColor: accent.solidBg,
                    color: accent.solidText,
                  }}
                >
                  {playState === 'playing' ? (
                    <Pause className="h-3.5 w-3.5" />
                  ) : (
                    <Play className="h-3.5 w-3.5" />
                  )}
                </button>
                <button
                  type="button"
                  onClick={handleNext}
                  aria-label="Next"
                  className="flex h-9 items-center justify-center border border-[#262C3D] bg-[#11131A] text-[#EEF1F7] transition-colors hover:border-[#4A536D]"
                >
                  <SkipForward className="h-3.5 w-3.5" />
                </button>
                <button
                  type="button"
                  onClick={handleToggleShuffle}
                  disabled={!enabledFeatures.has('shuffle_fy')}
                  title="Fisher-Yates Shuffle"
                  className={`flex h-9 items-center justify-center gap-1 border text-[11px] transition-colors ${
                    !enabledFeatures.has('shuffle_fy')
                      ? 'cursor-not-allowed border-[#1B1F2C] bg-[#0E1017] text-[#4A5164]'
                      : shuffle
                      ? 'border-[#EEF1F7] bg-[#EEF1F7] font-bold text-[#0B0C10]'
                      : 'border-[#262C3D] bg-[#11131A] font-normal text-[#9DA5B8] hover:border-[#4A536D] hover:text-[#EEF1F7]'
                  }`}
                >
                  <Shuffle className="h-3 w-3" />
                  <span className="hidden sm:inline">SHF</span>
                </button>
                <button
                  type="button"
                  onClick={handleCycleRepeat}
                  disabled={!enabledFeatures.has('repeat_modes')}
                  title="Repeat Mode"
                  className={`flex h-9 items-center justify-center gap-1 border text-[11px] uppercase transition-colors ${
                    !enabledFeatures.has('repeat_modes')
                      ? 'cursor-not-allowed border-[#1B1F2C] bg-[#0E1017] text-[#4A5164]'
                      : repeat !== 'off'
                      ? 'border-[#EEF1F7] bg-[#EEF1F7] font-bold text-[#0B0C10]'
                      : 'border-[#262C3D] bg-[#11131A] font-normal text-[#9DA5B8] hover:border-[#4A536D] hover:text-[#EEF1F7]'
                  }`}
                >
                  {repeat === 'one' ? (
                    <Repeat1 className="h-3 w-3" />
                  ) : (
                    <Repeat className="h-3 w-3" />
                  )}
                  <span className="hidden sm:inline">{repeat}</span>
                </button>
                <button
                  type="button"
                  onClick={handleToggleFavorite}
                  disabled={!enabledFeatures.has('favorites')}
                  aria-label="Toggle favorite"
                  className={`flex h-9 items-center justify-center border transition-colors ${
                    !enabledFeatures.has('favorites')
                      ? 'cursor-not-allowed border-[#1B1F2C] bg-[#0E1017] text-[#4A5164]'
                      : isCurrentFav
                      ? 'border-[#FACC15] bg-[#1C1B12] text-[#FACC15]'
                      : 'border-[#262C3D] bg-[#11131A] text-[#9DA5B8] hover:border-[#4A536D] hover:text-[#EEF1F7]'
                  }`}
                >
                  <Star className={`h-3.5 w-3.5 ${isCurrentFav ? 'fill-current' : ''}`} />
                </button>
              </div>
            </div>

            {/* Unboxed Dark Hairline Parameter Ledger */}
            <div className="divide-y divide-[#222634] border-y border-[#222634]">
              {/* Row 1: Stage Visualizer (Spectrum / Tape Reel / Pure / Path) & Live Audio */}
              <div className="flex flex-wrap items-center justify-between gap-2.5 py-3">
                <span className="text-[11.5px] font-normal text-[#848CA0]">
                  Stage
                </span>
                <div className="flex flex-wrap items-center gap-2.5">
                  <div className="flex items-center gap-2.5">
                    {VISUALIZER_TABS.map((m) => {
                      const active = !wpsShowInfo && visualizerMode === m.id;
                      return (
                        <button
                          key={m.id}
                          type="button"
                          onClick={() => {
                            setVisualizerMode(m.id);
                            setWpsShowInfo(false);
                            if (screen !== 'wps') setScreen('wps');
                          }}
                          className={`whitespace-nowrap text-[11px] transition-colors ${
                            active
                              ? 'font-bold text-[#EEF1F7] underline decoration-[2px] underline-offset-4'
                              : 'font-normal text-[#848CA0] hover:text-[#EEF1F7]'
                          }`}
                          style={active ? { textDecorationColor: accent.border } : undefined}
                        >
                          {m.label}
                        </button>
                      );
                    })}
                    <button
                      type="button"
                      onClick={() => {
                        setWpsShowInfo((v) => !v);
                        if (screen !== 'wps') setScreen('wps');
                      }}
                      className={`whitespace-nowrap text-[11px] transition-colors ${
                        wpsShowInfo
                          ? 'font-bold underline decoration-[2px] underline-offset-4'
                          : 'font-normal text-[#848CA0] hover:text-[#EEF1F7]'
                      }`}
                      style={wpsShowInfo ? { color: accent.text } : undefined}
                    >
                      Path
                    </button>
                  </div>

                  <span className="h-3 w-px bg-[#2A3042]" />

                  <div className="flex items-center gap-1.5">
                    <button
                      type="button"
                      onClick={handleToggleLiveSynth}
                      className={`inline-flex items-center gap-1 whitespace-nowrap border px-2 py-0.5 text-[10.5px] transition-colors ${
                        audioSourceMode !== 'off'
                          ? 'border-[#EEF1F7] bg-[#EEF1F7] font-bold text-[#0B0C10]'
                          : 'border-[#2B3144] bg-[#11131A] font-normal text-[#CBD3E4] hover:border-[#4A536D] hover:text-[#EEF1F7]'
                      }`}
                    >
                      {audioSourceMode !== 'off' ? (
                        <Volume2 className="h-3 w-3" />
                      ) : (
                        <VolumeX className="h-3 w-3" />
                      )}
                      <span>{audioSourceMode === 'off' ? 'Sound' : 'Live FFT'}</span>
                    </button>
                    <button
                      type="button"
                      onClick={() => fileInputRef.current?.click()}
                      title="Analyze local audio file in real time"
                      className="inline-flex items-center gap-1 whitespace-nowrap border border-[#2B3144] bg-[#11131A] px-2 py-0.5 text-[10.5px] font-normal text-[#CBD3E4] transition-colors hover:border-[#4A536D] hover:text-[#EEF1F7]"
                    >
                      <Upload className="h-3 w-3" />
                      <span>File</span>
                    </button>
                  </div>
                </div>
              </div>

              {/* Row 2: Sound DSP (5-Band Q15 EQ + Lite Q15 MSEB + ReplayGain) */}
              <div className="flex flex-wrap items-center justify-between gap-2.5 py-3">
                <span className="text-[11.5px] font-normal text-[#848CA0]">
                  Sound DSP
                </span>
                <div className="flex flex-wrap items-center gap-3">
                  <button
                    type="button"
                    onClick={handleCycleEq}
                    className="flex items-center gap-2 text-[11px] font-bold text-[#EEF1F7] transition-colors hover:text-[#60A5FA]"
                  >
                    <span
                      aria-hidden="true"
                      className="flex h-3.5 items-end gap-[2px]"
                      style={{ color: accent.text }}
                    >
                      {eqGains.map((db, idx) => {
                        const pct = Math.max(22, Math.min(100, ((db + 4) / 8) * 100));
                        return (
                          <span
                            key={idx}
                            className="w-[2px] bg-current"
                            style={{ height: `${pct}%` }}
                          />
                        );
                      })}
                    </span>
                    <span>EQ {EQ_PRESETS[eqPreset].short}</span>
                  </button>

                  <span className="h-3 w-px bg-[#2A3042]" />

                  <button
                    type="button"
                    onClick={handleCycleMseb}
                    className="text-[11px] font-bold text-[#EEF1F7] transition-colors hover:text-[#60A5FA]"
                  >
                    MSEB {MSEB_PRESETS[msebPreset].short}
                  </button>

                  <span className="h-3 w-px bg-[#2A3042]" />

                  <button
                    type="button"
                    onClick={handleCycleReplayGain}
                    className="text-[11px] font-normal text-[#848CA0] transition-colors hover:text-[#EEF1F7]"
                  >
                    RG {replayGain.toUpperCase()}
                  </button>
                </div>
              </div>

              {/* Row 3: CS43131 Hardware (Filter + Gain + Output) */}
              <div className="flex flex-wrap items-center justify-between gap-2.5 py-3">
                <span className="text-[11.5px] font-normal text-[#848CA0]">
                  CS43131 &amp; Out
                </span>
                <div className="flex flex-wrap items-center gap-3">
                  <button
                    type="button"
                    onClick={handleCycleDac}
                    className="text-[11px] font-bold text-[#EEF1F7] transition-colors hover:text-[#60A5FA]"
                  >
                    {DAC_FILTERS[dacFilter].short}
                  </button>

                  <span className="h-3 w-px bg-[#2A3042]" />

                  <button
                    type="button"
                    onClick={handleToggleGain}
                    className="text-[11px] font-bold transition-colors hover:opacity-85"
                    style={{
                      color: gainMode === 'high' ? accent.text : '#EEF1F7',
                    }}
                  >
                    Gain {gainMode === 'high' ? 'High' : 'Low'}
                  </button>

                  <span className="h-3 w-px bg-[#2A3042]" />

                  <button
                    type="button"
                    onClick={handleCycleOutput}
                    className="text-[11px] font-bold transition-colors hover:opacity-85"
                    style={{
                      color: outputMode !== 'po35' ? accent.text : '#EEF1F7',
                    }}
                  >
                    {OUTPUT_MODES[outputMode].label}
                  </button>
                </div>
              </div>

              {/* Row 4: Playback Power Tools (A-B Loop + Speed + Pocket Lock) */}
              <div className="flex flex-wrap items-center justify-between gap-2.5 py-3">
                <span className="text-[11.5px] font-normal text-[#848CA0]">
                  Playback Tools
                </span>
                <div className="flex flex-wrap items-center gap-2">
                  <button
                    type="button"
                    onClick={handleStepAbLoop}
                    className={`border px-2 py-0.5 text-[10.5px] tabular-nums transition-colors ${
                      abLoopA !== null
                        ? 'border-[#EEF1F7] bg-[#EEF1F7] font-bold text-[#0B0C10]'
                        : 'border-[#2B3144] bg-[#11131A] font-normal text-[#CBD3E4] hover:border-[#4A536D]'
                    }`}
                  >
                    {abLabel}
                  </button>

                  <button
                    type="button"
                    onClick={handleCycleSpeed}
                    className={`border px-2 py-0.5 text-[10.5px] tabular-nums transition-colors ${
                      playbackSpeed !== 1
                        ? 'border-[#EEF1F7] bg-[#EEF1F7] font-bold text-[#0B0C10]'
                        : 'border-[#2B3144] bg-[#11131A] font-normal text-[#CBD3E4] hover:border-[#4A536D]'
                    }`}
                  >
                    {playbackSpeed}×
                  </button>

                  <button
                    type="button"
                    onClick={() => setTouchLocked((l) => !l)}
                    className={`inline-flex items-center gap-1 border px-2 py-0.5 text-[10.5px] transition-colors ${
                      touchLocked
                        ? 'border-[#FACC15] bg-[#FACC15] font-bold text-[#0B0C10]'
                        : 'border-[#2B3144] bg-[#11131A] font-normal text-[#CBD3E4] hover:border-[#4A536D]'
                    }`}
                  >
                    {touchLocked ? (
                      <Lock className="h-3 w-3" />
                    ) : (
                      <Unlock className="h-3 w-3" />
                    )}
                    <span>{touchLocked ? 'Locked' : 'Lock'}</span>
                  </button>
                </div>
              </div>

              {/* Row 5: Display Palette, Volume & Async Blank */}
              <div className="flex flex-wrap items-center justify-between gap-3 py-3">
                <div className="flex items-center gap-3.5">
                  {PALETTE_CHOICES.map((p) => {
                    const active = activePreset.id === p.id;
                    return (
                      <button
                        key={p.id}
                        type="button"
                        onClick={() => handleSelectPalette(p.id)}
                        className={`flex items-center gap-1.5 text-[11.5px] transition-colors ${
                          active
                            ? 'font-bold text-[#EEF1F7] underline decoration-[2px] underline-offset-4'
                            : 'font-normal text-[#848CA0] hover:text-[#EEF1F7]'
                        }`}
                        style={active ? { textDecorationColor: p.swatch } : undefined}
                      >
                        <span
                          className="h-2.5 w-2.5 border border-white/20"
                          style={{ backgroundColor: p.swatch }}
                        />
                        <span>{p.label}</span>
                      </button>
                    );
                  })}
                </div>

                <div className="flex items-center gap-3">
                  <div className="flex items-center gap-1">
                    <button
                      type="button"
                      onClick={() => setVolumePct((v) => Math.max(0, v - 4))}
                      aria-label="Decrease volume"
                      className="flex h-6 w-6 items-center justify-center border border-[#2B3144] bg-[#11131A] text-[#EEF1F7] hover:border-[#4A536D]"
                    >
                      <Minus className="h-3 w-3" />
                    </button>
                    <span className="w-11 text-center text-[11px] font-bold tabular-nums text-[#EEF1F7]">
                      {outputMode === 'lineout' ? '0 dB' : `${volumePct}%`}
                    </span>
                    <button
                      type="button"
                      onClick={() => setVolumePct((v) => Math.min(100, v + 4))}
                      aria-label="Increase volume"
                      className="flex h-6 w-6 items-center justify-center border border-[#2B3144] bg-[#11131A] text-[#EEF1F7] hover:border-[#4A536D]"
                    >
                      <Plus className="h-3 w-3" />
                    </button>
                  </div>

                  <span className="h-3 w-px bg-[#2A3042]" />

                  <button
                    type="button"
                    onClick={handleToggleBacklight}
                    className="text-[11px] font-bold hover:underline"
                    style={{ color: accent.text }}
                  >
                    {backlightOn ? 'Blank' : 'Wake'}
                  </button>
                </div>
              </div>
            </div>

            {/* 64 MB Memory & Lightness Ledger */}
            <div className="space-y-2.5 pt-4">
              <div className="flex h-[3px] w-full overflow-hidden bg-[#1A1E2B]">
                <div
                  style={{
                    width: `${Math.max(2, 100 - audioFreePct)}%`,
                    backgroundColor: accent.border,
                  }}
                />
                <div
                  className="bg-[#343C52]"
                  style={{ width: `${audioFreePct}%` }}
                />
              </div>
              <div className="flex flex-wrap items-center justify-between gap-3">
                <div className="flex flex-wrap items-center gap-4 text-[11px] tabular-nums">
                  <div>
                    <span className="font-bold" style={{ color: accent.text }}>
                      {featKb} KB
                    </span>{' '}
                    <span className="text-[#848CA0]">structs</span>
                  </div>
                  <div>
                    <span className="font-bold text-[#EEF1F7]">{remainMib} MiB</span>{' '}
                    <span className="text-[#848CA0]">audio free</span>
                  </div>
                  <div>
                    <span className="font-bold text-[#EEF1F7]">
                      ~{budget.estimatedPlayCpuPct}%
                    </span>{' '}
                    <span className="text-[#848CA0]">CPU</span>
                  </div>
                </div>

                <button
                  type="button"
                  onClick={() => setAppTab('spec')}
                  className="text-[11px] font-bold text-[#EEF1F7] underline underline-offset-4 transition-colors hover:opacity-80"
                  style={{ textDecorationColor: accent.border }}
                >
                  Audit vs HiBy &amp; Sonix →
                </button>
              </div>
            </div>
          </section>
        </main>
      )}

      {/* ============================================================
          TAB 2: AUDIT & SPEC (Parity vs Stock HiByOS & Sonix/Musix)
      ============================================================ */}
      {appTab === 'spec' && (
        <main className="mx-auto max-w-[960px] space-y-10 px-5 py-10 sm:px-8">
          <div className="flex flex-col justify-between gap-4 border-b border-[#222634] pb-6 sm:flex-row sm:items-end">
            <div className="max-w-lg">
              <h1 className="text-[24px] font-bold leading-tight tracking-tight text-[#EEF1F7] sm:text-[26px]">
                Feature Parity &amp; C99 Spec
              </h1>
              <p className="mt-2 text-[12.5px] font-normal leading-relaxed text-[#9DA5B8]">
                Side-by-side audit against Stock HiByOS and Sonix / Musix / Rockbox. Toggle C99 modules below to customize the firmware spec.
              </p>
            </div>

            <div className="flex shrink-0 flex-wrap gap-2 sm:flex-nowrap">
              {SPEC_PROFILE_PRESETS.map((profile) => (
                <button
                  key={profile.id}
                  type="button"
                  onClick={() => handleApplyProfile(profile)}
                  className="whitespace-nowrap border border-[#2B3144] bg-[#11131A] px-3 py-1.5 text-[11px] font-bold text-[#EEF1F7] transition-colors hover:border-[#EEF1F7] hover:bg-[#EEF1F7] hover:text-[#0B0C10]"
                >
                  {profile.id === 'reload'
                    ? 'Full Parity (~21 KB)'
                    : profile.id === 'audiophile'
                    ? 'Full + XFade'
                    : 'Bare Metal'}
                </button>
              ))}
            </div>
          </div>

          {/* 3-Metric Budget Strip */}
          <div className="grid grid-cols-3 divide-x divide-[#222634] border-b border-[#222634] pb-6">
            <div>
              <div className="text-[11px] font-normal text-[#848CA0]">
                Static UI Overhead
              </div>
              <div
                className="mt-1 text-[20px] font-bold tabular-nums"
                style={{ color: accent.text }}
              >
                {featKb} KB
              </div>
            </div>
            <div className="pl-5 sm:pl-8">
              <div className="text-[11px] font-normal text-[#848CA0]">
                Audio Buffer Free
              </div>
              <div className="mt-1 text-[20px] font-bold tabular-nums text-[#EEF1F7]">
                {remainMib} MiB
              </div>
            </div>
            <div className="pl-5 sm:pl-8">
              <div className="text-[11px] font-normal text-[#848CA0]">
                Est. FLAC / Idle CPU
              </div>
              <div className="mt-1 text-[20px] font-bold tabular-nums text-[#EEF1F7]">
                {budget.estimatedPlayCpuPct}% / {budget.estimatedIdleCpuPct}%
              </div>
            </div>
          </div>

          {/* Feature Parity & Lightness Audit Table */}
          <section>
            <div className="mb-3 flex items-baseline justify-between gap-4">
              <h2 className="text-[11.5px] font-bold uppercase tracking-wider text-[#9DA5B8]">
                Feature &amp; Efficiency Audit vs Stock HiByOS &amp; Sonix / Musix
              </h2>
              <span className="text-[11px] font-normal text-[#6C7488]">
                64 MB X1600 target
              </span>
            </div>

            <div className="overflow-x-auto border-y border-[#222634]">
              <table className="w-full min-w-[680px] border-collapse text-left text-[12px]">
                <thead>
                  <tr className="border-b border-[#222634] bg-[#11131A] text-[10.5px] uppercase tracking-wide text-[#848CA0]">
                    <th className="px-2 py-2.5 pr-4 font-bold">Capability</th>
                    <th
                      className="py-2.5 pr-4 font-bold"
                      style={{ color: accent.text }}
                    >
                      V1 Light C99
                    </th>
                    <th className="py-2.5 pr-4 font-bold">Stock HiByOS</th>
                    <th className="py-2.5 pr-4 font-bold">Sonix / Musix</th>
                    <th className="px-2 py-2.5 text-right font-bold">RAM</th>
                  </tr>
                </thead>
                <tbody className="divide-y divide-[#1A1E2B]">
                  {FEATURE_PARITY_AUDIT.map((row) => (
                    <tr key={row.capability} className="hover:bg-[#11131A]/70">
                      <td className="px-2 py-3 pr-4 font-bold text-[#EEF1F7]">
                        {row.capability}
                      </td>
                      <td className="py-3 pr-4 font-normal text-[#EEF1F7]">
                        {row.v1LightC}
                      </td>
                      <td className="py-3 pr-4 font-normal text-[#848CA0]">
                        {row.stockHiby}
                      </td>
                      <td className="py-3 pr-4 font-normal text-[#848CA0]">
                        {row.musixRockbox}
                      </td>
                      <td
                        className="whitespace-nowrap px-2 py-3 text-right font-bold tabular-nums"
                        style={{ color: accent.text }}
                      >
                        {row.ramCost}
                      </td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          </section>

          {/* Toggleable C99 Modules */}
          {(['playback', 'audio', 'ui', 'hardware'] as V1FeatureCategory[]).map(
            (cat) => {
              const items = V1_FEATURE_CATALOG.filter((f) => f.category === cat);
              return (
                <section key={cat}>
                  <h2 className="mb-3 text-[11.5px] font-bold uppercase tracking-wider text-[#9DA5B8]">
                    {CATEGORY_LABELS[cat]}
                  </h2>
                  <div className="divide-y divide-[#1C202E] border-y border-[#222634]">
                    {items.map((feat) => {
                      const checked = Boolean(
                        feat.locked || enabledFeatures.has(feat.id)
                      );
                      return (
                        <div
                          key={feat.id}
                          className="flex items-start justify-between gap-4 py-3.5"
                        >
                          <div className="flex items-start gap-3.5">
                            <button
                              type="button"
                              disabled={feat.locked}
                              onClick={() => handleToggleFeature(feat.id)}
                              aria-pressed={checked}
                              aria-label={`Toggle ${feat.name}`}
                              className={`mt-0.5 flex h-4 w-4 shrink-0 items-center justify-center border transition-colors ${
                                feat.locked
                                  ? 'cursor-not-allowed border-[#2A3042] bg-[#141722] text-[#6C7488]'
                                  : checked
                                  ? 'border-[#EEF1F7] bg-[#EEF1F7] text-[#0B0C10]'
                                  : 'border-[#3A4259] bg-transparent text-transparent hover:border-[#EEF1F7]'
                              }`}
                            >
                              {feat.locked ? (
                                <Lock className="h-2.5 w-2.5" />
                              ) : (
                                <Check className="h-3 w-3 stroke-[3]" />
                              )}
                            </button>
                            <div>
                              <div className="text-[13px] font-bold text-[#EEF1F7]">
                                {feat.name}
                              </div>
                              <p className="mt-1 text-[11.5px] font-normal leading-relaxed text-[#848CA0]">
                                {feat.summary}
                              </p>
                            </div>
                          </div>
                          <span className="shrink-0 whitespace-nowrap text-[11.5px] font-bold tabular-nums text-[#9DA5B8]">
                            {feat.ramBytes === 0
                              ? '0 B'
                              : feat.ramBytes >= 1024
                              ? `${(feat.ramBytes / 1024).toFixed(1)} KB`
                              : `${feat.ramBytes} B`}
                          </span>
                        </div>
                      );
                    })}
                  </div>
                </section>
              );
            }
          )}

          {/* Verified Hardware & Patches */}
          <section>
            <h2 className="mb-3 text-[11.5px] font-bold uppercase tracking-wider text-[#9DA5B8]">
              Verified V1 Hardware &amp; Patches (0001–0006)
            </h2>
            <div className="divide-y divide-[#1C202E] border-y border-[#222634]">
              {HARDWARE_SPECS.slice(0, 6).map((hw) => (
                <div
                  key={hw.subsystem}
                  className="flex flex-col justify-between gap-1 py-3 sm:flex-row sm:items-baseline"
                >
                  <span className="text-[11.5px] font-normal text-[#848CA0]">
                    {hw.subsystem}
                  </span>
                  <span className="text-[11.5px] font-bold text-[#EEF1F7]">
                    {hw.value}
                  </span>
                </div>
              ))}
              <div className="py-3 text-[11.5px] font-normal text-[#848CA0]">
                <span className="font-bold text-[#EEF1F7]">Patches: </span>
                {PATCH_RECORDS.map((p) => `${p.id} ${p.subsystem}`).join(' · ')}
              </div>
            </div>
          </section>
        </main>
      )}

      {/* ============================================================
          TAB 3: EXPORT (LLM Prompt & C99 Source)
      ============================================================ */}
      {appTab === 'export' && (
        <main className="mx-auto max-w-[960px] space-y-5 px-5 py-10 sm:px-8">
          <div className="flex flex-wrap items-center justify-between gap-4 border-b border-[#222634] pb-4">
            <div className="flex items-center gap-6">
              <button
                type="button"
                onClick={() => setExportTab('prompt')}
                className={`pb-1 text-[12px] transition-colors ${
                  exportTab === 'prompt'
                    ? 'border-b-[2px] font-bold text-[#EEF1F7]'
                    : 'font-normal text-[#848CA0] hover:text-[#EEF1F7]'
                }`}
                style={
                  exportTab === 'prompt' ? { borderColor: accent.border } : undefined
                }
              >
                TEMPOTEC_V1_LLM_SPEC.md
              </button>
              <button
                type="button"
                onClick={() => setExportTab('c')}
                className={`pb-1 text-[12px] transition-colors ${
                  exportTab === 'c'
                    ? 'border-b-[2px] font-bold text-[#EEF1F7]'
                    : 'font-normal text-[#848CA0] hover:text-[#EEF1F7]'
                }`}
                style={exportTab === 'c' ? { borderColor: accent.border } : undefined}
              >
                {activePreset.name.replace('-', '_')}_ui.c
              </button>
            </div>

            <div className="flex items-center gap-2">
              <button
                type="button"
                onClick={() =>
                  handleCopyPrompt(
                    exportTab === 'prompt' ? generatedSpecMd : generatedC
                  )
                }
                className="inline-flex items-center gap-1.5 px-3.5 py-1.5 text-[11px] font-bold transition-opacity hover:opacity-90"
                style={{
                  backgroundColor: accent.solidBg,
                  color: accent.solidText,
                }}
              >
                {copiedPrompt ? (
                  <Check className="h-3.5 w-3.5" />
                ) : (
                  <Copy className="h-3.5 w-3.5" />
                )}
                <span>{copiedPrompt ? 'Copied' : 'Copy'}</span>
              </button>
              <button
                type="button"
                onClick={() =>
                  handleDownloadFile(
                    exportTab === 'prompt'
                      ? 'TEMPOTEC_V1_LLM_SPEC.md'
                      : `${activePreset.name.replace('-', '_')}_ui.c`,
                    exportTab === 'prompt' ? generatedSpecMd : generatedC
                  )
                }
                className="inline-flex items-center gap-1.5 border border-[#2B3144] bg-[#11131A] px-3.5 py-1.5 text-[11px] font-bold text-[#EEF1F7] transition-colors hover:border-[#4A536D]"
              >
                <Download className="h-3.5 w-3.5" />
                <span>Download</span>
              </button>
            </div>
          </div>

          <pre className="max-h-[72vh] overflow-auto border border-[#222634] bg-[#07090E] p-5 text-[11.5px] leading-relaxed text-[#D8E0F0]">
            {exportTab === 'prompt' ? generatedSpecMd : generatedC}
          </pre>
        </main>
      )}
    </div>
  );
}

export default App;
