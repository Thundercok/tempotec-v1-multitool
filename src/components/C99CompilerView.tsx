import React, { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  AlertTriangle,
  Check,
  CheckCircle2,
  Copy,
  Download,
  Info,
  Loader2,
  Plus,
  RotateCcw,
  Search,
  Trash2,
  X,
  XCircle,
} from 'lucide-react';
import {
  COMPILER_PRESETS,
  type CompilerPreset,
  type FirmwareFile,
} from '../firmware/v1FirmwareTemplates';
import {
  buildMipsCrossCommand,
  buildShellBundle,
  computeStaticRamUsage,
  countCompilerSeverities,
  FILENAME_RE,
  filterAssemblyOutput,
  filterCompilerDiagnostics,
  filterCompilerLogLines,
  formatBytes,
  groupDiagnosticsByFile,
  parseCompilerLogLines,
  resolveCompileBadgeState,
  resolveCompileProgress,
  V1_DEFAULT_TARGET_SPECS,
  type CompileDiagnostic,
  type CompilerLogFilter,
  type CompileResponse,
  type ToolchainInfo,
} from '../utils/workbench';

type OutputTab = 'output' | 'size' | 'asm' | 'mips';
type CompileMode = 'link' | 'compile' | 'asm';
type CStd = 'gnu99' | 'c99' | 'c11';
type OptLevel = 'O0' | 'O2' | 'Os';

interface C99CompilerViewProps {
  toolchain: ToolchainInfo | null;
  compileNonce: number;
  onCompilingChange: (compiling: boolean) => void;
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

export function C99CompilerView({
  toolchain,
  compileNonce,
  onCompilingChange,
}: C99CompilerViewProps) {
  const [presets, setPresets] = useState<CompilerPreset[]>(COMPILER_PRESETS);
  const [presetId, setPresetId] = useState<string>(COMPILER_PRESETS[0].id);
  const [files, setFiles] = useState<FirmwareFile[]>(() =>
    COMPILER_PRESETS[0].files.map((f) => ({ ...f })),
  );
  const [activeFileName, setActiveFileName] = useState<string>(COMPILER_PRESETS[0].files[0].name);

  const [std, setStd] = useState<CStd>('gnu99');
  const [optLevel, setOptLevel] = useState<OptLevel>('O2');
  const [strictWarnings, setStrictWarnings] = useState<boolean>(true);
  const [mode, setMode] = useState<CompileMode>('link');

  const [result, setResult] = useState<CompileResponse | null>(null);
  const [isCompiling, setIsCompiling] = useState<boolean>(false);
  const [buildElapsedMs, setBuildElapsedMs] = useState<number>(0);
  const [activeBuildMode, setActiveBuildMode] = useState<CompileMode>('link');
  const [activeTab, setActiveTab] = useState<OutputTab>('output');
  const [asmFilter, setAsmFilter] = useState<string>('');
  const [logSeverityFilter, setLogSeverityFilter] = useState<CompilerLogFilter>('all');
  const [logSearchQuery, setLogSearchQuery] = useState<string>('');
  const [copiedId, setCopiedId] = useState<string | null>(null);

  const [addingFile, setAddingFile] = useState<boolean>(false);
  const [newFileName, setNewFileName] = useState<string>('');
  const [newFileError, setNewFileError] = useState<string>('');

  const textareaRef = useRef<HTMLTextAreaElement | null>(null);
  const gutterRef = useRef<HTMLDivElement | null>(null);
  const handledNonceRef = useRef<number>(compileNonce);
  const hasInitializedRef = useRef<boolean>(false);

  const activeFile = useMemo(
    () => files.find((f) => f.name === activeFileName) ?? files[0],
    [files, activeFileName],
  );

  const lineCount = useMemo(
    () => (activeFile ? activeFile.content.split('\n').length : 1),
    [activeFile],
  );

  const diagnosticsByFile = useMemo(
    () => groupDiagnosticsByFile(result?.diagnostics),
    [result?.diagnostics],
  );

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
      setActiveBuildMode(targetMode);
      setBuildElapsedMs(0);
      setIsCompiling(true);
      onCompilingChange(true);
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
        onCompilingChange(false);
      }
    },
    [files, mode, activeFileName, std, optLevel, strictWarnings, onCompilingChange],
  );

  const runCompileRef = useRef(runCompile);
  runCompileRef.current = runCompile;

  useEffect(() => {
    let cancelled = false;
    void (async () => {
      try {
        const resp = await fetch('/api/player-sources');
        if (resp.ok) {
          const livePreset = (await resp.json()) as CompilerPreset;
          if (!cancelled && livePreset && Array.isArray(livePreset.files) && livePreset.files.length > 0) {
            const cloned = livePreset.files.map((f) => ({ ...f }));
            setPresets([livePreset, ...COMPILER_PRESETS]);
            setPresetId(livePreset.id);
            setFiles(cloned);
            setActiveFileName(cloned[0].name);
            hasInitializedRef.current = true;
            void runCompileRef.current(cloned);
            return;
          }
        }
      } catch {
        // Fallback to bundled hardware reference preset
      }
      if (!cancelled) {
        hasInitializedRef.current = true;
        void runCompileRef.current();
      }
    })();
    return () => {
      cancelled = true;
    };
  }, []);

  useEffect(() => {
    if (!isCompiling) return;
    const started = performance.now();
    const id = window.setInterval(() => {
      setBuildElapsedMs(Math.round(performance.now() - started));
    }, 60);
    return () => window.clearInterval(id);
  }, [isCompiling]);

  useEffect(() => {
    if (!hasInitializedRef.current) return;
    void runCompileRef.current();
  }, [std, optLevel, strictWarnings, mode]);

  useEffect(() => {
    if (compileNonce !== handledNonceRef.current) {
      handledNonceRef.current = compileNonce;
      void runCompile();
    }
  }, [compileNonce, runCompile]);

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
    const preset = presets.find((p) => p.id === id);
    if (!preset) return;
    const cloned = preset.files.map((f) => ({ ...f }));
    setPresetId(id);
    setFiles(cloned);
    setActiveFileName(cloned[0].name);
    setAddingFile(false);
    setNewFileError('');
    void runCompile(cloned);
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
      handleCodeChange(`${value.slice(0, start)}    ${value.slice(end)}`);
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
      el.scrollTop = Math.max(0, (diag.line - 6) * 20);
      handleEditorScroll();
    });
  };

  const handleCreateFile = (e: React.FormEvent) => {
    e.preventDefault();
    const trimmed = newFileName.trim();
    if (!FILENAME_RE.test(trimmed)) {
      setNewFileError('Use letters, digits, or underscore ending in .c or .h');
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
    if (activeFileName === name) setActiveFileName(next[0].name);
  };

  const copyText = (id: string, text: string) => {
    navigator.clipboard?.writeText(text).then(() => {
      setCopiedId(id);
      setTimeout(() => setCopiedId((prev) => (prev === id ? null : prev)), 1400);
    });
  };

  const filteredAssembly = useMemo(
    () => filterAssemblyOutput(result?.assembly ?? '', asmFilter),
    [result?.assembly, asmFilter],
  );

  const fallbackOutputSummary = result
    ? `0 errors, 0 warnings. GCC ${std.toUpperCase()} build succeeded in ${result.durationMs} ms.`
    : '';

  const allLogLines = useMemo(
    () =>
      result
        ? parseCompilerLogLines(result.stderr, result.stdout, fallbackOutputSummary)
        : [],
    [result, fallbackOutputSummary],
  );

  const severityCounts = useMemo(
    () => countCompilerSeverities(result?.diagnostics, allLogLines),
    [result?.diagnostics, allLogLines],
  );

  const filteredDiagnostics = useMemo(
    () => filterCompilerDiagnostics(result?.diagnostics, logSeverityFilter, logSearchQuery),
    [result?.diagnostics, logSeverityFilter, logSearchQuery],
  );

  const filteredLogLines = useMemo(
    () => filterCompilerLogLines(allLogLines, logSeverityFilter, logSearchQuery),
    [allLogLines, logSeverityFilter, logSearchQuery],
  );

  const hasActiveLogFilter = logSeverityFilter !== 'all' || logSearchQuery.trim().length > 0;

  const mipsCrossCmd = useMemo(
    () => buildMipsCrossCommand(files, std, optLevel, strictWarnings),
    [files, std, optLevel, strictWarnings],
  );

  const targetSpecs = toolchain?.targetSpecs ?? V1_DEFAULT_TARGET_SPECS;
  const colimaMakeCmd =
    'make -C player device CC=mipsel-rockbox-linux-gnu-gcc OUT=build/player.v1';
  const abiVerifyCmd =
    'make -C player elf-report OUT=build/player.v1 && readelf -V -W player/build/player.v1';
  const adbDeployCmd =
    'adb push player/build/player.v1 /usr/data/player/bin/player\nadb shell chmod 755 /usr/data/player/bin/player\nadb shell start-stop-daemon -S -b -x /usr/data/player/start.sh';
  const ramUsage = computeStaticRamUsage(result?.totalSection ?? null);
  const compileBadge = resolveCompileBadgeState(isCompiling, result);
  const compileProgress = resolveCompileProgress(buildElapsedMs, activeBuildMode);

  return (
    <div className="flex-1 flex flex-col min-h-0 overflow-hidden bg-black">
      {/* Workspace Toolbar */}
      <div className="shrink-0 border-b border-[#1A2232] bg-[#06090F] px-4 py-2.5 flex flex-wrap items-center justify-between gap-3">
        <div className="flex flex-wrap items-center gap-2.5">
          <label className="sr-only" htmlFor="preset-select">
            Project Preset
          </label>
          <select
            id="preset-select"
            value={presetId}
            onChange={(e) => handleLoadPreset(e.target.value)}
            className="h-8 rounded-md bg-[#0C121D] border border-[#243044] px-2.5 text-xs text-[#F1F5F9]"
          >
            {presets.map((p) => (
              <option key={p.id} value={p.id}>
                {p.label}
              </option>
            ))}
          </select>

          <select
            aria-label="C Standard"
            value={std}
            onChange={(e) => setStd(e.target.value as CStd)}
            className="h-8 rounded-md bg-[#0C121D] border border-[#243044] px-2 text-xs font-code text-[#CBD5E1]"
          >
            <option value="gnu99">-std=gnu99</option>
            <option value="c99">-std=c99</option>
            <option value="c11">-std=c11</option>
          </select>

          <select
            aria-label="Optimization Level"
            value={optLevel}
            onChange={(e) => setOptLevel(e.target.value as OptLevel)}
            className="h-8 rounded-md bg-[#0C121D] border border-[#243044] px-2 text-xs font-code text-[#CBD5E1]"
          >
            <option value="O0">-O0</option>
            <option value="O2">-O2</option>
            <option value="Os">-Os</option>
          </select>

          <select
            aria-label="Build Mode"
            value={mode}
            onChange={(e) => setMode(e.target.value as CompileMode)}
            className="h-8 rounded-md bg-[#0C121D] border border-[#243044] px-2 text-xs text-[#CBD5E1]"
          >
            <option value="link">Link ELF</option>
            <option value="compile">Objects (-c)</option>
            <option value="asm">Assembly (-S)</option>
          </select>

          <button
            type="button"
            onClick={() => setStrictWarnings((v) => !v)}
            aria-pressed={strictWarnings}
            className={`h-8 px-2.5 rounded-md text-xs font-code border transition-colors whitespace-nowrap shrink-0 ${
              strictWarnings
                ? 'bg-[#1D1804] border-[#FFD400]/70 text-[#FFD400]'
                : 'bg-[#0C121D] border-[#243044] text-[#94A3B8] hover:text-white'
            }`}
          >
            -Werror
          </button>
        </div>

        <div className="flex items-center gap-3">
          <div
            role="status"
            aria-live="polite"
            data-testid="compile-status-badge"
            data-state={compileBadge.state}
            className={`relative overflow-hidden flex flex-col justify-center min-h-8 px-3 rounded-md border font-code text-[11px] transition-all duration-300 whitespace-nowrap shrink-0 ${
              compileBadge.state === 'building'
                ? 'v1-build-badge-active py-1 min-w-[238px] border-[#FFD400] bg-[#1A1403] text-[#FFD400]'
                : compileBadge.state === 'ok'
                  ? 'h-8 border-[#22C55E]/40 bg-[#07150D] text-[#4ADE80] shadow-[0_0_10px_rgba(34,197,94,0.12)]'
                  : compileBadge.state === 'error'
                    ? 'h-8 border-[#EF4444]/55 bg-[#1E0B0F] text-[#FCA5A5] shadow-[0_0_10px_rgba(239,68,68,0.16)]'
                    : 'h-8 border-[#243044] bg-[#0C121D] text-[#94A3B8]'
            }`}
          >
            {compileBadge.state === 'building' && (
              <span
                aria-hidden="true"
                className="v1-build-sweep pointer-events-none absolute inset-y-0 left-0 w-12 bg-gradient-to-r from-transparent via-[#FFD400]/25 to-transparent"
              />
            )}

            <div className="relative flex items-center justify-between gap-2.5">
              <span className="flex items-center gap-1.5 font-semibold">
                {compileBadge.state === 'building' ? (
                  <Loader2 className="w-3.5 h-3.5 animate-spin text-[#FFD400] shrink-0" aria-hidden="true" />
                ) : compileBadge.state === 'ok' ? (
                  <CheckCircle2 className="w-3.5 h-3.5 text-[#22C55E] shrink-0" aria-hidden="true" />
                ) : compileBadge.state === 'error' ? (
                  <XCircle className="w-3.5 h-3.5 text-[#EF4444] shrink-0" aria-hidden="true" />
                ) : (
                  <span className="inline-block w-2 h-2 rounded-full bg-[#64748B] shrink-0" aria-hidden="true" />
                )}
                {compileBadge.state === 'building' ? (
                  <span data-testid="compile-step-counter" className="text-[#FFD400]">
                    Step {compileProgress.stepIndex}/{compileProgress.totalSteps} · {compileProgress.stepLabel}
                  </span>
                ) : (
                  <span>{compileBadge.label}</span>
                )}
              </span>
              <span
                className={`text-[10px] ${
                  compileBadge.state === 'building'
                    ? 'text-[#FDE68A] font-semibold'
                    : compileBadge.state === 'ok'
                      ? 'text-[#86EFAC]/80'
                      : compileBadge.state === 'error'
                        ? 'text-[#FCA5A5]/80'
                        : 'text-[#64748B]'
                }`}
              >
                {compileBadge.state === 'building'
                  ? `${compileProgress.percent}%`
                  : `· ${compileBadge.detail}`}
              </span>
            </div>

            {compileBadge.state === 'building' && (
              <div
                role="progressbar"
                aria-label="C99 compilation progress"
                aria-valuemin={0}
                aria-valuemax={100}
                aria-valuenow={compileProgress.percent}
                data-testid="compile-progress-bar"
                className="relative mt-1 h-1 w-full rounded-full bg-black/85 border border-[#FFD400]/25 overflow-hidden"
              >
                <div
                  className="v1-progress-bar-fill h-full rounded-full transition-[width] duration-150 ease-out shadow-[0_0_8px_rgba(255,212,0,0.75)]"
                  style={{ width: `${compileProgress.percent}%` }}
                />
              </div>
            )}
          </div>

          {toolchain && (
            <span className="hidden xl:inline font-code text-[11px] text-[#64748B]">
              {toolchain.compiler.split(')')[0]})
            </span>
          )}
          <button
            type="button"
            onClick={() => triggerDownload('unpack_v1_firmware.sh', buildShellBundle(files))}
            className="flex items-center gap-1.5 h-8 px-3 rounded-md bg-[#161D2D] hover:bg-[#1E273D] border border-[#243044] text-xs font-medium text-[#CBD5E1] transition-colors whitespace-nowrap shrink-0"
          >
            <Download className="w-3.5 h-3.5" aria-hidden="true" />
            <span>Export Bundle</span>
          </button>
        </div>
      </div>

      {/* Main Split: Files · Editor · Output */}
      <div className="flex-1 flex flex-col lg:flex-row min-h-0">
        {/* Source Files Sidebar */}
        <aside className="lg:w-56 shrink-0 border-b lg:border-b-0 lg:border-r border-[#1A2232] bg-[#05070B] flex flex-col min-h-0 max-h-44 lg:max-h-none">
          <div className="px-3 py-2.5 border-b border-[#1A2232] flex items-center justify-between">
            <span className="text-xs font-semibold text-[#94A3B8]">
              Files ({files.length})
            </span>
            <div className="flex items-center gap-1">
              <button
                type="button"
                aria-label="New source file"
                onClick={() => {
                  setAddingFile((v) => !v);
                  setNewFileError('');
                }}
                className="p-1 rounded text-[#94A3B8] hover:text-white hover:bg-[#1A2233]"
              >
                <Plus className="w-3.5 h-3.5" aria-hidden="true" />
              </button>
              <button
                type="button"
                aria-label="Reset preset files"
                onClick={() => handleLoadPreset(presetId)}
                className="p-1 rounded text-[#94A3B8] hover:text-white hover:bg-[#1A2233]"
              >
                <RotateCcw className="w-3.5 h-3.5" aria-hidden="true" />
              </button>
            </div>
          </div>

          {addingFile && (
            <form onSubmit={handleCreateFile} className="p-2.5 border-b border-[#1A2232] bg-[#0A0F18] space-y-2">
              <input
                type="text"
                autoFocus
                aria-label="New filename"
                placeholder="v1_module.c"
                value={newFileName}
                onChange={(e) => {
                  setNewFileName(e.target.value);
                  setNewFileError('');
                }}
                className="w-full rounded bg-black border border-[#243044] px-2 py-1 text-xs font-code text-white"
              />
              {newFileError && <p className="text-[11px] text-[#FCA5A5]">{newFileError}</p>}
              <div className="flex gap-1.5">
                <button
                  type="submit"
                  className="flex-1 rounded bg-[#2563EB] hover:bg-[#1D4ED8] text-white text-xs py-1 font-medium"
                >
                  Add
                </button>
                <button
                  type="button"
                  onClick={() => setAddingFile(false)}
                  className="px-2.5 rounded bg-[#1A2233] text-[#94A3B8] text-xs py-1"
                >
                  Cancel
                </button>
              </div>
            </form>
          )}

          <div className="flex-1 overflow-y-auto p-1.5 space-y-0.5">
            {files.map((file) => {
              const isActive = file.name === activeFile?.name;
              const counts = diagnosticsByFile.get(file.name);
              return (
                <div
                  key={file.name}
                  className={`group flex items-center justify-between rounded-md transition-colors border-l-2 ${
                    isActive
                      ? 'bg-[#101C34] border-[#FFD400] text-white'
                      : 'border-transparent text-[#94A3B8] hover:bg-[#0D131F] hover:text-[#E2E8F0]'
                  }`}
                >
                  <button
                    type="button"
                    onClick={() => setActiveFileName(file.name)}
                    className="flex-1 flex items-center gap-2 px-2 py-1.5 text-left text-xs min-w-0"
                  >
                    <span className={`font-code text-[10px] w-4 shrink-0 ${isActive ? 'text-[#FFD400]' : 'text-[#60A5FA]'}`}>
                      {file.language === 'h' ? 'H' : file.language === 'makefile' ? 'MK' : 'C'}
                    </span>
                    <span className="truncate font-code">{file.name}</span>
                  </button>
                  <div className="flex items-center gap-1 pr-1.5 shrink-0">
                    {counts && counts.errors > 0 && (
                      <span className="font-code text-[10px] text-[#EF4444]">
                        {counts.errors}E
                      </span>
                    )}
                    {counts && counts.warnings > 0 && (
                      <span className="font-code text-[10px] text-[#F59E0B]">
                        {counts.warnings}W
                      </span>
                    )}
                    {files.length > 1 && (
                      <button
                        type="button"
                        aria-label={`Delete ${file.name}`}
                        onClick={() => handleDeleteFile(file.name)}
                        className="opacity-0 group-hover:opacity-100 focus:opacity-100 p-1 rounded text-[#64748B] hover:text-[#EF4444]"
                      >
                        <Trash2 className="w-3 h-3" aria-hidden="true" />
                      </button>
                    )}
                  </div>
                </div>
              );
            })}
          </div>

          <div className="hidden lg:block border-t border-[#1A2232] px-3 py-3 text-[11px] text-[#64748B] space-y-1">
            <div className="font-medium text-[#CBD5E1]">Ingenic X1600 · MIPS32r2 o32</div>
            <div>Linux 4.4.94 · glibc 2.22</div>
            <div>64 MB RAM (~27 MB free)</div>
            <div>ST7789 8080-8bit · CS43131 i2c-3</div>
            <div className="text-[#FFD400]/80 pt-0.5">Ctrl+Enter to compile</div>
          </div>
        </aside>

        {/* Code Editor */}
        <section className="flex-1 flex flex-col min-w-0 min-h-[260px] border-b lg:border-b-0 lg:border-r border-[#1E2738]">
          <div className="px-4 py-2 border-b border-[#1E2738] bg-[#0F131D] flex items-center justify-between gap-3">
            <div className="flex items-center gap-2 min-w-0 text-xs">
              <span className="font-code font-medium text-[#F1F5F9] truncate">
                {activeFile?.name}
              </span>
              <span className="text-[#64748B] hidden sm:inline">·</span>
              <span className="text-[#94A3B8] truncate hidden sm:inline">
                {activeFile?.description}
              </span>
            </div>
            <div className="flex items-center gap-3 shrink-0 text-xs text-[#64748B]">
              <span className="font-code">
                {lineCount} lines · {formatBytes(new Blob([activeFile?.content ?? '']).size)}
              </span>
              <button
                type="button"
                aria-label="Copy active file"
                onClick={() => activeFile && copyText('file', activeFile.content)}
                className="p-1 rounded text-[#94A3B8] hover:text-white hover:bg-[#1A2233]"
              >
                {copiedId === 'file' ? (
                  <Check className="w-3.5 h-3.5 text-[#22C55E]" aria-hidden="true" />
                ) : (
                  <Copy className="w-3.5 h-3.5" aria-hidden="true" />
                )}
              </button>
              <button
                type="button"
                aria-label="Download active file"
                onClick={() => activeFile && triggerDownload(activeFile.name, activeFile.content)}
                className="p-1 rounded text-[#94A3B8] hover:text-white hover:bg-[#1A2233]"
              >
                <Download className="w-3.5 h-3.5" aria-hidden="true" />
              </button>
            </div>
          </div>

          <div className="flex-1 flex min-h-0 bg-[#0B0E14] relative overflow-hidden">
            <div
              ref={gutterRef}
              aria-hidden="true"
              className="w-12 shrink-0 bg-[#0D1018] border-r border-[#1A2233] py-3 pr-2.5 text-right overflow-hidden font-code text-xs leading-[20px] text-[#475569] select-none"
            >
              {Array.from({ length: lineCount }, (_, idx) => {
                const ln = idx + 1;
                const hasDiag = activeFileErrorLines.has(ln);
                return (
                  <div key={ln} className={hasDiag ? 'text-[#FCA5A5] bg-[#2A1419]' : ''}>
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
              className="flex-1 w-full h-full resize-none bg-[#0B0E14] text-[#E2E8F0] px-4 py-3 font-code text-xs leading-[20px] whitespace-pre overflow-auto focus:outline-none"
            />
          </div>
        </section>

        {/* Output / ELF / Assembly / MIPS Panel */}
        <section className="h-[340px] lg:h-full lg:w-[440px] xl:w-[500px] shrink-0 flex flex-col min-h-0 bg-[#06090F]">
          <div className="px-3 border-b border-[#1A2232] flex items-center justify-between gap-2">
            <div role="tablist" aria-label="Compiler output views" className="flex items-center gap-1">
              {(
                [
                  ['output', 'Output'],
                  ['size', 'ELF / RAM'],
                  ['asm', 'Assembly'],
                  ['mips', 'MIPS32 / ABI'],
                ] as const
              ).map(([tabId, label]) => (
                <button
                  key={tabId}
                  type="button"
                  role="tab"
                  aria-selected={activeTab === tabId}
                  onClick={() => setActiveTab(tabId)}
                  className={`px-3 py-2.5 text-xs font-medium border-b-2 transition-colors whitespace-nowrap shrink-0 ${
                    activeTab === tabId
                      ? 'border-[#FFD400] text-[#FFD400]'
                      : 'border-transparent text-[#94A3B8] hover:text-[#E2E8F0]'
                  }`}
                >
                  {label}
                </button>
              ))}
            </div>

            {(isCompiling || result) && (
              <div
                data-testid="compile-panel-status"
                className={`flex items-center gap-1.5 font-code text-[11px] shrink-0 px-2 py-0.5 rounded border transition-all duration-300 ${
                  isCompiling
                    ? 'v1-build-badge-active border-[#FFD400] bg-[#1F1803] text-[#FFD400]'
                    : result?.ok
                      ? 'border-transparent text-[#22C55E]'
                      : 'border-transparent text-[#EF4444]'
                }`}
              >
                {isCompiling ? (
                  <span className="flex items-center gap-1 text-[#FFD400] font-semibold">
                    <Loader2 className="w-3.5 h-3.5 animate-spin" aria-hidden="true" />
                    <span>Building…</span>
                  </span>
                ) : result?.ok ? (
                  <>
                    <span className="flex items-center gap-1 text-[#22C55E]">
                      <CheckCircle2 className="w-3.5 h-3.5" aria-hidden="true" />
                      <span>OK</span>
                    </span>
                    <span className="text-[#64748B]">· {result.durationMs} ms</span>
                  </>
                ) : result ? (
                  <>
                    <span className="flex items-center gap-1 text-[#EF4444]">
                      <XCircle className="w-3.5 h-3.5" aria-hidden="true" />
                      <span>Exit {result.exitCode}</span>
                    </span>
                    <span className="text-[#64748B]">· {result.durationMs} ms</span>
                  </>
                ) : null}
              </div>
            )}
          </div>

          <div className="flex-1 overflow-y-auto p-4 text-xs">
            {activeTab === 'output' && (
              <div className="space-y-4">
                {!result ? (
                  <p className="text-[#94A3B8]">Running GCC verification…</p>
                ) : (
                  <>
                    <div
                      data-testid="compiler-target-summary"
                      className="p-2.5 rounded-lg bg-[#0A0E17] border border-[#1A2233] space-y-1 text-[11px] font-code"
                    >
                      <div className="flex items-center justify-between gap-2">
                        <span className="text-[#94A3B8]">Host Check</span>
                        <span className="text-[#CBD5E1] text-right">
                          gcc ({result.targetProfile?.hostArch ?? toolchain?.hostArch ?? 'x64'}) · -std={std} -{optLevel} -D_FILE_OFFSET_BITS=64
                          {strictWarnings ? ' -Werror -Wshadow' : ''} · -lpthread -lm
                        </span>
                      </div>
                      <div className="flex items-center justify-between gap-2 pt-1 border-t border-[#151D2B]">
                        <span className="text-[#94A3B8]">V1 Target</span>
                        <span className="text-[#FFD400] text-right">
                          {result.targetProfile?.targetArch ?? 'Ingenic X1600 MIPS32r2 o32'} · {result.targetProfile?.targetOs ?? 'Linux 4.4.94 / glibc 2.22'}
                        </span>
                      </div>
                    </div>

                    <div className="space-y-1.5">
                      <div className="text-[11px] font-medium text-[#94A3B8]">Command</div>
                      <code
                        data-testid="compiler-command-output"
                        className="block p-3 rounded-lg bg-[#0B0E14] border border-[#1A2233] font-code text-[11px] text-[#93C5FD] break-all"
                      >
                        $ {result.command}
                      </code>
                    </div>

                    {/* Output Log Search & Severity Filters */}
                    <div
                      data-testid="compiler-log-controls"
                      className="p-2.5 rounded-lg bg-[#0A0E17] border border-[#1A2233] space-y-2"
                    >
                      <div className="relative flex items-center">
                        <Search
                          className="w-3.5 h-3.5 text-[#64748B] absolute left-2.5 pointer-events-none"
                          aria-hidden="true"
                        />
                        <input
                          type="text"
                          data-testid="compiler-log-search"
                          aria-label="Search compiler output"
                          value={logSearchQuery}
                          onChange={(e) => setLogSearchQuery(e.target.value)}
                          placeholder="Search warnings, errors, file, or symbol…"
                          className="w-full h-8 rounded-md bg-black border border-[#243044] focus:border-[#FFD400]/70 focus:outline-none pl-8 pr-7 font-code text-[11px] text-[#F1F5F9] placeholder:text-[#64748B]"
                        />
                        {logSearchQuery && (
                          <button
                            type="button"
                            aria-label="Clear compiler search"
                            onClick={() => setLogSearchQuery('')}
                            className="absolute right-1.5 p-1 rounded text-[#64748B] hover:text-white"
                          >
                            <X className="w-3 h-3" aria-hidden="true" />
                          </button>
                        )}
                      </div>

                      <div className="flex flex-wrap items-center justify-between gap-2">
                        <div
                          role="group"
                          aria-label="Filter compiler output by severity"
                          className="flex flex-wrap items-center gap-1.5"
                        >
                          {(
                            [
                              ['all', 'All', severityCounts.all],
                              ['error', 'Errors', severityCounts.error],
                              ['warning', 'Warnings', severityCounts.warning],
                              ['note', 'Notes', severityCounts.note],
                            ] as const
                          ).map(([sev, label, count]) => {
                            const active = logSeverityFilter === sev;
                            const activeStyle =
                              sev === 'error'
                                ? 'bg-[#2A1015] border-[#EF4444]/75 text-[#FCA5A5]'
                                : sev === 'warning'
                                  ? 'bg-[#261B06] border-[#F59E0B]/75 text-[#FCD34D]'
                                  : sev === 'note'
                                    ? 'bg-[#0C1D36] border-[#60A5FA]/70 text-[#93C5FD]'
                                    : 'bg-[#1D1804] border-[#FFD400]/75 text-[#FFD400]';
                            return (
                              <button
                                key={sev}
                                type="button"
                                data-testid={`compiler-filter-${sev}`}
                                aria-pressed={active}
                                onClick={() => setLogSeverityFilter(sev)}
                                className={`h-6 px-2 rounded border font-code text-[10px] transition-colors flex items-center gap-1.5 ${
                                  active
                                    ? activeStyle
                                    : 'bg-[#0D131F] border-[#243044] text-[#94A3B8] hover:text-white hover:border-[#334155]'
                                }`}
                              >
                                <span>{label}</span>
                                <span
                                  className={`px-1 rounded text-[9px] ${
                                    active ? 'bg-black/40 text-current' : 'bg-[#162033] text-[#CBD5E1]'
                                  }`}
                                >
                                  {count}
                                </span>
                              </button>
                            );
                          })}
                        </div>

                        {hasActiveLogFilter && (
                          <button
                            type="button"
                            data-testid="compiler-log-clear-filters"
                            onClick={() => {
                              setLogSeverityFilter('all');
                              setLogSearchQuery('');
                            }}
                            className="font-code text-[10px] text-[#FFD400] hover:underline"
                          >
                            Clear filters
                          </button>
                        )}
                      </div>
                    </div>

                    {result.diagnostics.length > 0 && (
                      <div className="space-y-2">
                        <div className="flex items-center justify-between text-[11px] font-medium text-[#94A3B8]">
                          <span>
                            Diagnostics (
                            {hasActiveLogFilter
                              ? `${filteredDiagnostics.length} / ${result.diagnostics.length}`
                              : result.diagnostics.length}
                            )
                          </span>
                        </div>
                        {filteredDiagnostics.length === 0 ? (
                          <div
                            data-testid="compiler-diagnostics-empty"
                            className="p-3 rounded-lg bg-[#0B0E14] border border-[#1A2233] text-[11px] text-[#94A3B8]"
                          >
                            No diagnostics match the active severity filter or search query.
                          </div>
                        ) : (
                          <div data-testid="compiler-diagnostics-list" className="space-y-1.5">
                            {filteredDiagnostics.map((d, idx) => (
                              <button
                                key={`${d.file}-${d.line}-${idx}`}
                                type="button"
                                onClick={() => handleJumpToDiagnostic(d)}
                                className="w-full text-left p-2.5 rounded-lg bg-[#111622] hover:bg-[#192134] border border-[#1E2738] flex items-start gap-2.5 transition-colors"
                              >
                                {d.severity === 'error' ? (
                                  <XCircle className="w-4 h-4 text-[#EF4444] shrink-0 mt-0.5" aria-hidden="true" />
                                ) : d.severity === 'warning' ? (
                                  <AlertTriangle className="w-4 h-4 text-[#F59E0B] shrink-0 mt-0.5" aria-hidden="true" />
                                ) : (
                                  <Info className="w-4 h-4 text-[#60A5FA] shrink-0 mt-0.5" aria-hidden="true" />
                                )}
                                <div className="min-w-0">
                                  <div className="font-code text-[11px] font-medium text-[#F1F5F9]">
                                    {d.file}:{d.line}:{d.column} · {d.severity}
                                  </div>
                                  <div className="text-xs text-[#94A3B8] mt-0.5 break-words">
                                    {d.message}
                                  </div>
                                </div>
                              </button>
                            ))}
                          </div>
                        )}
                      </div>
                    )}

                    <div className="space-y-1.5">
                      <div className="flex items-center justify-between text-[11px] font-medium text-[#94A3B8]">
                        <span>Compiler Output</span>
                        <span data-testid="compiler-log-match-count" className="font-code text-[10px] text-[#64748B]">
                          {hasActiveLogFilter
                            ? `${filteredLogLines.length} / ${allLogLines.length} lines`
                            : `${allLogLines.length} ${allLogLines.length === 1 ? 'line' : 'lines'}`}
                        </span>
                      </div>
                      <div
                        data-testid="compiler-output-log"
                        className="rounded-lg bg-[#0B0E14] border border-[#1A2233] font-code text-[11px] leading-relaxed overflow-x-auto"
                      >
                        {filteredLogLines.length === 0 ? (
                          <div className="p-3 flex items-center justify-between gap-2 text-[#94A3B8]">
                            <span>No compiler output lines match the current filter.</span>
                            {hasActiveLogFilter && (
                              <button
                                type="button"
                                onClick={() => {
                                  setLogSeverityFilter('all');
                                  setLogSearchQuery('');
                                }}
                                className="text-[#FFD400] hover:underline shrink-0"
                              >
                                Reset
                              </button>
                            )}
                          </div>
                        ) : (
                          <div className="divide-y divide-[#121826]/70">
                            {filteredLogLines.map((entry) => {
                              const rowColor =
                                entry.severity === 'error'
                                  ? 'text-[#FCA5A5] bg-[#240B10]/45'
                                  : entry.severity === 'warning'
                                    ? 'text-[#FDE68A] bg-[#221805]/45'
                                    : entry.severity === 'note'
                                      ? 'text-[#93C5FD] bg-[#0B192E]/40'
                                      : result.ok
                                        ? 'text-[#4ADE80]'
                                        : 'text-[#CBD5E1]';
                              return (
                                <div
                                  key={entry.lineNumber}
                                  data-severity={entry.severity}
                                  className={`flex items-start gap-2.5 px-3 py-1.5 whitespace-pre-wrap break-words ${rowColor}`}
                                >
                                  <span className="w-6 shrink-0 text-right text-[10px] text-[#475569] select-none">
                                    {entry.lineNumber}
                                  </span>
                                  <span className="flex-1 min-w-0">{entry.text}</span>
                                </div>
                              );
                            })}
                          </div>
                        )}
                      </div>
                    </div>
                  </>
                )}
              </div>
            )}

            {activeTab === 'size' && (
              <div className="space-y-5">
                {!result?.totalSection ? (
                  <p className="text-[#94A3B8]">
                    Compile in Link ELF or Objects (-c) mode to inspect ELF section sizes.
                  </p>
                ) : (
                  <>
                    <div className="grid grid-cols-3 divide-x divide-[#1E2738] rounded-lg border border-[#1E2738] bg-[#111622]">
                      <div className="p-3">
                        <div className="text-[11px] text-[#94A3B8]">.text</div>
                        <div className="font-code text-sm font-semibold text-[#60A5FA] mt-1">
                          {formatBytes(result.totalSection.text)}
                        </div>
                      </div>
                      <div className="p-3">
                        <div className="text-[11px] text-[#94A3B8]">.data</div>
                        <div className="font-code text-sm font-semibold text-[#4ADE80] mt-1">
                          {formatBytes(result.totalSection.data)}
                        </div>
                      </div>
                      <div className="p-3">
                        <div className="text-[11px] text-[#94A3B8]">.bss</div>
                        <div className="font-code text-sm font-semibold text-[#FBBF24] mt-1">
                          {formatBytes(result.totalSection.bss)}
                        </div>
                      </div>
                    </div>

                    <div className="space-y-2">
                      <div className="flex justify-between text-xs gap-2">
                        <span className="text-[#CBD5E1] font-medium">
                          Static RAM (.data + .bss)
                        </span>
                        <span className="font-code text-[#4ADE80] text-right">
                          {formatBytes(ramUsage.bytes)} / ~27.1 MiB free ({ramUsage.availPercent.toFixed(2)}%)
                        </span>
                      </div>
                      <div className="h-2 rounded-full bg-black border border-[#1E2738] overflow-hidden">
                        <div
                          className="h-full bg-[#FFD400]"
                          style={{ width: `${ramUsage.barWidthPct}%` }}
                        />
                      </div>
                      <p className="text-[11px] text-[#94A3B8] leading-relaxed">
                        Host ({toolchain?.hostArch ?? 'x64'}) ELF size estimate only (64 MB configured, ~55.6 MiB Linux MemTotal, ~27.1 MiB available). Run{' '}
                        <code className="font-code text-[#FFD400]">readelf -V -W</code> on the MIPS32r2 build to verify target size &amp; <code className="font-code text-[#93C5FD]">GLIBC_2.22</code> ABI.
                      </p>
                    </div>

                    <div className="overflow-x-auto rounded-lg border border-[#1E2738]">
                      <table className="w-full text-left border-collapse font-code text-[11px]">
                        <thead>
                          <tr className="bg-[#111622] text-[#94A3B8] border-b border-[#1E2738]">
                            <th className="py-2 px-3 font-medium">Object</th>
                            <th className="py-2 px-3 text-right font-medium">.text</th>
                            <th className="py-2 px-3 text-right font-medium">.data</th>
                            <th className="py-2 px-3 text-right font-medium">.bss</th>
                            <th className="py-2 px-3 text-right font-medium">Total</th>
                          </tr>
                        </thead>
                        <tbody className="divide-y divide-[#1A2233]">
                          {result.sections.map((row) => (
                            <tr key={row.file} className="hover:bg-[#141A28]">
                              <td className="py-2 px-3 text-[#E2E8F0]">{row.file}</td>
                              <td className="py-2 px-3 text-right text-[#93C5FD]">
                                {row.text.toLocaleString()}
                              </td>
                              <td className="py-2 px-3 text-right text-[#4ADE80]">
                                {row.data.toLocaleString()}
                              </td>
                              <td className="py-2 px-3 text-right text-[#FBBF24]">
                                {row.bss.toLocaleString()}
                              </td>
                              <td className="py-2 px-3 text-right text-white">
                                {row.total.toLocaleString()}
                              </td>
                            </tr>
                          ))}
                          <tr className="bg-[#111622] font-semibold">
                            <td className="py-2 px-3 text-white">{result.totalSection.file}</td>
                            <td className="py-2 px-3 text-right text-[#60A5FA]">
                              {result.totalSection.text.toLocaleString()}
                            </td>
                            <td className="py-2 px-3 text-right text-[#4ADE80]">
                              {result.totalSection.data.toLocaleString()}
                            </td>
                            <td className="py-2 px-3 text-right text-[#FBBF24]">
                              {result.totalSection.bss.toLocaleString()}
                            </td>
                            <td className="py-2 px-3 text-right text-white">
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
              <div className="flex flex-col h-full gap-3">
                <div className="flex items-center gap-2 shrink-0">
                  <input
                    type="text"
                    aria-label="Filter assembly symbols"
                    value={asmFilter}
                    onChange={(e) => setAsmFilter(e.target.value)}
                    placeholder="Filter symbol (e.g. main)"
                    className="flex-1 h-8 rounded-md bg-[#0B0E14] border border-[#243044] px-2.5 font-code text-xs text-white"
                  />
                  <button
                    type="button"
                    onClick={() => void runCompile(undefined, 'asm')}
                    className="h-8 px-3 rounded-md bg-[#161D2D] hover:bg-[#1E273D] border border-[#243044] font-code text-xs text-[#93C5FD] whitespace-nowrap shrink-0"
                  >
                    gcc -S
                  </button>
                </div>
                <p className="text-[11px] text-[#94A3B8] shrink-0">
                  Host (<span className="font-code text-[#CBD5E1]">{toolchain?.hostArch ?? 'x64'}</span>) Intel-syntax disassembly — host verification only (use <span className="font-code text-[#FFD400]">mipsel-rockbox-linux-gnu-objdump -d</span> for MIPS32r2 ISA).
                </p>
                <pre className="flex-1 overflow-auto rounded-lg bg-[#0B0E14] border border-[#1A2233] p-3 font-code text-[11px] leading-[18px] text-[#CBD5E1] whitespace-pre">
                  {filteredAssembly || 'Click "gcc -S" or choose Assembly (-S) to inspect host Intel-syntax disassembly.'}
                </pre>
              </div>
            )}

            {activeTab === 'mips' && (
              <div className="space-y-4">
                <p className="text-xs text-[#94A3B8] leading-relaxed">
                  Host verification compiles with native{' '}
                  <code className="font-code text-[#93C5FD]">
                    gcc ({toolchain?.hostArch ?? 'x64'})
                  </code>
                  . Target device binaries for the Ingenic X1600 (MIPS32r2 o32, Linux 4.4.94, glibc 2.22) must be built with{' '}
                  <code className="font-code text-[#FFD400]">mipsel-rockbox-linux-gnu-gcc</code> and deployed to writable{' '}
                  <code className="font-code text-[#CBD5E1]">/usr/data</code> (<code className="font-code text-[#94A3B8]">/usr</code> is read-only SquashFS).
                </p>

                {/* Audited TempoTec Variations V1 Hardware Target Map */}
                <div className="rounded-lg border border-[#1E2738] bg-[#0B0E14] overflow-hidden">
                  <div className="px-3 py-2 border-b border-[#1A2233] bg-[#0F1420] flex items-center justify-between">
                    <span className="text-[11px] font-bold uppercase tracking-[0.08em] text-white">
                      TempoTec Variations V1 Target Map
                    </span>
                    <span className="font-code text-[10px] text-[#FFD400]">
                      docs/hardware.md
                    </span>
                  </div>
                  <dl
                    data-testid="v1-target-spec-table"
                    className="divide-y divide-[#151D2B] px-3 text-[11px]"
                  >
                    {(
                      [
                        ['SoC / ISA', targetSpecs.soc],
                        ['OS / ABI', targetSpecs.os],
                        ['Memory', targetSpecs.memory],
                        ['Flash / Deploy', targetSpecs.flash],
                        ['Display', targetSpecs.display],
                        ['Audio / DAC', targetSpecs.audio],
                        ['USB Gadget', targetSpecs.usb],
                        ['Input', targetSpecs.input],
                      ] as const
                    ).map(([label, value]) => (
                      <div key={label} className="py-1.5 flex items-start justify-between gap-3">
                        <dt className="text-[#94A3B8] shrink-0">{label}</dt>
                        <dd className="font-code text-[#E2E8F0] text-right">{value}</dd>
                      </div>
                    ))}
                  </dl>
                </div>

                <div className="rounded-lg border border-[#FFD400]/30 bg-[#141004] px-3 py-2 text-[11px] text-[#FDE68A] leading-relaxed">
                  ABI guard: V1 ships <span className="font-code font-semibold">glibc 2.22</span>. Any <span className="font-code">GLIBC_2.27+</span> symbol (such as <span className="font-code">powf</span>) fails at launch — always check <span className="font-code">readelf -V -W</span> before pushing.
                </div>

                {(
                  [
                    ['colima', 'Colima V1 Player Build (player/Makefile)', colimaMakeCmd, 'text-[#4ADE80]'],
                    ['mips', 'Direct Cross-Compile (Current Files)', mipsCrossCmd, 'text-[#93C5FD]'],
                    ['abi', 'Verify MIPS32r2 ELF & GLIBC <= 2.22 ABI', abiVerifyCmd, 'text-[#FFD400]'],
                    ['adb', 'Deploy to /usr/data over ADB (No Reflash)', adbDeployCmd, 'text-[#FBBF24]'],
                  ] as const
                ).map(([id, title, cmd, color]) => (
                  <div key={id} className="space-y-1.5">
                    <div className="flex items-center justify-between">
                      <span className="text-xs font-medium text-[#CBD5E1]">{title}</span>
                      <button
                        type="button"
                        onClick={() => copyText(id, cmd)}
                        className="flex items-center gap-1 text-xs text-[#93C5FD] hover:text-white"
                      >
                        {copiedId === id ? (
                          <Check className="w-3.5 h-3.5 text-[#22C55E]" aria-hidden="true" />
                        ) : (
                          <Copy className="w-3.5 h-3.5" aria-hidden="true" />
                        )}
                        <span>{copiedId === id ? 'Copied' : 'Copy'}</span>
                      </button>
                    </div>
                    <pre
                      className={`p-3 rounded-lg bg-black border border-[#1A2233] font-code text-[11px] whitespace-pre-wrap break-all ${color}`}
                    >
                      {cmd}
                    </pre>
                  </div>
                ))}
              </div>
            )}
          </div>
        </section>
      </div>
    </div>
  );
}
