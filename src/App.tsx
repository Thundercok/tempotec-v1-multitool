import React, { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  AlertTriangle,
  Check,
  CheckCircle2,
  Copy,
  Cpu,
  Download,
  FileCode2,
  Monitor,
  Play,
  Plus,
  RotateCcw,
  Terminal,
  Trash2,
  XCircle,
} from 'lucide-react';
import { COMPILER_PRESETS, type FirmwareFile } from './firmware/v1FirmwareTemplates';
import { V1LiveScreen } from './components/V1LiveScreen';

interface ToolchainInfo {
  compiler: string;
  hostArch: string;
  platform: string;
  standards: string[];
  optLevels: string[];
  mipsTarget: string;
}

interface CompileDiagnostic {
  file: string;
  line: number;
  column: number;
  severity: 'error' | 'warning' | 'note';
  message: string;
}

interface ElfSectionSize {
  file: string;
  text: number;
  data: number;
  bss: number;
  total: number;
}

interface CompileResponse {
  ok: boolean;
  exitCode: number;
  durationMs: number;
  command: string;
  stdout: string;
  stderr: string;
  diagnostics: CompileDiagnostic[];
  sections: ElfSectionSize[];
  totalSection: ElfSectionSize | null;
  assembly: string;
  error?: string;
}

type OutputTab = 'output' | 'size' | 'asm' | 'mips';
type CompileMode = 'link' | 'compile' | 'asm';
type CStd = 'c99' | 'c11';
type OptLevel = 'O0' | 'O2' | 'Os';

const V1_TOTAL_RAM_BYTES = 64 * 1024 * 1024;
const FILENAME_RE = /^[a-zA-Z0-9_]+\.[ch]$/;

function formatBytes(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KiB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MiB`;
}

function triggerDownload(filename: string, content: string) {
  const blob = new Blob([content], { type: 'text/plain;charset=utf-8' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  URL.revokeObjectURL(url);
}

function buildShellBundle(files: FirmwareFile[]): string {
  const lines: string[] = [
    '#!/usr/bin/env sh',
    '# TempoTec Variations V1 C99 Firmware Source Bundle',
    'set -eu',
    'mkdir -p tempotec-v1-c99',
    'cd tempotec-v1-c99',
    '',
  ];
  for (const file of files) {
    const eof = `EOF_${file.name.replace(/[^a-zA-Z0-9]/g, '_').toUpperCase()}`;
    lines.push(`cat <<'${eof}' > "${file.name}"`);
    lines.push(file.content);
    lines.push(eof);
    lines.push('');
  }
  lines.push('echo "Unpacked TempoTec V1 C99 project into ./tempotec-v1-c99"');
  lines.push('echo "Run: cd tempotec-v1-c99 && make host   (or: make mips)"');
  return lines.join('\n');
}

export function App() {
  const [workspaceView, setWorkspaceView] = useState<'screen' | 'compiler'>('screen');
  const [presetId, setPresetId] = useState<string>('tempotec-v1');
  const [files, setFiles] = useState<FirmwareFile[]>(() =>
    COMPILER_PRESETS[0].files.map((f) => ({ ...f })),
  );
  const [activeFileName, setActiveFileName] = useState<string>(COMPILER_PRESETS[0].files[0].name);

  const [std, setStd] = useState<CStd>('c99');
  const [optLevel, setOptLevel] = useState<OptLevel>('O2');
  const [strictWarnings, setStrictWarnings] = useState<boolean>(true);
  const [mode, setMode] = useState<CompileMode>('link');
  const [editorFont, setEditorFont] = useState<'mono' | 'pixel'>('mono');

  const [toolchain, setToolchain] = useState<ToolchainInfo | null>(null);
  const [isCompiling, setIsCompiling] = useState<boolean>(false);
  const [result, setResult] = useState<CompileResponse | null>(null);
  const [activeTab, setActiveTab] = useState<OutputTab>('output');
  const [asmFilter, setAsmFilter] = useState<string>('');
  const [copiedId, setCopiedId] = useState<string | null>(null);

  const [addingFile, setAddingFile] = useState<boolean>(false);
  const [newFileName, setNewFileName] = useState<string>('');
  const [newFileError, setNewFileError] = useState<string>('');

  const textareaRef = useRef<HTMLTextAreaElement | null>(null);
  const gutterRef = useRef<HTMLDivElement | null>(null);

  const activeFile = useMemo(
    () => files.find((f) => f.name === activeFileName) ?? files[0],
    [files, activeFileName],
  );

  const lineCount = useMemo(
    () => (activeFile ? activeFile.content.split('\n').length : 1),
    [activeFile],
  );

  const diagnosticsByFile = useMemo(() => {
    const map = new Map<string, { errors: number; warnings: number }>();
    if (!result?.diagnostics) return map;
    for (const d of result.diagnostics) {
      const prev = map.get(d.file) ?? { errors: 0, warnings: 0 };
      if (d.severity === 'error') prev.errors += 1;
      else if (d.severity === 'warning') prev.warnings += 1;
      map.set(d.file, prev);
    }
    return map;
  }, [result]);

  const activeFileErrorLines = useMemo(() => {
    const set = new Set<number>();
    if (!result?.diagnostics || !activeFile) return set;
    for (const d of result.diagnostics) {
      if (d.file === activeFile.name && (d.severity === 'error' || d.severity === 'warning')) {
        set.add(d.line);
      }
    }
    return set;
  }, [result, activeFile]);

  const runCompile = useCallback(
    async (overrideFiles?: FirmwareFile[], overrideMode?: CompileMode) => {
      const targetFiles = overrideFiles ?? files;
      const targetMode = overrideMode ?? mode;
      setIsCompiling(true);
      try {
        const fileMap: Record<string, string> = {};
        for (const f of targetFiles) {
          if (f.name.endsWith('.c') || f.name.endsWith('.h')) {
            fileMap[f.name] = f.content;
          }
        }
        const asmFile = activeFileName.endsWith('.c')
          ? activeFileName
          : targetFiles.find((f) => f.name.endsWith('.c'))?.name;

        const resp = await fetch('/api/compile', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({
            files: fileMap,
            std,
            optLevel,
            strictWarnings,
            mode: targetMode,
            asmFile,
          }),
        });
        const data = (await resp.json()) as CompileResponse;
        if (!resp.ok) {
          setResult({
            ok: false,
            exitCode: 1,
            durationMs: 0,
            command: 'gcc',
            stdout: '',
            stderr: data.error || `HTTP ${resp.status}`,
            diagnostics: [],
            sections: [],
            totalSection: null,
            assembly: '',
          });
          setActiveTab('output');
        } else {
          setResult(data);
          if (!data.ok) {
            setActiveTab('output');
          } else if (targetMode === 'asm') {
            setActiveTab('asm');
          }
        }
      } catch (err) {
        setResult({
          ok: false,
          exitCode: 1,
          durationMs: 0,
          command: 'gcc',
          stdout: '',
          stderr: err instanceof Error ? err.message : 'Network error calling /api/compile',
          diagnostics: [],
          sections: [],
          totalSection: null,
          assembly: '',
        });
        setActiveTab('output');
      } finally {
        setIsCompiling(false);
      }
    },
    [files, mode, activeFileName, std, optLevel, strictWarnings],
  );

  useEffect(() => {
    let active = true;
    fetch('/api/toolchain')
      .then((r) => r.json())
      .then((info: ToolchainInfo) => {
        if (active) setToolchain(info);
      })
      .catch(() => {});
    return () => {
      active = false;
    };
  }, []);

  const didInitialCompile = useRef(false);
  useEffect(() => {
    if (didInitialCompile.current) return;
    didInitialCompile.current = true;
    void runCompile();
  }, [runCompile]);

  useEffect(() => {
    const onKeyDown = (e: KeyboardEvent) => {
      if ((e.ctrlKey || e.metaKey) && e.key === 'Enter') {
        e.preventDefault();
        void runCompile();
      }
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [runCompile]);

  const handleLoadPreset = (id: string) => {
    const preset = COMPILER_PRESETS.find((p) => p.id === id);
    if (!preset) return;
    const cloned = preset.files.map((f) => ({ ...f }));
    setPresetId(id);
    setFiles(cloned);
    setActiveFileName(cloned[0].name);
    setAddingFile(false);
    setNewFileError('');
    void runCompile(cloned);
  };

  const handleResetCurrent = () => {
    handleLoadPreset(presetId);
  };

  const handleCodeChange = (nextContent: string) => {
    setFiles((prev) =>
      prev.map((f) => (f.name === activeFileName ? { ...f, content: nextContent } : f)),
    );
  };

  const handleEditorKeyDown = (e: React.KeyboardEvent<HTMLTextAreaElement>) => {
    if (e.key === 'Tab') {
      e.preventDefault();
      const el = e.currentTarget;
      const start = el.selectionStart;
      const end = el.selectionEnd;
      const value = el.value;
      const next = `${value.slice(0, start)}    ${value.slice(end)}`;
      handleCodeChange(next);
      requestAnimationFrame(() => {
        el.selectionStart = start + 4;
        el.selectionEnd = start + 4;
      });
    }
  };

  const handleEditorScroll = () => {
    if (textareaRef.current && gutterRef.current) {
      gutterRef.current.scrollTop = textareaRef.current.scrollTop;
    }
  };

  const handleJumpToDiagnostic = (diag: CompileDiagnostic) => {
    if (!files.some((f) => f.name === diag.file)) return;
    setActiveFileName(diag.file);
    requestAnimationFrame(() => {
      const target = files.find((f) => f.name === diag.file);
      const el = textareaRef.current;
      if (!target || !el) return;
      const lines = target.content.split('\n');
      let offset = 0;
      for (let i = 0; i < Math.min(diag.line - 1, lines.length); i++) {
        offset += lines[i].length + 1;
      }
      offset += Math.max(0, diag.column - 1);
      el.focus();
      el.setSelectionRange(offset, offset);
      const approxLineH = 20;
      el.scrollTop = Math.max(0, (diag.line - 6) * approxLineH);
      handleEditorScroll();
    });
  };

  const handleCreateFile = (e: React.FormEvent) => {
    e.preventDefault();
    const trimmed = newFileName.trim();
    if (!FILENAME_RE.test(trimmed)) {
      setNewFileError('Use alphanumeric/underscore + .c or .h');
      return;
    }
    if (files.some((f) => f.name === trimmed)) {
      setNewFileError('File already exists');
      return;
    }
    const isHeader = trimmed.endsWith('.h');
    const guard = trimmed.toUpperCase().replace(/[^A-Z0-9]/g, '_');
    const initialContent = isHeader
      ? `#ifndef ${guard}\n#define ${guard}\n\n#include <stdint.h>\n\n#endif /* ${guard} */\n`
      : `#include <stdint.h>\n\n`;

    const created: FirmwareFile = {
      name: trimmed,
      language: isHeader ? 'h' : 'c',
      description: isHeader ? 'Custom header' : 'Custom C source',
      content: initialContent,
    };
    setFiles((prev) => [...prev, created]);
    setActiveFileName(trimmed);
    setNewFileName('');
    setNewFileError('');
    setAddingFile(false);
  };

  const handleDeleteFile = (name: string) => {
    if (files.length <= 1) return;
    const next = files.filter((f) => f.name !== name);
    setFiles(next);
    if (activeFileName === name) {
      setActiveFileName(next[0].name);
    }
  };

  const copyText = (id: string, text: string) => {
    navigator.clipboard?.writeText(text).then(() => {
      setCopiedId(id);
      setTimeout(() => setCopiedId((prev) => (prev === id ? null : prev)), 1400);
    });
  };

  const filteredAssembly = useMemo(() => {
    if (!result?.assembly) return '';
    const q = asmFilter.trim().toLowerCase();
    if (!q) return result.assembly;
    const lines = result.assembly.split('\n');
    const matched: string[] = [];
    for (let i = 0; i < lines.length; i++) {
      if (lines[i].toLowerCase().includes(q)) {
        const start = Math.max(0, i - 1);
        const end = Math.min(lines.length, i + 18);
        matched.push(...lines.slice(start, end), '---');
        i = end;
      }
    }
    return matched.length > 0 ? matched.join('\n') : `No assembly lines matched "${asmFilter}".`;
  }, [result?.assembly, asmFilter]);

  const mipsCrossCmd = `mipsel-linux-gnu-gcc -std=${std} -${optLevel} -march=mips32r2 -mtune=xburst -msoft-float -Wall -Wextra -fno-strict-aliasing ${files
    .filter((f) => f.name.endsWith('.c'))
    .map((f) => f.name)
    .join(' ')} -Wl,--gc-sections -s -o v1_firmware_mips`;

  const dockerCrossCmd = `docker run --rm -v "$PWD:/src" -w /src dockcross/linux-mipsel-lts bash -c '${mipsCrossCmd}'`;

  const totalRamBytes = result?.totalSection
    ? result.totalSection.data + result.totalSection.bss
    : 0;
  const totalRamPct = (totalRamBytes / V1_TOTAL_RAM_BYTES) * 100;

  return (
    <div className="h-screen w-screen overflow-hidden flex flex-col bg-[#0B0C10] text-[#EEF1F7] select-none">
      <header className="h-11 shrink-0 border-b border-[#222634] bg-[#101219] px-3 flex items-center justify-between gap-2 overflow-x-auto">
        <div className="flex items-center gap-2.5 shrink-0">
          <div className="flex items-center gap-1.5 bg-[#2563EB] text-white px-2 py-0.5 text-xs font-bold tracking-wider">
            <Terminal className="w-3.5 h-3.5" />
            <span>V1·ROM</span>
          </div>
          <div className="flex items-center border border-[#2A3042] bg-[#161924]">
            <button
              type="button"
              onClick={() => setWorkspaceView('screen')}
              className={`flex items-center gap-1.5 px-2.5 py-1 text-xs font-bold transition-colors ${
                workspaceView === 'screen'
                  ? 'bg-[#2563EB] text-white'
                  : 'text-[#9AA4B8] hover:text-white'
              }`}
            >
              <Monitor className="w-3.5 h-3.5" />
              <span>LIVE V1 SCREEN</span>
            </button>
            <button
              type="button"
              onClick={() => setWorkspaceView('compiler')}
              className={`flex items-center gap-1.5 px-2.5 py-1 text-xs font-bold transition-colors ${
                workspaceView === 'compiler'
                  ? 'bg-[#2563EB] text-white'
                  : 'text-[#9AA4B8] hover:text-white'
              }`}
            >
              <FileCode2 className="w-3.5 h-3.5" />
              <span>C99 COMPILER</span>
            </button>
          </div>
          {workspaceView === 'compiler' && (
            <>
              <div className="h-4 w-px bg-[#222634]" />
              <select
                aria-label="Project Preset"
                value={presetId}
                onChange={(e) => handleLoadPreset(e.target.value)}
                className="bg-[#161924] border border-[#2A3042] text-[#EEF1F7] text-xs px-2 py-1 focus:outline-none focus:border-[#2563EB]"
              >
                {COMPILER_PRESETS.map((p) => (
                  <option key={p.id} value={p.id}>
                    {p.label}
                  </option>
                ))}
              </select>
            </>
          )}
        </div>

        {workspaceView === 'screen' ? (
          <div className="text-[11px] text-[#8E98AD] shrink-0 hidden md:block">
            Running real <code className="text-[#93C5FD]">player/src/*.c</code> ·{' '}
            {toolchain ? toolchain.compiler.split(')')[0] + ')' : 'GCC'}
          </div>
        ) : (
        <div className="flex items-center gap-1.5 shrink-0">
          <select
            aria-label="C Standard"
            value={std}
            onChange={(e) => setStd(e.target.value as CStd)}
            className="bg-[#161924] border border-[#2A3042] text-[#D7DFEE] text-xs px-1.5 py-1 focus:outline-none focus:border-[#2563EB]"
          >
            <option value="c99">-std=c99</option>
            <option value="c11">-std=c11</option>
          </select>

          <select
            aria-label="Optimization Level"
            value={optLevel}
            onChange={(e) => setOptLevel(e.target.value as OptLevel)}
            className="bg-[#161924] border border-[#2A3042] text-[#D7DFEE] text-xs px-1.5 py-1 focus:outline-none focus:border-[#2563EB]"
          >
            <option value="O0">-O0</option>
            <option value="O2">-O2</option>
            <option value="Os">-Os</option>
          </select>

          <select
            aria-label="Build Mode"
            value={mode}
            onChange={(e) => setMode(e.target.value as CompileMode)}
            className="bg-[#161924] border border-[#2A3042] text-[#D7DFEE] text-xs px-1.5 py-1 focus:outline-none focus:border-[#2563EB]"
          >
            <option value="link">Link ELF</option>
            <option value="compile">Objects (-c)</option>
            <option value="asm">Asm (-S)</option>
          </select>

          <button
            type="button"
            onClick={() => setStrictWarnings((v) => !v)}
            className={`px-2 py-1 text-xs border transition-colors ${
              strictWarnings
                ? 'bg-[#1D2B4C] border-[#2563EB] text-[#93C5FD]'
                : 'bg-[#161924] border-[#2A3042] text-[#8E98AD]'
            }`}
            title="Toggle -Werror -Wshadow"
          >
            -Werror
          </button>

          <button
            type="button"
            onClick={() => void runCompile()}
            disabled={isCompiling}
            className="flex items-center gap-1.5 bg-[#2563EB] hover:bg-[#1D4ED8] disabled:opacity-60 text-white px-3 py-1 text-xs font-bold tracking-wide transition-colors"
            title="Compile with real GCC (Ctrl+Enter)"
          >
            <Play className="w-3.5 h-3.5 fill-current" />
            <span>{isCompiling ? 'BUILDING...' : 'COMPILE'}</span>
          </button>

          <button
            type="button"
            onClick={() => triggerDownload('unpack_v1_firmware.sh', buildShellBundle(files))}
            className="flex items-center gap-1 bg-[#161924] hover:bg-[#1E2333] border border-[#2A3042] text-[#D7DFEE] px-2.5 py-1 text-xs transition-colors"
            title="Download all project files + Makefile as unpack script"
          >
            <Download className="w-3.5 h-3.5" />
            <span className="hidden md:inline">BUNDLE</span>
          </button>
        </div>
        )}
      </header>

      {workspaceView === 'screen' ? (
        <V1LiveScreen />
      ) : (
      <div className="flex-1 flex min-h-0">
        <aside className="w-48 md:w-56 shrink-0 border-r border-[#222634] bg-[#0E1016] flex flex-col min-h-0">
          <div className="h-8 px-2.5 border-b border-[#222634] flex items-center justify-between">
            <span className="text-[11px] font-bold tracking-wider text-[#8E98AD] uppercase">
              Source Files ({files.length})
            </span>
            <div className="flex items-center gap-1">
              <button
                type="button"
                onClick={() => {
                  setAddingFile((v) => !v);
                  setNewFileError('');
                }}
                className="p-1 text-[#9AA4B8] hover:text-white hover:bg-[#1B2030]"
                title="New .c or .h file"
              >
                <Plus className="w-3.5 h-3.5" />
              </button>
              <button
                type="button"
                onClick={handleResetCurrent}
                className="p-1 text-[#9AA4B8] hover:text-white hover:bg-[#1B2030]"
                title="Reset preset files"
              >
                <RotateCcw className="w-3.5 h-3.5" />
              </button>
            </div>
          </div>

          {addingFile && (
            <form onSubmit={handleCreateFile} className="p-2 border-b border-[#222634] bg-[#131620]">
              <input
                type="text"
                autoFocus
                placeholder="e.g. v1_dac.c"
                value={newFileName}
                onChange={(e) => {
                  setNewFileName(e.target.value);
                  setNewFileError('');
                }}
                className="w-full bg-[#0B0C10] border border-[#2F374D] px-2 py-1 text-xs text-white focus:outline-none focus:border-[#2563EB]"
              />
              {newFileError && (
                <p className="mt-1 text-[10px] text-[#F87171]">{newFileError}</p>
              )}
              <div className="mt-1.5 flex gap-1">
                <button
                  type="submit"
                  className="flex-1 bg-[#2563EB] text-white text-[11px] py-0.5 font-bold"
                >
                  ADD
                </button>
                <button
                  type="button"
                  onClick={() => setAddingFile(false)}
                  className="px-2 bg-[#1D2230] text-[#9AA4B8] text-[11px] py-0.5"
                >
                  ESC
                </button>
              </div>
            </form>
          )}

          <div className="flex-1 overflow-y-auto py-1">
            {files.map((file) => {
              const isActive = file.name === activeFile?.name;
              const counts = diagnosticsByFile.get(file.name);
              const badge =
                file.language === 'h' ? 'H' : file.language === 'makefile' ? 'MK' : 'C';
              const badgeColor =
                file.language === 'h'
                  ? 'text-[#38BDF8]'
                  : file.language === 'makefile'
                    ? 'text-[#FBBF24]'
                    : 'text-[#60A5FA]';
              return (
                <div
                  key={file.name}
                  className={`group flex items-center justify-between px-2.5 py-1.5 text-xs cursor-pointer border-l-2 ${
                    isActive
                      ? 'bg-[#171C2A] border-[#2563EB] text-white'
                      : 'border-transparent text-[#A8B2C5] hover:bg-[#141722] hover:text-white'
                  }`}
                  onClick={() => setActiveFileName(file.name)}
                >
                  <div className="flex items-center gap-2 min-w-0">
                    <span className={`text-[10px] font-bold w-4 shrink-0 ${badgeColor}`}>
                      {badge}
                    </span>
                    <span className="truncate">{file.name}</span>
                  </div>
                  <div className="flex items-center gap-1 shrink-0">
                    {counts && counts.errors > 0 && (
                      <span className="text-[10px] font-bold text-[#F87171]">
                        {counts.errors}E
                      </span>
                    )}
                    {counts && counts.warnings > 0 && (
                      <span className="text-[10px] font-bold text-[#FBBF24]">
                        {counts.warnings}W
                      </span>
                    )}
                    {files.length > 1 && (
                      <button
                        type="button"
                        onClick={(e) => {
                          e.stopPropagation();
                          handleDeleteFile(file.name);
                        }}
                        className="opacity-0 group-hover:opacity-100 p-0.5 text-[#7C879E] hover:text-[#F87171]"
                        title={`Delete ${file.name}`}
                      >
                        <Trash2 className="w-3 h-3" />
                      </button>
                    )}
                  </div>
                </div>
              );
            })}
          </div>

          <div className="border-t border-[#222634] p-2.5 bg-[#0B0D12] text-[10px] text-[#7D889E] space-y-1">
            <div className="flex items-center gap-1.5 text-[#B4C0D6] font-bold">
              <Cpu className="w-3 h-3 text-[#2563EB]" />
              <span>TARGET: TEMPOTEC V1</span>
            </div>
            <div>X1600 MIPS32r2 · 64 MB RAM</div>
            <div>ST7789 240×320 · Dual CS43131</div>
            <div>Keys: Ctrl+Enter to build</div>
          </div>
        </aside>

        <div className="flex-1 flex flex-col lg:flex-row min-w-0 min-h-0">
          <section className="flex-1 flex flex-col min-w-0 min-h-0 border-b lg:border-b-0 lg:border-r border-[#222634]">
            <div className="h-8 shrink-0 px-3 border-b border-[#222634] bg-[#10131C] flex items-center justify-between gap-2">
              <div className="flex items-center gap-2 min-w-0 text-xs">
                <FileCode2 className="w-3.5 h-3.5 text-[#60A5FA] shrink-0" />
                <span className="font-bold text-white truncate">{activeFile?.name}</span>
                <span className="text-[#78839B] text-[11px] truncate hidden sm:inline">
                  — {activeFile?.description}
                </span>
              </div>
              <div className="flex items-center gap-2 shrink-0 text-[11px] text-[#8E98AD]">
                <span>{lineCount} ln</span>
                <span>{formatBytes(new Blob([activeFile?.content ?? '']).size)}</span>
                <button
                  type="button"
                  onClick={() => setEditorFont((f) => (f === 'mono' ? 'pixel' : 'mono'))}
                  className="px-1.5 py-0.5 bg-[#181C29] border border-[#2A3042] text-[#C8D1E3] hover:text-white"
                  title="Toggle code editor font"
                >
                  {editorFont === 'mono' ? 'Mono' : 'Pixel'}
                </button>
                <button
                  type="button"
                  onClick={() => activeFile && copyText('file', activeFile.content)}
                  className="p-1 hover:text-white"
                  title="Copy active file"
                >
                  {copiedId === 'file' ? (
                    <Check className="w-3.5 h-3.5 text-[#34D399]" />
                  ) : (
                    <Copy className="w-3.5 h-3.5" />
                  )}
                </button>
                <button
                  type="button"
                  onClick={() => activeFile && triggerDownload(activeFile.name, activeFile.content)}
                  className="p-1 hover:text-white"
                  title="Download active file"
                >
                  <Download className="w-3.5 h-3.5" />
                </button>
              </div>
            </div>

            <div className="flex-1 flex min-h-0 bg-[#0B0C10] relative overflow-hidden">
              <div
                ref={gutterRef}
                aria-hidden="true"
                className={`w-12 shrink-0 bg-[#0D0F16] border-r border-[#1D2130] py-3 pr-2 text-right overflow-hidden text-[12px] leading-[20px] text-[#555F75] select-none ${
                  editorFont === 'mono' ? 'font-code-mono' : 'font-code-pixel'
                }`}
              >
                {Array.from({ length: lineCount }, (_, idx) => {
                  const ln = idx + 1;
                  const hasDiag = activeFileErrorLines.has(ln);
                  return (
                    <div
                      key={ln}
                      className={hasDiag ? 'text-[#F87171] font-bold bg-[#2B1218]' : ''}
                    >
                      {ln}
                    </div>
                  );
                })}
              </div>

              <textarea
                ref={textareaRef}
                value={activeFile?.content ?? ''}
                onChange={(e) => handleCodeChange(e.target.value)}
                onKeyDown={handleEditorKeyDown}
                onScroll={handleEditorScroll}
                spellCheck={false}
                autoCapitalize="off"
                autoComplete="off"
                autoCorrect="off"
                aria-label="C Source Editor"
                className={`flex-1 w-full h-full resize-none bg-[#0B0C10] text-[#E6ECF7] px-3 py-3 text-[12px] leading-[20px] whitespace-pre overflow-auto focus:outline-none select-text ${
                  editorFont === 'mono' ? 'font-code-mono' : 'font-code-pixel'
                }`}
              />
            </div>
          </section>

          <section className="h-[42%] lg:h-full lg:w-[440px] xl:w-[500px] shrink-0 flex flex-col min-h-0 bg-[#0D0F15]">
            <div className="h-8 shrink-0 border-b border-[#222634] bg-[#10131C] flex items-center justify-between px-2">
              <div className="flex items-center h-full">
                {(
                  [
                    ['output', 'GCC Output'],
                    ['size', 'ELF / RAM'],
                    ['asm', 'Assembly'],
                    ['mips', 'MIPS32'],
                  ] as const
                ).map(([tabId, label]) => (
                  <button
                    key={tabId}
                    type="button"
                    onClick={() => setActiveTab(tabId)}
                    className={`h-full px-2.5 text-[11px] font-bold border-b-2 transition-colors ${
                      activeTab === tabId
                        ? 'border-[#2563EB] text-white bg-[#151A28]'
                        : 'border-transparent text-[#8590A6] hover:text-[#D7DFEE]'
                    }`}
                  >
                    {label}
                  </button>
                ))}
              </div>

              {result && (
                <div className="flex items-center gap-1.5 text-[11px] pr-1">
                  {result.ok ? (
                    <span className="flex items-center gap-1 text-[#34D399] font-bold">
                      <CheckCircle2 className="w-3.5 h-3.5" />
                      OK
                    </span>
                  ) : (
                    <span className="flex items-center gap-1 text-[#F87171] font-bold">
                      <XCircle className="w-3.5 h-3.5" />
                      ERR {result.exitCode}
                    </span>
                  )}
                  <span className="text-[#78839B]">{result.durationMs}ms</span>
                </div>
              )}
            </div>

            <div className="flex-1 overflow-y-auto p-3 text-xs select-text">
              {activeTab === 'output' && (
                <div className="space-y-3">
                  {!result ? (
                    <div className="text-[#8590A6]">Running initial GCC verification...</div>
                  ) : (
                    <>
                      <div className="bg-[#121622] border border-[#22283A] p-2">
                        <div className="text-[10px] uppercase tracking-wider text-[#78839B] mb-1">
                          Executed Command
                        </div>
                        <code className="block text-[11px] text-[#93C5FD] break-all font-code-mono">
                          $ {result.command}
                        </code>
                      </div>

                      {result.diagnostics.length > 0 && (
                        <div className="space-y-1">
                          <div className="text-[10px] uppercase tracking-wider text-[#78839B]">
                            Diagnostics ({result.diagnostics.length}) — click to jump
                          </div>
                          {result.diagnostics.map((d, idx) => (
                            <button
                              key={`${d.file}-${d.line}-${idx}`}
                              type="button"
                              onClick={() => handleJumpToDiagnostic(d)}
                              className="w-full text-left p-2 bg-[#131724] hover:bg-[#1A2033] border border-[#252C40] flex items-start gap-2 transition-colors"
                            >
                              {d.severity === 'error' ? (
                                <XCircle className="w-3.5 h-3.5 text-[#F87171] shrink-0 mt-0.5" />
                              ) : (
                                <AlertTriangle className="w-3.5 h-3.5 text-[#FBBF24] shrink-0 mt-0.5" />
                              )}
                              <div className="min-w-0">
                                <div className="text-[11px] font-bold text-[#E2E8F0]">
                                  {d.file}:{d.line}:{d.column}
                                  <span
                                    className={`ml-1.5 uppercase text-[10px] ${
                                      d.severity === 'error'
                                        ? 'text-[#F87171]'
                                        : 'text-[#FBBF24]'
                                    }`}
                                  >
                                    {d.severity}
                                  </span>
                                </div>
                                <div className="text-[11px] text-[#B6C0D4] break-words">
                                  {d.message}
                                </div>
                              </div>
                            </button>
                          ))}
                        </div>
                      )}

                      <div className="bg-[#090B10] border border-[#1E2333] p-2.5">
                        <div className="text-[10px] uppercase tracking-wider text-[#78839B] mb-1.5">
                          Compiler Stderr / Stdout
                        </div>
                        <pre
                          className={`text-[11px] leading-relaxed whitespace-pre-wrap break-words font-code-mono ${
                            result.ok ? 'text-[#34D399]' : 'text-[#FCA5A5]'
                          }`}
                        >
                          {result.stderr.trim() ||
                            result.stdout.trim() ||
                            `0 errors, 0 warnings. Real GCC ${std.toUpperCase()} build succeeded (${result.durationMs}ms).`}
                        </pre>
                      </div>
                    </>
                  )}
                </div>
              )}

              {activeTab === 'size' && (
                <div className="space-y-3">
                  {!result?.totalSection ? (
                    <div className="text-[#8590A6]">
                      Compile in <strong className="text-white">Link ELF</strong> or{' '}
                      <strong className="text-white">Objects (-c)</strong> mode to inspect real ELF
                      section sizes via <code className="text-[#93C5FD]">/usr/bin/size</code>.
                    </div>
                  ) : (
                    <>
                      <div className="grid grid-cols-3 gap-2">
                        <div className="bg-[#121622] border border-[#22283A] p-2">
                          <div className="text-[10px] text-[#7D889E]">.TEXT (CODE)</div>
                          <div className="text-sm font-bold text-[#60A5FA] mt-0.5">
                            {formatBytes(result.totalSection.text)}
                          </div>
                          <div className="text-[10px] text-[#667085]">
                            {result.totalSection.text.toLocaleString()} B
                          </div>
                        </div>
                        <div className="bg-[#121622] border border-[#22283A] p-2">
                          <div className="text-[10px] text-[#7D889E]">.DATA</div>
                          <div className="text-sm font-bold text-[#34D399] mt-0.5">
                            {formatBytes(result.totalSection.data)}
                          </div>
                          <div className="text-[10px] text-[#667085]">
                            {result.totalSection.data.toLocaleString()} B
                          </div>
                        </div>
                        <div className="bg-[#121622] border border-[#22283A] p-2">
                          <div className="text-[10px] text-[#7D889E]">.BSS (STATIC)</div>
                          <div className="text-sm font-bold text-[#FBBF24] mt-0.5">
                            {formatBytes(result.totalSection.bss)}
                          </div>
                          <div className="text-[10px] text-[#667085]">
                            {result.totalSection.bss.toLocaleString()} B
                          </div>
                        </div>
                      </div>

                      <div className="bg-[#121622] border border-[#22283A] p-2.5 space-y-1.5">
                        <div className="flex justify-between text-[11px]">
                          <span className="text-[#C3CCE0] font-bold">
                            TempoTec V1 Static RAM (.data + .bss)
                          </span>
                          <span className="text-[#34D399] font-bold">
                            {formatBytes(totalRamBytes)} / 64 MiB ({totalRamPct.toFixed(3)}%)
                          </span>
                        </div>
                        <div className="h-2 bg-[#090B10] border border-[#22283A] overflow-hidden">
                          <div
                            className="h-full bg-[#2563EB]"
                            style={{ width: `${Math.max(1.2, Math.min(100, totalRamPct * 8))}%` }}
                          />
                        </div>
                        <div className="text-[10px] text-[#7D889E]">
                          Includes 150 KiB RGB565 240×320 shadow framebuffer + 4,000-track shuffle
                          order + 512 B favorites bitset. Zero heap fragmentation.
                        </div>
                      </div>

                      <div className="border border-[#22283A] overflow-hidden">
                        <table className="w-full text-left border-collapse text-[11px]">
                          <thead>
                            <tr className="bg-[#121622] text-[#8E98AD] border-b border-[#22283A]">
                              <th className="py-1.5 px-2">Object</th>
                              <th className="py-1.5 px-2 text-right">.text</th>
                              <th className="py-1.5 px-2 text-right">.data</th>
                              <th className="py-1.5 px-2 text-right">.bss</th>
                              <th className="py-1.5 px-2 text-right">Total</th>
                            </tr>
                          </thead>
                          <tbody>
                            {result.sections.map((row) => (
                              <tr
                                key={row.file}
                                className="border-b border-[#1A1F2E] hover:bg-[#131724]"
                              >
                                <td className="py-1.5 px-2 font-bold text-[#D7DFEE]">{row.file}</td>
                                <td className="py-1.5 px-2 text-right text-[#93C5FD]">
                                  {row.text.toLocaleString()}
                                </td>
                                <td className="py-1.5 px-2 text-right text-[#6EE7B7]">
                                  {row.data.toLocaleString()}
                                </td>
                                <td className="py-1.5 px-2 text-right text-[#FCD34D]">
                                  {row.bss.toLocaleString()}
                                </td>
                                <td className="py-1.5 px-2 text-right text-white">
                                  {row.total.toLocaleString()}
                                </td>
                              </tr>
                            ))}
                            <tr className="bg-[#141A29] font-bold">
                              <td className="py-1.5 px-2 text-white">{result.totalSection.file}</td>
                              <td className="py-1.5 px-2 text-right text-[#60A5FA]">
                                {result.totalSection.text.toLocaleString()}
                              </td>
                              <td className="py-1.5 px-2 text-right text-[#34D399]">
                                {result.totalSection.data.toLocaleString()}
                              </td>
                              <td className="py-1.5 px-2 text-right text-[#FBBF24]">
                                {result.totalSection.bss.toLocaleString()}
                              </td>
                              <td className="py-1.5 px-2 text-right text-white">
                                {result.totalSection.total.toLocaleString()}
                              </td>
                            </tr>
                          </tbody>
                        </table>
                      </div>
                    </>
                  )}
                </div>
              )}

              {activeTab === 'asm' && (
                <div className="flex flex-col h-full gap-2">
                  <div className="flex items-center gap-2 shrink-0">
                    <input
                      type="text"
                      value={asmFilter}
                      onChange={(e) => setAsmFilter(e.target.value)}
                      placeholder="Filter symbol (e.g. v1_dsp_process_stereo)"
                      className="flex-1 bg-[#121622] border border-[#262D42] px-2 py-1 text-[11px] text-white focus:outline-none focus:border-[#2563EB]"
                    />
                    <button
                      type="button"
                      onClick={() => void runCompile(undefined, 'asm')}
                      className="px-2 py-1 bg-[#181E2E] hover:bg-[#222B42] border border-[#2B3550] text-[11px] text-[#93C5FD]"
                    >
                      gcc -S
                    </button>
                  </div>
                  <pre className="flex-1 overflow-auto bg-[#090B10] border border-[#1E2333] p-2.5 text-[11px] leading-[17px] text-[#B7C4DC] whitespace-pre font-code-mono">
                    {filteredAssembly || 'Compile to inspect real x86_64 Intel-syntax assembly.'}
                  </pre>
                </div>
              )}

              {activeTab === 'mips' && (
                <div className="space-y-3">
                  <div className="bg-[#121622] border border-[#22283A] p-2.5 text-[11px] text-[#B6C0D4] space-y-1">
                    <div className="font-bold text-white">Host Verification vs MIPS32r2 Target</div>
                    <p>
                      Live builds run real host{' '}
                      <code className="text-[#93C5FD]">gcc ({toolchain?.hostArch ?? 'x64'})</code>{' '}
                      for strict C99 checking, diagnostics, ELF sizing, and disassembly. To flash
                      the Ingenic X1600 MIPS32r2 TempoTec V1, cross-compile the exact same bundle
                      with <code className="text-[#93C5FD]">mipsel-linux-gnu-gcc</code>:
                    </p>
                  </div>

                  <div className="bg-[#090B10] border border-[#22283A] p-2.5 space-y-1.5">
                    <div className="flex items-center justify-between">
                      <span className="text-[10px] uppercase tracking-wider text-[#78839B]">
                        1. Direct MIPS32r2 Cross-Compile
                      </span>
                      <button
                        type="button"
                        onClick={() => copyText('mips', mipsCrossCmd)}
                        className="text-[10px] text-[#93C5FD] hover:text-white flex items-center gap-1"
                      >
                        {copiedId === 'mips' ? <Check className="w-3 h-3" /> : <Copy className="w-3 h-3" />}
                        Copy
                      </button>
                    </div>
                    <pre className="text-[11px] text-[#6EE7B7] whitespace-pre-wrap break-all font-code-mono">
                      {mipsCrossCmd}
                    </pre>
                  </div>

                  <div className="bg-[#090B10] border border-[#22283A] p-2.5 space-y-1.5">
                    <div className="flex items-center justify-between">
                      <span className="text-[10px] uppercase tracking-wider text-[#78839B]">
                        2. Zero-Install Docker MIPS Build
                      </span>
                      <button
                        type="button"
                        onClick={() => copyText('docker', dockerCrossCmd)}
                        className="text-[10px] text-[#93C5FD] hover:text-white flex items-center gap-1"
                      >
                        {copiedId === 'docker' ? <Check className="w-3 h-3" /> : <Copy className="w-3 h-3" />}
                        Copy
                      </button>
                    </div>
                    <pre className="text-[11px] text-[#93C5FD] whitespace-pre-wrap break-all font-code-mono">
                      {dockerCrossCmd}
                    </pre>
                  </div>

                  <div className="bg-[#090B10] border border-[#22283A] p-2.5 space-y-1.5">
                    <div className="flex items-center justify-between">
                      <span className="text-[10px] uppercase tracking-wider text-[#78839B]">
                        3. Deploy to TempoTec V1 via ADB
                      </span>
                      <button
                        type="button"
                        onClick={() =>
                          copyText(
                            'adb',
                            'adb push v1_firmware_mips /usr/bin/v1_ui_custom\nadb shell chmod +x /usr/bin/v1_ui_custom\nadb shell /usr/bin/v1_ui_custom',
                          )
                        }
                        className="text-[10px] text-[#93C5FD] hover:text-white flex items-center gap-1"
                      >
                        {copiedId === 'adb' ? <Check className="w-3 h-3" /> : <Copy className="w-3 h-3" />}
                        Copy
                      </button>
                    </div>
                    <pre className="text-[11px] text-[#FCD34D] whitespace-pre-wrap font-code-mono">
                      {`adb push v1_firmware_mips /usr/bin/v1_ui_custom\nadb shell chmod +x /usr/bin/v1_ui_custom\nadb shell /usr/bin/v1_ui_custom`}
                    </pre>
                  </div>
                </div>
              )}
            </div>
          </section>
        </div>
      </div>
      )}
    </div>
  );
}

export default App;
