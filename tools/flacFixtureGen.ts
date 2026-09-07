import { promises as fs } from 'node:fs';
import path from 'node:path';

function crc8Flac(buf: Uint8Array, len: number): number {
  let crc = 0;
  for (let i = 0; i < len; i++) {
    crc ^= buf[i];
    for (let b = 0; b < 8; b++) {
      crc = (crc & 0x80) ? ((crc << 1) ^ 0x07) & 0xff : (crc << 1) & 0xff;
    }
  }
  return crc;
}

function crc16Flac(buf: Uint8Array, len: number): number {
  let crc = 0;
  for (let i = 0; i < len; i++) {
    crc ^= buf[i] << 8;
    for (let b = 0; b < 8; b++) {
      crc = (crc & 0x8000) ? ((crc << 1) ^ 0x8005) & 0xffff : (crc << 1) & 0xffff;
    }
  }
  return crc;
}

function encodeUtf8Num(n: number): number[] {
  if (n < 0x80) return [n];
  if (n < 0x800) return [0xc0 | (n >> 6), 0x80 | (n & 0x3f)];
  return [0xe0 | (n >> 12), 0x80 | ((n >> 6) & 0x3f), 0x80 | (n & 0x3f)];
}

export interface FlacTrackSpec {
  relPath: string;
  durationSec: number;
  title: string;
  artist: string;
  album: string;
  track?: number;
  disc?: number;
  rgTrack?: string;
  rgAlbum?: string;
  lrc?: string;
}

/**
 * Generates a 100% valid 44.1kHz 16-bit stereo FLAC file with VORBIS_COMMENT tags
 * and constant-subframe audio blocks so dr_flac.h and player/src/tags.c decode it natively.
 */
export function generateValidFlacBuffer(spec: FlacTrackSpec): Buffer {
  const sampleRate = 44100;
  const blockSize = 4096;
  const numFrames = Math.max(1, Math.round((spec.durationSec * sampleRate) / blockSize));
  const totalSamples = numFrames * blockSize;

  // 1. fLaC magic
  const magic = Buffer.from('fLaC', 'ascii');

  // 2. STREAMINFO block (not last = 0x00, len = 34)
  const streamInfo = Buffer.alloc(4 + 34);
  streamInfo[0] = 0x00;
  streamInfo[1] = 0x00;
  streamInfo[2] = 0x00;
  streamInfo[3] = 34;
  streamInfo.writeUInt16BE(blockSize, 4);
  streamInfo.writeUInt16BE(blockSize, 6);
  // min/max frame size = 0 (bytes 8..13)
  // Pack 20-bit sampleRate | 3-bit (ch-1=1) | 5-bit (bps-1=15) | 36-bit totalSamples
  const top32 =
    ((sampleRate & 0xfffff) << 12) |
    (1 << 9) |
    (15 << 4) |
    Math.floor(totalSamples / 0x100000000);
  streamInfo.writeUInt32BE(top32 >>> 0, 14);
  streamInfo.writeUInt32BE(totalSamples >>> 0, 18);

  // 3. VORBIS_COMMENT block (last = 0x84)
  const comments: string[] = [
    `TITLE=${spec.title}`,
    `ARTIST=${spec.artist}`,
    `ALBUM=${spec.album}`,
  ];
  if (spec.track != null) comments.push(`TRACKNUMBER=${spec.track}`);
  if (spec.disc != null) comments.push(`DISCNUMBER=${spec.disc}`);
  if (spec.rgTrack) comments.push(`REPLAYGAIN_TRACK_GAIN=${spec.rgTrack}`);
  if (spec.rgAlbum) comments.push(`REPLAYGAIN_ALBUM_GAIN=${spec.rgAlbum}`);

  const vendorBuf = Buffer.from('tempotec-v1-sim', 'utf8');
  const commentBufs = comments.map((c) => Buffer.from(c, 'utf8'));
  const vcBodyLen =
    4 + vendorBuf.length + 4 + commentBufs.reduce((sum, b) => sum + 4 + b.length, 0);

  const vcBlock = Buffer.alloc(4 + vcBodyLen);
  vcBlock[0] = 0x84; // last metadata block + type 4 (VORBIS_COMMENT)
  vcBlock[1] = (vcBodyLen >> 16) & 0xff;
  vcBlock[2] = (vcBodyLen >> 8) & 0xff;
  vcBlock[3] = vcBodyLen & 0xff;

  let off = 4;
  vcBlock.writeUInt32LE(vendorBuf.length, off);
  off += 4;
  vendorBuf.copy(vcBlock, off);
  off += vendorBuf.length;
  vcBlock.writeUInt32LE(commentBufs.length, off);
  off += 4;
  for (const cb of commentBufs) {
    vcBlock.writeUInt32LE(cb.length, off);
    off += 4;
    cb.copy(vcBlock, off);
    off += cb.length;
  }

  // 4. FLAC constant-subframe audio frames
  const frameChunks: Buffer[] = [];
  for (let i = 0; i < numFrames; i++) {
    const numBytes = encodeUtf8Num(i);
    const hdrLen = 4 + numBytes.length;
    // Header + CRC8 + 2*(1B constant subframe hdr + 2B sample) + CRC16
    const frame = Buffer.alloc(hdrLen + 1 + 6 + 2);
    frame[0] = 0xff;
    frame[1] = 0xf8; // sync + fixed blocksize
    frame[2] = 0xc9; // 4096 samples + 44.1 kHz
    frame[3] = 0x18; // stereo independent + 16-bit
    for (let k = 0; k < numBytes.length; k++) {
      frame[4 + k] = numBytes[k];
    }
    frame[hdrLen] = crc8Flac(frame, hdrLen);
    // Left + Right constant subframes (6 zero bytes already initialized)
    const crc16 = crc16Flac(frame, hdrLen + 1 + 6);
    frame.writeUInt16BE(crc16, hdrLen + 1 + 6);
    frameChunks.push(frame);
  }

  return Buffer.concat([magic, streamInfo, vcBlock, ...frameChunks]);
}

export const SIM_CARD_TRACKS: FlacTrackSpec[] = [
  {
    relPath: 'Sơn Tùng M-TP/01 Nơi Này Có Anh.flac',
    durationSec: 260,
    title: 'Nơi Này Có Anh',
    artist: 'Sơn Tùng M-TP',
    album: 'm-tp M-TP',
    track: 1,
    disc: 1,
    rgTrack: '-6.54 dB',
    rgAlbum: '-7.20 dB',
    lrc: [
      '[00:00.00]Em là ai từ đâu bước đến nơi đây dịu dàng pha sắc nắng',
      '[00:05.50]Em là ai tựa như ánh nắng ban mai ngọt ngào trong sương sớm',
      '[00:11.00]Cầm tay anh dựa vai anh kề bên anh nơi này có anh',
      '[00:17.50]Gió mang câu tình ca ngàn ánh sao vụt qua nhẹ ôm lấy em',
      '[00:24.00]Cầm tay anh dựa vai anh kề bên anh nơi này có anh',
      '[00:31.00]Khép đôi mi thật lâu nguyện mãi bên cạnh nhau yêu say đắm như ngày đầu',
      '[00:39.00]Mùa xuân đến bình yên cho anh những giấc mơ',
      '[00:46.00]Hạ lưu giữ ngày mưa ngọt ngào nên thơ',
      '',
    ].join('\n'),
  },
  {
    relPath: 'Sơn Tùng M-TP/02 Chạy Ngay Đi.flac',
    durationSec: 248,
    title: 'Chạy Ngay Đi',
    artist: 'Sơn Tùng M-TP',
    album: 'm-tp M-TP',
    track: 2,
    disc: 1,
    rgTrack: '-7.10 dB',
    rgAlbum: '-7.20 dB',
  },
  {
    relPath: 'YOASOBI/01 夜に駆ける.flac',
    durationSec: 261,
    title: '夜に駆ける (Racing Into The Night)',
    artist: 'YOASOBI',
    album: 'THE BOOK',
    track: 1,
    disc: 1,
    rgTrack: '-8.30 dB',
    lrc: [
      '[00:00.00]沈むように溶けてゆくように',
      '[00:05.00]二人だけの空が広がる夜に',
      '[00:10.50]「さよなら」だけだった',
      '[00:15.00]その一言で全てが分かった',
      '[00:21.00]日が沈み出した空と君の姿',
      '[00:27.50]フェンス越しに重なっていた',
      '[00:34.00]初めて会った日から僕の心の全てを奪った',
      '[00:42.00]騒がしい日々に笑えない君に 思い付く限り眩しい明日を',
      '',
    ].join('\n'),
  },
  {
    relPath: 'YOASOBI/02 アイドル.flac',
    durationSec: 213,
    title: 'アイドル (Idol)',
    artist: 'YOASOBI',
    album: 'THE BOOK 3',
    track: 2,
    disc: 1,
    rgTrack: '-9.15 dB',
  },
  {
    relPath: 'NewJeans/01 Ditto.flac',
    durationSec: 185,
    title: 'Ditto',
    artist: 'NewJeans',
    album: 'OMG',
    track: 1,
    disc: 1,
    rgTrack: '-5.80 dB',
  },
  {
    relPath: 'Persona 3 Reload OST/01 Color Your Night.flac',
    durationSec: 227,
    title: 'Color Your Night',
    artist: 'Lotus Juice & Azumi Takahashi',
    album: 'Persona 3 Reload OST',
    track: 1,
    disc: 1,
    rgTrack: '-4.25 dB',
    lrc: [
      '[00:00.00]The evening breeze drifts across the quiet bay',
      '[00:04.50]Neon reflections paint the cobalt avenue',
      '[00:09.00]Color your night with every chord we play',
      '[00:14.00]Midnight resonance through dual CS43131',
      '[00:20.00]Slow down the tempo, trace the horn refrain',
      '[00:28.00]Drop A-B markers where the brass comes in',
      '[00:36.00]Starlight and vinyl hum before the Dark Hour',
      '[00:45.00]Fade into silence as the city sleeps',
      '',
    ].join('\n'),
  },
  {
    relPath: 'Persona 3 Reload OST/02 It\'s Going Down Now.flac',
    durationSec: 189,
    title: 'It\'s Going Down Now',
    artist: 'Lotus Juice feat. Azumi Takahashi',
    album: 'Persona 3 Reload OST',
    track: 2,
    disc: 1,
    rgTrack: '-6.00 dB',
  },
  {
    relPath: 'Persona 3 Reload OST/03 Full Moon Full Life.flac',
    durationSec: 274,
    title: 'Full Moon Full Life',
    artist: 'Azumi Takahashi & Lotus Juice',
    album: 'Persona 3 Reload OST',
    track: 3,
    disc: 1,
    rgTrack: '-5.50 dB',
  },
];

export async function ensureSimCardPopulated(cardDir: string): Promise<void> {
  await fs.mkdir(cardDir, { recursive: true });
  for (const track of SIM_CARD_TRACKS) {
    const full = path.join(cardDir, track.relPath);
    try {
      await fs.access(full);
    } catch {
      await fs.mkdir(path.dirname(full), { recursive: true });
      const buf = generateValidFlacBuffer(track);
      await fs.writeFile(full, buf);
    }
    if (track.lrc) {
      const lrcPath = full.replace(/\.flac$/i, '.lrc');
      try {
        await fs.access(lrcPath);
      } catch {
        await fs.writeFile(lrcPath, track.lrc, 'utf8');
      }
    }
  }
}
