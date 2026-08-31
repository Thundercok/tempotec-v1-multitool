import Foundation

/// One row of the palette.
public struct PaletteAction: Equatable, Identifiable, Sendable {
    public let id: String
    public let title: String
    /// Short right-hand note: current value, "current", etc.
    public let detail: String
    /// Extra words the matcher also looks at.
    public let keywords: [String]
    public let command: CtlCommand
    /// Marked as the setting in effect.
    public let isCurrent: Bool

    public init(id: String, title: String, detail: String = "", keywords: [String] = [],
                command: CtlCommand, isCurrent: Bool = false) {
        self.id = id
        self.title = title
        self.detail = detail
        self.keywords = keywords
        self.command = command
        self.isCurrent = isCurrent
    }
}

public enum ActionCatalog {
    /// The palette's rows, in the order shown with an empty query. With a
    /// state (from `status`), rows show current values and the card's AutoEQ
    /// profiles are added.
    public static func actions(for state: DeviceState?) -> [PaletteAction] {
        var rows: [PaletteAction] = []
        let playing = state?.playback == .playing
        rows.append(PaletteAction(
            id: "toggle", title: playing ? "Pause" : "Play",
            detail: state.map { $0.trackTitle } ?? "",
            keywords: ["play", "pause", "resume", "toggle"], command: .toggle))
        rows.append(PaletteAction(id: "next", title: "Next track", keywords: ["skip", "forward"], command: .next))
        rows.append(PaletteAction(id: "prev", title: "Previous track", keywords: ["back", "restart"], command: .prev))
        let vol = state.map { "\($0.volume)/\($0.volumeMax)" } ?? ""
        rows.append(PaletteAction(id: "vol+", title: "Volume up", detail: vol, keywords: ["louder", "+"], command: .volumeUp))
        rows.append(PaletteAction(id: "vol-", title: "Volume down", detail: vol, keywords: ["quieter", "-"], command: .volumeDown))
        rows.append(PaletteAction(id: "now", title: "Show Now Playing", keywords: ["screen", "wake"], command: .showNowPlaying))
        let screenOn = state?.screenOn ?? true
        rows.append(PaletteAction(
            id: "screen", title: screenOn ? "Screen off" : "Screen on",
            keywords: ["display", "backlight"], command: screenOn ? .screenOff : .screenOn))

        for level in Crossfeed.allCases {
            rows.append(PaletteAction(
                id: "xf-\(level.wire)", title: "Crossfeed: \(level.title)",
                keywords: ["xf", "crossfeed", "headphone"], command: .crossfeed(level),
                isCurrent: state?.crossfeed == level))
        }
        for mode in ReplayGain.allCases {
            rows.append(PaletteAction(
                id: "rg-\(mode.wire)", title: "ReplayGain: \(mode.title)",
                keywords: ["rg", "replaygain", "loudness"], command: .replayGain(mode),
                isCurrent: state?.replayGain == mode))
        }
        rows.append(PaletteAction(
            id: "eq-off", title: "EQ: Off", keywords: ["eq", "autoeq", "bypass"], command: .eqOff,
            isCurrent: state.map { !$0.eqOn } ?? false))
        if let state {
            for (i, name) in state.eqProfiles.enumerated() {
                guard let cmd = CtlCommand.eq(profile: i) else { continue }
                rows.append(PaletteAction(
                    id: "eq-\(i)", title: "EQ: \(name)", keywords: ["eq", "autoeq", "profile"], command: cmd,
                    isCurrent: state.eqOn && state.eqName == name))
            }
        }
        return rows
    }
}

/// Fuzzy matcher: every query character must appear in order in the title
/// (or a keyword); case and diacritics are ignored. Higher score is better.
public enum Matcher {
    static func fold(_ s: String) -> [Character] {
        Array(s.folding(options: [.caseInsensitive, .diacriticInsensitive], locale: nil)
            .replacingOccurrences(of: "đ", with: "d"))
    }

    /// nil when `query` does not match `text`.
    public static func score(_ query: String, in text: String) -> Int? {
        let q = fold(query).filter { $0 != " " }
        if q.isEmpty { return 0 }
        let t = fold(text)
        var score = 0, ti = 0, run = 0
        for qc in q {
            var found = false
            while ti < t.count {
                let tc = t[ti]
                let wordStart = ti == 0 || !(t[ti - 1].isLetter || t[ti - 1].isNumber)
                ti += 1
                if tc == qc {
                    run += 1
                    score += 1 + (wordStart ? 8 : 0) + (run > 1 ? 4 * (run - 1) : 0)
                    found = true
                    break
                }
                run = 0
            }
            if !found { return nil }
        }
        if t.count >= q.count && Array(t.prefix(q.count)) == q { score += 20 }
        return score - t.count / 8   /* shorter titles win ties */
    }

    /// Rows matching `query`, best first; an empty query keeps the catalog order.
    /// Each space-separated word must match the title or a keyword, so
    /// "xf hi" finds "Crossfeed: High" through its "xf" keyword.
    public static func filter(_ actions: [PaletteAction], query: String) -> [PaletteAction] {
        let words = query.split(whereSeparator: { $0 == " " }).map(String.init)
        if words.isEmpty { return actions }
        var scored: [(PaletteAction, Int, Int)] = []
        for (i, a) in actions.enumerated() {
            var total = 0
            var matched = true
            for w in words {
                var best = score(w, in: a.title)
                for k in a.keywords {
                    if let s = score(w, in: k).map({ $0 - 6 }) {   /* a keyword hit ranks below a title hit */
                        best = max(best ?? s, s)
                    }
                }
                guard let best else { matched = false; break }
                total += best
            }
            if matched { scored.append((a, total, i)) }
        }
        scored.sort { $0.1 != $1.1 ? $0.1 > $1.1 : $0.2 < $1.2 }
        return scored.map { $0.0 }
    }
}
