import CoreGraphics
import CoreText
import Foundation
import ImageIO

/// The V1's Paper colours (player/src/ui_theme.h), as 0xRRGGBB.
public enum Ink {
    static let paper: UInt32 = 0xF0F0E8, well: UInt32 = 0xE8E4D8, grid: UInt32 = 0xD8D4C8, hair: UInt32 = 0xC8C4B8
    static let border: UInt32 = 0x787060, ink: UInt32 = 0x181410, muted: UInt32 = 0x484438, dim: UInt32 = 0x686050
    static let red: UInt32 = 0xD03818, onInk: UInt32 = 0xF0F0E8, onSoft: UInt32 = 0xD0CCC0, onRed: UInt32 = 0xF8A080
    static let night: UInt32 = 0x302A22               /* a thing hardly seen on ink */
}

/// A picture of big square pixels, drawn with rectangles only, as on the V1.
public struct Pixels {
    public let w: Int, h: Int
    public private(set) var px: [UInt32]

    public init(_ w: Int, _ h: Int, _ c: UInt32) {
        self.w = max(1, w)
        self.h = max(1, h)
        px = Array(repeating: c, count: self.w * self.h)
    }

    public mutating func rect(_ x: Int, _ y: Int, _ rw: Int, _ rh: Int, _ c: UInt32) {
        let x0 = max(0, x), x1 = min(w, x + rw), y0 = max(0, y), y1 = min(h, y + rh)
        guard x0 < x1, y0 < y1 else { return }
        for r in y0..<y1 {
            for k in x0..<x1 { px[r * w + k] = c }
        }
    }

    public mutating func outline(_ x: Int, _ y: Int, _ rw: Int, _ rh: Int, _ c: UInt32, _ t: Int = 1) {
        rect(x, y, rw, t, c)
        rect(x, y + rh - t, rw, t, c)
        rect(x, y, t, rh, c)
        rect(x + rw - t, y, t, rh, c)
    }

    /// Every other pixel: the grey of a printed page.
    mutating func shade(_ x: Int, _ y: Int, _ rw: Int, _ rh: Int, _ c: UInt32, every n: Int = 2) {
        for r in max(0, y)..<max(max(0, y), min(h, y + rh)) {
            for k in max(0, x)..<max(max(0, x), min(w, x + rw)) where (k + r) % n == 0 && (n == 2 || (k - r) % n == 0) { px[r * w + k] = c }
        }
    }

    mutating func line(_ x0: Int, _ y0: Int, _ x1: Int, _ y1: Int, _ c: UInt32, dash: Int = 0) {
        let n = max(abs(x1 - x0), abs(y1 - y0), 1)
        for i in 0...n where dash == 0 || i % (dash * 2) < dash {
            rect(x0 + Int((Double((x1 - x0) * i) / Double(n)).rounded()), y0 + Int((Double((y1 - y0) * i) / Double(n)).rounded()), 1, 1, c)
        }
    }

    public var image: CGImage? {
        var b = [UInt8](repeating: 255, count: w * h * 4)
        for (i, c) in px.enumerated() {
            b[i * 4] = UInt8(c >> 16 & 255)
            b[i * 4 + 1] = UInt8(c >> 8 & 255)
            b[i * 4 + 2] = UInt8(c & 255)
        }
        guard let p = CGDataProvider(data: Data(b) as CFData), let s = CGColorSpace(name: CGColorSpace.sRGB) else { return nil }
        return CGImage(width: w, height: h, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: w * 4, space: s,
                       bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipLast.rawValue), provider: p,
                       decode: nil, shouldInterpolate: false, intent: .defaultIntent)
    }

    /// Each pixel `scale` wide, as the screen shows it.
    public func writePNG(_ to: URL, scale: Int) throws {
        guard let i = image, let s = i.colorSpace,
              let c = CGContext(data: nil, width: w * scale, height: h * scale, bitsPerComponent: 8, bytesPerRow: 0, space: s,
                                bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue) else { throw CocoaError(.fileWriteUnknown) }
        c.interpolationQuality = .none
        c.draw(i, in: CGRect(x: 0, y: 0, width: w * scale, height: h * scale))
        guard let big = c.makeImage(), let d = CGImageDestinationCreateWithURL(to as CFURL, "public.png" as CFString, 1, nil)
        else { throw CocoaError(.fileWriteUnknown) }
        CGImageDestinationAddImage(d, big, nil)
        guard CGImageDestinationFinalize(d) else { throw CocoaError(.fileWriteUnknown) }
    }
}

/// The player's own letters.
public final class Font {
    struct Glyph { let adv: Int, x: Int, y: Int, w: Int, h: Int, rows: [UInt8] }
    let cap: Int
    private var glyphs: [UInt32: Glyph] = [:]
    private let lock = NSLock()

    static let big = Font(FontData.g11, cap: 11), bold = Font(FontData.g11b, cap: 11)
    static let small = Font(FontData.g9, cap: 9), tiny = Font(FontData.g7, cap: 7)

    private init(_ base64: String, cap: Int) {
        self.cap = cap
        let d = [UInt8](Data(base64Encoded: base64)!)
        let n = Int(d[2]) | Int(d[3]) << 8
        var at = 4 + n * 7
        for i in 0..<n {
            let o = 4 + i * 7
            func s(_ k: Int) -> Int { Int(Int8(bitPattern: d[o + k])) }
            let size = (s(5) + 7) / 8 * s(6)
            glyphs[UInt32(d[o]) | UInt32(d[o + 1]) << 8] = Glyph(adv: s(2), x: s(3), y: s(4), w: s(5), h: s(6), rows: Array(d[at..<at + size]))
            at += size
        }
    }

    /// A letter Galmuri's Latin part lacks comes from the system, made of the same pixels.
    private func glyph(_ u: Unicode.Scalar) -> Glyph {
        lock.lock()
        defer { lock.unlock() }
        if let g = glyphs[u.value] { return g }
        let side = cap + 5
        var rows = [UInt8](repeating: 0, count: side * 4), adv = cap + 1
        var gray = [UInt8](repeating: 0, count: side * 32)
        let f = CTFontCreateWithName("PingFang SC" as CFString, CGFloat(cap + 1), nil)
        let a = NSAttributedString(string: String(u), attributes: [
            NSAttributedString.Key(kCTFontAttributeName as String): f,
            NSAttributedString.Key(kCTForegroundColorAttributeName as String): CGColor(gray: 1, alpha: 1)])
        let l = CTLineCreateWithAttributedString(a)
        adv = min(30, max(1, Int(CTLineGetTypographicBounds(l, nil, nil, nil).rounded(.up))))
        gray.withUnsafeMutableBytes { b in
            guard let c = CGContext(data: b.baseAddress, width: 32, height: side, bitsPerComponent: 8, bytesPerRow: 32,
                                    space: CGColorSpaceCreateDeviceGray(), bitmapInfo: CGImageAlphaInfo.none.rawValue) else { return }
            c.setShouldAntialias(false)
            c.textPosition = CGPoint(x: 0, y: 3)
            CTLineDraw(l, c)
        }
        for r in 0..<side {
            for k in 0..<32 where gray[r * 32 + k] > 100 { rows[r * 4 + k / 8] |= 0x80 >> UInt8(k % 8) }
        }
        let g = Glyph(adv: adv, x: 0, y: -(side - 3), w: 32, h: side, rows: rows)
        glyphs[u.value] = g
        return g
    }

    func width(_ s: String, _ scale: Int = 1) -> Int {
        s.precomposedStringWithCanonicalMapping.unicodeScalars.reduce(0) { $0 + glyph($1).adv } * scale - (s.isEmpty ? 0 : scale)
    }

    /// `s`, with "…" when it is wider than `most`.
    func fit(_ s: String, _ most: Int, _ scale: Int = 1) -> String {
        if width(s, scale) <= most { return s }
        var t = s
        while !t.isEmpty, width(t + "…", scale) > most { t.removeLast() }
        return t.trimmingCharacters(in: .whitespaces) + "…"
    }

    /// `y` is the top of the capitals.
    func draw(_ p: inout Pixels, _ x: Int, _ y: Int, _ s: String, _ c: UInt32, _ scale: Int = 1) {
        var at = x
        for u in s.precomposedStringWithCanonicalMapping.unicodeScalars {
            let g = glyph(u), stride = (g.w + 7) / 8
            for r in 0..<g.h {
                for k in 0..<g.w where g.rows[r * stride + k / 8] & (0x80 >> UInt8(k % 8)) != 0 {
                    p.rect(at + (g.x + k) * scale, y + (cap + g.y + r) * scale, scale, scale, c)
                }
            }
            at += g.adv * scale
        }
    }
}

public enum Side { case left, middle, right }

extension Pixels {
    /// Text by its left edge, its middle or its right edge, cut at `most`.
    @discardableResult
    mutating func text(_ f: Font, _ x: Int, _ y: Int, _ s: String, _ c: UInt32, scale: Int = 1, side: Side = .left, most: Int = .max) -> Int {
        let t = most == .max ? s : f.fit(s, most, scale), tw = f.width(t, scale)
        f.draw(&self, side == .left ? x : side == .right ? x - tw : x - tw / 2, y, t, c, scale)
        return tw
    }

    /// As `ui_tag`: words in a block of ink, and the red bar after it.
    @discardableResult
    mutating func tag(_ x: Int, _ y: Int, _ s: String, ground: UInt32 = Ink.ink, letters: UInt32 = Ink.onInk, scale: Int = 1, bar: Bool = true) -> Int {
        let tw = Font.bold.width(s, scale) + 12 * scale, th = 19 * scale
        rect(x, y, tw, th, ground)
        text(Font.bold, x + 6 * scale, y + 4 * scale, s, letters, scale: scale)
        if bar { rect(x + tw + 3 * scale, y, 3 * scale, th, Ink.red) }
        return tw + (bar ? 6 * scale : 0)
    }

    /// The Profiler's creatures (prof_creature in player/src/prof_ui.c), one for each name.
    mutating func creature(_ x: Int, _ y: Int, _ seed: UInt32, scale: Int, _ c: UInt32, asleep: Bool = false) {
        for (r, row) in Creature.rows(seed, asleep: asleep).enumerated() {
            for k in 0..<Creature.w where row >> UInt16(Creature.w - 1 - k) & 1 == 1 {
                rect(x + k * scale, y + r * scale, scale, scale, c)
            }
        }
    }
}

public enum Creature {
    static let w = 9, h = 8
    private static let ears: [[UInt8]] = [[0x08, 0x04], [0x04, 0x04], [0x0c, 0x0e], [0x10, 0x08], [0x00, 0x07], [0x01, 0x01], [0x18, 0x0c], [0x05, 0x07]]
    private static let body: [[UInt8]] = [
        [0x07, 0x0f, 0x1f, 0x0f], [0x0f, 0x0f, 0x0f, 0x0f], [0x0f, 0x1f, 0x1f, 0x1f], [0x07, 0x0f, 0x0f, 0x07],
        [0x07, 0x1f, 0x17, 0x07], [0x0f, 0x0f, 0x1f, 0x17], [0x07, 0x0f, 0x1f, 0x1f], [0x0f, 0x1f, 0x0f, 0x07]]
    private static let legs: [[UInt8]] = [[0x04, 0x08], [0x0a, 0x10], [0x08, 0x0c], [0x0d, 0x09], [0x15, 0x00], [0x06, 0x0c]]

    static func seed(_ name: String) -> UInt32 {
        var h: UInt32 = 2166136261
        for b in name.utf8 { h = (h ^ UInt32(b)) &* 16777619 }
        return h ^ h >> 15
    }

    static func rows(_ s: UInt32, asleep: Bool) -> [UInt16] {
        var half = ears[Int(s & 7)] + body[Int(s >> 3 & 7)] + legs[Int((s >> 6) % 6)]
        half[asleep ? 4 : 3] &= ~0x04
        return half.map { b in
            var r = UInt16(b) << 4
            for k in 1..<5 { r |= UInt16(b >> UInt8(k) & 1) << UInt16(4 - k) }
            return r
        }
    }
}
