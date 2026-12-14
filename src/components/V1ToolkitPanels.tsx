import { useEffect, useState } from 'react';
import {
  Activity,
  Disc3,
  FileCode2,
  KeyRound,
  Keyboard,
  Network,
  Radio,
  RefreshCw,
  Upload,
  Zap,
} from 'lucide-react';
import {
  filterIrPresets,
  formatBytes,
  formatIrCarrierSummary,
  formatReplayGainLabel,
  formatSigGenSummary,
  formatTotpCode,
  IR_CATEGORY_OPTIONS,
  IR_REMOTE_PRESETS,
  IR_SWEEP_SCOPES,
  REPLAYGAIN_MODES,
  SIGGEN_FREQS,
  SIGGEN_LEVELS,
  SIGGEN_ROUTES,
  SIGGEN_WAVES,
  VAULT_ACCOUNTS,
  type IrCategoryId,
  type SimStatus,
} from '../utils/workbench';

export type ToolkitPanelId =
  | 'ir'
  | 'siggen'
  | 'vault'
  | 'usbnet'
  | 'hex'
  | 'audio'
  | 'badusb'
  | 'modem';

interface V1ToolkitPanelsProps {
  status: SimStatus | null;
  onStatusUpdate: (st: SimStatus) => Promise<void>;
  onError: (msg: string) => void;
}

const SAMPLE_FLIPPER_IR = `Filetype: IR signals file
Version: 1
#
name: Lab_Monitor_Power
type: parsed
protocol: NEC
address: 04 00 00 00
command: 08 00 00 00
`;

export function V1ToolkitPanels({
  status,
  onStatusUpdate,
  onError,
}: V1ToolkitPanelsProps) {
  const [selectedPanel, setSelectedPanel] = useState<ToolkitPanelId>('ir');
  const [irQuery, setIrQuery] = useState<string>('');
  const [autoEqProfiles, setAutoEqProfiles] = useState<string[]>([]);
  const [dropFolder, setDropFolder] = useState<'' | 'ir' | 'AutoEQ' | 'ducky-examples'>('ir');
  const [dropFilename, setDropFilename] = useState<string>('custom_tv.ir');
  const [dropContent, setDropContent] = useState<string>(SAMPLE_FLIPPER_IR);
  const [dropNotice, setDropNotice] = useState<{ ok: boolean; text: string } | null>(null);
  const [dropBusy, setDropBusy] = useState<boolean>(false);
  const [activeAction, setActiveAction] = useState<'ir-blast' | 'ir-sweep' | 'siggen-burst' | null>(null);

  // Sync the active sub-panel when the user navigates on the V1 LCD itself
  useEffect(() => {
    const scr = status?.screen;
    if (scr === 'ir') setSelectedPanel('ir');
    else if (scr === 'siggen') setSelectedPanel('siggen');
    else if (scr === 'vault') setSelectedPanel('vault');
    else if (scr === 'usbnet') setSelectedPanel('usbnet');
    else if (scr === 'hex') setSelectedPanel('hex');
    else if (scr === 'cue' || scr === 'autoeq') setSelectedPanel('audio');
    else if (scr === 'badusb') setSelectedPanel('badusb');
    else if (scr === 'modem') setSelectedPanel('modem');
  }, [status?.screen]);

  const fetchAutoEqProfiles = async () => {
    try {
      const resp = await fetch('/api/sim/autoeq-profiles', { cache: 'no-store' });
      if (!resp.ok) return;
      const data = (await resp.json()) as { profiles?: string[] };
      if (Array.isArray(data.profiles)) setAutoEqProfiles(data.profiles);
    } catch {
      // ignore transient poll errors
    }
  };

  useEffect(() => {
    void fetchAutoEqProfiles();
  }, [status?.autoeq_count, status?.usbnet_drops]);

  const postSim = async (
    url: string,
    body: Record<string, unknown>,
    errLabel: string,
    busyTag?: 'ir-blast' | 'ir-sweep' | 'siggen-burst',
  ) => {
    if (busyTag) setActiveAction(busyTag);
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
      if (busyTag) setActiveAction((cur) => (cur === busyTag ? null : cur));
    }
  };

  const openTool = async (
    tool: 'badusb' | 'modem' | 'ir' | 'siggen' | 'vault' | 'usbnet' | 'hex' | 'autoeq' | 'cue',
    panel: ToolkitPanelId,
  ) => {
    setSelectedPanel(panel);
    await postSim('/api/sim/tool', { tool }, 'Failed to open V1 hardware tool screen.');
  };

  const handleDropSubmit = async (e: React.FormEvent) => {
    e.preventDefault();
    const trimmedName = dropFilename.trim();
    if (!trimmedName || !dropContent.trim()) {
      setDropNotice({ ok: false, text: 'Enter both filename and file content.' });
      return;
    }
    setDropBusy(true);
    setDropNotice(null);
    try {
      const resp = await fetch('/api/sim/drop', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          folder: dropFolder,
          filename: trimmedName,
          content: dropContent,
        }),
      });
      const data = (await resp.json()) as {
        savedPath?: string;
        bytes?: number;
        status?: SimStatus;
        error?: string;
      };
      if (!resp.ok) {
        setDropNotice({ ok: false, text: data.error || 'Drop rejected.' });
        return;
      }
      setDropNotice({
        ok: true,
        text: `Saved /card/${data.savedPath} (${data.bytes ?? 0} B)`,
      });
      if (data.status) {
        await onStatusUpdate(data.status);
      }
      if (dropFolder === 'ir') {
        await postSim('/api/sim/ir', { reload: true }, 'Failed to reload custom .ir library.');
      } else if (dropFolder === 'AutoEQ') {
        void fetchAutoEqProfiles();
      }
    } catch {
      setDropNotice({ ok: false, text: 'Network error dropping file.' });
    } finally {
      setDropBusy(false);
    }
  };

  const irCat: IrCategoryId = status?.ir_cat === 1 ? 1 : status?.ir_cat === 2 ? 2 : 0;
  const irPresetIdx = status?.ir_preset ?? 0;
  const irRate = status?.ir_rate === 96000 ? 96000 : 48000;
  const irTxCount = status?.ir_tx_count ?? 0;
  const irLastFrames = status?.ir_last_frames ?? 0;
  const irCustomCount = status?.ir_custom_count ?? 0;
  const irTotalCount = status?.ir_total_count ?? IR_REMOTE_PRESETS.length;
  const activeIrPreset = IR_REMOTE_PRESETS[irPresetIdx] ?? IR_REMOTE_PRESETS[0];
  const filteredIrPresets = filterIrPresets(irCat, irQuery);
  const irSelectOptions =
    irPresetIdx < IR_REMOTE_PRESETS.length &&
    !filteredIrPresets.some((p) => p.index === activeIrPreset.index)
      ? [activeIrPreset, ...filteredIrPresets]
      : filteredIrPresets;

  const sigWave = status?.sig_wave ?? 0;
  const sigFreq = status?.sig_freq ?? 1000;
  const sigRoute =
    status?.sig_invert === 1 || status?.sig_invert === 2 || status?.sig_invert === 3
      ? status.sig_invert
      : 0;
  const sigLevel = status?.sig_level ?? 1;
  const sigTxCount = status?.sig_tx_count ?? 0;

  const vaultIdx = status?.vault_idx ?? 0;
  const vaultQr = Boolean(status?.vault_qr);
  const vaultCode = status?.vault_code ?? 0;
  const vaultRem = status?.vault_rem ?? 30;
  const vaultLabel = status?.vault_label || VAULT_ACCOUNTS[vaultIdx]?.label || 'GitHub Ops';

  const usbnetActive = Boolean(status?.usbnet_active);
  const usbnetHttp = Boolean(status?.usbnet_http);
  const usbnetDrops = status?.usbnet_drops ?? 0;
  const usbnetDiag = status?.usbnet_diag || 'Idle (run check)';

  const hexIdx = status?.hex_idx ?? 0;
  const hexCount = status?.hex_count ?? 0;
  const hexOffset = status?.hex_offset ?? 0;
  const hexSize = status?.hex_size ?? 0;
  const hexName = status?.hex_name || '(none)';
  const hexSha = status?.hex_sha256 || '';

  const rgMode = status?.rg_mode ?? 0;
  const autoEqOn = Boolean(status?.autoeq_on);
  const autoEqName = status?.autoeq_name || '';
  const cueActive = Boolean(status?.cue_active);
  const cueTracks = status?.cue_tracks ?? 0;
  const cueCursor = status?.cue_cursor ?? 0;
  const cueAlbum = status?.cue_album || '';

  const toolButtons: Array<{
    id: ToolkitPanelId;
    tool: 'ir' | 'siggen' | 'vault' | 'usbnet' | 'hex' | 'cue' | 'badusb' | 'modem';
    label: string;
    hotkey?: string;
    testId: string;
    lcdActive: boolean;
    icon: typeof Zap;
  }> = [
    {
      id: 'ir',
      tool: 'ir',
      label: 'IR Blaster',
      hotkey: '1',
      testId: 'tool-open-ir',
      lcdActive: status?.screen === 'ir',
      icon: Zap,
    },
    {
      id: 'siggen',
      tool: 'siggen',
      label: 'SigGen',
      hotkey: '2',
      testId: 'tool-open-siggen',
      lcdActive: status?.screen === 'siggen',
      icon: Activity,
    },
    {
      id: 'vault',
      tool: 'vault',
      label: '2FA Vault',
      hotkey: '3',
      testId: 'tool-open-vault',
      lcdActive: status?.screen === 'vault',
      icon: KeyRound,
    },
    {
      id: 'usbnet',
      tool: 'usbnet',
      label: 'USB Net',
      hotkey: '4',
      testId: 'tool-open-usbnet',
      lcdActive: status?.screen === 'usbnet',
      icon: Network,
    },
    {
      id: 'hex',
      tool: 'hex',
      label: 'Hex / SHA',
      hotkey: '5',
      testId: 'tool-open-hex',
      lcdActive: status?.screen === 'hex',
      icon: FileCode2,
    },
    {
      id: 'audio',
      tool: 'cue',
      label: 'Audio Lab',
      hotkey: '6',
      testId: 'tool-open-audio',
      lcdActive: status?.screen === 'cue' || status?.screen === 'autoeq',
      icon: Disc3,
    },
    {
      id: 'badusb',
      tool: 'badusb',
      label: 'BadUSB',
      testId: 'tool-open-badusb',
      lcdActive: status?.screen === 'badusb',
      icon: Keyboard,
    },
    {
      id: 'modem',
      tool: 'modem',
      label: 'Modem',
      testId: 'tool-open-modem',
      lcdActive: status?.screen === 'modem',
      icon: Radio,
    },
  ];

  return (
    <div className="space-y-2.5">
      <div className="flex items-center justify-between text-[11px]">
        <span className="font-semibold text-[#CBD5E1]">Device Tools (LCD)</span>
        <span className="font-code text-[10px] text-[#64748B]">
          Keys 1–6 · instant open
        </span>
      </div>

      {/* Compact 2x4 Hardware Tool Selector Grid */}
      <div className="grid grid-cols-4 gap-1">
        {toolButtons.map((btn) => {
          const Icon = btn.icon;
          const highlighted = btn.lcdActive || selectedPanel === btn.id;
          return (
            <button
              key={btn.id}
              type="button"
              data-testid={btn.testId}
              aria-pressed={highlighted}
              title={btn.hotkey ? `${btn.label} (Key ${btn.hotkey})` : btn.label}
              onClick={() => void openTool(btn.tool, btn.id)}
              className={`relative flex items-center justify-center gap-1 h-7 px-1 rounded border text-[10px] font-semibold transition-colors duration-100 whitespace-nowrap ${
                btn.lcdActive
                  ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400] shadow-[0_0_10px_rgba(255,212,0,0.28)]'
                  : selectedPanel === btn.id
                    ? 'border-[#FFD400]/55 bg-[#121006] text-[#FDE68A]'
                    : 'border-[#1C2537] bg-[#070A10] text-[#CBD5E1] hover:border-[#FFD400]/55 hover:text-white'
              }`}
            >
              <Icon className="w-3 h-3 shrink-0" aria-hidden="true" />
              <span className="truncate">{btn.label}</span>
              {btn.hotkey && (
                <span
                  aria-hidden="true"
                  className="hidden sm:inline font-code text-[8px] text-[#64748B] ml-0.5"
                >
                  {btn.hotkey}
                </span>
              )}
            </button>
          );
        })}
      </div>

      {/* 1. Audio-to-IR Blaster + TV-B-Gone Power Sweep + Custom /card/ir/*.ir */}
      {selectedPanel === 'ir' && (
        <div
          data-testid="ir-blaster-card"
          className={`p-3 rounded-lg border space-y-2 transition-all ${
            status?.screen === 'ir' || irTxCount > 0
              ? 'bg-[#090803] border-[#FFD400]/55'
              : 'bg-[#070A10] border-[#1A2233]'
          }`}
        >
          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] font-bold uppercase tracking-[0.06em] text-white">
              Audio-to-IR · 3.5mm
            </span>
            <span
              data-testid="ir-tx-badge"
              className={`font-code text-[10px] font-semibold ${
                irTxCount > 0 ? 'text-[#FFD400]' : 'text-[#94A3B8]'
              }`}
            >
              {irTxCount > 0
                ? `TX #${irTxCount} · ${irLastFrames} fr`
                : `${activeIrPreset.audioKhz} kHz L/-R`}
            </span>
          </div>

          <div
            data-testid="ir-carrier-summary"
            className="font-code text-[10px] text-[#94A3B8]"
          >
            {formatIrCarrierSummary(irPresetIdx, irRate)}
          </div>

          {/* TV / Projector Category Filter + Brand/Hex Search */}
          <div className="flex items-center gap-1.5">
            <div
              role="group"
              aria-label="IR preset library category"
              className="grid grid-cols-3 gap-1 shrink-0"
            >
              {IR_CATEGORY_OPTIONS.map((opt) => (
                <button
                  key={opt.id}
                  type="button"
                  data-testid={`ir-cat-${opt.label.toLowerCase()}`}
                  aria-pressed={irCat === opt.id}
                  onClick={() =>
                    void postSim('/api/sim/ir', { open: true, category: opt.id }, 'IR category failed.')
                  }
                  className={`h-6 px-1.5 rounded border font-code text-[10px] font-semibold transition-colors ${
                    irCat === opt.id
                      ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                      : 'border-[#1C2537] bg-[#06090F] text-[#94A3B8] hover:text-white'
                  }`}
                >
                  {opt.label} {opt.count}
                </button>
              ))}
            </div>
            <input
              type="text"
              aria-label="Filter IR brand or hex code"
              data-testid="ir-filter-input"
              value={irQuery}
              onChange={(e) => setIrQuery(e.target.value)}
              placeholder="Brand / hex…"
              className="flex-1 min-w-0 h-6 px-2 rounded border border-[#1C2537] bg-[#05070B] font-code text-[10px] text-[#F1F5F9] placeholder-[#475569] focus:outline-none focus:border-[#FFD400]/75"
            />
          </div>

          <div className="flex items-center gap-1.5">
            <select
              aria-label="IR remote command preset"
              data-testid="ir-preset-select"
              value={irPresetIdx < IR_REMOTE_PRESETS.length ? irPresetIdx : 0}
              onChange={(e) =>
                void postSim(
                  '/api/sim/ir',
                  { open: true, preset: Number(e.target.value) },
                  'IR preset failed.',
                )
              }
              className="flex-1 min-w-0 h-7 px-2 rounded border border-[#1C2537] bg-[#05070B] font-code text-[10px] text-[#F1F5F9] focus:outline-none focus:border-[#FFD400]/75"
            >
              {irSelectOptions.map((p) => (
                <option key={p.index} value={p.index}>
                  {p.name} ({p.protocol} {p.code})
                </option>
              ))}
            </select>
            <div
              role="group"
              aria-label="IR carrier PCM rate"
              className="flex items-center gap-1 shrink-0"
            >
              {([48000, 96000] as const).map((r) => (
                <button
                  key={r}
                  type="button"
                  data-testid={`ir-rate-${r / 1000}`}
                  aria-pressed={irRate === r}
                  onClick={() =>
                    void postSim('/api/sim/ir', { open: true, rate: r }, 'IR rate failed.')
                  }
                  className={`h-7 px-1.5 rounded border font-code text-[10px] font-semibold transition-colors ${
                    irRate === r
                      ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                      : 'border-[#1C2537] bg-[#06090F] text-[#94A3B8] hover:text-white'
                  }`}
                >
                  {r / 1000}k
                </button>
              ))}
            </div>
          </div>

          <div className="flex items-center justify-between text-[10px] font-code text-[#64748B]">
            <span data-testid="ir-hex-readout">
              HEX 0x{activeIrPreset.code.replace(':', ':0x')} · {activeIrPreset.brand}
            </span>
            <span data-testid="ir-custom-count-badge" className="text-[#38BDF8]">
              +{irCustomCount} /card/ir ({irTotalCount} total)
            </span>
          </div>

          <div className="grid grid-cols-2 gap-1.5">
            <button
              type="button"
              data-testid="ir-blast-btn"
              disabled={activeAction !== null}
              onClick={() =>
                void postSim(
                  '/api/sim/ir',
                  { open: true, preset: irPresetIdx, rate: irRate, blast: true },
                  'IR blast failed.',
                  'ir-blast',
                )
              }
              className="h-7 rounded border border-[#FFD400]/70 bg-[#1B1503] hover:bg-[#271E04] hover:border-[#FFD400] disabled:opacity-60 text-[#FFD400] text-[10px] font-bold tracking-wide transition-colors"
            >
              {activeAction === 'ir-blast'
                ? 'Blasting…'
                : `Blast ${activeIrPreset.audioKhz}k Burst`}
            </button>
            <button
              type="button"
              data-testid="ir-sweep-btn"
              disabled={activeAction !== null}
              onClick={() =>
                void postSim(
                  '/api/sim/ir',
                  { open: true, sweep: true, sweepCategory: irCat },
                  'IR power sweep failed.',
                  'ir-sweep',
                )
              }
              className="h-7 rounded border border-[#38BDF8]/65 bg-[#071422] hover:bg-[#0B1E33] hover:border-[#38BDF8] disabled:opacity-60 text-[#38BDF8] text-[10px] font-bold tracking-wide transition-colors"
            >
              {activeAction === 'ir-sweep' ? 'Sweeping…' : 'Power Sweep (TV-B-Gone)'}
            </button>
          </div>

          {/* 1-Click TV-B-Gone Scope Strip */}
          <div
            role="group"
            aria-label="Quick TV-B-Gone power sweep scope"
            className="grid grid-cols-3 gap-1"
          >
            {IR_SWEEP_SCOPES.map((sc) => (
              <button
                key={sc.id}
                type="button"
                data-testid={`ir-sweep-scope-${sc.label.toLowerCase()}`}
                disabled={activeAction !== null}
                onClick={() =>
                  void postSim(
                    '/api/sim/ir',
                    { open: true, category: sc.id, sweep: true, sweepCategory: sc.id },
                    'IR power sweep failed.',
                    'ir-sweep',
                  )
                }
                className="h-6 rounded border border-[#1C2537] bg-[#05080F] hover:border-[#38BDF8]/65 hover:text-[#38BDF8] disabled:opacity-50 font-code text-[10px] text-[#94A3B8] transition-colors whitespace-nowrap"
              >
                Sweep {sc.label} ({sc.count})
              </button>
            ))}
          </div>

          <div className="flex items-center justify-between gap-2 pt-0.5">
            <button
              type="button"
              data-testid="ir-reload-custom-btn"
              onClick={() =>
                void postSim('/api/sim/ir', { open: true, reload: true }, 'Failed to scan /card/ir.')
              }
              className="inline-flex items-center gap-1 px-2 py-1 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#FFD400]/60 text-[10px] font-code text-[#CBD5E1] hover:text-white"
            >
              <RefreshCw className="w-3 h-3" aria-hidden="true" />
              <span>Scan /card/ir/*.ir</span>
            </button>
            {irCustomCount > 0 && (
              <button
                type="button"
                data-testid="ir-select-first-custom-btn"
                onClick={() =>
                  void postSim(
                    '/api/sim/ir',
                    { open: true, preset: IR_REMOTE_PRESETS.length },
                    'Failed to select custom .ir code.',
                  )
                }
                className="px-2 py-1 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#38BDF8]/60 text-[10px] font-code text-[#38BDF8]"
              >
                Use .ir #1
              </button>
            )}
          </div>
        </div>
      )}

      {/* 2. Audio Lab Signal & Sweep Generator */}
      {selectedPanel === 'siggen' && (
        <div
          data-testid="siggen-card"
          className="p-3 rounded-lg border bg-[#070A10] border-[#1A2233] space-y-2"
        >
          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] font-bold uppercase tracking-[0.06em] text-white">
              SigGen · Dual CS43131
            </span>
            <span data-testid="siggen-tx-badge" className="font-code text-[10px] text-[#FFD400]">
              {sigTxCount > 0 ? `Emitted #${sigTxCount}` : '48 kHz PCM'}
            </span>
          </div>

          <div data-testid="siggen-summary" className="font-code text-[10px] text-[#94A3B8]">
            {formatSigGenSummary(sigWave, sigFreq, status?.sig_invert, sigLevel)}
          </div>

          <div role="group" aria-label="Signal generator waveform" className="grid grid-cols-4 gap-1">
            {SIGGEN_WAVES.map((w) => (
              <button
                key={w.id}
                type="button"
                data-testid={`siggen-wave-${w.id}`}
                aria-pressed={sigWave === w.id}
                onClick={() =>
                  void postSim('/api/sim/siggen', { open: true, wave: w.id }, 'SigGen wave failed.')
                }
                className={`h-6 rounded border font-code text-[10px] font-semibold transition-colors ${
                  sigWave === w.id
                    ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                    : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:text-white'
                }`}
              >
                {w.label}
              </button>
            ))}
          </div>

          <div role="group" aria-label="Signal generator frequency" className="grid grid-cols-5 gap-1">
            {SIGGEN_FREQS.map((hz) => (
              <button
                key={hz}
                type="button"
                data-testid={`siggen-freq-${hz}`}
                disabled={sigWave === 2 || sigWave === 3}
                aria-pressed={sigFreq === hz && sigWave < 2}
                onClick={() =>
                  void postSim('/api/sim/siggen', { open: true, freq: hz }, 'SigGen freq failed.')
                }
                className={`h-6 rounded border font-code text-[10px] font-semibold transition-colors disabled:opacity-40 ${
                  sigFreq === hz && sigWave < 2
                    ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                    : 'border-[#1C2537] bg-[#06090F] text-[#94A3B8] hover:text-white'
                }`}
              >
                {hz >= 1000 ? `${hz / 1000}k` : `${hz}`}
              </button>
            ))}
          </div>

          {/* 4-Mode L/R Channel Routing for IEM/Cable Polarity & Isolation */}
          <div className="space-y-1">
            <div className="flex items-center justify-between text-[10px] text-[#94A3B8]">
              <span>L/R Channel Routing</span>
              <span className="font-code text-[#64748B]">IEM &amp; cable test</span>
            </div>
            <div role="group" aria-label="Signal generator channel routing" className="grid grid-cols-4 gap-1">
              {SIGGEN_ROUTES.map((rt) => (
                <button
                  key={rt.id}
                  type="button"
                  data-testid={rt.id === 1 ? 'siggen-phase-toggle' : `siggen-route-${rt.id}`}
                  aria-pressed={sigRoute === rt.id}
                  title={rt.desc}
                  onClick={() =>
                    void postSim(
                      '/api/sim/siggen',
                      { open: true, invert: rt.id },
                      'SigGen channel routing failed.',
                    )
                  }
                  className={`h-6 rounded border font-code text-[10px] font-semibold transition-colors whitespace-nowrap ${
                    sigRoute === rt.id
                      ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                      : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:text-white'
                  }`}
                >
                  {rt.label}
                </button>
              ))}
            </div>
          </div>

          <div className="flex items-center justify-between gap-1.5">
            <div role="group" aria-label="Signal generator level" className="grid grid-cols-3 gap-1 shrink-0">
              {SIGGEN_LEVELS.map((lv) => (
                <button
                  key={lv.id}
                  type="button"
                  aria-pressed={sigLevel === lv.id}
                  onClick={() =>
                    void postSim('/api/sim/siggen', { open: true, level: lv.id }, 'SigGen level failed.')
                  }
                  className={`h-7 px-1.5 rounded border font-code text-[10px] font-semibold transition-colors ${
                    sigLevel === lv.id
                      ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                      : 'border-[#1C2537] bg-[#06090F] text-[#94A3B8] hover:text-white'
                  }`}
                >
                  {lv.label}
                </button>
              ))}
            </div>

            <button
              type="button"
              data-testid="siggen-burst-btn"
              disabled={activeAction !== null}
              onClick={() =>
                void postSim(
                  '/api/sim/siggen',
                  { open: true, burst: true },
                  'SigGen emit failed.',
                  'siggen-burst',
                )
              }
              className="flex-1 h-7 px-2 rounded border border-[#FFD400]/70 bg-[#1B1503] hover:bg-[#271E04] hover:border-[#FFD400] disabled:opacity-60 text-[#FFD400] text-[10px] font-bold tracking-wide transition-colors whitespace-nowrap"
            >
              {activeAction === 'siggen-burst'
                ? 'Emitting…'
                : sigWave === 3
                  ? 'Emit 500ms Sweep'
                  : 'Emit 250ms Burst'}
            </button>
          </div>
        </div>
      )}

      {/* 3. Offline TOTP 2FA Vault & QR Renderer */}
      {selectedPanel === 'vault' && (
        <div
          data-testid="vault-card"
          className="p-3 rounded-lg border bg-[#070A10] border-[#1A2233] space-y-2"
        >
          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] font-bold uppercase tracking-[0.06em] text-white">
              Offline TOTP Vault · QR
            </span>
            <span data-testid="vault-rem-badge" className="font-code text-[10px] text-[#38BDF8]">
              RFC 6238 · {vaultRem}s
            </span>
          </div>

          <div role="group" aria-label="Vault account" className="grid grid-cols-3 gap-1">
            {VAULT_ACCOUNTS.map((acc) => (
              <button
                key={acc.id}
                type="button"
                data-testid={`vault-acc-${acc.id}`}
                aria-pressed={vaultIdx === acc.id}
                onClick={() =>
                  void postSim('/api/sim/vault', { open: true, index: acc.id }, 'Vault select failed.')
                }
                className={`h-7 px-1 rounded border text-[10px] font-semibold truncate ${
                  vaultIdx === acc.id
                    ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                    : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:text-white'
                }`}
              >
                {acc.label}
              </button>
            ))}
          </div>

          <div className="flex items-center justify-between px-2.5 py-2 rounded border border-[#1A2233] bg-[#05070B]">
            <div>
              <div className="text-[10px] text-[#94A3B8]">{vaultLabel}</div>
              <div
                data-testid="vault-totp-code"
                className="font-code text-base font-bold tracking-[0.14em] text-[#FFD400]"
              >
                {formatTotpCode(vaultCode)}
              </div>
            </div>
            <button
              type="button"
              data-testid="vault-qr-toggle"
              aria-pressed={vaultQr}
              onClick={() =>
                void postSim('/api/sim/vault', { open: true, qr: !vaultQr }, 'Vault QR toggle failed.')
              }
              className={`h-7 px-2.5 rounded border font-code text-[10px] font-bold ${
                vaultQr
                  ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                  : 'border-[#38BDF8]/60 bg-[#071422] text-[#38BDF8] hover:border-[#38BDF8]'
              }`}
            >
              {vaultQr ? 'Showing QR' : 'Show QR on LCD'}
            </button>
          </div>
          {status?.vault_qr_text && (
            <p className="font-code text-[10px] text-[#64748B] truncate">
              QR v3-L (29×29): {status.vault_qr_text}
            </p>
          )}
        </div>
      )}

      {/* 4. USB Ethernet (RNDIS/ECM) + Pocket HTTP File Drop */}
      {selectedPanel === 'usbnet' && (
        <div
          data-testid="usbnet-card"
          className="p-3 rounded-lg border bg-[#070A10] border-[#1A2233] space-y-2.5"
        >
          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] font-bold uppercase tracking-[0.06em] text-white">
              USB Net · RNDIS / Drop
            </span>
            <span
              data-testid="usbnet-state-badge"
              className={`font-code text-[10px] font-semibold ${
                usbnetActive ? 'text-[#38BDF8]' : 'text-[#94A3B8]'
              }`}
            >
              {usbnetActive ? 'usb0 10.66.0.1' : 'Standby'}
            </span>
          </div>

          <div className="grid grid-cols-3 gap-1.5">
            <button
              type="button"
              data-testid="usbnet-nic-toggle"
              aria-pressed={usbnetActive}
              onClick={() =>
                void postSim(
                  '/api/sim/usbnet',
                  { open: true, active: !usbnetActive },
                  'USB Net toggle failed.',
                )
              }
              className={`h-7 rounded border font-code text-[10px] font-semibold ${
                usbnetActive
                  ? 'border-[#38BDF8] bg-[#071422] text-[#38BDF8]'
                  : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:text-white'
              }`}
            >
              {usbnetActive ? 'NIC: UP' : 'NIC: DOWN'}
            </button>
            <button
              type="button"
              data-testid="usbnet-http-toggle"
              aria-pressed={usbnetHttp}
              onClick={() =>
                void postSim(
                  '/api/sim/usbnet',
                  { open: true, http: !usbnetHttp },
                  'HTTP drop toggle failed.',
                )
              }
              className={`h-7 rounded border font-code text-[10px] font-semibold ${
                usbnetHttp
                  ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                  : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:text-white'
              }`}
            >
              {usbnetHttp ? 'Drop :8080 ON' : 'Drop :8080'}
            </button>
            <button
              type="button"
              data-testid="usbnet-diag-btn"
              onClick={() =>
                void postSim('/api/sim/usbnet', { open: true, diag: true }, 'Net probe failed.')
              }
              className="h-7 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#FFD400]/65 font-code text-[10px] font-semibold text-[#E2E8F0]"
            >
              Net Probe
            </button>
          </div>

          <div className="flex items-center justify-between text-[10px] font-code text-[#94A3B8]">
            <span data-testid="usbnet-diag-text" className="truncate">
              {usbnetDiag}
            </span>
            <span data-testid="usbnet-drops-count" className="shrink-0 text-[#FFD400]">
              Drops: {usbnetDrops}
            </span>
          </div>

          {/* Pocket HTTP Drop Uploader -> writes real file into simulated /card */}
          <form onSubmit={(e) => void handleDropSubmit(e)} className="space-y-1.5 pt-1.5 border-t border-[#151D2B]">
            <div className="flex items-center gap-1.5">
              <select
                aria-label="Drop target folder on microSD"
                data-testid="usbnet-drop-folder"
                value={dropFolder}
                onChange={(e) =>
                  setDropFolder(e.target.value as '' | 'ir' | 'AutoEQ' | 'ducky-examples')
                }
                className="h-7 px-1.5 rounded border border-[#1C2537] bg-[#05070B] font-code text-[10px] text-[#F1F5F9]"
              >
                <option value="ir">/card/ir/</option>
                <option value="AutoEQ">/card/AutoEQ/</option>
                <option value="ducky-examples">/card/ducky/</option>
                <option value="">/card/</option>
              </select>
              <input
                type="text"
                aria-label="Filename to drop onto microSD"
                data-testid="usbnet-drop-filename"
                value={dropFilename}
                onChange={(e) => setDropFilename(e.target.value)}
                placeholder="custom_tv.ir"
                className="flex-1 min-w-0 h-7 px-2 rounded border border-[#1C2537] bg-[#05070B] font-code text-[10px] text-[#F1F5F9] focus:outline-none focus:border-[#FFD400]/75"
              />
            </div>
            <textarea
              rows={3}
              aria-label="File payload to drop onto microSD"
              data-testid="usbnet-drop-content"
              value={dropContent}
              onChange={(e) => setDropContent(e.target.value)}
              className="w-full p-2 rounded border border-[#1C2537] bg-[#05070B] font-code text-[10px] text-[#CBD5E1] focus:outline-none focus:border-[#FFD400]/75"
            />
            <button
              type="submit"
              disabled={dropBusy}
              data-testid="usbnet-drop-submit"
              className="w-full h-7 inline-flex items-center justify-center gap-1.5 rounded border border-[#FFD400]/70 bg-[#1B1503] hover:bg-[#271E04] text-[#FFD400] text-[10px] font-bold disabled:opacity-50"
            >
              <Upload className="w-3 h-3" aria-hidden="true" />
              <span>{dropBusy ? 'Dropping…' : 'Drop File to Simulated /card'}</span>
            </button>
            {dropNotice && (
              <p
                data-testid="usbnet-drop-notice"
                className={`font-code text-[10px] ${
                  dropNotice.ok ? 'text-[#34D399]' : 'text-[#F87171]'
                }`}
              >
                {dropNotice.text}
              </p>
            )}
          </form>
        </div>
      )}

      {/* 5. MicroSD Hex Viewer & SHA-256 Verifier */}
      {selectedPanel === 'hex' && (
        <div
          data-testid="hex-card"
          className="p-3 rounded-lg border bg-[#070A10] border-[#1A2233] space-y-2"
        >
          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] font-bold uppercase tracking-[0.06em] text-white">
              Hex Viewer · SHA-256
            </span>
            <span className="font-code text-[10px] text-[#94A3B8]">
              {hexCount > 0 ? `${hexIdx + 1}/${hexCount}` : '0 files'} · {formatBytes(hexSize)}
            </span>
          </div>

          <div
            data-testid="hex-file-name"
            className="font-code text-[10px] text-[#38BDF8] truncate"
          >
            /card/{hexName} @ 0x{hexOffset.toString(16).toUpperCase().padStart(4, '0')}
          </div>

          <div className="grid grid-cols-4 gap-1">
            <button
              type="button"
              data-testid="hex-prev-btn"
              disabled={hexCount <= 1}
              onClick={() =>
                void postSim(
                  '/api/sim/hex',
                  { open: true, index: (hexIdx - 1 + Math.max(1, hexCount)) % Math.max(1, hexCount) },
                  'Hex prev failed.',
                )
              }
              className="h-7 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#FFD400]/65 font-code text-[10px] text-[#E2E8F0] disabled:opacity-40"
            >
              Prev
            </button>
            <button
              type="button"
              data-testid="hex-next-btn"
              disabled={hexCount <= 1}
              onClick={() =>
                void postSim(
                  '/api/sim/hex',
                  { open: true, index: (hexIdx + 1) % Math.max(1, hexCount) },
                  'Hex next failed.',
                )
              }
              className="h-7 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#FFD400]/65 font-code text-[10px] text-[#E2E8F0] disabled:opacity-40"
            >
              Next
            </button>
            <button
              type="button"
              data-testid="hex-page-btn"
              onClick={() =>
                void postSim(
                  '/api/sim/hex',
                  { open: true, offset: hexOffset + 48 < hexSize ? hexOffset + 48 : 0 },
                  'Hex scroll failed.',
                )
              }
              className="h-7 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#FFD400]/65 font-code text-[10px] text-[#E2E8F0]"
            >
              +48 B
            </button>
            <button
              type="button"
              data-testid="hex-hash-btn"
              onClick={() =>
                void postSim('/api/sim/hex', { open: true, hash: true }, 'SHA-256 failed.')
              }
              className="h-7 rounded border border-[#FFD400]/70 bg-[#1B1503] hover:bg-[#271E04] font-code text-[10px] font-bold text-[#FFD400]"
            >
              SHA-256
            </button>
          </div>

          <div
            data-testid="hex-sha256-readout"
            className="p-2 rounded border border-[#1A2233] bg-[#05070B] font-code text-[10px] break-all text-[#CBD5E1]"
          >
            {hexSha ? `SHA-256: ${hexSha}` : 'Press SHA-256 (or Play on LCD) to hash active file.'}
          </div>
        </div>
      )}

      {/* 6. Playback Lab: ReplayGain, Gapless CUE Splitting & Parametric AutoEQ */}
      {selectedPanel === 'audio' && (
        <div
          data-testid="audio-lab-card"
          className="p-3 rounded-lg border bg-[#070A10] border-[#1A2233] space-y-2.5"
        >
          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] font-bold uppercase tracking-[0.06em] text-white">
              ReplayGain · CUE · AutoEQ
            </span>
            <span className="font-code text-[10px] text-[#FFD400]">
              RG {formatReplayGainLabel(rgMode)}
            </span>
          </div>

          {/* ReplayGain Selector */}
          <div className="space-y-1">
            <div className="flex items-center justify-between text-[10px] text-[#94A3B8]">
              <span>ReplayGain Normalization</span>
              <span className="font-code">FLAC Vorbis tags</span>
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
                  className={`h-7 rounded border font-code text-[10px] font-semibold ${
                    rgMode === m.id
                      ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                      : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:text-white'
                  }`}
                >
                  {m.label}
                </button>
              ))}
            </div>
          </div>

          {/* Parametric AutoEQ Picker */}
          <div className="space-y-1 pt-1 border-t border-[#151D2B]">
            <div className="flex items-center justify-between text-[10px]">
              <span className="text-[#94A3B8]">Parametric AutoEQ (/card/AutoEQ)</span>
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
                  void postSim(
                    '/api/sim/audio-tools',
                    { applyAutoEq: -1 },
                    'AutoEQ bypass failed.',
                  )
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
                    void postSim(
                      '/api/sim/audio-tools',
                      { applyAutoEq: idx },
                      'AutoEQ apply failed.',
                    )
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

          {/* Gapless CUE Album Splitter */}
          <div className="space-y-1.5 pt-1 border-t border-[#151D2B]">
            <div className="flex items-center justify-between text-[10px]">
              <span className="text-[#94A3B8]">Single-File FLAC + .CUE Split</span>
              <span data-testid="cue-status-badge" className="font-code text-[#38BDF8]">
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
                className="flex-1 h-7 rounded border border-[#38BDF8]/65 bg-[#071422] hover:bg-[#0B1E33] text-[#38BDF8] font-code text-[10px] font-bold"
              >
                Open .CUE Sheet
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
                  className={`h-7 px-2 rounded border font-code text-[10px] font-semibold ${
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
              <p className="font-code text-[10px] text-[#64748B] truncate">
                {cueAlbum}
              </p>
            )}
          </div>
        </div>
      )}

      {/* Compact info cards for BadUSB & Audio Modem */}
      {selectedPanel === 'badusb' && (
        <div className="p-2.5 rounded-lg border bg-[#070A10] border-[#1A2233] text-[10px] font-code text-[#94A3B8]">
          BadUSB HID active on LCD. Use Up/Down + Play on the V1 to preview or dry-run Ducky scripts from /card/ducky/.
        </div>
      )}
      {selectedPanel === 'modem' && (
        <div className="p-2.5 rounded-lg border bg-[#070A10] border-[#1A2233] text-[10px] font-code text-[#94A3B8]">
          Audio FSK Modem active on LCD (1200/2200 Hz). Use V1 keys to emit or decode acoustic key drops.
        </div>
      )}
    </div>
  );
}
