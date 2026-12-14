import Foundation

/// One command line for `player --ctl` (player/src/remote.h). Only the
/// grammar the player accepts can be built, so nothing else ever reaches the
/// V1's shell.
public struct CtlCommand: Equatable, Hashable, Sendable, CustomStringConvertible {
    public let words: [String]

    private init(_ words: [String]) { self.words = words }

    public var description: String { words.joined(separator: " ") }

    public static let toggle = CtlCommand(["toggle"])
    public static let play = CtlCommand(["play"])
    public static let pause = CtlCommand(["pause"])
    public static let next = CtlCommand(["next"])
    public static let prev = CtlCommand(["prev"])
    public static let volumeUp = CtlCommand(["vol", "+"])
    public static let volumeDown = CtlCommand(["vol", "-"])
    public static let eqOff = CtlCommand(["eq", "off"])
    public static let screenOn = CtlCommand(["screen", "on"])
    public static let screenOff = CtlCommand(["screen", "off"])
    public static let screenToggle = CtlCommand(["screen", "toggle"])
    public static let showNowPlaying = CtlCommand(["now"])
    public static let status = CtlCommand(["status"])
    /// Writes the track's cover to /tmp/v1ctl.art on the V1.
    public static let art = CtlCommand(["art"])

    /// Seconds into the loaded file, 0...9999 (the player's 4-digit limit).
    public static func seek(seconds: Int) -> CtlCommand? {
        (0...9999).contains(seconds) ? CtlCommand(["seek", String(seconds)]) : nil
    }

    /// 0...9999, the player's own limit.
    public static func volume(_ v: Int) -> CtlCommand? {
        (0...9999).contains(v) ? CtlCommand(["vol", String(v)]) : nil
    }

    public static func eq(profile index: Int) -> CtlCommand? {
        (0...9999).contains(index) ? CtlCommand(["eq", String(index)]) : nil
    }

    public static func crossfeed(_ level: Crossfeed) -> CtlCommand { CtlCommand(["xf", level.wire]) }
    public static func replayGain(_ mode: ReplayGain) -> CtlCommand { CtlCommand(["rg", mode.wire]) }

    /// Parses a typed line with the player's grammar (for a "send raw" box or
    /// config files). Returns nil for anything the player would refuse to parse.
    public init?(parsing line: String) {
        let w = line.split(separator: " ", omittingEmptySubsequences: true).map(String.init)
        guard let first = w.first, w.count <= 2 else { return nil }
        let arg = w.count == 2 ? w[1] : nil
        func num(_ s: String?) -> Int? {
            guard let s, (1...4).contains(s.count), s.allSatisfy({ $0.isASCII && $0.isNumber }) else { return nil }
            return Int(s)
        }
        switch (first, arg) {
        case ("toggle", nil), ("play", nil), ("pause", nil), ("next", nil), ("prev", nil),
             ("now", nil), ("status", nil), ("art", nil):
            self.init([first])
        case ("vol", "+"), ("vol", "-"), ("eq", "off"), ("screen", "on"), ("screen", "off"),
             ("screen", "toggle"):
            self.init(w)
        case ("vol", let a?), ("eq", let a?), ("seek", let a?):
            guard num(a) != nil else { return nil }
            self.init(w)
        case ("xf", let a?):
            guard Crossfeed(wire: a) != nil || (num(a).map { (0...3).contains($0) } ?? false) else { return nil }
            self.init(w)
        case ("rg", let a?):
            guard ReplayGain(wire: a) != nil else { return nil }
            self.init(w)
        default:
            return nil
        }
    }
}

public enum Crossfeed: Int, CaseIterable, Sendable {
    case off = 0, low, medium, high
    public var wire: String { ["off", "low", "medium", "high"][rawValue] }
    public var title: String { ["Off", "Low", "Medium", "High"][rawValue] }
    public init?(wire: String) {
        guard let i = ["off", "low", "medium", "high"].firstIndex(of: wire) else { return nil }
        self.init(rawValue: i)
    }
}

public enum ReplayGain: Int, CaseIterable, Sendable {
    case off = 0, track, album
    public var wire: String { ["off", "track", "album"][rawValue] }
    public var title: String { ["Off", "Track", "Album"][rawValue] }
    public init?(wire: String) {
        guard let i = ["off", "track", "album"].firstIndex(of: wire) else { return nil }
        self.init(rawValue: i)
    }
}

/// The state file the player writes after each command (remote.c,
/// rc_format_state): `key=value` lines.
public struct DeviceState: Equatable, Sendable {
    public enum Playback: String, Sendable { case playing, paused, stopped }

    public var playback: Playback = .stopped
    public var volume: Int = 0
    public var volumeMax: Int = 0
    public var track: String = ""
    public var eqOn = false
    public var eqName = ""
    public var crossfeed: Crossfeed = .off
    public var replayGain: ReplayGain = .off
    public var screenOn = true
    public var usb = "off"
    /// Profiles on the card; `eqProfiles` holds at most the first 32.
    public var eqCount = 0
    public var eqProfiles: [String] = []
    /// Into the loaded file; 0 when stopped. `lengthMs` 0: unknown.
    public var positionMs = 0
    public var lengthMs = 0
    public var sampleRate = 0
    /// Tags of the loaded track, "" when untagged.
    public var title = ""
    public var artist = ""
    public var album = ""
    /// "FLAC" | "MP3" | "".
    public var codec = ""
    /// A CUE track: position and length still count the whole file.
    public var isCue = false
    /// Tracks waiting in the play queue.
    public var queueCount = 0

    public init() {}

    /// The tag title, else the file name.
    public var displayTitle: String { title.isEmpty ? trackTitle : title }

    /// "FLAC · 96 kHz", "MP3 · 44.1 kHz", "" when nothing is loaded.
    public var formatLabel: String {
        var parts: [String] = []
        if !codec.isEmpty { parts.append(codec) }
        if sampleRate > 0 {
            let k = Double(sampleRate) / 1000
            parts.append(k == k.rounded() ? "\(Int(k)) kHz" : String(format: "%.1f kHz", k))
        }
        return parts.joined(separator: " · ")
    }

    public var trackTitle: String {
        guard !track.isEmpty else { return "" }
        let base = (track as NSString).lastPathComponent
        let ext = (base as NSString).pathExtension
        return ext.isEmpty ? base : String(base.dropLast(ext.count + 1))
    }

    public init(parsing text: String) {
        var kv: [String: String] = [:]
        for line in text.split(separator: "\n", omittingEmptySubsequences: true) {
            guard let eq = line.firstIndex(of: "=") else { continue }
            kv[String(line[..<eq])] = String(line[line.index(after: eq)...])
        }
        self.init()
        playback = kv["state"].flatMap(Playback.init(rawValue:)) ?? .stopped
        volume = kv["vol"].flatMap(Int.init) ?? 0
        volumeMax = kv["vol_max"].flatMap(Int.init) ?? 0
        track = kv["track"] ?? ""
        eqOn = kv["eq_on"] == "1"
        eqName = kv["eq_name"] ?? ""
        crossfeed = kv["xf"].flatMap(Int.init).flatMap(Crossfeed.init(rawValue:)) ?? .off
        replayGain = kv["rg"].flatMap(Int.init).flatMap(ReplayGain.init(rawValue:)) ?? .off
        screenOn = kv["screen"] != "0"
        usb = kv["usb"] ?? "off"
        eqCount = kv["eq.count"].flatMap(Int.init) ?? 0
        var list: [String] = []
        while let name = kv["eq.\(list.count)"], list.count < 32 { list.append(name) }
        eqProfiles = list
        positionMs = max(0, kv["pos_ms"].flatMap(Int.init) ?? 0)
        lengthMs = max(0, kv["len_ms"].flatMap(Int.init) ?? 0)
        sampleRate = max(0, kv["rate"].flatMap(Int.init) ?? 0)
        title = kv["title"] ?? ""
        artist = kv["artist"] ?? ""
        album = kv["album"] ?? ""
        codec = kv["codec"] ?? ""
        isCue = kv["cue"] == "1"
        queueCount = max(0, kv["qn"].flatMap(Int.init) ?? 0)
    }
}

/// What `player --ctl` printed: "ok" or "err REASON" on the first line, then
/// the state file when the player answered.
public struct CtlReply: Equatable, Sendable {
    public var ok: Bool
    public var error: String?
    public var state: DeviceState?

    public init(ok: Bool, error: String?, state: DeviceState?) {
        self.ok = ok
        self.error = error
        self.state = state
    }

    /// nil when the output is not from `player --ctl` (an adb or shell error).
    public init?(parsing output: String) {
        let text = output.replacingOccurrences(of: "\r\n", with: "\n")
        let lines = text.split(separator: "\n", maxSplits: 1, omittingEmptySubsequences: false)
        guard let first = lines.first.map({ String($0).trimmingCharacters(in: .whitespaces) }) else { return nil }
        let rest = lines.count > 1 ? String(lines[1]) : ""
        let state = rest.contains("req=") ? DeviceState(parsing: rest) : nil
        if first == "ok" {
            self.init(ok: true, error: nil, state: state)
        } else if first.hasPrefix("err ") {
            self.init(ok: false, error: String(first.dropFirst(4)), state: state)
        } else {
            return nil
        }
    }
}
