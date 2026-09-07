import { useEffect, useState } from 'react';
import {
  Activity,
  Disc,
  Download,
  FileCode2,
  KeyRound,
  Network,
  Radio,
  RefreshCw,
  ShieldAlert,
  Terminal,
  Wifi,
  Zap,
} from 'lucide-react';
import {
  classifyChannelCongestion,
  filterIrPresets,
  formatBytes,
  formatIrCarrierSummary,
  formatIsoBadge,
  formatProbeRtt,
  formatSigGenSummary,
  formatTotpCode,
  IR_CATEGORY_OPTIONS,
  IR_REMOTE_PRESETS,
  IR_SWEEP_SCOPES,
  NETDIAG_PORTS,
  NETDIAG_TARGETS,
  NETDIAG_VIEWS,
  SERIAL_BAUD_RATES,
  SIGGEN_FREQS,
  SIGGEN_LEVELS,
  SIGGEN_ROUTES,
  SIGGEN_WAVES,
  VAULT_ACCOUNTS,
  type IrCategoryId,
  type NetDiagTargetId,
  type SimStatus,
} from '../utils/workbench';

export type ToolkitPanelId =
  | 'ir'
  | 'wifiradar'
  | 'netdiag'
  | 'serial'
  | 'iso'
  | 'modem'
  | 'siggen'
  | 'vault'
  | 'hex';

interface V1ToolkitPanelsProps {
  status: SimStatus | null;
  onStatusUpdate: (st: SimStatus) => Promise<void>;
  onError: (msg: string) => void;
}

export function V1ToolkitPanels({
  status,
  onStatusUpdate,
  onError,
}: V1ToolkitPanelsProps) {
  const [selectedPanel, setSelectedPanel] = useState<ToolkitPanelId>('ir');
  const [irQuery, setIrQuery] = useState<string>('');
  const [netTarget, setNetTarget] = useState<NetDiagTargetId>('localhost');
  const [netPort, setNetPort] = useState<number>(3000);
  const [wifiCsvPreview, setWifiCsvPreview] = useState<{
    open: boolean;
    exists: boolean;
    lines: number;
    csv: string;
  }>({ open: false, exists: false, lines: 0, csv: '' });
  const [activeAction, setActiveAction] = useState<
    | 'ir-blast'
    | 'ir-sweep'
    | 'siggen-burst'
    | 'siggen-cont'
    | 'net-ping'
    | 'net-tcp'
    | 'iso-mount'
    | 'wifi-scan'
    | 'wifi-export'
    | 'serial-beacon'
    | null
  >(null);

  // Sync the active sub-panel when the user navigates on the V1 LCD itself
  useEffect(() => {
    const scr = status?.screen;
    if (scr === 'ir') setSelectedPanel('ir');
    else if (scr === 'wifi:radar') setSelectedPanel('wifiradar');
    else if (scr === 'netdiag') setSelectedPanel('netdiag');
    else if (scr === 'serial') setSelectedPanel('serial');
    else if (scr === 'iso') setSelectedPanel('iso');
    else if (scr === 'modem') setSelectedPanel('modem');
    else if (scr === 'siggen') setSelectedPanel('siggen');
    else if (scr === 'vault') setSelectedPanel('vault');
    else if (scr === 'hex') setSelectedPanel('hex');
  }, [status?.screen]);

  const fetchWifiCsvPreview = async (openDrawer = true) => {
    try {
      const resp = await fetch('/api/sim/wifi-csv', { cache: 'no-store' });
      if (!resp.ok) return;
      const data = (await resp.json()) as { exists?: boolean; lines?: number; csv?: string };
      setWifiCsvPreview({
        open: openDrawer,
        exists: Boolean(data.exists),
        lines: Number(data.lines ?? 0),
        csv: typeof data.csv === 'string' ? data.csv : '',
      });
    } catch {
      onError('Failed to read BSSID CSV log.');
    }
  };

  const postSim = async (
    url: string,
    body: Record<string, unknown>,
    errLabel: string,
    busyTag?:
      | 'ir-blast'
      | 'ir-sweep'
      | 'siggen-burst'
      | 'siggen-cont'
      | 'net-ping'
      | 'net-tcp'
      | 'iso-mount'
      | 'wifi-scan'
      | 'wifi-export'
      | 'serial-beacon',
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
    panel: ToolkitPanelId,
  ) => {
    setSelectedPanel(panel);
    await postSim('/api/sim/tool', { tool }, 'Failed to open V1 hardware tool screen.');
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
  const sigRunning = Boolean(status?.sig_running);

  const vaultIdx = status?.vault_idx ?? 0;
  const vaultQr = Boolean(status?.vault_qr);
  const vaultCode = status?.vault_code ?? 0;
  const vaultRem = status?.vault_rem ?? 30;
  const vaultFromCard = Boolean(status?.vault_from_card);
  const vaultClockSynced = status?.vault_clock_synced !== 0;
  const vaultLabel = status?.vault_label || VAULT_ACCOUNTS[vaultIdx]?.label || 'GitHub Ops';

  const hexIdx = status?.hex_idx ?? 0;
  const hexCount = status?.hex_count ?? 0;
  const hexOffset = status?.hex_offset ?? 0;
  const hexSize = status?.hex_size ?? 0;
  const hexName = status?.hex_name || '(none)';
  const hexSha = status?.hex_sha256 || '';

  const netView = status?.net_view ?? 0;
  const netIfaces = status?.net_ifaces_list ?? [];
  const netRoutes = status?.net_routes_list ?? [];
  const netArp = status?.net_arp_list ?? [];
  const netPrimaryIp = status?.net_primary_ip || '127.0.0.1';
  const netPrimaryIface = status?.net_primary_iface || 'lo';
  const netDefaultGw = status?.net_default_gw || '--';
  const netProbeStatus = status?.net_probe_status || 'IDLE';
  const netProbeReachable = Boolean(status?.net_probe_reachable);
  const netExported = Boolean(status?.net_exported);

  const isoIdx = status?.iso_idx ?? 0;
  const isoList = status?.iso_list ?? [];
  const isoMounted = Boolean(status?.iso_mounted);
  const isoCdrom = Boolean(status?.iso_cdrom);
  const isoActiveName = status?.iso_active_name || '';

  const wifiBestCh = status?.wifi_best_ch ?? 11;
  const wifiRadarCh = status?.wifi_radar_ch ?? 0;
  const wifiCsvExports = status?.wifi_csv_exports ?? 0;
  const wifiChScore =
    Array.isArray(status?.wifi_ch_score) && status.wifi_ch_score.length === 13
      ? status.wifi_ch_score
      : [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0];
  const wifiChCount =
    Array.isArray(status?.wifi_ch_count) && status.wifi_ch_count.length === 13
      ? status.wifi_ch_count
      : [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0];
  const wifiMaxScore = Math.max(1, ...wifiChScore);
  const wifiAps = status?.wifi_aps_list ?? [];
  const wifiAlerts = status?.wifi_alerts_list ?? [];
  const filteredWifiAps =
    wifiRadarCh > 0 ? wifiAps.filter((ap) => ap.ch === wifiRadarCh) : wifiAps;

  const serialPort = status?.serial_port || '/dev/ttyGS0';
  const serialBaud = status?.serial_baud ?? 115200;
  const serialFrozen = Boolean(status?.serial_frozen);
  const serialBeacons = status?.serial_beacons ?? 0;
  const serialLines = status?.serial_lines ?? [];

  type ToolBtnDef = {
    id: ToolkitPanelId;
    tool: ToolkitPanelId;
    hotkey: string;
    label: string;
    testId: string;
    lcdActive: boolean;
    icon: typeof Activity;
  };

  const toolRows: Array<{ domain: string; items: ToolBtnDef[] }> = [
    {
      domain: 'RF & NET',
      items: [
        {
          id: 'ir',
          tool: 'ir',
          hotkey: '1',
          label: 'IR Blast',
          testId: 'tool-open-ir',
          lcdActive: status?.screen === 'ir',
          icon: Zap,
        },
        {
          id: 'wifiradar',
          tool: 'wifiradar',
          hotkey: '2',
          label: 'Wi-Fi Radar',
          testId: 'tool-open-wifiradar',
          lcdActive: status?.screen === 'wifi:radar',
          icon: Wifi,
        },
        {
          id: 'netdiag',
          tool: 'netdiag',
          hotkey: '3',
          label: 'Net Diag',
          testId: 'tool-open-netdiag',
          lcdActive: status?.screen === 'netdiag',
          icon: Network,
        },
      ],
    },
    {
      domain: 'BUS & SERIAL',
      items: [
        {
          id: 'serial',
          tool: 'serial',
          hotkey: '4',
          label: 'USB Serial',
          testId: 'tool-open-serial',
          lcdActive: status?.screen === 'serial',
          icon: Terminal,
        },
        {
          id: 'iso',
          tool: 'iso',
          hotkey: '5',
          label: 'ISO Boot',
          testId: 'tool-open-iso',
          lcdActive: status?.screen === 'iso',
          icon: Disc,
        },
        {
          id: 'modem',
          tool: 'modem',
          hotkey: '6',
          label: 'Modem',
          testId: 'tool-open-modem',
          lcdActive: status?.screen === 'modem',
          icon: Radio,
        },
      ],
    },
    {
      domain: 'LAB & CRYPTO',
      items: [
        {
          id: 'siggen',
          tool: 'siggen',
          hotkey: '7',
          label: 'SigGen',
          testId: 'tool-open-siggen',
          lcdActive: status?.screen === 'siggen',
          icon: Activity,
        },
        {
          id: 'vault',
          tool: 'vault',
          hotkey: '8',
          label: '2FA Vault',
          testId: 'tool-open-vault',
          lcdActive: status?.screen === 'vault',
          icon: KeyRound,
        },
        {
          id: 'hex',
          tool: 'hex',
          hotkey: '9',
          label: 'Hex / SHA',
          testId: 'tool-open-hex',
          lcdActive: status?.screen === 'hex',
          icon: FileCode2,
        },
      ],
    },
  ];

  return (
    <div className="space-y-2.5">
      <div className="flex items-center justify-between text-[11px]">
        <span className="font-semibold text-[#CBD5E1]">Hardware Field Lab</span>
        <span className="font-code text-[10px] text-[#64748B]">
          Keys 1–9 · Physical Layer
        </span>
      </div>

      {/* Scientific 3x3 Matrix Grouped by Physical-Layer Row */}
      <div className="space-y-1.5" data-testid="hardware-tool-matrix">
        {toolRows.map((row) => (
          <div key={row.domain} className="space-y-1">
            <div className="font-code text-[9px] uppercase tracking-[0.12em] text-[#64748B]">
              {row.domain}
            </div>
            <div className="grid grid-cols-3 gap-1">
              {row.items.map((btn) => {
                const Icon = btn.icon;
                const highlighted = btn.lcdActive || selectedPanel === btn.id;
                return (
                  <button
                    key={btn.id}
                    type="button"
                    data-testid={btn.testId}
                    aria-pressed={highlighted}
                    title={`${btn.label} (Key ${btn.hotkey})`}
                    onClick={() => void openTool(btn.tool, btn.id)}
                    className={`relative flex items-center justify-center gap-1 h-7 px-1 rounded border text-[10px] font-semibold transition-colors duration-100 whitespace-nowrap ${
                      btn.lcdActive
                        ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                        : selectedPanel === btn.id
                          ? 'border-[#FFD400]/55 bg-[#121006] text-[#FDE68A]'
                          : 'border-[#1C2537] bg-[#070A10] text-[#CBD5E1] hover:border-[#FFD400]/55 hover:text-white'
                    }`}
                  >
                    <span className="font-code text-[9px] opacity-60 shrink-0">{btn.hotkey}</span>
                    <Icon className="w-3 h-3 shrink-0" aria-hidden="true" />
                    <span className="truncate">{btn.label}</span>
                  </button>
                );
              })}
            </div>
          </div>
        ))}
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
              {sigRunning ? 'LIVE · 48 kHz' : sigTxCount > 0 ? `Emitted #${sigTxCount}` : '48 kHz PCM'}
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
              data-testid="siggen-continuous-btn"
              aria-pressed={sigRunning}
              disabled={activeAction !== null}
              onClick={() =>
                void postSim(
                  '/api/sim/siggen',
                  { open: true, continuous: !sigRunning },
                  'SigGen toggle failed.',
                  'siggen-cont',
                )
              }
              className={`flex-1 h-7 px-2 rounded border text-[10px] font-bold tracking-wide transition-colors whitespace-nowrap disabled:opacity-60 ${
                sigRunning
                  ? 'border-[#34D399] bg-[#06241B] text-[#34D399] hover:bg-[#093427]'
                  : 'border-[#FFD400]/70 bg-[#1B1503] hover:bg-[#271E04] hover:border-[#FFD400] text-[#FFD400]'
              }`}
            >
              {sigRunning ? 'Stop Tone' : 'Start Tone'}
            </button>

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
              className="h-7 px-2 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#38BDF8]/65 hover:text-[#38BDF8] disabled:opacity-60 text-[#CBD5E1] text-[10px] font-semibold tracking-wide transition-colors whitespace-nowrap"
            >
              {activeAction === 'siggen-burst'
                ? 'Emitting…'
                : sigWave === 3
                  ? '500ms'
                  : 'Burst'}
            </button>
          </div>
        </div>
      )}

      {/* 3. Pocket Net Diagnostics (Ping, TCP Port Check, ARP, Interfaces & Routes) */}
      {selectedPanel === 'netdiag' && (
        <div
          data-testid="netdiag-card"
          className="p-3 rounded-lg border bg-[#070A10] border-[#1A2233] space-y-2"
        >
          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] font-bold uppercase tracking-[0.06em] text-white">
              Pocket Net Diagnostics
            </span>
            <span data-testid="netdiag-primary-badge" className="font-code text-[10px] text-[#38BDF8] truncate">
              {netPrimaryIface} · {netPrimaryIp}
            </span>
          </div>

          <div className="flex items-center justify-between gap-1.5 text-[10px] font-code text-[#94A3B8]">
            <span>
              GW {netDefaultGw} · {netIfaces.length} IF · {netRoutes.length} RT · {netArp.length} ARP
            </span>
            <div className="flex items-center gap-1 shrink-0">
              <button
                type="button"
                data-testid="netdiag-refresh-btn"
                onClick={() =>
                  void postSim('/api/sim/netdiag', { open: true, refresh: true }, 'Net refresh failed.')
                }
                className="inline-flex items-center gap-1 h-6 px-1.5 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#38BDF8]/65 text-[#CBD5E1] hover:text-white"
              >
                <RefreshCw className="w-3 h-3" aria-hidden="true" />
                <span>Refresh</span>
              </button>
              <button
                type="button"
                data-testid="netdiag-export-btn"
                onClick={() =>
                  void postSim('/api/sim/netdiag', { open: true, exportCard: true }, 'Export failed.')
                }
                className={`inline-flex items-center gap-1 h-6 px-1.5 rounded border ${
                  netExported
                    ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                    : 'border-[#1C2537] bg-[#06090F] hover:border-[#FFD400]/65 text-[#CBD5E1] hover:text-white'
                }`}
              >
                <Download className="w-3 h-3" aria-hidden="true" />
                <span>{netExported ? 'Saved' : 'Export'}</span>
              </button>
            </div>
          </div>

          {/* LCD View Switcher */}
          <div role="group" aria-label="Net Diag LCD view" className="grid grid-cols-3 gap-1">
            {NETDIAG_VIEWS.map((v) => (
              <button
                key={v.id}
                type="button"
                data-testid={`netdiag-view-${v.id}`}
                aria-pressed={netView === v.id}
                onClick={() =>
                  void postSim('/api/sim/netdiag', { open: true, view: v.id }, 'Net Diag view switch failed.')
                }
                className={`h-6 rounded border font-code text-[10px] font-semibold transition-colors ${
                  netView === v.id
                    ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                    : 'border-[#1C2537] bg-[#06090F] text-[#94A3B8] hover:text-white'
                }`}
              >
                {v.label}
              </button>
            ))}
          </div>

          {/* Ping & TCP Reachability Probe Bar */}
          <div className="space-y-1.5 pt-1 border-t border-[#151D2B]">
            <div className="flex items-center gap-1.5">
              <select
                aria-label="Diagnostic target host"
                data-testid="netdiag-target-select"
                value={netTarget}
                onChange={(e) => {
                  const id = e.target.value as NetDiagTargetId;
                  setNetTarget(id);
                  const found = NETDIAG_TARGETS.find((t) => t.id === id);
                  if (found) setNetPort(found.defaultPort);
                }}
                className="flex-1 min-w-0 h-7 px-2 rounded border border-[#1C2537] bg-[#05070B] font-code text-[10px] text-[#F1F5F9] focus:outline-none focus:border-[#FFD400]/75"
              >
                {NETDIAG_TARGETS.map((t) => (
                  <option key={t.id} value={t.id}>
                    {t.label}
                  </option>
                ))}
              </select>
              <select
                aria-label="TCP probe port"
                data-testid="netdiag-port-select"
                value={netPort}
                onChange={(e) => setNetPort(Number(e.target.value))}
                className="w-[70px] shrink-0 h-7 px-1.5 rounded border border-[#1C2537] bg-[#05070B] font-code text-[10px] text-[#F1F5F9] focus:outline-none focus:border-[#FFD400]/75"
              >
                {NETDIAG_PORTS.map((p) => (
                  <option key={p} value={p}>
                    :{p}
                  </option>
                ))}
              </select>
            </div>

            <div className="grid grid-cols-2 gap-1.5">
              <button
                type="button"
                data-testid="netdiag-ping-btn"
                disabled={activeAction !== null}
                onClick={() =>
                  void postSim(
                    '/api/sim/netdiag',
                    { open: true, action: 'ping', target: netTarget },
                    'Ping probe failed.',
                    'net-ping',
                  )
                }
                className="h-7 rounded border border-[#38BDF8]/65 bg-[#071422] hover:bg-[#0B1E33] disabled:opacity-60 text-[#38BDF8] font-code text-[10px] font-bold"
              >
                {activeAction === 'net-ping' ? 'Pinging…' : 'Ping RTT'}
              </button>
              <button
                type="button"
                data-testid="netdiag-tcp-btn"
                disabled={activeAction !== null}
                onClick={() =>
                  void postSim(
                    '/api/sim/netdiag',
                    { open: true, action: 'tcp', target: netTarget, port: netPort },
                    'TCP check failed.',
                    'net-tcp',
                  )
                }
                className="h-7 rounded border border-[#FFD400]/70 bg-[#1B1503] hover:bg-[#271E04] disabled:opacity-60 text-[#FFD400] font-code text-[10px] font-bold"
              >
                {activeAction === 'net-tcp' ? 'Checking…' : `TCP :${netPort}`}
              </button>
            </div>

            <div
              data-testid="netdiag-probe-readout"
              className="flex items-center justify-between gap-2 px-2 py-1.5 rounded border border-[#1A2233] bg-[#05070B] font-code text-[10px]"
            >
              <span
                className={
                  netProbeStatus === 'IDLE'
                    ? 'text-[#64748B]'
                    : netProbeReachable
                      ? 'text-[#34D399] font-bold'
                      : 'text-[#F87171] font-bold'
                }
              >
                {netProbeStatus === 'IDLE'
                  ? 'No probe run yet'
                  : `${status?.net_probe_method || 'TCP'} ${netProbeStatus} · ${status?.net_probe_detail || ''}`}
              </span>
              <span className="text-[#FFD400] shrink-0">
                {formatProbeRtt(status?.net_probe_rtt_us)}
              </span>
            </div>
          </div>

          {/* Live C99 Parsed Table (Interfaces / Routes / ARP) */}
          <div className="max-h-28 overflow-y-auto rounded border border-[#151D2B] bg-[#05070B] divide-y divide-[#111827] font-code text-[10px]">
            {netView === 1 ? (
              netArp.length === 0 ? (
                <div className="px-2 py-2 text-[#64748B]">ARP cache empty (/proc/net/arp).</div>
              ) : (
                netArp.map((a, idx) => (
                  <div key={`${a.ip}-${idx}`} className="flex items-center justify-between gap-2 px-2 py-1">
                    <span className="text-[#E2E8F0]">{a.ip}</span>
                    <span className="text-[#38BDF8] truncate">{a.mac}</span>
                    <span className={a.state === 'REACH' ? 'text-[#FFD400]' : 'text-[#64748B]'}>
                      {a.state}
                    </span>
                  </div>
                ))
              )
            ) : (
              <>
                {netIfaces.map((inf) => (
                  <div key={`${inf.name}-${inf.ip}`} className="flex items-center justify-between gap-2 px-2 py-1">
                    <span className="text-[#E2E8F0] font-semibold">{inf.name}</span>
                    <span className="text-[#38BDF8]">{inf.ip}</span>
                    <span className={inf.up ? 'text-[#34D399]' : 'text-[#64748B]'}>
                      {inf.up ? 'UP' : 'DOWN'}
                    </span>
                  </div>
                ))}
                {netRoutes.slice(0, 3).map((r, idx) => (
                  <div key={`${r.iface}-${r.dest}-${idx}`} className="flex items-center justify-between gap-2 px-2 py-1 text-[#94A3B8]">
                    <span className={r.is_default ? 'text-[#FFD400]' : ''}>
                      {r.is_default ? `DEF → ${r.gateway}` : `${r.dest}`}
                    </span>
                    <span>{r.iface}</span>
                  </div>
                ))}
              </>
            )}
          </div>
        </div>
      )}

      {/* 4. Wi-Fi Channel Congestion Graph & MicroSD BSSID CSV Logger */}
      {selectedPanel === 'wifiradar' && (
        <div
          data-testid="wifi-radar-card"
          className="p-3 rounded-lg border bg-[#070A10] border-[#1A2233] space-y-2.5"
        >
          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] font-bold uppercase tracking-[0.06em] text-white">
              2.4 GHz Channel Radar · CSV
            </span>
            <span
              data-testid="wifi-best-ch-badge"
              className="font-code text-[10px] font-bold px-1.5 py-0.5 rounded border border-[#FFD400]/70 bg-[#1F1803] text-[#FFD400]"
            >
              Best CH {wifiBestCh}
            </span>
          </div>

          <div className="flex items-center justify-between gap-2 text-[10px] font-code text-[#94A3B8]">
            <span>
              {status?.wifi_n_24g ?? 0} APs (2.4G) · {status?.wifi_n_5g ?? 0} (5G)
            </span>
            <span className="text-[#38BDF8]">
              {wifiRadarCh > 0 ? `Filter CH ${wifiRadarCh}` : 'All Channels'}
            </span>
          </div>

          {/* 13-Channel Overlap-Aware Congestion Bar Chart */}
          <div className="p-2 rounded border border-[#151D2B] bg-[#05070B] space-y-1.5">
            <div className="flex items-center justify-between text-[9px] font-code text-[#64748B]">
              <span>Overlap-weighted load (Ch 1–13)</span>
              <button
                type="button"
                data-testid="wifi-ch-all-btn"
                aria-pressed={wifiRadarCh === 0}
                onClick={() =>
                  void postSim(
                    '/api/sim/wifi-radar',
                    { open: true, selectCh: 0 },
                    'Channel reset failed.',
                  )
                }
                className={`px-1.5 py-0.5 rounded border transition-colors ${
                  wifiRadarCh === 0
                    ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                    : 'border-[#1C2537] bg-[#06090F] text-[#94A3B8] hover:text-white'
                }`}
              >
                All
              </button>
            </div>
            <div
              role="group"
              aria-label="2.4 GHz Wi-Fi channels 1 through 13"
              className="grid grid-cols-13 gap-0.5 items-end h-20 pt-2"
            >
              {wifiChScore.map((score, idx) => {
                const ch = idx + 1;
                const tier = classifyChannelCongestion(score, wifiMaxScore);
                const heightPct =
                  score <= 0 ? 8 : Math.max(16, Math.round((score / wifiMaxScore) * 100));
                const isSelected = wifiRadarCh === ch;
                const isBest = wifiBestCh === ch;
                const barColor =
                  tier === 'high'
                    ? 'bg-[#FF4D5E]'
                    : tier === 'med'
                      ? 'bg-[#FFD400]'
                      : tier === 'low'
                        ? 'bg-[#38BDF8]'
                        : 'bg-[#1E293B]';
                return (
                  <button
                    key={ch}
                    type="button"
                    data-testid={`wifi-ch-bar-${ch}`}
                    aria-label={`Channel ${ch}: ${wifiChCount[idx] ?? 0} APs, congestion ${score}`}
                    aria-pressed={isSelected}
                    title={`CH ${ch} · ${wifiChCount[idx] ?? 0} APs · load ${score}${isBest ? ' (cleanest)' : ''}`}
                    onClick={() =>
                      void postSim(
                        '/api/sim/wifi-radar',
                        { open: true, selectCh: isSelected ? 0 : ch },
                        'Channel select failed.',
                      )
                    }
                    className={`flex flex-col items-center justify-end h-full rounded-sm px-0.5 pt-1 pb-0.5 transition-colors ${
                      isSelected
                        ? 'bg-[#1F1803] ring-1 ring-[#FFD400]'
                        : 'hover:bg-[#0D131F]'
                    }`}
                  >
                    <div className="w-full flex-1 flex items-end justify-center">
                      <span
                        className={`block w-full rounded-t-[2px] ${barColor}`}
                        style={{ height: `${heightPct}%` }}
                      />
                    </div>
                    <span
                      className={`mt-1 font-code text-[8px] leading-none ${
                        isBest
                          ? 'text-[#FFD400] font-bold'
                          : isSelected
                            ? 'text-white font-bold'
                            : 'text-[#64748B]'
                      }`}
                    >
                      {ch}
                    </span>
                  </button>
                );
              })}
            </div>
          </div>

          {/* Security Mode Breakdown */}
          <div
            data-testid="wifi-sec-summary"
            className="grid grid-cols-4 gap-1 font-code text-[10px]"
          >
            <div className="px-1.5 py-1 rounded border border-[#151D2B] bg-[#05070B] flex items-center justify-between">
              <span className="text-[#FF4D5E]">OPEN</span>
              <span className="text-white font-semibold">{status?.wifi_sec_open ?? 0}</span>
            </div>
            <div className="px-1.5 py-1 rounded border border-[#151D2B] bg-[#05070B] flex items-center justify-between">
              <span className="text-[#38BDF8]">WPA2</span>
              <span className="text-white font-semibold">{status?.wifi_sec_wpa2 ?? 0}</span>
            </div>
            <div className="px-1.5 py-1 rounded border border-[#151D2B] bg-[#05070B] flex items-center justify-between">
              <span className="text-[#34D399]">WPA3</span>
              <span className="text-white font-semibold">{status?.wifi_sec_wpa3 ?? 0}</span>
            </div>
            <div className="px-1.5 py-1 rounded border border-[#151D2B] bg-[#05070B] flex items-center justify-between">
              <span className="text-[#94A3B8]">WEP/1</span>
              <span className="text-white font-semibold">
                {(status?.wifi_sec_wep ?? 0) + (status?.wifi_sec_wpa ?? 0)}
              </span>
            </div>
          </div>

          {/* Actions: Rescan, Log CSV, Preview/Download */}
          <div className="grid grid-cols-2 gap-1.5">
            <button
              type="button"
              data-testid="wifi-radar-scan-btn"
              disabled={activeAction !== null}
              onClick={() =>
                void postSim(
                  '/api/sim/wifi-radar',
                  { open: true, scan: true },
                  'Wi-Fi rescan failed.',
                  'wifi-scan',
                )
              }
              className="inline-flex items-center justify-center gap-1 h-7 rounded border border-[#38BDF8]/65 bg-[#071422] hover:bg-[#0B1E33] disabled:opacity-60 text-[#38BDF8] font-code text-[10px] font-bold"
            >
              <RefreshCw className="w-3 h-3" aria-hidden="true" />
              <span>{activeAction === 'wifi-scan' ? 'Scanning…' : 'Rescan APs'}</span>
            </button>
            <button
              type="button"
              data-testid="wifi-radar-csv-btn"
              disabled={activeAction !== null}
              onClick={async () => {
                await postSim(
                  '/api/sim/wifi-radar',
                  { open: true, exportCsv: true },
                  'BSSID CSV export failed.',
                  'wifi-export',
                );
                await fetchWifiCsvPreview(true);
              }}
              className="inline-flex items-center justify-center gap-1 h-7 rounded border border-[#FFD400]/75 bg-[#1B1503] hover:bg-[#271E04] disabled:opacity-60 text-[#FFD400] font-code text-[10px] font-bold"
            >
              <Download className="w-3 h-3" aria-hidden="true" />
              <span>
                {activeAction === 'wifi-export'
                  ? 'Logging…'
                  : wifiCsvExports > 0
                    ? `Log CSV (#${wifiCsvExports})`
                    : 'Log BSSIDs (.csv)'}
              </span>
            </button>
          </div>

          <div className="flex items-center justify-between gap-2 text-[10px] font-code">
            <button
              type="button"
              data-testid="wifi-csv-preview-btn"
              onClick={() => {
                if (wifiCsvPreview.open) {
                  setWifiCsvPreview((cur) => ({ ...cur, open: false }));
                } else {
                  void fetchWifiCsvPreview(true);
                }
              }}
              className="text-[#94A3B8] hover:text-white underline underline-offset-2"
            >
              {wifiCsvPreview.open ? 'Hide CSV preview' : 'Inspect /card/wifi_bssids.csv'}
            </button>
            {(wifiCsvExports > 0 || wifiCsvPreview.exists) && (
              <a
                href="/api/sim/wifi-csv?download=1"
                download="wifi_bssids.csv"
                data-testid="wifi-csv-download-link"
                className="text-[#38BDF8] hover:text-[#FFD400]"
              >
                Download .csv
              </a>
            )}
          </div>

          {wifiCsvPreview.open && (
            <pre
              data-testid="wifi-csv-preview"
              className="max-h-24 overflow-auto p-2 rounded border border-[#1A2233] bg-[#04060A] font-code text-[9px] leading-snug text-[#CBD5E1] whitespace-pre"
            >
              {wifiCsvPreview.exists
                ? wifiCsvPreview.csv
                : 'No BSSIDs logged yet. Click "Log BSSIDs (.csv)" to append to /card/wifi_bssids.csv.'}
            </pre>
          )}

          {/* Passive Probe / Rogue-AP Watchlist */}
          <div
            data-testid="wifi-watchlist-panel"
            className="pt-2 border-t border-[#151D2B] space-y-1.5"
          >
            <div className="flex items-center justify-between gap-2 text-[10px]">
              <span className="inline-flex items-center gap-1 font-bold uppercase tracking-[0.06em] text-[#F1F5F9]">
                <ShieldAlert className="w-3 h-3 text-[#FF4D5E]" aria-hidden="true" />
                <span>Passive Rogue-AP Watchlist</span>
              </span>
              <span
                data-testid="wifi-watchlist-count"
                className={`font-code tabular-nums font-bold ${
                  wifiAlerts.length > 0 ? 'text-[#FF4D5E]' : 'text-[#34D399]'
                }`}
              >
                {wifiAlerts.length > 0 ? `${wifiAlerts.length} FLAGGED` : 'CLEAR'}
              </span>
            </div>

            {wifiAlerts.length === 0 ? (
              <div className="px-2 py-1.5 rounded border border-[#151D2B] bg-[#05070B] font-code text-[10px] text-[#64748B]">
                No unexpected OPEN APs, Evil-Twin SSID clones, or RSSI spikes detected.
              </div>
            ) : (
              <div className="max-h-28 overflow-y-auto rounded border border-[#2B1720] bg-[#070408] divide-y divide-[#1D1219] font-code text-[10px]">
                {wifiAlerts.map((al, idx) => {
                  const badgeClass =
                    al.label === 'EVIL TWIN'
                      ? 'border-[#FF4D5E]/80 bg-[#2A0E15] text-[#FF4D5E]'
                      : al.label === 'RSSI SPIKE'
                        ? 'border-[#FFD400]/80 bg-[#211A03] text-[#FFD400]'
                        : 'border-[#38BDF8]/75 bg-[#071826] text-[#38BDF8]';
                  return (
                    <div
                      key={`${al.label}-${al.bssid}-${idx}`}
                      data-testid={`wifi-alert-row-${idx}`}
                      className="px-2 py-1.5 space-y-0.5"
                    >
                      <div className="flex items-center justify-between gap-1.5">
                        <span
                          className={`px-1.5 py-0.5 rounded border text-[9px] font-bold tracking-wide shrink-0 ${badgeClass}`}
                        >
                          {al.label}
                        </span>
                        <span className="text-white font-semibold truncate flex-1">
                          {al.ssid || '<hidden>'}
                        </span>
                        <span className="text-[#CBD5E1] tabular-nums shrink-0">
                          CH {al.ch} · {al.rssi} dBm
                        </span>
                      </div>
                      <div className="flex items-center justify-between gap-2 text-[9px] text-[#94A3B8]">
                        <span className="truncate">{al.bssid}</span>
                        <span className="truncate text-[#CBD5E1]">{al.detail}</span>
                      </div>
                    </div>
                  );
                })}
              </div>
            )}
          </div>

          {/* Live Filtered AP Table */}
          <div
            data-testid="wifi-ap-list"
            className="max-h-28 overflow-y-auto rounded border border-[#151D2B] bg-[#05070B] divide-y divide-[#111827] font-code text-[10px]"
          >
            {filteredWifiAps.length === 0 ? (
              <div className="px-2 py-2 text-[#64748B]">
                No APs detected on CH {wifiRadarCh}.
              </div>
            ) : (
              filteredWifiAps.map((ap, idx) => (
                <div
                  key={`${ap.bssid}-${idx}`}
                  className="flex items-center justify-between gap-1.5 px-2 py-1"
                >
                  <div className="min-w-0 flex-1">
                    <div className="text-[#F1F5F9] truncate font-semibold">
                      {ap.ssid || '<hidden>'}
                    </div>
                    <div className="text-[9px] text-[#64748B] truncate">{ap.bssid}</div>
                  </div>
                  <span className="text-[#38BDF8] shrink-0">CH {ap.ch}</span>
                  <span className="text-[#FFD400] shrink-0">{ap.rssi} dBm</span>
                  <span
                    className={`shrink-0 ${
                      ap.sec === 'OPEN'
                        ? 'text-[#FF4D5E] font-bold'
                        : ap.sec === 'WPA3'
                          ? 'text-[#34D399]'
                          : 'text-[#94A3B8]'
                    }`}
                  >
                    {ap.sec}
                  </span>
                </div>
              ))
            )}
          </div>
        </div>
      )}

      {/* 5. Read-Only Rescue ISO / .img ConfigFS USB Mount */}
      {selectedPanel === 'iso' && (
        <div
          data-testid="iso-card"
          className={`p-3 rounded-lg border space-y-2 transition-all ${
            isoMounted
              ? 'bg-[#090803] border-[#FFD400]/65'
              : 'bg-[#070A10] border-[#1A2233]'
          }`}
        >
          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] font-bold uppercase tracking-[0.06em] text-white">
              Rescue ISO / .img · USB LUN
            </span>
            <span
              data-testid="iso-ro-badge"
              className={`font-code text-[10px] font-bold ${
                isoMounted ? 'text-[#FFD400]' : 'text-[#38BDF8]'
              }`}
            >
              {isoMounted ? formatIsoBadge(isoCdrom ? 1 : 0, true) : 'lun.0/ro=1 LOCKED'}
            </span>
          </div>

          <div className="flex items-center justify-between gap-2 text-[10px] font-code text-[#94A3B8]">
            <span>
              {isoMounted
                ? `Mounted: ${isoActiveName}`
                : `/card/iso/ (${isoList.length} bootable images)`}
            </span>
            <button
              type="button"
              data-testid="iso-rescan-btn"
              onClick={() =>
                void postSim('/api/sim/iso', { open: true, reload: true }, 'Failed to scan /card/iso.')
              }
              className="inline-flex items-center gap-1 h-6 px-1.5 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#38BDF8]/65 text-[#CBD5E1] hover:text-white"
            >
              <RefreshCw className="w-3 h-3" aria-hidden="true" />
              <span>Scan</span>
            </button>
          </div>

          {isoList.length === 0 ? (
            <div className="px-2.5 py-3 rounded border border-[#1A2233] bg-[#05070B] font-code text-[10px] text-[#64748B]">
              No .iso or .img files found in /card/iso/.
            </div>
          ) : (
            <div className="space-y-1">
              {isoList.map((img) => {
                const isSelected = isoIdx === img.index;
                const isLive = isoMounted && isoActiveName === img.name;
                return (
                  <div
                    key={img.name}
                    data-testid={`iso-item-${img.index}`}
                    className={`flex items-center justify-between gap-2 px-2 py-1.5 rounded border transition-colors ${
                      isLive
                        ? 'border-[#FFD400] bg-[#1F1803]'
                        : isSelected
                          ? 'border-[#38BDF8]/65 bg-[#081322]'
                          : 'border-[#1A2233] bg-[#05070B]'
                    }`}
                  >
                    <button
                      type="button"
                      onClick={() =>
                        void postSim('/api/sim/iso', { open: true, select: img.index }, 'ISO select failed.')
                      }
                      className="flex-1 min-w-0 text-left"
                    >
                      <div className="font-code text-[10px] font-semibold text-white truncate">
                        {img.name}
                      </div>
                      <div className="font-code text-[9px] text-[#94A3B8]">
                        {formatBytes(img.size_bytes)} · {img.is_iso ? 'ISO 9660 CD-ROM' : 'Raw MBR Disk'} · ro=1
                      </div>
                    </button>
                    {isLive ? (
                      <button
                        type="button"
                        data-testid="iso-eject-btn"
                        disabled={activeAction !== null}
                        onClick={() =>
                          void postSim('/api/sim/iso', { eject: true }, 'ISO eject failed.', 'iso-mount')
                        }
                        className="h-6 px-2 rounded border border-[#FFD400] bg-[#2B2004] text-[#FFD400] font-code text-[10px] font-bold shrink-0"
                      >
                        Eject
                      </button>
                    ) : (
                      <button
                        type="button"
                        data-testid={`iso-mount-btn-${img.index}`}
                        disabled={activeAction !== null || isoMounted}
                        onClick={() =>
                          void postSim(
                            '/api/sim/iso',
                            { open: true, mount: img.index },
                            'ISO mount failed.',
                            'iso-mount',
                          )
                        }
                        className="h-6 px-2 rounded border border-[#38BDF8]/65 bg-[#071422] hover:bg-[#0B1E33] disabled:opacity-45 text-[#38BDF8] font-code text-[10px] font-bold shrink-0"
                      >
                        Mount RO
                      </button>
                    )}
                  </div>
                );
              })}
            </div>
          )}

          <p className="font-code text-[9px] text-[#64748B]">
            Exposes /card/iso/*.iso via ConfigFS mass_storage.0 with lun.0/ro=1 (stops playback &amp; UAC2).
          </p>
        </div>
      )}

      {/* 5. Offline TOTP 2FA Vault & QR Renderer */}
      {selectedPanel === 'vault' && (
        <div
          data-testid="vault-card"
          className="p-3 rounded-lg border bg-[#070A10] border-[#1A2233] space-y-2"
        >
          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] font-bold uppercase tracking-[0.06em] text-white">
              Offline TOTP Vault · QR
            </span>
            <span
              data-testid="vault-rem-badge"
              className={`font-code text-[10px] ${vaultClockSynced ? 'text-[#38BDF8]' : 'text-[#FFD400]'}`}
            >
              {vaultClockSynced
                ? `${vaultFromCard ? '/card/vault.txt' : 'Demo'} · ${vaultRem}s`
                : 'CLOCK UNSYNCED'}
            </span>
          </div>

          {!vaultClockSynced && (
            <div className="px-2 py-1 rounded border border-[#FFD400]/50 bg-[#1F1803] text-[10px] text-[#FFD400]">
              Clock not set — sync via Wi-Fi or ADB for valid TOTP codes.
            </div>
          )}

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

      {/* 3. MicroSD Hex Viewer & SHA-256 Verifier */}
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

      {/* 4. USB-Serial (CDC-ACM) Pocket Console */}
      {selectedPanel === 'serial' && (
        <div
          data-testid="serial-console-card"
          className="p-3 rounded-lg border bg-[#070A10] border-[#1A2233] space-y-2.5"
        >
          <div className="flex items-center justify-between gap-2">
            <span className="text-[11px] font-bold uppercase tracking-[0.06em] text-white">
              USB-Serial · CDC-ACM Console
            </span>
            <span
              data-testid="serial-status-badge"
              className={`font-code tabular-nums text-[10px] font-bold ${
                serialFrozen ? 'text-[#FFD400]' : 'text-[#34D399]'
              }`}
            >
              {serialFrozen ? 'FROZEN' : 'LIVE'} · {serialBaud} 8N1
            </span>
          </div>

          <div className="flex items-center justify-between gap-2 font-code text-[10px] text-[#94A3B8]">
            <span data-testid="serial-port-label" className="text-[#38BDF8] truncate">
              {serialPort} (allowlisted)
            </span>
            <span className="tabular-nums shrink-0">
              {serialLines.length} lines · {serialBeacons} TX
            </span>
          </div>

          {/* Baud Rate Selector */}
          <div role="group" aria-label="USB-Serial baud rate" className="grid grid-cols-4 gap-1">
            {SERIAL_BAUD_RATES.map((baud) => (
              <button
                key={baud}
                type="button"
                data-testid={`serial-baud-${baud}`}
                aria-pressed={serialBaud === baud}
                onClick={() =>
                  void postSim(
                    '/api/sim/serial',
                    { open: true, baud },
                    'USB-Serial baud change failed.',
                  )
                }
                className={`h-6 rounded border font-code tabular-nums text-[10px] font-semibold transition-colors whitespace-nowrap ${
                  serialBaud === baud
                    ? 'border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                    : 'border-[#1C2537] bg-[#06090F] text-[#CBD5E1] hover:text-white'
                }`}
              >
                {baud}
              </button>
            ))}
          </div>

          {/* Beacon / Freeze / Clear Actions */}
          <div className="grid grid-cols-3 gap-1.5">
            <button
              type="button"
              data-testid="serial-beacon-btn"
              disabled={activeAction !== null}
              onClick={() =>
                void postSim(
                  '/api/sim/serial',
                  { open: true, beacon: true },
                  'Serial beacon TX failed.',
                  'serial-beacon',
                )
              }
              className="h-7 rounded border border-[#FFD400]/75 bg-[#1B1503] hover:bg-[#271E04] disabled:opacity-60 text-[#FFD400] font-code text-[10px] font-bold whitespace-nowrap"
            >
              {activeAction === 'serial-beacon' ? 'Sending…' : 'Send Beacon'}
            </button>
            <button
              type="button"
              data-testid="serial-freeze-btn"
              aria-pressed={serialFrozen}
              onClick={() =>
                void postSim(
                  '/api/sim/serial',
                  { open: true, frozen: !serialFrozen },
                  'Serial freeze toggle failed.',
                )
              }
              className={`h-7 rounded border font-code text-[10px] font-bold whitespace-nowrap ${
                serialFrozen
                  ? 'border-[#38BDF8] bg-[#071826] text-[#38BDF8]'
                  : 'border-[#1C2537] bg-[#06090F] hover:border-[#38BDF8]/65 text-[#CBD5E1] hover:text-white'
              }`}
            >
              {serialFrozen ? 'Resume RX' : 'Freeze RX'}
            </button>
            <button
              type="button"
              data-testid="serial-clear-btn"
              onClick={() =>
                void postSim(
                  '/api/sim/serial',
                  { open: true, clear: true },
                  'Serial clear failed.',
                )
              }
              className="h-7 rounded border border-[#1C2537] bg-[#06090F] hover:border-[#FF4D5E]/65 hover:text-[#FF4D5E] text-[#94A3B8] font-code text-[10px] font-semibold whitespace-nowrap"
            >
              Clear Log
            </button>
          </div>

          {/* Sanitized Monospace UART / Log Tailer */}
          <div
            data-testid="serial-log-output"
            className="max-h-40 overflow-y-auto rounded border border-[#151D2B] bg-[#04060A] p-2 font-code text-[10px] leading-relaxed space-y-0.5"
          >
            {serialLines.length === 0 ? (
              <div className="text-[#64748B]">
                Console cleared. Click Send Beacon or stream over {serialPort}.
              </div>
            ) : (
              serialLines.map((line, idx) => (
                <div
                  key={`${idx}-${line.slice(0, 12)}`}
                  className={
                    line.startsWith('TX>') || line.startsWith('[TX]')
                      ? 'text-[#FFD400] font-semibold'
                      : line.startsWith('READY>') || line.startsWith('[SYS]')
                        ? 'text-[#38BDF8]'
                        : 'text-[#CBD5E1]'
                  }
                >
                  {line}
                </div>
              ))
            )}
          </div>

          <p className="font-code text-[9px] text-[#64748B]">
            Read-only UART/log tailer + fixed status beacon. Control/ANSI escape bytes are stripped in C99.
          </p>
        </div>
      )}

      {selectedPanel === 'modem' && (
        <div className="p-2.5 rounded-lg border bg-[#070A10] border-[#1A2233] text-[10px] font-code text-[#94A3B8]">
          Audio FSK Modem TX on LCD (1008/1500 Hz, 3.5 mm jack). Loads custom payloads from /card/modem.txt; use Prev/Next + Play to transmit (TX only — V1 has no audio input).
        </div>
      )}
    </div>
  );
}
