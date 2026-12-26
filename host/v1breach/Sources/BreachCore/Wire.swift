import Foundation

/// The lines of docs/breach.md, both ways.
public enum Wire {
    public static let version = 1
    /// Bytes in one line, with its "\n".
    public static let maxLine = 200
    public static let maxNodeName = 23

    /// At most `bytes` bytes of UTF-8, and never half a letter.
    public static func cut(_ s: String, bytes: Int) -> String {
        if s.utf8.count <= bytes { return s }
        var out = "", n = 0
        for c in s {
            let k = String(c).utf8.count
            if n + k > bytes { break }
            out.append(c)
            n += k
        }
        if out.isEmpty {                       /* one endless cluster: go by code points */
            for u in s.unicodeScalars {
                let k = String(u).utf8.count
                if n + k > bytes { break }
                out.unicodeScalars.append(u)
                n += k
            }
        }
        return out.trimmingCharacters(in: .whitespaces)
    }

    /// One line's worth of plain text: no control characters, single spaces.
    public static func clean(_ s: String, bytes: Int = 80) -> String {
        let bad = CharacterSet.controlCharacters.union(.newlines).union(.illegalCharacters)
        var t = ""
        for u in s.precomposedStringWithCanonicalMapping.unicodeScalars {
            if bad.contains(u) || CharacterSet.whitespaces.contains(u) || u == "\\" {     /* the V1's shell may read "\\" */
                t += " " } else { t.unicodeScalars.append(u) }
        }
        return cut(t.split(separator: " ").joined(separator: " "), bytes: bytes)
    }

    public static func isID<S: StringProtocol>(_ s: S) -> Bool {
        (1...12).contains(s.utf8.count) && s.utf8.allSatisfy { (0x61...0x7A).contains($0) || (0x30...0x39).contains($0) }
    }

    static func number<S: StringProtocol>(_ s: S, _ range: ClosedRange<Int>) -> Int? {
        guard (1...10).contains(s.utf8.count), s.utf8.allSatisfy({ (0x30...0x39).contains($0) }),
              let n = Int(s), range.contains(n) else { return nil }
        return n
    }
}

public enum FactKey: String, CaseIterable, Sendable {
    case os, chip, up, app, battery, power, cpu, mem, disk, vol, mute, out, net, procs
    case firewall, encrypt, integrity, ssh, screen, mic, cam, exposed, local
}

public struct Node: Equatable, Hashable, Sendable {
    public enum Kind: String, Sendable { case port, app }
    public let kind: Kind
    public let port: Int
    public let name: String
    public init(kind: Kind, port: Int, name: String) {
        self.kind = kind
        self.port = kind == .port ? port : 0
        self.name = Node.short(name)
    }

    /// Fits, and ends with a whole word when that leaves enough of it.
    private static func short(_ s: String) -> String {
        let all = Wire.clean(s, bytes: 200), t = Wire.cut(all, bytes: Wire.maxNodeName)
        guard t != all, !all.dropFirst(t.count).hasPrefix(" "), let gap = t.lastIndex(of: " "), t[..<gap].utf8.count >= 8 else { return t }
        return String(t[..<gap])
    }
}

public enum ActKind: String, Sendable { case tap, level, flip, pick }

public struct Act: Equatable, Sendable {
    public let id: String
    public let kind: ActKind
    public let title: String
    public init(id: String, kind: ActKind, title: String) {
        self.id = id
        self.kind = kind
        self.title = Wire.clean(title, bytes: 60)
    }
}

public enum GateState: Equatable, Sendable {
    case shut, open, wait(Int)
}

/// Mac to V1.
public enum ToV1: Equatable, Sendable {
    case hello(seed: UInt32, model: String)
    case alive
    case fact(FactKey, String)
    case nodes([Node])
    case acts([Act])
    case opts(String, [String])
    case val(String, Int)
    case gate(GateState)
    case did(String, no: String?)
    case show(Bool)

    /// Without the "\n"; every one fits in Wire.maxLine with it.
    public var lines: [String] {
        switch self {
        case .hello(let seed, let model): return ["hello \(Wire.version) \(seed) \(Wire.clean(model))"]
        case .alive: return ["alive"]
        case .fact(let k, let v): return ["fact \(k.rawValue) \(Wire.clean(v))"]
        case .nodes(let n): return ["nodes \(n.count)"] + n.map { "node \($0.kind.rawValue) \($0.port) \($0.name)" }
        case .acts(let a): return ["acts \(a.count)"] + a.map { "act \($0.id) \($0.kind.rawValue) \($0.title)" }
        case .opts(let id, let o):
            return ["opts \(id) \(o.count)"] + o.enumerated().map { "opt \(id) \($0.offset) \(Wire.clean($0.element, bytes: 60))" }
        case .val(let id, let v): return ["val \(id) \(v)"]
        case .gate(.shut): return ["gate shut"]
        case .gate(.open): return ["gate open"]
        case .gate(.wait(let s)): return ["gate wait \(s)"]
        case .did(let id, nil): return ["did \(id) ok"]
        case .did(let id, let why?): return ["did \(id) no \(Wire.clean(why, bytes: 100))"]
        case .show(let on): return [on ? "show on" : "show off"]
        }
    }
}

/// V1 to Mac. Anything that is not exactly one of these is nil, and ignored.
public enum FromV1: Equatable, Sendable {
    case hi, alive
    case breachStart, breachWon, breachLost, breachQuit
    case breachNode(taken: Int, of: Int, name: String)
    case breachTrace(Int)
    case act(String, Int?)
    case showStart, showNext, showEnd

    public init?(line: String) {
        guard line.utf8.count < Wire.maxLine,
              !line.unicodeScalars.contains(where: { CharacterSet.controlCharacters.contains($0) }) else { return nil }
        let w = line.split(separator: " ", maxSplits: 4, omittingEmptySubsequences: false)
        switch line {
        case "hi \(Wire.version)": self = .hi
        case "alive": self = .alive
        case "breach start": self = .breachStart
        case "breach won": self = .breachWon
        case "breach lost": self = .breachLost
        case "breach quit": self = .breachQuit
        case "show start": self = .showStart
        case "show next": self = .showNext
        case "show end": self = .showEnd
        default:
            if w.count == 5, w[0] == "breach", w[1] == "node",
               let n = Wire.number(w[3], 1...12), let k = Wire.number(w[2], 0...n) {
                let name = Wire.clean(String(w[4]), bytes: Wire.maxNodeName)
                guard !name.isEmpty else { return nil }
                self = .breachNode(taken: k, of: n, name: name)
            } else if w.count == 3, w[0] == "breach", w[1] == "trace", let p = Wire.number(w[2], 0...100) {
                self = .breachTrace(p)
            } else if w.count == 2, w[0] == "do", Wire.isID(w[1]) {
                self = .act(String(w[1]), nil)
            } else if w.count == 3, w[0] == "do", Wire.isID(w[1]), let v = Wire.number(w[2], 0...999) {
                self = .act(String(w[1]), v)
            } else {
                return nil
            }
        }
    }
}

/// Bytes in, whole lines out. "\r" is the terminal's and goes; a line that is
/// too long, or is not UTF-8, goes as a whole.
public struct LineBuffer {
    private var part: [UInt8] = []
    private var skipping = false
    public init() {}

    public mutating func feed(_ data: Data) -> [String] {
        var out: [String] = []
        for b in data {
            if b == 0x0A {
                if !skipping, !part.isEmpty, let s = String(validatingUTF8: part.map { CChar(bitPattern: $0) } + [0]) {
                    out.append(s)
                }
                part.removeAll(keepingCapacity: true)
                skipping = false
            } else if b != 0x0D, !skipping {
                part.append(b == 0 ? 1 : b)    /* a NUL would hide the rest: make it a bad character */
                if part.count >= Wire.maxLine {
                    skipping = true
                    part.removeAll(keepingCapacity: true)
                }
            }
        }
        return out
    }
}
