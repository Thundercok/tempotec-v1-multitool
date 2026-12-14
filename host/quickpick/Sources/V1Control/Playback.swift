import Foundation

/// The position between two `status` answers. The player reports where it
/// was when it answered; while it plays, the position moves on with the
/// clock. A seek the app just sent is held for a moment, so the bar does not
/// jump back to an answer that was written before the seek landed.
public struct PlaybackClock: Equatable, Sendable {
    public private(set) var anchorMs = 0
    public private(set) var anchorAt: TimeInterval = 0
    public private(set) var lengthMs = 0
    public private(set) var playing = false
    private var holdUntil: TimeInterval = 0

    public init() {}

    /// A fresh answer, received at `now` (seconds, any monotonic origin).
    public mutating func update(with state: DeviceState, at now: TimeInterval) {
        lengthMs = state.lengthMs
        playing = state.playback == .playing
        if now < holdUntil { return }
        anchorMs = state.playback == .stopped ? 0 : state.positionMs
        anchorAt = now
    }

    /// The app sent `seek`; show `ms` until an answer can know about it.
    public mutating func seeked(to ms: Int, at now: TimeInterval, hold: TimeInterval = 1.5) {
        anchorMs = max(0, ms)
        anchorAt = now
        holdUntil = now + hold
    }

    /// Estimated position at `now`, within 0...lengthMs when the length is known.
    public func position(at now: TimeInterval) -> Int {
        var ms = anchorMs
        if playing {
            ms += Int(max(0, now - anchorAt) * 1000)
        }
        if lengthMs > 0 { ms = min(ms, lengthMs) }
        return max(0, ms)
    }

    /// 0...1 of the track, 0 when the length is unknown.
    public func fraction(at now: TimeInterval) -> Double {
        lengthMs > 0 ? Double(position(at: now)) / Double(lengthMs) : 0
    }
}

public enum TimeText {
    /// "0:07", "3:25", "1:02:09". Negative values count as 0.
    public static func clock(ms: Int) -> String {
        let total = max(0, ms) / 1000
        let h = total / 3600, m = (total / 60) % 60, s = total % 60
        return h > 0 ? String(format: "%d:%02d:%02d", h, m, s) : String(format: "%d:%02d", m, s)
    }

    /// "-2:31": time left.
    public static func remaining(positionMs: Int, lengthMs: Int) -> String {
        "-" + clock(ms: max(0, lengthMs - positionMs))
    }
}
