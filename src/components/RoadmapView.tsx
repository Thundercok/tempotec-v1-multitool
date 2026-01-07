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
    name: 'player/src/ui.c + ui_theme.h + engine.c',
    area: 'Core Player & OLED Theme',
    state: 'Active',
    notes: 'FLAC & MP3 gapless ALSA playback, Genres, .m3u/.m3u8 playlists, synced .lrc lyrics, A-B repeat, on-device Device Name rename, and Ice Blue / Amber Pager / Monochrome OLED colorways.',
  },
  {
    name: 'player/src/cue.c + eq.c + autoeq.c + vis.c',
    area: 'CUE & Audio DSP',
    state: 'Active',
    notes: 'CUE sheet parser (75 fps CD-DA frames, INDEX 01 ranges, UTF-8 BOM), 5-band integer PEQ, AutoEQ importer, integer crossfeed, and 20-band FFT spectrum.',
  },
  {
    name: 'player/src/cover.c + jpeg.c + png.c',
    area: 'Album Art Decoders',
    state: 'Active',
    notes: 'Custom baseline/progressive JPEG and PNG decoders for folder covers and embedded FLAC PICTURE / MP3 APIC artwork; companion fetch/v1fetch.py for LRCLIB + Cover Art Archive.',
  },
  {
    name: 'player/src/v1_dac.c',
    area: 'Dual CS43131 · UAC2',
    state: 'Active · UAC2',
    notes: 'UAC2 asynchronous USB DAC engine, 44.1kHz–384kHz PCM sample rate switching, dual CS43131 lockstep hardware passthrough volume (0.5 dB steps), and guarded /dev/i2c-3 probing.',
  },
  {
    name: 'player/src/ducky.c + hidkbd.c + modem.c + wifi_ui.c',
    area: 'Pocket USB & RF Tools',
    state: 'Active',
    notes: 'BadUSB DuckyScript runner with dry-run validator & keystroke jitter (v1-hid), FSK acoustic Audio Modem, USB Mass Storage (v1-usbdisk), and wpa_cli Wi-Fi scanner/join UI.',
  },
  {
    name: 'player/src/toolbox.c',
    area: 'Pocket Lab Primitives',
    state: 'Active · C99',
    notes: 'Zero-dependency FIPS 180-4 SHA-256, 8-byte LCD Hex/ASCII formatter, RFC 6238 6-digit TOTP, ISO/IEC 18004 QR v3-L (29×29), 24-code IR + Flipper .ir parser + TV-B-Gone sweep, and 20Hz–20kHz SigGen with L=-R inversion.',
  },
  {
    name: 'player/src/v1_display.c',
    area: 'ST7789 Display',
    state: 'Active',
    notes: '240×320 RGB565 double-buffered /dev/fb0 (240×640 virtual, 8080 8-bit bus lcd_st7789_8080_8bit) with partial dirty-window descriptor builder.',
  },
];

const OVERHAUL_PHASES: RoadmapPhase[] = [
  {
    index: '01',
    title: 'Identity, ReplayGain, CUE Splitting & AutoEQ Picker',
    status: 'Implemented · Host',
    summary: 'Settings device-name & OLED colorway switcher, ReplayGain normalization, single-file FLAC + .CUE chapter splitting, and parametric AutoEQ picker.',
    details: [
      'MODE_CUE opens .cue sheets from Library or workbench and jumps directly to chapter timestamps via engine_play_at()',
      'ReplayGain (Off / Track / Album) and /card/AutoEQ EqualizerAPO profiles (HD 650, Blessing 3, MDR-7506) switch live',
      'Still open on physical device: long-session gapless verification and ReplayGain clipping check on CS43131',
    ],
  },
  {
    index: '02',
    title: 'USB Gadget Suite: BadUSB, UAC2, USB Net & Pocket Drop',
    status: 'Implemented · Host',
    summary: 'Single-UDC exclusive USB-C gadgets for UAC2 DAC, MSC storage, BadUSB HID, and RNDIS/ECM pocket HTTP file drop.',
    details: [
      'Tools > USB Net (MODE_USBNET) configures usb0 10.66.0.1/24 + HTTP Drop :8080 with POSIX socket probe and microSD file drop',
      'BadUSB dry-run validator & bounded keystroke jitter active in ducky.c; folder browser & abort key still open',
      'Still open on physical Linux 4.4 hardware: ConfigFS RNDIS gadget enumeration, CDC-ACM serial, and Read-Only ISO mode',
    ],
  },
  {
    index: '03',
    title: '3.5mm Audio-to-IR Sweep, Custom .ir & Audio Lab SigGen',
    status: 'Implemented · Host',
    summary: 'Dual CS43131 headphone output drives 19 kHz inverted-stereo IR remotes, TV-B-Gone power sweeps, and a pocket signal/sweep generator.',
    details: [
      '24 built-in TV/Projector presets + Flipper /card/ir/*.ir loader + one-button Power Sweep ("TV-B-Gone") in Tools > IR Blaster',
      'Tools > SigGen emits Sine, Square, Pink Noise, and 20 Hz–20 kHz log sweeps with L=-R polarity inversion and LCD oscilloscope',
      'Still open on physical device: real 3.5 mm dual-IR LED optical range measurement and two-way FSK terminal UI',
    ],
  },
  {
    index: '04',
    title: 'Wi-Fi Radar & Pocket Net Diagnostics',
    status: 'Planned',
    summary: 'Expand wifi_ui.c and Linux 4.4 procfs/net tooling for passive RF channel visibility and fast field connectivity checks.',
    details: [
      'Passive AP & Channel Radar: live RSSI/channel congestion graph, Open/WPA2/WPA3 breakdown, and microSD BSSID logger',
      'Pocket Net Diagnostics: quick ping, TCP port reachability check, ARP neighbor viewer, and dmesg/interface snapshot exporter',
      'Strict read-only / authorized-lab defaults using native Linux 4.4 tools within the 64 MB RAM ceiling',
    ],
  },
  {
    index: '05',
    title: 'Offline TOTP 2FA Vault, QR Display & Hex/SHA-256 Inspector',
    status: 'Implemented · Host',
    summary: 'Self-contained offline security utilities rendered crisply on the 240×320 pixel LCD with zero external dependencies.',
    details: [
      'Tools > 2FA Vault renders live RFC 6238 6-digit TOTP codes, 30s countdown bar, and a real 29×29 Version 3-L QR code',
      'Tools > Hex / SHA-256 browses microSD files in scrollable 8-byte hex/ASCII rows and verifies full FIPS 180-4 SHA-256 digests',
      'Still open on physical device: custom user-provided TOTP seed import from microSD',
    ],
  },
  {
    index: '06',
    title: 'P0 / P1 · GLIBC 2.22 ABI & Real-Hardware Audio Validation',
    status: 'Active',
    summary: 'Preserve the TempoTec V1 hardware, enforce GLIBC <= 2.22 ABI compatibility, and measure real ALSA/CS43131 audio behavior.',
    details: [
      'Verify every MIPS32r2 ELF via make -C player elf-report (<= GLIBC_2.22) and keep all 7 NAND partition backups safe',
      'Run extended FLAC/MP3 sessions on device checking gapless transitions, underruns, ReplayGain headroom, and RSS/CPU',
      'Attach live uac_sa gadget & HID consumer controls (/dev/hidg0) for on-device UAC2 USB DAC verification',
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
    label: 'Verify MIPS32r2 ELF & GLIBC <= 2.22 ABI (player/tools/elf_report.sh)',
    cmd: 'make -C player elf-report OUT=build/player.v1',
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
              const isImplemented = phase.status.startsWith('Implemented');
              const isGold =
                isImplemented ||
                phase.status === 'Backlog' ||
                phase.status === 'Active';
              return (
                <article
                  key={phase.index}
                  className={`rounded-xl border p-5 space-y-3 bg-[#070A10] ${
                    isImplemented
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
