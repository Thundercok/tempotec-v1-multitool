import { useState } from 'react';
import { Check, Copy } from 'lucide-react';

interface RoadmapPhase {
  index: string;
  title: string;
  status: string;
  summary: string;
  details: string[];
}

const LIVE_MODULES = [
  {
    name: 'player/src/wifi_ui.c',
    area: 'Wi-Fi Settings',
    state: 'Active',
    notes: 'wpa_cli scan_results, character-strip password input, and wlan0 join flow under Settings.',
  },
  {
    name: 'player/src/v1_display.c',
    area: 'ST7789 Display',
    state: 'Active',
    notes: '240×320 RGB565 double-buffered /dev/fb0 (240×640 virtual, 8080 8-bit bus lcd_st7789_8080_8bit) with partial dirty-window descriptor builder.',
  },
  {
    name: 'player/src/v1_dac.c',
    area: 'Dual CS43131 · UAC2',
    state: 'Active · UAC2',
    notes: 'UAC2 asynchronous USB DAC engine, 44.1kHz–384kHz PCM sample rate switching, dual CS43131 lockstep hardware passthrough volume (0.5 dB steps), and guarded /dev/i2c-3 probing.',
  },
  {
    name: 'player/src/ui.c + engine.c',
    area: 'Core Player',
    state: 'Active',
    notes: 'FLAC and MP3 gapless ALSA playback, background tag index, Vietnamese UTF-8, queue, Tools (USB DAC, USB storage, Wi-Fi), key lock, and Thundercock device identity.',
  },
];

const OVERHAUL_PHASES: RoadmapPhase[] = [
  {
    index: '01',
    title: 'P0 · Reproducible Build & GLIBC 2.22 ABI',
    status: 'Active',
    summary: 'Preserve the device and close the reproducibility gaps documented in docs/build.md before shipping new binaries.',
    details: [
      'Keep all 7 NAND partition backups and SHA-256 hashes in at least two off-device locations',
      'Capture exact Colima VM, MIPS32r2 cross-compiler/sysroot, and ALSA inputs from the build host',
      'Verify every ELF via readelf -V -W to enforce <= GLIBC_2.22 compatibility (host tests alone do not prove ABI)',
    ],
  },
  {
    index: '02',
    title: 'P1 · Audio-Path Validation & Reliability',
    status: 'Next',
    summary: 'Validate the full path from FLAC/MP3 files to headphone output with objective measurements before making playback claims.',
    details: [
      'Long-session FLAC/MP3 runs checking gapless transitions, underruns, RSS/CPU, and reboot persistence',
      'Trace exact ALSA format, sample-rate routing, ReplayGain headroom, and CS43131 register state',
      'Test glyph fallback within 64 MB RAM and keep music library files strictly read-only',
    ],
  },
  {
    index: '03',
    title: 'USB DAC Mode (UAC2)',
    status: 'Implemented',
    summary: 'UAC2 asynchronous streaming core, 44.1kHz–384kHz PCM switching, and dual CS43131 hardware passthrough volume implemented in v1_dac.c and UI.',
    details: [
      'Pure-integer 16.16 async Isochronous feedback calculation and 8-rate PCM clock staging (44.1k–384k)',
      'Lockstep dual CS43131 PCM_VOL_A/B hardware passthrough attenuation (0.0 to -96.0 dB in 0.5 dB steps)',
      'Remaining on-device hardware task: attach live uac_sa gadget & HID consumer controls (/dev/hidg0)',
    ],
  },
  {
    index: '04',
    title: 'P2 · Pocket Linux Research Toolbox',
    status: 'Planned',
    summary: 'Small, fast, read-only inspection tools built on existing Linux 4.4 sysfs/procfs interfaces—no external ESP32 or radio hardware required.',
    details: [
      'System & hardware inspector: kernel build, CPU/RSS, AXP2101 battery, mounts, and loaded modules',
      'Network diagnostics: Wi-Fi scan, interface/route checks, DNS lookup, and readable dmesg/syslog viewer',
      'Diagnostic snapshot export over microSD or ADB; external radio/link/ experiments stay out of core builds',
    ],
  },
  {
    index: '05',
    title: 'Custom Device Name (Self-Rename)',
    status: 'Backlog',
    summary: 'On-device Settings UI to rename the player from its active "Thundercock" default without editing flash files manually.',
    details: [
      'Reuses the button-driven 7-cell character reel (Prev/Next/Play) already proven in Search and Wi-Fi',
      'Persists custom name to /usr/data/player/device_name (already loaded at startup in ui_init)',
      'Syncs across the Home top status row, Startup splash, and USB DAC gadget product descriptor',
    ],
  },
];

const QUICK_COMMANDS = [
  {
    id: 'check',
    label: 'Host C Tests & Driver Checks (not a MIPS ABI proof)',
    cmd: 'make -C player clean && make -C player check',
  },
  {
    id: 'device',
    label: 'Cross-Compile V1 Binary (Colima MIPS Toolchain)',
    cmd: 'make -C player device CC=mipsel-rockbox-linux-gnu-gcc OUT=build/player.v1',
  },
  {
    id: 'abi',
    label: 'Verify ELF & Required GLIBC <= 2.22 Symbol Versions',
    cmd: 'file player/build/player.v1 && readelf -V -W player/build/player.v1',
  },
  {
    id: 'deploy',
    label: 'Push & Restart Player over ADB (check running process first)',
    cmd: "adb push player/build/player.v1 /usr/data/player/bin/player && adb shell 'chmod 755 /usr/data/player/bin/player && start-stop-daemon -S -b -x /usr/data/player/start.sh'",
  },
];

export function RoadmapView() {
  const [copiedId, setCopiedId] = useState<string | null>(null);

  const copyCommand = (id: string, cmd: string) => {
    navigator.clipboard?.writeText(cmd).then(() => {
      setCopiedId(id);
      setTimeout(() => setCopiedId((prev) => (prev === id ? null : prev)), 1400);
    });
  };

  return (
    <div className="flex-1 overflow-y-auto bg-black">
      <div className="max-w-5xl mx-auto px-6 py-10 space-y-12">
        {/* Header */}
        <section className="space-y-3 border-b border-[#1A2232] pb-8">
          <p className="font-code text-xs text-[#FFD400]">
            THUNDERCOCK · Ingenic X1600E · MIPS32r2 o32 · Linux 4.4.94 · glibc 2.22 · 64 MB RAM
          </p>
          <h1 className="text-2xl sm:text-3xl font-semibold tracking-tight text-white max-w-2xl [text-wrap:balance]">
            TempoTec V1 Pocket Linux Lab
          </h1>
          <p className="text-sm text-[#94A3B8] max-w-2xl leading-relaxed">
            Software-first roadmap: preserve the hardware, validate the local C player (
            <code className="font-code text-[#CBD5E1]">ui.c</code>,{' '}
            <code className="font-code text-[#CBD5E1]">v1_dac.c</code>,{' '}
            <code className="font-code text-[#CBD5E1]">wifi_ui.c</code>,{' '}
            <code className="font-code text-[#CBD5E1]">audio.c</code>), and build small read-only
            Linux research tools without extra external hardware or reflashing.
          </p>
        </section>

        {/* Active Firmware Modules */}
        <section className="space-y-4">
          <div className="flex items-baseline justify-between gap-4">
            <h2 className="text-base font-semibold text-white">Active C Modules</h2>
            <span className="text-xs text-[#64748B]">Verified via host GCC -Wall -Wextra</span>
          </div>

          <div className="overflow-x-auto rounded-xl border border-[#1A2232] bg-[#070A10]">
            <table className="w-full text-left border-collapse text-xs">
              <thead>
                <tr className="border-b border-[#1A2232] text-[#94A3B8]">
                  <th className="py-3 px-4 font-medium">Module</th>
                  <th className="py-3 px-4 font-medium">Subsystem</th>
                  <th className="py-3 px-4 font-medium">Status</th>
                  <th className="py-3 px-4 font-medium">Scope</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-[#141C2B]">
                {LIVE_MODULES.map((mod) => (
                  <tr key={mod.name} className="hover:bg-[#0D1320]">
                    <td className="py-3 px-4 font-code text-[#93C5FD] whitespace-nowrap">
                      {mod.name}
                    </td>
                    <td className="py-3 px-4 text-[#F1F5F9] whitespace-nowrap">{mod.area}</td>
                    <td
                      className={`py-3 px-4 font-code whitespace-nowrap ${
                        mod.state.includes('UAC2') ? 'text-[#FFD400] font-semibold' : 'text-[#4ADE80]'
                      }`}
                    >
                      {mod.state}
                    </td>
                    <td className="py-3 px-4 text-[#94A3B8] leading-relaxed">{mod.notes}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        </section>

        {/* Roadmap & Backlog */}
        <section className="space-y-4">
          <div className="flex items-baseline justify-between gap-4">
            <h2 className="text-base font-semibold text-white">Roadmap &amp; Backlog</h2>
            <span className="text-xs text-[#64748B]">Synced from docs/roadmap.md &amp; docs/build.md</span>
          </div>

          <div className="grid grid-cols-1 md:grid-cols-2 gap-5">
            {OVERHAUL_PHASES.map((phase) => {
              const isGold =
                phase.status === 'Implemented' ||
                phase.status === 'Backlog' ||
                phase.status === 'Active';
              return (
                <article
                  key={phase.index}
                  className={`rounded-xl border p-5 space-y-3 bg-[#070A10] ${
                    phase.status === 'Implemented'
                      ? 'border-[#FFD400]/55 shadow-[0_0_16px_rgba(255,212,0,0.1)]'
                      : 'border-[#1A2232]'
                  }`}
                >
                  <div className="flex items-center justify-between gap-3 text-xs text-[#94A3B8]">
                    <span className="font-code text-[#FFD400] font-semibold">{phase.index}</span>
                    <span
                      className={`font-code text-[11px] font-semibold ${
                        isGold ? 'text-[#FFD400]' : 'text-[#94A3B8]'
                      }`}
                    >
                      {phase.status}
                    </span>
                  </div>
                  <h3 className="text-sm font-semibold text-white">{phase.title}</h3>
                  <p className="text-xs text-[#94A3B8] leading-relaxed">{phase.summary}</p>
                  <ul className="space-y-1.5 pt-2 border-t border-[#141C2B] text-xs text-[#CBD5E1]">
                    {phase.details.map((item) => (
                      <li key={item} className="leading-relaxed text-[#94A3B8]">
                        · {item}
                      </li>
                    ))}
                  </ul>
                </article>
              );
            })}
          </div>
        </section>

        {/* Build & Deploy Commands */}
        <section className="space-y-4 pb-6">
          <h2 className="text-base font-semibold text-white">Build, ABI &amp; Device Commands</h2>
          <div className="divide-y divide-[#1A2232] rounded-xl border border-[#1A2232] bg-[#070A10]">
            {QUICK_COMMANDS.map((item) => (
              <div key={item.id} className="p-4 flex flex-col sm:flex-row sm:items-center justify-between gap-3">
                <div className="min-w-0 space-y-1">
                  <div className="text-xs font-medium text-[#CBD5E1]">{item.label}</div>
                  <code className="block font-code text-[11px] text-[#93C5FD] break-all">
                    {item.cmd}
                  </code>
                </div>
                <button
                  type="button"
                  onClick={() => copyCommand(item.id, item.cmd)}
                  className="self-start sm:self-center flex items-center gap-1.5 px-3 py-1.5 rounded-md bg-[#0D1320] hover:bg-[#151E32] border border-[#1E2A40] hover:border-[#FFD400]/55 text-xs text-[#CBD5E1] hover:text-white transition-colors whitespace-nowrap shrink-0"
                >
                  {copiedId === item.id ? (
                    <Check className="w-3.5 h-3.5 text-[#22C55E]" aria-hidden="true" />
                  ) : (
                    <Copy className="w-3.5 h-3.5" aria-hidden="true" />
                  )}
                  <span>{copiedId === item.id ? 'Copied' : 'Copy'}</span>
                </button>
              </div>
            ))}
          </div>
        </section>
      </div>
    </div>
  );
}
