import Foundation

/// The colour the player window takes from a cover: an average of a small
/// RGBA thumbnail, weighted toward saturated pixels so a grey border or a
/// white background does not wash it out, then held in a range that reads
/// well behind white text.
public enum ArtTint {
    public struct HSB: Equatable, Sendable {
        public var hue, saturation, brightness: Double
    }

    /// `rgba`: 8-bit RGBA pixels, any count (a multiple of 4). nil when empty.
    public static func pick(rgba: [UInt8]) -> HSB? {
        var r = 0.0, g = 0.0, b = 0.0, total = 0.0
        var i = 0
        while i + 3 < rgba.count {
            let pr = Double(rgba[i]) / 255, pg = Double(rgba[i + 1]) / 255, pb = Double(rgba[i + 2]) / 255
            let a = Double(rgba[i + 3]) / 255
            let hi = max(pr, pg, pb), lo = min(pr, pg, pb)
            let sat = hi > 0 ? (hi - lo) / hi : 0
            let w = a * (0.15 + sat * sat * 3)
            r += pr * w; g += pg * w; b += pb * w; total += w
            i += 4
        }
        guard total > 0 else { return nil }
        var hsb = hsbOf(r: r / total, g: g / total, b: b / total)
        hsb.saturation = min(max(hsb.saturation, 0.30), 0.85)
        hsb.brightness = min(max(hsb.brightness, 0.40), 0.75)
        return hsb
    }

    static func hsbOf(r: Double, g: Double, b: Double) -> HSB {
        let hi = max(r, g, b), lo = min(r, g, b), d = hi - lo
        var h = 0.0
        if d > 0 {
            if hi == r { h = ((g - b) / d).truncatingRemainder(dividingBy: 6) }
            else if hi == g { h = (b - r) / d + 2 }
            else { h = (r - g) / d + 4 }
            h /= 6
            if h < 0 { h += 1 }
        }
        return HSB(hue: h, saturation: hi > 0 ? d / hi : 0, brightness: hi)
    }
}
