import { useEffect, useState } from 'react';
import { V1LiveScreen } from './components/V1LiveScreen';
import { HardwareTestView } from './components/HardwareTestView';
import { C99CompilerView } from './components/C99CompilerView';
import { RoadmapView } from './components/RoadmapView';
import type { ToolchainInfo } from './utils/workbench';

type WorkspaceView = 'screen' | 'hwtest' | 'compiler' | 'roadmap';

export function App() {
  const [view, setView] = useState<WorkspaceView>('screen');
  const [toolchain, setToolchain] = useState<ToolchainInfo | null>(null);
  const [simRebuildNonce, setSimRebuildNonce] = useState<number>(0);
  const [simBusy, setSimBusy] = useState<boolean>(false);
  const [captureToggleNonce, setCaptureToggleNonce] = useState<number>(0);
  const [analyzerRunning, setAnalyzerRunning] = useState<boolean>(true);
  const [compileNonce, setCompileNonce] = useState<number>(0);
  const [isCompiling, setIsCompiling] = useState<boolean>(false);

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

  const handlePrimaryAction = () => {
    if (view === 'screen') {
      setSimRebuildNonce((n) => n + 1);
    } else if (view === 'hwtest') {
      setCaptureToggleNonce((n) => n + 1);
    } else if (view === 'compiler') {
      setCompileNonce((n) => n + 1);
    } else {
      setView('screen');
    }
  };

  const primaryLabel =
    view === 'screen'
      ? simBusy
        ? 'Rebuilding…'
        : 'Rebuild C'
      : view === 'hwtest'
        ? analyzerRunning
          ? 'Pause Capture'
          : 'Run Capture'
        : view === 'compiler'
          ? isCompiling
            ? 'Compiling…'
            : 'Compile'
          : 'Open Simulator';

  const primaryDisabled =
    (view === 'screen' && simBusy) || (view === 'compiler' && isCompiling);

  return (
    <div className="h-screen w-screen overflow-hidden flex flex-col bg-black text-[#F1F5F9]">
      {/* Strict 3-Zone Top Bar Contract */}
      <header className="h-13 sm:h-14 shrink-0 border-b border-[#1A2232] bg-[#05070B] px-2.5 sm:px-6 flex items-center justify-between gap-2 sm:gap-8 min-w-0">
        <a
          href="#top"
          onClick={(e) => {
            e.preventDefault();
            setView('screen');
          }}
          className="flex items-center gap-2 whitespace-nowrap shrink-0"
        >
          <span className="text-sm sm:text-base font-bold tracking-tight text-white">V1</span>
          <span className="hidden sm:inline-block border-l-2 border-[#FFD400] bg-[#171203] px-2 py-0.5 font-code text-[10px] font-bold tracking-[0.14em] text-[#FFD400] shadow-[0_0_10px_rgba(255,212,0,0.2)]">
            THUNDERCOCK
          </span>
        </a>

        <nav
          aria-label="Primary sections"
          className="h-full flex items-center gap-2.5 sm:gap-7 min-w-0 overflow-x-auto"
        >
          {(
            [
              ['screen', 'Screen', 'Live Screen'],
              ['hwtest', 'GPIO', 'Hardware Test'],
              ['compiler', 'C99', 'C99 Compiler'],
              ['roadmap', 'Plan', 'Roadmap'],
            ] as const
          ).map(([id, shortLabel, fullLabel]) => {
            const active = view === id;
            return (
              <button
                key={id}
                type="button"
                aria-current={active ? 'page' : undefined}
                onClick={() => setView(id)}
                className={`h-full flex items-center border-b-2 text-xs sm:text-sm font-semibold transition-all whitespace-nowrap shrink-0 ${
                  active
                    ? 'border-[#FFD400] text-white drop-shadow-[0_0_8px_rgba(255,212,0,0.38)]'
                    : 'border-transparent text-[#94A3B8] hover:text-white'
                }`}
              >
                <span className="sm:hidden">{shortLabel}</span>
                <span className="hidden sm:inline">{fullLabel}</span>
              </button>
            );
          })}
        </nav>

        <div className="shrink-0">
          <button
            type="button"
            onClick={handlePrimaryAction}
            disabled={primaryDisabled}
            className={`px-2 sm:px-3.5 py-1.5 sm:py-2 rounded-lg border text-[11px] sm:text-xs font-semibold transition-all duration-300 whitespace-nowrap shrink-0 ${
              primaryDisabled
                ? 'v1-build-badge-active bg-[#1F1803] border-[#FFD400] text-[#FFD400] cursor-wait'
                : 'bg-[#1652FF] hover:bg-[#1D4ED8] border-[#FFD400]/55 hover:border-[#FFD400] text-white shadow-[0_0_12px_rgba(255,212,0,0.18)]'
            }`}
          >
            {primaryLabel}
          </button>
        </div>
      </header>

      <main className="flex-1 flex flex-col min-h-0 overflow-hidden">
        {view === 'screen' && (
          <V1LiveScreen rebuildNonce={simRebuildNonce} onBusyChange={setSimBusy} />
        )}
        {view === 'hwtest' && (
          <HardwareTestView
            captureToggleNonce={captureToggleNonce}
            onRunningChange={setAnalyzerRunning}
          />
        )}
        {view === 'compiler' && (
          <C99CompilerView
            toolchain={toolchain}
            compileNonce={compileNonce}
            onCompilingChange={setIsCompiling}
          />
        )}
        {view === 'roadmap' && <RoadmapView />}
      </main>
    </div>
  );
}

export default App;
