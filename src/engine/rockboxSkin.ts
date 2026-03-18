export interface RockboxConfig {
  wps: string;
  sbs: string;
  backdrop: string;
  albumArt: string;
  font: string;
  showIcons: boolean;
  iconset: string;
  foregroundColor: string;
  backgroundColor: string;
  selectorType: 'color' | 'gradient';
  selectorStartColor: string;
  selectorEndColor: string;
  selectorTextColor: string;
  scrollbar: 'right' | 'left' | 'off';
  scrollbarWidth: number;
  listPadding: number;
  maxFilesInDir: number;
  tagcacheRam: boolean;
  dircache: boolean;
  ledIndicators: boolean;
  usbMode: string;
}

export interface RectPrimitive {
  x: number;
  y: number;
  w: number;
  h: number;
  color: string;
}

export interface ProgressBarPrimitive {
  x: number;
  y: number;
  w: number;
  h: number;
  noborder: boolean;
}

export interface SkinViewport {
  kind: 'standard' | 'ui';
  label: string;
  x: number;
  y: number;
  w: number;
  h: number;
  fontId: number;
  fg: string;
  bg: string;
  rects: RectPrimitive[];
  progressBars: ProgressBarPrimitive[];
  lines: string[];
  sourceLine: number;
}

export interface ParsedSkin {
  kind: 'wps' | 'sbs';
  disableStatusBar: boolean;
  fonts: Record<number, string>;
  viewports: SkinViewport[];
  uiViewport: SkinViewport | null;
  enabledNamedUiViewport: string | null;
  bitmapRefs: number;
}

export interface SkinDiagnostic {
  severity: 'error' | 'warning' | 'info';
  source: 'wps' | 'sbs' | 'cfg';
  line?: number;
  code: string;
  message: string;
}

export interface PlayerEvalState {
  title: string;
  artist: string;
  albumArtist?: string;
  filename: string;
  screenTitle: string;
  status: 'stop' | 'play' | 'pause' | 'ff' | 'rw';
  elapsedSec: number;
  durationSec: number;
  clockHours: string;
  clockMinutes: string;
  batteryPct: number;
}

export interface EvaluatedTextLine {
  left: string;
  center: string;
  right: string;
  scroll: boolean;
}

export interface MemoryBudget {
  framebufferSingleBytes: number;
  framebufferDoubleBytes: number;
  dirBufferBytes: number;
  bitmapEstimateBytes: number;
  albumArtBufferBytes: number;
  totalUiOverheadBytes: number;
  audioBufferTotalBytes: number;
  audioBufferRemainingBytes: number;
}

export const V1_LCD_WIDTH = 240;
export const V1_LCD_HEIGHT = 320;
export const V1_MEMORY_MIB = 6; // memory=6 in configure -> 5 MiB audio buffer

export function normalizeHex(raw: string | undefined, fallback: string): string {
  if (!raw) return fallback;
  const cleaned = raw.trim().replace(/^#/, '').toUpperCase();
  if (/^[0-9A-F]{6}$/.test(cleaned)) {
    return `#${cleaned}`;
  }
  return fallback;
}

export function isValidHex6(raw: string): boolean {
  return /^[0-9A-Fa-f]{6}$/.test(raw.trim().replace(/^#/, ''));
}

export function hexToRgb565(hex: string): number {
  const clean = normalizeHex(hex, '#000000').slice(1);
  const r = parseInt(clean.slice(0, 2), 16);
  const g = parseInt(clean.slice(2, 4), 16);
  const b = parseInt(clean.slice(4, 6), 16);
  return ((r & 0xf8) << 8) | ((g & 0xfc) << 3) | (b >> 3);
}

export function formatRgb565(hex: string): string {
  return `0x${hexToRgb565(hex).toString(16).toUpperCase().padStart(4, '0')}`;
}

export function formatTimeMMSS(totalSec: number): string {
  const clamped = Math.max(0, Math.floor(totalSec));
  const m = Math.floor(clamped / 60);
  const s = clamped % 60;
  return `${m}:${s.toString().padStart(2, '0')}`;
}

export function parseCfg(text: string): RockboxConfig {
  const cfg: RockboxConfig = {
    wps: '-',
    sbs: '-',
    backdrop: '-',
    albumArt: 'off',
    font: '/.rockbox/fonts/18-Fixed.fnt',
    showIcons: true,
    iconset: '/.rockbox/icons/tango_icons.16x16.bmp',
    foregroundColor: '#EDEDED',
    backgroundColor: '#000000',
    selectorType: 'color',
    selectorStartColor: '#1E6A8C',
    selectorEndColor: '#1E6A8C',
    selectorTextColor: '#FFFFFF',
    scrollbar: 'right',
    scrollbarWidth: 4,
    listPadding: 4,
    maxFilesInDir: 4000,
    tagcacheRam: false,
    dircache: false,
    ledIndicators: true,
    usbMode: 'adb',
  };

  for (const rawLine of text.split(/\r?\n/)) {
    const line = rawLine.trim();
    if (!line || line.startsWith('#')) continue;
    const colon = line.indexOf(':');
    if (colon === -1) continue;
    const key = line.slice(0, colon).trim().toLowerCase();
    const val = line.slice(colon + 1).trim();

    switch (key) {
      case 'wps':
        cfg.wps = val;
        break;
      case 'sbs':
        cfg.sbs = val;
        break;
      case 'backdrop':
        cfg.backdrop = val;
        break;
      case 'album art':
        cfg.albumArt = val.toLowerCase();
        break;
      case 'font':
        cfg.font = val;
        break;
      case 'show icons':
        cfg.showIcons = val.toLowerCase() !== 'off';
        break;
      case 'iconset':
        cfg.iconset = val;
        break;
      case 'foreground color':
        cfg.foregroundColor = normalizeHex(val, cfg.foregroundColor);
        break;
      case 'background color':
        cfg.backgroundColor = normalizeHex(val, cfg.backgroundColor);
        break;
      case 'selector type':
        cfg.selectorType = val.toLowerCase().includes('gradient') ? 'gradient' : 'color';
        break;
      case 'line selector start color':
        cfg.selectorStartColor = normalizeHex(val, cfg.selectorStartColor);
        break;
      case 'line selector end color':
        cfg.selectorEndColor = normalizeHex(val, cfg.selectorEndColor);
        break;
      case 'line selector text color':
        cfg.selectorTextColor = normalizeHex(val, cfg.selectorTextColor);
        break;
      case 'scrollbar':
        if (val === 'left' || val === 'right' || val === 'off') {
          cfg.scrollbar = val;
        }
        break;
      case 'scrollbar width': {
        const parsed = parseInt(val, 10);
        if (!Number.isNaN(parsed) && parsed >= 1 && parsed <= 24) {
          cfg.scrollbarWidth = parsed;
        }
        break;
      }
      case 'list padding': {
        const parsed = parseInt(val, 10);
        if (!Number.isNaN(parsed) && parsed >= 0 && parsed <= 24) {
          cfg.listPadding = parsed;
        }
        break;
      }
      case 'max files in dir': {
        const parsed = parseInt(val, 10);
        if (!Number.isNaN(parsed) && parsed > 0) {
          cfg.maxFilesInDir = parsed;
        }
        break;
      }
      case 'tagcache_ram':
        cfg.tagcacheRam = val.toLowerCase() === 'on';
        break;
      case 'dircache':
        cfg.dircache = val.toLowerCase() === 'on';
        break;
      case 'led indicators':
        cfg.ledIndicators = val.toLowerCase() !== 'off';
        break;
      case 'usb mode':
        cfg.usbMode = val;
        break;
      default:
        break;
    }
  }

  return cfg;
}

function parseViewportDimension(token: string, maxSpan: number, origin: number): number {
  if (token === '-') {
    return Math.max(0, maxSpan - origin);
  }
  const n = parseInt(token, 10);
  return Number.isNaN(n) ? 0 : n;
}

export function parseSkin(
  source: string,
  kind: 'wps' | 'sbs',
  defaultFg = '#EDEDED',
  defaultBg = '#000000'
): ParsedSkin {
  const result: ParsedSkin = {
    kind,
    disableStatusBar: false,
    fonts: { 1: '18-Fixed.fnt' },
    viewports: [],
    uiViewport: null,
    enabledNamedUiViewport: null,
    bitmapRefs: 0,
  };

  let currentVp: SkinViewport | null = null;
  const lines = source.split(/\r?\n/);

  lines.forEach((rawLine, idx) => {
    const lineNo = idx + 1;
    const trimmed = rawLine.trim();
    if (!trimmed || trimmed.startsWith('#')) return;

    if (trimmed === '%wd') {
      result.disableStatusBar = true;
      return;
    }

    if (trimmed.startsWith('%X(')) {
      return;
    }

    // Font load: %Fl(id,filename)
    const fontMatch = trimmed.match(/^%Fl\((\d+)\s*,\s*([^)]+)\)/);
    if (fontMatch) {
      result.fonts[parseInt(fontMatch[1], 10)] = fontMatch[2].trim();
      return;
    }

    // Enable named UI viewport: %VI(name)
    const viEnableMatch = trimmed.match(/^%VI\(([^)]+)\)/);
    if (viEnableMatch) {
      result.enabledNamedUiViewport = viEnableMatch[1].trim();
      return;
    }

    // Bitmap load/display tags (%xl, %xd, %Cl)
    if (/^%(xl|xd|Cl)\(/.test(trimmed)) {
      result.bitmapRefs += 1;
      return;
    }

    // Standard viewport: %V(x,y,w,h,font)
    const vpMatch = trimmed.match(/^%V\(([^)]+)\)/);
    if (vpMatch) {
      const parts = vpMatch[1].split(',').map((s) => s.trim());
      if (parts.length >= 5) {
        const x = parseInt(parts[0], 10) || 0;
        const y = parseInt(parts[1], 10) || 0;
        const w = parseViewportDimension(parts[2], V1_LCD_WIDTH, x);
        const h = parseViewportDimension(parts[3], V1_LCD_HEIGHT, y);
        const fontId = parseInt(parts[4], 10) || 1;
        currentVp = {
          kind: 'standard',
          label: '-',
          x,
          y,
          w,
          h,
          fontId,
          fg: defaultFg,
          bg: defaultBg,
          rects: [],
          progressBars: [],
          lines: [],
          sourceLine: lineNo,
        };
        result.viewports.push(currentVp);
      }
      return;
    }

    // UI viewport: %Vi(label,x,y,w,h,font)
    const uiVpMatch = trimmed.match(/^%Vi\(([^)]+)\)/);
    if (uiVpMatch) {
      const parts = uiVpMatch[1].split(',').map((s) => s.trim());
      if (parts.length >= 6) {
        const label = parts[0];
        const x = parseInt(parts[1], 10) || 0;
        const y = parseInt(parts[2], 10) || 0;
        const w = parseViewportDimension(parts[3], V1_LCD_WIDTH, x);
        const h = parseViewportDimension(parts[4], V1_LCD_HEIGHT, y);
        const fontId = parseInt(parts[5], 10) || 1;
        currentVp = {
          kind: 'ui',
          label,
          x,
          y,
          w,
          h,
          fontId,
          fg: defaultFg,
          bg: defaultBg,
          rects: [],
          progressBars: [],
          lines: [],
          sourceLine: lineNo,
        };
        result.uiViewport = currentVp;
      }
      return;
    }

    if (!currentVp) return;

    // Foreground color: %Vf(HEX)
    const vfMatch = trimmed.match(/^%Vf\(([^)]+)\)/);
    if (vfMatch) {
      currentVp.fg = normalizeHex(vfMatch[1], currentVp.fg);
      return;
    }

    // Background color: %Vb(HEX)
    const vbMatch = trimmed.match(/^%Vb\(([^)]+)\)/);
    if (vbMatch) {
      currentVp.bg = normalizeHex(vbMatch[1], currentVp.bg);
      return;
    }

    // Draw rectangle: %dr(x,y,w,h,HEX)
    const drMatch = trimmed.match(/^%dr\(([^)]+)\)/);
    if (drMatch) {
      const parts = drMatch[1].split(',').map((s) => s.trim());
      if (parts.length >= 4) {
        const rx = parseInt(parts[0], 10) || 0;
        const ry = parseInt(parts[1], 10) || 0;
        const rw = parseViewportDimension(parts[2], currentVp.w, rx);
        const rh = parseViewportDimension(parts[3], currentVp.h, ry);
        const color = parts[4] ? normalizeHex(parts[4], currentVp.fg) : currentVp.fg;
        currentVp.rects.push({ x: rx, y: ry, w: rw, h: rh, color });
      }
      return;
    }

    // Progress bar: %pb(x,y,w,h,bmp,options...)
    const pbMatch = trimmed.match(/^%pb\(([^)]+)\)/);
    if (pbMatch) {
      const parts = pbMatch[1].split(',').map((s) => s.trim());
      const px = parseInt(parts[0], 10) || 0;
      const py = parseInt(parts[1], 10) || 0;
      const pw = parseViewportDimension(parts[2] ?? '-', currentVp.w, px);
      const ph = parseViewportDimension(parts[3] ?? '-', currentVp.h, py);
      const noborder = parts.some((p) => p.toLowerCase() === 'noborder');
      currentVp.progressBars.push({ x: px, y: py, w: pw, h: ph, noborder });
      return;
    }

    // Otherwise treat as a formatted text line inside the current viewport
    currentVp.lines.push(trimmed);
  });

  return result;
}

export function validateSkin(
  source: string,
  kind: 'wps' | 'sbs',
  cfg: RockboxConfig
): SkinDiagnostic[] {
  const diagnostics: SkinDiagnostic[] = [];
  const lines = source.split(/\r?\n/);

  let seenUiViewportLabel: string | null = null;
  let seenUiViewportLine = 0;
  let seenEnabledUiName: string | null = null;
  let bitmapTagCount = 0;

  lines.forEach((rawLine, idx) => {
    const lineNo = idx + 1;
    const trimmed = rawLine.trim();
    if (!trimmed || trimmed.startsWith('#')) return;

    const viMatch = trimmed.match(/^%Vi\(([^)]*)\)/);
    if (viMatch) {
      const parts = viMatch[1].split(',').map((s) => s.trim());
      if (parts.length < 6) {
        diagnostics.push({
          severity: 'error',
          source: kind,
          line: lineNo,
          code: 'CHECKWPS_VI_ARGS',
          message: `Not enough arguments at %Vi(${viMatch[1]}): expected 6 (label,x,y,w,h,font). Missing label causes Rockbox to reject the .sbs.`,
        });
      } else {
        seenUiViewportLabel = parts[0];
        seenUiViewportLine = lineNo;
        const x = parseInt(parts[1], 10);
        const y = parseInt(parts[2], 10);
        const w = parts[3] === '-' ? V1_LCD_WIDTH - x : parseInt(parts[3], 10);
        const h = parts[4] === '-' ? V1_LCD_HEIGHT - y : parseInt(parts[4], 10);
        if (x < 0 || y < 0 || x + w > V1_LCD_WIDTH || y + h > V1_LCD_HEIGHT) {
          diagnostics.push({
            severity: 'error',
            source: kind,
            line: lineNo,
            code: 'CHECKWPS_BOUNDS',
            message: `UI viewport exceeds TempoTec V1 240×320 bounds (${x}+${w} × ${y}+${h}).`,
          });
        }
      }
    }

    const viEnable = trimmed.match(/^%VI\(([^)]+)\)/);
    if (viEnable) {
      seenEnabledUiName = viEnable[1].trim();
    }

    const vpMatch = trimmed.match(/^%V\(([^)]*)\)/);
    if (vpMatch) {
      const parts = vpMatch[1].split(',').map((s) => s.trim());
      if (parts.length < 5) {
        diagnostics.push({
          severity: 'error',
          source: kind,
          line: lineNo,
          code: 'CHECKWPS_V_ARGS',
          message: `Not enough arguments at %V(${vpMatch[1]}): expected 5 (x,y,w,h,font).`,
        });
      } else {
        const x = parseInt(parts[0], 10);
        const y = parseInt(parts[1], 10);
        const w = parts[2] === '-' ? V1_LCD_WIDTH - x : parseInt(parts[2], 10);
        const h = parts[3] === '-' ? V1_LCD_HEIGHT - y : parseInt(parts[3], 10);
        if (
          Number.isNaN(x) ||
          Number.isNaN(y) ||
          x < 0 ||
          y < 0 ||
          x + w > V1_LCD_WIDTH ||
          y + h > V1_LCD_HEIGHT
        ) {
          diagnostics.push({
            severity: 'error',
            source: kind,
            line: lineNo,
            code: 'CHECKWPS_BOUNDS',
            message: `Viewport (%V) at line ${lineNo} overflows 240×320 ST7789 panel.`,
          });
        }
      }
    }

    const colorMatch = trimmed.match(/^%V[fb]\(([^)]+)\)/);
    if (colorMatch && !isValidHex6(colorMatch[1])) {
      diagnostics.push({
        severity: 'error',
        source: kind,
        line: lineNo,
        code: 'CHECKWPS_HEX',
        message: `Invalid 6-digit hex color "${colorMatch[1]}" (expected RRGGBB).`,
      });
    }

    if (/^%(xl|xd|Cl)\(/.test(trimmed)) {
      bitmapTagCount += 1;
    }
  });

  if (kind === 'sbs') {
    if (!seenUiViewportLabel) {
      diagnostics.push({
        severity: 'warning',
        source: 'sbs',
        code: 'SBS_NO_UI_VP',
        message: 'No %Vi(-,0,23,240,297,1) viewport declared; lists will fall back to full screen.',
      });
    } else if (seenUiViewportLabel !== '-' && seenEnabledUiName !== seenUiViewportLabel) {
      diagnostics.push({
        severity: 'error',
        source: 'sbs',
        line: seenUiViewportLine,
        code: 'SBS_NAMED_VI_UNBOUND',
        message: `%Vi(${seenUiViewportLabel},...) is ignored by sb_skin_get_info_vp() without %VI(${seenUiViewportLabel}); lists will draw over the status strip. Use "-" as the label.`,
      });
    }
  }

  if (bitmapTagCount > 0) {
    diagnostics.push({
      severity: 'warning',
      source: kind,
      code: 'V1_BITMAP_OVERHEAD',
      message: `${bitmapTagCount} bitmap tag(s) detected. Text-only skins avoid extra RAM and decode latency on the 55 MB V1.`,
    });
  }

  if (kind === 'wps') {
    if (cfg.albumArt !== 'off') {
      diagnostics.push({
        severity: 'warning',
        source: 'cfg',
        code: 'V1_ALBUM_ART',
        message: `album art is "${cfg.albumArt}". Decoding embedded art adds ~256 KB RAM pressure and track-change I/O on slow SD cards.`,
      });
    }
    if (cfg.maxFilesInDir < 2200) {
      diagnostics.push({
        severity: 'info',
        source: 'cfg',
        code: 'V1_DIR_LIMIT',
        message: `max files in dir is ${cfg.maxFilesInDir}; folders with >2173 tracks will hit "Dir buffer is full!". Set 4000 (368 KB).`,
      });
    }
    if (cfg.tagcacheRam || cfg.dircache) {
      diagnostics.push({
        severity: 'warning',
        source: 'cfg',
        code: 'V1_CACHE_RAM',
        message: 'tagcache_ram / dircache should stay off to protect the 5 MiB audio buffer and contiguous DMA pool.',
      });
    }
  }

  return diagnostics;
}

function resolveConditionals(input: string, state: PlayerEvalState): string {
  let out = input;

  // Playback status conditional: %?mp<stop|play|pause|ff|rw>
  out = out.replace(/%\?mp<([^>]*)>/g, (_m, branches: string) => {
    const parts = branches.split('|');
    const idxMap: Record<PlayerEvalState['status'], number> = {
      stop: 0,
      play: 1,
      pause: 2,
      ff: 3,
      rw: 4,
    };
    return parts[idxMap[state.status]] ?? '';
  });

  // Track title fallback: %?it<%it|%fn>
  out = out.replace(/%\?it<([^|>]*)(\|([^>]*))?>/g, (_m, truthy: string, _g2, falsy?: string) => {
    return state.title.trim() ? truthy : falsy ?? '';
  });

  // Nested album artist fallback: %?ia<%ia|%?iA<%iA|>>
  out = out.replace(/%\?ia<%ia\|%\?iA<%iA\|>>/g, () => {
    if (state.artist.trim()) return state.artist;
    if (state.albumArtist?.trim()) return state.albumArtist;
    return '';
  });

  // Simple %?ia<a|b>
  out = out.replace(/%\?ia<([^|>]*)(\|([^>]*))?>/g, (_m, truthy: string, _g2, falsy?: string) => {
    return state.artist.trim() ? truthy : falsy ?? '';
  });

  // Screen title: %?Lt<%Lt|Rockbox>
  out = out.replace(/%\?Lt<([^|>]*)(\|([^>]*))?>/g, (_m, truthy: string, _g2, falsy?: string) => {
    return state.screenTitle.trim() ? truthy : falsy ?? '';
  });

  return out;
}

function substituteTokens(input: string, state: PlayerEvalState): string {
  return input
    .replace(/%cH/g, state.clockHours)
    .replace(/%cM/g, state.clockMinutes)
    .replace(/%bl%%/g, `${state.batteryPct}%`)
    .replace(/%bl/g, `${state.batteryPct}`)
    .replace(/%it/g, state.title)
    .replace(/%fn/g, state.filename)
    .replace(/%ia/g, state.artist)
    .replace(/%iA/g, state.albumArtist ?? '')
    .replace(/%Lt/g, state.screenTitle)
    .replace(/%pc/g, formatTimeMMSS(state.elapsedSec))
    .replace(/%pt/g, formatTimeMMSS(state.durationSec));
}

export function evaluateSkinLine(rawLine: string, state: PlayerEvalState): EvaluatedTextLine {
  let scroll = false;
  let working = rawLine;

  if (working.startsWith('%s')) {
    scroll = true;
    working = working.slice(2);
  }

  working = resolveConditionals(working, state);
  working = substituteTokens(working, state);

  // Split by alignment tokens %al, %ac, %ar
  const hasAlign = /%a[lcr]/.test(working);
  if (!hasAlign) {
    return { left: working, center: '', right: '', scroll };
  }

  let left = '';
  let center = '';
  let right = '';
  let mode: 'l' | 'c' | 'r' = 'l';

  const tokens = working.split(/(%a[lcr])/g);
  for (const tok of tokens) {
    if (tok === '%al') {
      mode = 'l';
    } else if (tok === '%ac') {
      mode = 'c';
    } else if (tok === '%ar') {
      mode = 'r';
    } else if (tok) {
      if (mode === 'l') left += tok;
      else if (mode === 'c') center += tok;
      else right += tok;
    }
  }

  return { left, center, right, scroll };
}

export function estimateMemoryBudget(
  cfg: RockboxConfig,
  wps: ParsedSkin,
  sbs: ParsedSkin
): MemoryBudget {
  const framebufferSingleBytes = V1_LCD_WIDTH * V1_LCD_HEIGHT * 2; // 153,600 B
  const framebufferDoubleBytes = framebufferSingleBytes * 2; // 307,200 B (virtual 240x640)
  const dirBufferBytes = cfg.maxFilesInDir * (52 + 40); // Exact formula from v1-lite.cfg
  const bitmapEstimateBytes = (wps.bitmapRefs + sbs.bitmapRefs) * 16384;
  const albumArtBufferBytes = cfg.albumArt !== 'off' ? 256 * 1024 : 0;
  const cacheBytes = (cfg.tagcacheRam ? 512 * 1024 : 0) + (cfg.dircache ? 256 * 1024 : 0);

  const audioBufferTotalBytes = (V1_MEMORY_MIB - 1) * 1024 * 1024; // 5 MiB = 5,242,880 B
  const totalUiOverheadBytes = dirBufferBytes + bitmapEstimateBytes + albumArtBufferBytes + cacheBytes;
  const audioBufferRemainingBytes = Math.max(0, audioBufferTotalBytes - totalUiOverheadBytes);

  return {
    framebufferSingleBytes,
    framebufferDoubleBytes,
    dirBufferBytes,
    bitmapEstimateBytes,
    albumArtBufferBytes,
    totalUiOverheadBytes,
    audioBufferTotalBytes,
    audioBufferRemainingBytes,
  };
}

/**
 * Exact Rockbox list row height for 18-Fixed.fnt:
 * font height (18 px) + top padding + bottom padding.
 * At list padding: 4 -> 26 px/row -> floor(297 / 26) = 11 rows/screen (v1-lite.cfg).
 */
export function getRockboxRowHeight(listPadding: number, fontHeight = 18): number {
  return fontHeight + Math.max(0, listPadding) * 2;
}

export type V1PlayState = 'stopped' | 'playing' | 'paused';

export interface Sgm31324LedState {
  patternCode: 0 | 4 | 6 | 8;
  patternName: 'LED_OFF' | 'LED_ORANGE' | 'LED_RED_BLINK' | 'LED_GREEN';
  label: string;
  blinking: boolean;
  colorHex: string;
}

/**
 * Exact 1:1 port of choose_pattern() from rockbox/patches/0001
 * (firmware/target/hosted/hiby/tempotecv1/led-tempotecv1.c).
 *
 * Playing wins over charging: the point of the LED is "music on".
 * When LED indicators is off, the LED still reports charging.
 * Stopped turns it off to save battery unless the charger is in.
 */
export function chooseSgm31324LedPattern(
  charging: boolean,
  play: V1PlayState,
  indicators: boolean
): Sgm31324LedState {
  if (indicators && play === 'playing') {
    return {
      patternCode: 8,
      patternName: 'LED_GREEN',
      label: 'Green (Playing)',
      blinking: false,
      colorHex: '#16A34A',
    };
  }
  if (charging) {
    return {
      patternCode: 6,
      patternName: 'LED_RED_BLINK',
      label: 'Red blink (Charging)',
      blinking: true,
      colorHex: '#DC2626',
    };
  }
  if (indicators && play === 'paused') {
    return {
      patternCode: 4,
      patternName: 'LED_ORANGE',
      label: 'Orange (Paused)',
      blinking: false,
      colorHex: '#EA580C',
    };
  }
  return {
    patternCode: 0,
    patternName: 'LED_OFF',
    label: indicators ? 'Off (Stopped)' : 'Off (Indicators disabled)',
    blinking: false,
    colorHex: '#2C313A',
  };
}

export type PowerHoldPhase = 'PH_IDLE' | 'PH_HELD' | 'PH_PULSE' | 'PH_DARK' | 'PH_DONE' | 'PH_COMBO';
export type PowerHoldEvent = 'POWER_HOLD_NONE' | 'POWER_HOLD_SCREEN_OFF' | 'POWER_HOLD_POWER_OFF';

export interface PowerHoldState {
  phase: PowerHoldPhase;
  downTick: number;
  event: PowerHoldEvent;
}

export const POWER_HOLD_BUTTON = 0x01;
export const POWER_HOLD_KEYS = 0x3e; // The other 5 physical keys
export const POWER_HOLD_OFF_TICKS = 100; // 1 s at HZ = 100
export const POWER_HOLD_POWEROFF_TICKS = 300; // 3 s at HZ = 100

export function createPowerHoldState(): PowerHoldState {
  return {
    phase: 'PH_IDLE',
    downTick: 0,
    event: 'POWER_HOLD_NONE',
  };
}

/**
 * Exact 1:1 port of power_hold_filter() from rockbox/patches/0002
 * (firmware/target/hosted/hiby/tempotecv1/power-hold.c).
 */
export function powerHoldFilter(
  ph: PowerHoldState,
  buttons: number,
  tick: number
): { nextState: PowerHoldState; reportedButtons: number } {
  const power = (buttons & POWER_HOLD_BUTTON) !== 0;
  const others = buttons & ~POWER_HOLD_BUTTON;
  const held = (tick - ph.downTick) >>> 0;
  const next: PowerHoldState = { ...ph, event: 'POWER_HOLD_NONE' };

  switch (ph.phase) {
    case 'PH_PULSE':
      next.phase = 'PH_IDLE';
      return { nextState: next, reportedButtons: others };

    case 'PH_HELD':
      if (!power) {
        next.phase = 'PH_PULSE';
        return { nextState: next, reportedButtons: others | POWER_HOLD_BUTTON };
      }
      if ((others & POWER_HOLD_KEYS) !== 0) {
        next.phase = 'PH_COMBO';
        return { nextState: next, reportedButtons: buttons };
      }
      if (held >= POWER_HOLD_OFF_TICKS) {
        next.phase = 'PH_DARK';
        next.event = 'POWER_HOLD_SCREEN_OFF';
      }
      return { nextState: next, reportedButtons: others };

    case 'PH_DARK':
      if (!power) {
        next.phase = 'PH_IDLE';
      } else if (held >= POWER_HOLD_POWEROFF_TICKS) {
        next.phase = 'PH_DONE';
        next.event = 'POWER_HOLD_POWER_OFF';
      }
      return { nextState: next, reportedButtons: others };

    case 'PH_DONE':
      if (!power) next.phase = 'PH_IDLE';
      return { nextState: next, reportedButtons: others };

    case 'PH_COMBO':
      if (!power) next.phase = 'PH_IDLE';
      return { nextState: next, reportedButtons: buttons };

    default:
      if (!power) return { nextState: next, reportedButtons: buttons };
      if ((others & POWER_HOLD_KEYS) !== 0) {
        next.phase = 'PH_COMBO';
        return { nextState: next, reportedButtons: buttons };
      }
      next.phase = 'PH_HELD';
      next.downTick = tick >>> 0;
      return { nextState: next, reportedButtons: others };
  }
}

