import { useEffect, useState } from 'react';
import {
  Bookmark,
  Disc3,
  Gauge,
  ListMusic,
  Moon,
  Play,
  Repeat,
  SlidersHorizontal,
  Subtitles,
  Trash2,
} from 'lucide-react';
import {
  BEAT_JUMP_DELTAS,
  formatAbRange,
  formatDurationMs,
  formatLrcTimestamp,
  formatPracticeSpeed,
  formatReplayGainLabel,
  formatSleepRemaining,
  NOW_PLAYING_VIEWS,
  PRACTICE_SPEED_PRESETS,
  REPLAYGAIN_MODES,
  SLEEP_TIMER_PRESETS,
  SMART_PLAYLIST_KINDS,
  type SimStatus,
} from '../utils/workbench';

interface V1PlaybackDeckProps {
  status: SimStatus | null;
  onStatusUpdate: (st: SimStatus) => Promise<void>;
  onError: (msg: string) => void;
}

export function V1PlaybackDeck({
  status,
  onStatusUpdate,
  onError,
}: V1PlaybackDeckProps) {
  const [autoEqProfiles, setAutoEqProfiles] = useState<string[]>([]);
  const [busyTag, setBusyTag] = useState<string | null>(null);

  useEffect(() => {
    let cancelled = false;
    const loadProfiles = async () => {
      try {
        const resp = await fetch('/api/sim/autoeq-profiles', { cache: 'no-store' });
        if (!resp.ok || cancelled) return;
        const data = (await resp.json()) as { profiles?: string[] };
        if (!cancelled && Array.isArray(data.profiles)) {
          setAutoEqProfiles(data.profiles);
        }
      } catch {
        // ignore transient poll errors
      }
    };
    void loadProfiles();
    return () => {
      cancelled = true;
    };
  }, [status?.autoeq_count]);

  const postSim = async (
    url: string,
    body: Record<string, unknown>,
    errLabel: string,
    tag?: string,
  ) => {
    if (tag) setBusyTag(tag);
    try {
      const resp = await fetch(url, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(body),
      });
      if (!resp.ok) {
        const data = (await resp.json().catch(() => ({}))) as { error?: string };
        onError(data.error || errLabel);
        return;
      }
      const st = (await resp.json()) as SimStatus;
      await onStatusUpdate(st);
    } catch {
      onError(errLabel);
    } finally {
      if (tag) setBusyTag((cur) => (cur === tag ? null : cur));
    }
  };

  const smartCounts = status?.smart_counts ?? [0, 0, 0];
  const smartKind = status?.smart_kind ?? 0;
  const smartTracks = status?.smart_tracks ?? [];
  const abAMs = status?.ab_a_ms ?? -1;
  const abBMs = status?.ab_b_ms ?? -1;
  const abActive = abAMs >= 0 && abBMs > abAMs;

  const speedPct = status?.speed_pct === 75 || status?.speed_pct === 125 ? status.speed_pct : 100;
  const tempoActive = Boolean(status?.tempo_active) || speedPct !== 100;

  const sleepMode = status?.sleep_mode ?? 0;
  const sleepRemSec = status?.sleep_rem_sec ?? 0;
  const sleepFading = status?.sleep_fading ?? 0;

  const nowView = status?.now_view ?? 0;
  const lyricsSynced = Boolean(status?.lyrics_synced);
  const lyricsActive = status?.lyrics_active ?? -1;
  const lyricsList = status?.lyrics_list ?? [];

  const bookmarks = status?.bookmarks_list ?? [];
  const rgMode = status?.rg_mode ?? 0;
  const autoEqOn = Boolean(status?.autoeq_on);
  const autoEqName = status?.autoeq_name || '';
  const cueActive = Boolean(status?.cue_active);
  const cueTracks = status?.cue_tracks ?? 0;
  const cueCursor = status?.cue_cursor ?? 0;
  const cueAlbum = status?.cue_album || '';

  return (
    <div data-testid="v1-playback-deck" className="divide-y divide-[#151D2B]">
      {/* 1. Smart Dynamic Playlists */}
      <section aria-label="Smart Dynamic Playlists" className="pb-3 space-y-2">
        <div className="flex items-center justify-between gap-2">
          <span className="inline-flex items-center gap-1.5 text-[11px] font-bold uppercase tracking-[0.07em] text-white">
            <ListMusic className="w-3.5 h-3.5 text-[#FFD400]" aria-hidden="true" />
            <span>Smart Playlists</span>
          </span>
          <span className="font-code tabular-nums text-[10px] text-[#64748B]">
            Auto-indexed microSD
          </span>
        </div>

        <div className="space-y-1">
          {SMART_PLAYLIST_KINDS.map((sp) => {
            const count = smartCounts[sp.id] ?? 0;
            const isActive = status?.screen === 'smart' && smartKind === sp.id;
            return (
              <div
                key={sp.id}
                data-testid={`smart-pl-row-${sp.id}`}
                className={`flex items-center justify-between gap-2 px-2 py-1.5 rounded border transition-colors ${
                  isActive
                    ? 'border-[#FFD400] bg-[#171203]'
                    : 'border-[#1A2233] bg-[#070A10]'
                }`}
              >
                <div className="min-w-0 flex-1 flex items-center gap-2">
                  <span className="text-[11px] font-semibold text-[#F1F5F9] truncate">
                    {sp.label}
                  </span>
                  <span
                    data-testid={`smart-pl-count-${sp.id}`}
                    className="font-code tabular-nums text-[10px] text-[#94A3B8] shrink-0"
                  >
                    {count} {count === 1 ? 'track' : 'tracks'}
                  </span>
                </div>
                <div className="flex items-center gap-1 shrink-0">
                  <button
                    type="button"
                    data-testid={`smart-pl-open-${sp.id}`}
                    disabled={busyTag !== null}
                    onClick={() =>
                      void postSim(
                        '/api/sim/playback-tools',
                        { smartOpen: sp.id },
                        'Failed to open smart playlist.',
                        `smart-open-${sp.id}`,
                      )
                    }
                    className="h-6 px-2 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#38BDF8]/70 text-[#CBD5E1] hover:text-white font-code text-[10px] whitespace-nowrap"
                  >
                    Browse
                  </button>
                  <button
                    type="button"
                    data-testid={`smart-pl-play-${sp.id}`}
                    disabled={busyTag !== null || count === 0}
                    onClick={() =>
                      void postSim(
                        '/api/sim/playback-tools',
                        { smartPlay: sp.id },
                        'Failed to play smart playlist.',
                        `smart-play-${sp.id}`,
                      )
                    }
                    className="inline-flex items-center gap-1 h-6 px-2 rounded border border-[#FFD400]/75 bg-[#1B1503] hover:bg-[#271E04] disabled:opacity-45 text-[#FFD400] font-code text-[10px] font-bold whitespace-nowrap"
                  >
                    <Play className="w-2.5 h-2.5 fill-current" aria-hidden="true" />
                    <span>Play</span>
                  </button>
                </div>
              </div>
            );
          })}
        </div>

        {status?.screen === 'smart' && smartTracks.length > 0 && (
          <div
            data-testid="smart-pl-preview"
            className="max-h-20 overflow-y-auto rounded border border-[#151D2B] bg-[#04060A] divide-y divide-[#111827] font-code text-[10px]"
          >
            {smartTracks.slice(0, 6).map((t, idx) => (
              <div key={`${t.title}-${idx}`} className="flex items-center justify-between gap-2 px-2 py-1">
                <span className="text-[#E2E8F0] truncate">
                  {idx + 1}. {t.title}
                </span>
                <span className="text-[#64748B] tabular-nums shrink-0">{t.plays}×</span>
              </div>
            ))}
          </div>
        )}
      </section>

      {/* 2. A-B Loop & Beat-Jump Markers */}
      <section aria-label="A-B Loop and Beat-Jump" className="py-3 space-y-2">
        <div className="flex items-center justify-between gap-2">
          <span className="inline-flex items-center gap-1.5 text-[11px] font-bold uppercase tracking-[0.07em] text-white">
            <Repeat className="w-3.5 h-3.5 text-[#FFD400]" aria-hidden="true" />
            <span>A-B Loop &amp; Beat-Jump</span>
          </span>
          <span
            data-testid="ab-loop-readout"
            className={`font-code tabular-nums text-[10px] font-semibold ${
              abActive ? 'text-[#FFD400]' : abAMs >= 0 ? 'text-[#38BDF8]' : 'text-[#64748B]'
            }`}
          >
            {formatAbRange(abAMs, abBMs)}
          </span>
        </div>

        <div className="grid grid-cols-3 gap-1">
          <button
            type="button"
            data-testid="ab-set-a-btn"
            aria-pressed={abAMs >= 0}
            onClick={() =>
              void postSim('/api/sim/playback-tools', { abAction: 'set_a' }, 'Set A point failed.')
            }
            className={`h-7 rounded border font-code text-[10px] font-bold transition-colors whitespace-nowrap ${
              abAMs >= 0
                ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:border-[#FFD400]/65 hover:text-white'
            }`}
          >
            Set A
          </button>
          <button
            type="button"
            data-testid="ab-set-b-btn"
            aria-pressed={abActive}
            onClick={() =>
              void postSim('/api/sim/playback-tools', { abAction: 'set_b' }, 'Set B point failed.')
            }
            className={`h-7 rounded border font-code text-[10px] font-bold transition-colors whitespace-nowrap ${
              abActive
                ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:border-[#FFD400]/65 hover:text-white'
            }`}
          >
            Set B
          </button>
          <button
            type="button"
            data-testid="ab-clear-btn"
            disabled={abAMs < 0 && abBMs < 0}
            onClick={() =>
              void postSim('/api/sim/playback-tools', { abAction: 'clear' }, 'Clear A-B failed.')
            }
            className="h-7 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#FF4D5E]/65 hover:text-[#FF4D5E] disabled:opacity-40 font-code text-[10px] font-semibold text-[#94A3B8] transition-colors whitespace-nowrap"
          >
            Clear
          </button>
        </div>

        <div role="group" aria-label="Beat jump seek controls" className="grid grid-cols-4 gap-1">
          {BEAT_JUMP_DELTAS.map((d) => (
            <button
              key={d.ms}
              type="button"
              data-testid={`beat-jump-${d.ms}`}
              onClick={() =>
                void postSim('/api/sim/playback-tools', { beatJumpMs: d.ms }, 'Beat-jump failed.')
              }
              className="h-6 rounded border border-[#1C2537] bg-[#05080F] hover:border-[#38BDF8]/70 hover:text-[#38BDF8] font-code tabular-nums text-[10px] font-semibold text-[#CBD5E1] transition-colors whitespace-nowrap"
            >
              {d.label}
            </button>
          ))}
        </div>
      </section>

      {/* 3. Practice Speed (WSOLA) & Sleep Fade-Out */}
      <section aria-label="Practice Speed and Sleep Timer" className="py-3 space-y-2.5">
        <div className="space-y-1.5">
          <div className="flex items-center justify-between gap-2 text-[10px]">
            <span className="inline-flex items-center gap-1.5 text-[11px] font-bold uppercase tracking-[0.07em] text-white">
              <Gauge className="w-3.5 h-3.5 text-[#FFD400]" aria-hidden="true" />
              <span>Practice Speed</span>
            </span>
            <span
              data-testid="practice-speed-status"
              className={`font-code tabular-nums ${tempoActive ? 'text-[#FFD400] font-semibold' : 'text-[#64748B]'}`}
            >
              {formatPracticeSpeed(speedPct)} · {tempoActive ? 'WSOLA Locked' : 'Bit-Exact'}
            </span>
          </div>
          <div role="group" aria-label="Pitch-locked playback speed" className="grid grid-cols-3 gap-1">
            {PRACTICE_SPEED_PRESETS.map((sp) => (
              <button
                key={sp.pct}
                type="button"
                data-testid={`practice-speed-${sp.pct}`}
                aria-pressed={speedPct === sp.pct}
                title={sp.desc}
                onClick={() =>
                  void postSim('/api/sim/audio-tools', { speedPct: sp.pct }, 'Practice speed update failed.')
                }
                className={`h-7 rounded border font-code tabular-nums text-[10px] font-semibold transition-colors whitespace-nowrap ${
                  speedPct === sp.pct
                    ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                    : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:text-white'
                }`}
              >
                {sp.label}
              </button>
            ))}
          </div>
        </div>

        <div className="space-y-1.5">
          <div className="flex items-center justify-between gap-2 text-[10px]">
            <span className="inline-flex items-center gap-1.5 text-[11px] font-bold uppercase tracking-[0.07em] text-white">
              <Moon className="w-3.5 h-3.5 text-[#38BDF8]" aria-hidden="true" />
              <span>Sleep Fade-Out</span>
            </span>
            <span
              data-testid="sleep-timer-readout"
              className={`font-code tabular-nums font-semibold ${
                sleepFading
                  ? 'text-[#FBBF24]'
                  : sleepMode !== 0
                    ? 'text-[#38BDF8]'
                    : 'text-[#64748B]'
              }`}
            >
              {formatSleepRemaining(sleepMode, sleepRemSec, sleepFading)}
            </span>
          </div>
          <div role="group" aria-label="Sleep timer preset" className="grid grid-cols-5 gap-1">
            {SLEEP_TIMER_PRESETS.map((sl) => (
              <button
                key={sl.mode}
                type="button"
                data-testid={`sleep-mode-${sl.mode}`}
                aria-pressed={sleepMode === sl.mode}
                title={sl.desc}
                onClick={() =>
                  void postSim('/api/sim/playback-tools', { sleepMode: sl.mode }, 'Sleep timer update failed.')
                }
                className={`h-7 rounded border font-code tabular-nums text-[10px] font-semibold transition-colors whitespace-nowrap ${
                  sleepMode === sl.mode
                    ? 'border-[#38BDF8] bg-[#071826] text-[#38BDF8]'
                    : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:text-white'
                }`}
              >
                {sl.label}
              </button>
            ))}
          </div>
        </div>
      </section>

      {/* 4. LRC Time-Synced Lyrics & Karaoke Scrubber */}
      <section aria-label="Time-Synced Lyrics Scrubber" className="py-3 space-y-2">
        <div className="flex items-center justify-between gap-2">
          <span className="inline-flex items-center gap-1.5 text-[11px] font-bold uppercase tracking-[0.07em] text-white">
            <Subtitles className="w-3.5 h-3.5 text-[#FFD400]" aria-hidden="true" />
            <span>LRC Lyrics Scrubber</span>
          </span>
          <span
            data-testid="lyrics-sync-badge"
            className={`font-code tabular-nums text-[10px] ${
              lyricsSynced ? 'text-[#34D399]' : 'text-[#64748B]'
            }`}
          >
            {lyricsList.length > 0
              ? `${lyricsList.length} lines · ${lyricsSynced ? 'Synced' : 'Plain'}`
              : 'No .lrc loaded'}
          </span>
        </div>

        {/* Now Playing LCD Stage Switcher */}
        <div role="group" aria-label="Now Playing LCD view" className="grid grid-cols-4 gap-1">
          {NOW_PLAYING_VIEWS.map((v) => (
            <button
              key={v.id}
              type="button"
              data-testid={`now-view-${v.id}`}
              aria-pressed={nowView === v.id}
              onClick={() =>
                void postSim('/api/sim/playback-tools', { nowView: v.id }, 'Now Playing view switch failed.')
              }
              className={`h-6 rounded border font-code text-[10px] font-semibold transition-colors whitespace-nowrap ${
                nowView === v.id
                  ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                  : 'border-[#1C2537] bg-[#06090F] text-[#94A3B8] hover:text-white'
              }`}
            >
              {v.label}
            </button>
          ))}
        </div>

        {lyricsList.length === 0 ? (
          <div className="px-2.5 py-2 rounded border border-[#151D2B] bg-[#05070B] font-code text-[10px] text-[#64748B]">
            Start a track with a matching .lrc sidecar (e.g., via Smart Playlists above) to scrub lyrics.
          </div>
        ) : (
          <div
            data-testid="lyrics-scrubber-list"
            className="max-h-32 overflow-y-auto rounded border border-[#151D2B] bg-[#05070B] divide-y divide-[#111827]"
          >
            {lyricsList.map((ln) => {
              const isCurrent = ln.idx === lyricsActive;
              return (
                <button
                  key={ln.idx}
                  type="button"
                  data-testid={`lyric-line-${ln.idx}`}
                  onClick={() =>
                    void postSim(
                      '/api/sim/playback-tools',
                      { lyricsJumpIdx: ln.idx },
                      'Lyric seek failed.',
                    )
                  }
                  className={`w-full flex items-center gap-2 px-2 py-1.5 text-left transition-colors ${
                    isCurrent
                      ? 'bg-[#1F1803] text-[#FFD400] font-semibold'
                      : 'hover:bg-[#0C121E] text-[#CBD5E1]'
                  }`}
                >
                  <span className="font-code tabular-nums text-[9px] text-[#38BDF8] shrink-0">
                    {formatLrcTimestamp(ln.ms)}
                  </span>
                  <span className="text-[11px] truncate">{ln.text}</span>
                </button>
              );
            })}
          </div>
        )}
      </section>

      {/* 5. Folder Bookmarks */}
      <section aria-label="Folder Bookmarks" data-testid="bookmarks-section" className="py-3 space-y-2">
        <div className="flex items-center justify-between gap-2">
          <span className="inline-flex items-center gap-1.5 text-[11px] font-bold uppercase tracking-[0.07em] text-white">
            <Bookmark className="w-3.5 h-3.5 text-[#38BDF8]" aria-hidden="true" />
            <span>Folder Bookmarks ({bookmarks.length})</span>
          </span>
          <button
            type="button"
            data-testid="bookmark-save-btn"
            onClick={() =>
              void postSim('/api/sim/audio-tools', { bookmarkAction: 'save' }, 'Save bookmark failed.')
            }
            className="h-6 px-2 rounded border border-[#FFD400]/70 bg-[#1B1503] hover:bg-[#271E04] text-[#FFD400] font-code text-[10px] font-bold whitespace-nowrap"
          >
            Save Current
          </button>
        </div>

        {bookmarks.length === 0 ? (
          <div className="px-2.5 py-2 rounded border border-[#151D2B] bg-[#05070B] font-code text-[10px] text-[#64748B]">
            No folder bookmarks saved yet.
          </div>
        ) : (
          <div className="max-h-24 overflow-y-auto rounded border border-[#151D2B] bg-[#05070B] divide-y divide-[#111827]">
            {bookmarks.map((bm) => {
              const folderName = bm.folder.split('/').filter(Boolean).pop() || 'Root';
              return (
                <div
                  key={`${bm.folder}-${bm.index}`}
                  data-testid={`bookmark-row-${bm.index}`}
                  className="flex items-center justify-between gap-1.5 px-2 py-1.5 font-code text-[10px]"
                >
                  <div className="min-w-0 flex-1">
                    <div className="text-[#F1F5F9] truncate font-semibold">
                      {bm.label || bm.track}
                    </div>
                    <div className="text-[9px] text-[#64748B] tabular-nums truncate">
                      {folderName} · {formatDurationMs(bm.pos_ms)}
                    </div>
                  </div>
                  <button
                    type="button"
                    data-testid={`bookmark-jump-${bm.index}`}
                    aria-label={`Resume ${bm.label || bm.track}`}
                    onClick={() =>
                      void postSim(
                        '/api/sim/audio-tools',
                        { bookmarkAction: 'jump', bookmarkIdx: bm.index },
                        'Bookmark resume failed.',
                      )
                    }
                    className="inline-flex items-center gap-0.5 h-6 px-1.5 rounded border border-[#38BDF8]/65 bg-[#071422] hover:bg-[#0B1E33] text-[#38BDF8] font-bold shrink-0"
                  >
                    <Play className="w-2.5 h-2.5 fill-current" aria-hidden="true" />
                    <span>Jump</span>
                  </button>
                  <button
                    type="button"
                    data-testid={`bookmark-clear-${bm.index}`}
                    aria-label={`Clear bookmark for ${folderName}`}
                    onClick={() =>
                      void postSim(
                        '/api/sim/audio-tools',
                        { bookmarkAction: 'clear', bookmarkIdx: bm.index },
                        'Clear bookmark failed.',
                      )
                    }
                    className="inline-flex items-center justify-center h-6 w-6 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#FF4D5E]/70 text-[#94A3B8] hover:text-[#FF4D5E] shrink-0"
                  >
                    <Trash2 className="w-3 h-3" aria-hidden="true" />
                  </button>
                </div>
              );
            })}
          </div>
        )}
      </section>

      {/* 6. DSP: ReplayGain, Parametric AutoEQ & Gapless CUE */}
      <section aria-label="DSP and CUE Sheets" className="pt-3 space-y-2.5">
        <div className="flex items-center justify-between gap-2">
          <span className="inline-flex items-center gap-1.5 text-[11px] font-bold uppercase tracking-[0.07em] text-white">
            <SlidersHorizontal className="w-3.5 h-3.5 text-[#FFD400]" aria-hidden="true" />
            <span>DSP · AutoEQ · CUE</span>
          </span>
          <span className="font-code text-[10px] text-[#94A3B8]">
            RG {formatReplayGainLabel(rgMode)}
          </span>
        </div>

        <div role="group" aria-label="ReplayGain mode" className="grid grid-cols-3 gap-1">
          {REPLAYGAIN_MODES.map((m) => (
            <button
              key={m.id}
              type="button"
              data-testid={`rg-mode-${m.label.toLowerCase()}`}
              aria-pressed={rgMode === m.id}
              onClick={() =>
                void postSim('/api/sim/audio-tools', { rgMode: m.id }, 'ReplayGain update failed.')
              }
              className={`h-6 rounded border font-code text-[10px] font-semibold whitespace-nowrap ${
                rgMode === m.id
                  ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                  : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:text-white'
              }`}
            >
              RG {m.label}
            </button>
          ))}
        </div>

        <div className="space-y-1">
          <div className="flex items-center justify-between text-[10px]">
            <span className="text-[#94A3B8]">AutoEQ (/card/AutoEQ)</span>
            <span
              data-testid="autoeq-active-label"
              className={`font-code ${autoEqOn ? 'text-[#34D399]' : 'text-[#64748B]'}`}
            >
              {autoEqOn && autoEqName ? autoEqName : 'Bypass'}
            </span>
          </div>
          <div className="flex flex-wrap gap-1">
            <button
              type="button"
              data-testid="autoeq-bypass-btn"
              aria-pressed={!autoEqOn}
              onClick={() =>
                void postSim('/api/sim/audio-tools', { applyAutoEq: -1 }, 'AutoEQ bypass failed.')
              }
              className={`h-6 px-2 rounded border font-code text-[10px] font-semibold ${
                !autoEqOn
                  ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                  : 'border-[#1C2537] bg-[#06090F] text-[#94A3B8] hover:text-white'
              }`}
            >
              Bypass
            </button>
            {autoEqProfiles.map((name, idx) => (
              <button
                key={name}
                type="button"
                data-testid={`autoeq-profile-${idx}`}
                aria-pressed={autoEqOn && autoEqName === name}
                onClick={() =>
                  void postSim('/api/sim/audio-tools', { applyAutoEq: idx }, 'AutoEQ apply failed.')
                }
                className={`h-6 px-2 rounded border font-code text-[10px] font-semibold ${
                  autoEqOn && autoEqName === name
                    ? 'border-[#34D399] bg-[#051B14] text-[#34D399]'
                    : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:text-white'
                }`}
              >
                {name}
              </button>
            ))}
          </div>
        </div>

        <div className="space-y-1.5">
          <div className="flex items-center justify-between text-[10px]">
            <span className="inline-flex items-center gap-1 text-[#94A3B8]">
              <Disc3 className="w-3 h-3 text-[#38BDF8]" aria-hidden="true" />
              <span>Gapless .CUE Album Split</span>
            </span>
            <span data-testid="cue-status-badge" className="font-code tabular-nums text-[#38BDF8]">
              {cueActive ? `${cueTracks} ch` : 'Ready'}
            </span>
          </div>
          <div className="flex items-center gap-1">
            <button
              type="button"
              data-testid="cue-open-btn"
              onClick={() =>
                void postSim('/api/sim/audio-tools', { openCue: true }, 'Open CUE failed.')
              }
              className="flex-1 h-7 rounded border border-[#38BDF8]/65 bg-[#071422] hover:bg-[#0B1E33] text-[#38BDF8] font-code text-[10px] font-bold whitespace-nowrap"
            >
              Open .CUE
            </button>
            {[0, 1, 2].map((ch) => (
              <button
                key={ch}
                type="button"
                data-testid={`cue-track-${ch}`}
                onClick={() =>
                  void postSim(
                    '/api/sim/audio-tools',
                    { openCue: true, playCueTrack: ch },
                    'CUE chapter jump failed.',
                  )
                }
                className={`h-7 px-2 rounded border font-code text-[10px] font-semibold whitespace-nowrap ${
                  cueActive && cueCursor === ch
                    ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                    : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:text-white'
                }`}
              >
                Ch {ch + 1}
              </button>
            ))}
          </div>
          {cueAlbum && (
            <p className="font-code text-[10px] text-[#64748B] truncate">{cueAlbum}</p>
          )}
        </div>
      </section>
    </div>
  );
}
