import React from 'react';
import {
  chooseSgm31324LedPattern,
  ParsedSkin,
  RockboxConfig,
} from '../engine/rockboxSkin';
import { TrackItem } from '../data/v1ReferenceData';
import {
  DacFilterId,
  EqPresetId,
  GainMode,
  MsebPresetId,
  OutputMode,
  PlaybackSpeed,
  ReplayGainMode,
  RepeatMode,
  SleepTimerMin,
  V1FeatureId,
} from '../engine/v1SpecEngine';
import { V1WebAudioEngine } from '../engine/audioSpectrum';
import {
  LibraryFilter,
  ScreenMode,
  SwitchActionId,
  V1CanvasScreen,
  VisualizerMode,
} from './V1CanvasScreen';

interface V1HardwareDeviceProps {
  presetId: 'reload' | 'velvet' | 'mono' | 'lite';
  screen: ScreenMode;
  cfg: RockboxConfig;
  wps: ParsedSkin;
  sbs: ParsedSkin;
  tracks: TrackItem[];
  queueOrder: number[];
  queuePos: number;
  selectedRow: number;
  elapsedSec: number;
  playState: 'playing' | 'paused' | 'stopped';
  batteryPct: number;
  volumePct: number;
  backlightOn: boolean;
  backlightPwm: number;
  unblanking: boolean;
  charging: boolean;
  ledIndicatorsOn: boolean;
  shuffle: boolean;
  repeat: RepeatMode;
  eqPreset: EqPresetId;
  msebPreset: MsebPresetId;
  dacFilter: DacFilterId;
  gainMode: GainMode;
  replayGain: ReplayGainMode;
  balanceStep: -2 | 0 | 2;
  outputMode: OutputMode;
  playbackSpeed: PlaybackSpeed;
  abLoopA: number | null;
  abLoopB: number | null;
  touchLocked: boolean;
  sleepTimer: SleepTimerMin;
  favorites: ReadonlySet<string>;
  enabledFeatures: ReadonlySet<V1FeatureId>;
  visualizerMode: VisualizerMode;
  wpsShowInfo: boolean;
  libraryFilter: LibraryFilter;
  audioEngine?: V1WebAudioEngine | null;
  liveAudioActive?: boolean;
  onCycleVisualizerMode: (dir?: 1 | -1) => void;
  onToggleWpsInfo: () => void;
  onSetLibraryFilter: (filter: LibraryFilter) => void;
  onShortPower: () => void;
  onPlayPause: () => void;
  onPrev: () => void;
  onNext: () => void;
  onVolUp: () => void;
  onVolDown: () => void;
  onNavigateScreen: (target: ScreenMode) => void;
  onSelectTrackFromFiles: (idx: number) => void;
  onSelectQueueSlot: (slotIdx: number) => void;
  onSwitchAction: (id: SwitchActionId) => void;
  onScrubProgress: (ratio: number) => void;
  onOpenQueue: () => void;
  onOpenWps: () => void;
  onWakeScreen?: () => void;
  zoomed?: boolean;
}

export const V1HardwareDevice: React.FC<V1HardwareDeviceProps> = ({
  presetId,
  screen,
  cfg,
  wps,
  sbs,
  tracks,
  queueOrder,
  queuePos,
  selectedRow,
  elapsedSec,
  playState,
  batteryPct,
  volumePct,
  backlightOn,
  backlightPwm,
  unblanking,
  charging,
  ledIndicatorsOn,
  shuffle,
  repeat,
  eqPreset,
  msebPreset,
  dacFilter,
  gainMode,
  replayGain,
  balanceStep,
  outputMode,
  playbackSpeed,
  abLoopA,
  abLoopB,
  touchLocked,
  sleepTimer,
  favorites,
  enabledFeatures,
  visualizerMode,
  wpsShowInfo,
  libraryFilter,
  audioEngine,
  liveAudioActive = false,
  onCycleVisualizerMode,
  onToggleWpsInfo,
  onSetLibraryFilter,
  onShortPower,
  onPlayPause,
  onPrev,
  onNext,
  onVolUp,
  onVolDown,
  onNavigateScreen,
  onSelectTrackFromFiles,
  onSelectQueueSlot,
  onSwitchAction,
  onScrubProgress,
  onOpenQueue,
  onOpenWps,
  onWakeScreen,
  zoomed = false,
}) => {
  const led = chooseSgm31324LedPattern(charging, playState, ledIndicatorsOn);

  const ledCoreStyle: React.CSSProperties =
    led.patternCode === 8
      ? {
          backgroundColor: '#34D399',
          boxShadow: '0 0 12px 3px rgba(16, 185, 129, 0.82)',
        }
      : led.patternCode === 6
      ? {
          backgroundColor: '#F87171',
          boxShadow: '0 0 12px 3px rgba(239, 68, 68, 0.82)',
        }
      : led.patternCode === 4
      ? {
          backgroundColor: '#FBBF24',
          boxShadow: '0 0 12px 3px rgba(245, 158, 11, 0.76)',
        }
      : {
          backgroundColor: '#17191F',
          boxShadow: 'none',
        };

  return (
    <div
      className={`group/device relative select-none transition-[width] duration-200 ${
        zoomed ? 'w-[292px] sm:w-[356px]' : 'w-[268px] sm:w-[310px]'
      }`}
      style={{ aspectRatio: '356 / 704' }}
    >
      {/* True alpha-masked real TempoTec V1 hardware cutout floating cleanly on deep dark charcoal */}
      <div className="relative h-full w-full overflow-hidden drop-shadow-[0_28px_52px_rgba(0,0,0,0.78)]">
        <img
          src="/assets/v1-hardware-cutout.png"
          alt="TempoTec Variations V1 digital audio player"
          draggable={false}
          referrerPolicy="no-referrer"
          className="pointer-events-none absolute max-w-none"
          style={{
            width: '224.7191%',
            height: '113.6364%',
            left: '-62.3596%',
            top: '-6.8182%',
          }}
        />

        {/* Flush ST7789 240x320 LCD screen overlay */}
        <div
          className="absolute overflow-hidden bg-black"
          style={{
            left: '16.011%',
            top: '6.960%',
            width: '67.978%',
            height: '46.023%',
          }}
        >
          <V1CanvasScreen
            presetId={presetId}
            screen={screen}
            cfg={cfg}
            wps={wps}
            sbs={sbs}
            tracks={tracks}
            queueOrder={queueOrder}
            queuePos={queuePos}
            selectedRow={selectedRow}
            elapsedSec={elapsedSec}
            playState={playState}
            batteryPct={batteryPct}
            volumePct={volumePct}
            backlightOn={backlightOn}
            backlightPwm={backlightPwm}
            unblanking={unblanking}
            charging={charging}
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
            audioEngine={audioEngine}
            liveAudioActive={liveAudioActive}
            fillContainer
            onCycleVisualizerMode={onCycleVisualizerMode}
            onToggleWpsInfo={onToggleWpsInfo}
            onSetLibraryFilter={onSetLibraryFilter}
            onNavigateScreen={onNavigateScreen}
            onSelectTrackFromFiles={onSelectTrackFromFiles}
            onSelectQueueSlot={onSelectQueueSlot}
            onSwitchAction={onSwitchAction}
            onScrubProgress={onScrubProgress}
            onOpenQueue={onOpenQueue}
            onOpenWps={onOpenWps}
            onPlayPause={onPlayPause}
            onPrev={onPrev}
            onNext={onNext}
            onWakeScreen={onWakeScreen}
          />
        </div>

        {/* Dynamic SGM31324 bottom-left vertical RGB LED slit */}
        <div
          title={`SGM31324 LED: ${led.label}`}
          aria-label={`SGM31324 LED: ${led.label}`}
          className="pointer-events-none absolute flex items-center justify-center"
          style={{
            left: '8.708%',
            top: '85.227%',
            width: '15.449%',
            height: '9.375%',
            background:
              'radial-gradient(ellipse at center, #030405 56%, rgba(3,4,5,0.88) 74%, transparent 100%)',
          }}
        >
          <span
            className={`block h-[42%] w-[10%] rounded-full transition-all duration-200 ${
              led.patternCode === 6 ? 'animate-pulse' : ''
            }`}
            style={ledCoreStyle}
          />
        </div>
      </div>

      {/* Physical Left Buttons: Vol+ / Vol- */}
      <button
        type="button"
        onClick={onVolUp}
        aria-label="Volume Up"
        title="Volume +"
        className="group/btn absolute cursor-pointer rounded-l-sm transition-colors hover:bg-white/10"
        style={{ left: '-1.5%', top: '16.5%', width: '6.5%', height: '9.6%' }}
      >
        <span className="pointer-events-none absolute right-full top-1/2 mr-2.5 hidden -translate-y-1/2 whitespace-nowrap text-[10px] font-bold tracking-wide text-[#7E869A] opacity-0 transition-opacity group-hover/btn:text-[#EEF1F7] group-hover/device:opacity-100 sm:block">
          VOL +
        </span>
      </button>
      <button
        type="button"
        onClick={onVolDown}
        aria-label="Volume Down"
        title="Volume −"
        className="group/btn absolute cursor-pointer rounded-l-sm transition-colors hover:bg-white/10"
        style={{ left: '-1.5%', top: '27.7%', width: '6.5%', height: '9.6%' }}
      >
        <span className="pointer-events-none absolute right-full top-1/2 mr-2.5 hidden -translate-y-1/2 whitespace-nowrap text-[10px] font-bold tracking-wide text-[#7E869A] opacity-0 transition-opacity group-hover/btn:text-[#EEF1F7] group-hover/device:opacity-100 sm:block">
          VOL −
        </span>
      </button>

      {/* Physical Right Buttons: Power / Prev / Play-Pause / Next */}
      <button
        type="button"
        onClick={onShortPower}
        aria-label="Power / Switch Screen"
        title="Power / Menu"
        className="group/btn absolute cursor-pointer rounded-r-sm transition-colors hover:bg-white/10"
        style={{ left: '95.0%', top: '16.5%', width: '6.5%', height: '9.6%' }}
      >
        <span className="pointer-events-none absolute left-full top-1/2 ml-2.5 hidden -translate-y-1/2 whitespace-nowrap text-[10px] font-bold tracking-wide text-[#7E869A] opacity-0 transition-opacity group-hover/btn:text-[#EEF1F7] group-hover/device:opacity-100 sm:block">
          MENU
        </span>
      </button>
      <button
        type="button"
        onClick={onPrev}
        aria-label="Previous Track"
        title="Previous"
        className="group/btn absolute cursor-pointer rounded-r-sm transition-colors hover:bg-white/10"
        style={{ left: '95.0%', top: '27.7%', width: '6.5%', height: '9.6%' }}
      >
        <span className="pointer-events-none absolute left-full top-1/2 ml-2.5 hidden -translate-y-1/2 whitespace-nowrap text-[10px] font-bold tracking-wide text-[#7E869A] opacity-0 transition-opacity group-hover/btn:text-[#EEF1F7] group-hover/device:opacity-100 sm:block">
          PREV
        </span>
      </button>
      <button
        type="button"
        onClick={onPlayPause}
        aria-label="Play / Pause"
        title="Play / Pause"
        className="group/btn absolute cursor-pointer rounded-r-sm transition-colors hover:bg-white/10"
        style={{ left: '95.0%', top: '38.9%', width: '6.5%', height: '9.6%' }}
      >
        <span className="pointer-events-none absolute left-full top-1/2 ml-2.5 hidden -translate-y-1/2 whitespace-nowrap text-[10px] font-bold tracking-wide text-[#7E869A] opacity-0 transition-opacity group-hover/btn:text-[#EEF1F7] group-hover/device:opacity-100 sm:block">
          PLAY
        </span>
      </button>
      <button
        type="button"
        onClick={onNext}
        aria-label="Next Track"
        title="Next"
        className="group/btn absolute cursor-pointer rounded-r-sm transition-colors hover:bg-white/10"
        style={{ left: '95.0%', top: '50.1%', width: '6.5%', height: '9.6%' }}
      >
        <span className="pointer-events-none absolute left-full top-1/2 ml-2.5 hidden -translate-y-1/2 whitespace-nowrap text-[10px] font-bold tracking-wide text-[#7E869A] opacity-0 transition-opacity group-hover/btn:text-[#EEF1F7] group-hover/device:opacity-100 sm:block">
          NEXT
        </span>
      </button>
    </div>
  );
};
