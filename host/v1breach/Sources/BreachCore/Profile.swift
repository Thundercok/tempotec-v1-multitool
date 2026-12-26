import Foundation

/// What is known about this Mac. nil: this Mac does not have it.
public struct MacFacts: Equatable, Sendable {
    public var os: String?, chip: String?, up: Int?, app: String?
    public var battery: Int?, onCable: Bool?
    public var cpu: Int?, mem: Int?, disk: Int?
    public var vol: Int?, mute: Bool?, out: String?
    public var net: String?, procs: Int?
    public var firewall: String?, encrypt: String?, integrity: String?
    public var ssh: String?, screen: String?, mic: String?, cam: String?
    public var exposed: Int?, local: Int?
    public init() {}

    public func text(_ k: FactKey) -> String? {
        func pct(_ v: Int?) -> String? { v.map { String(min(100, max(0, $0))) } }
        switch k {
        case .os: return os
        case .chip: return chip
        case .up: return up.map { String(max(0, $0)) }
        case .app: return app
        case .battery: return pct(battery)
        case .power: return onCable.map { $0 ? "cable" : "battery" }
        case .cpu: return pct(cpu)
        case .mem: return pct(mem)
        case .disk: return pct(disk)
        case .vol: return pct(vol)
        case .mute: return mute.map { $0 ? "1" : "0" }
        case .out: return out
        case .net: return net
        case .procs: return procs.map(String.init)
        case .firewall: return firewall
        case .encrypt: return encrypt
        case .integrity: return integrity
        case .ssh: return ssh
        case .screen: return screen
        case .mic: return mic
        case .cam: return cam
        case .exposed: return exposed.map { String(max(0, $0)) }
        case .local: return local.map { String(max(0, $0)) }
        }
    }
}

/// Says a fact at the start and when it changed, at most once a second each.
/// Figures that never stand still only count when they moved enough.
public struct FactFeed {
    private var said: [FactKey: (text: String, at: TimeInterval)] = [:]
    public init() {}

    /// (seconds between two, how far it must move)
    private static func rule(_ k: FactKey) -> (TimeInterval, Int) {
        switch k {
        case .up: return (60, 1)
        case .cpu: return (2, 3)
        case .mem: return (2, 1)
        case .procs: return (5, 3)
        default: return (1, 0)
        }
    }

    public mutating func news(_ f: MacFacts, now: TimeInterval) -> [ToV1] {
        var out: [ToV1] = []
        for k in FactKey.allCases {
            guard let raw = f.text(k) else { continue }
            let t = Wire.clean(raw)
            guard !t.isEmpty else { continue }
            if let old = said[k] {
                let (gap, step) = FactFeed.rule(k)
                if old.text == t || now - old.at < gap { continue }
                if step > 0, let a = Int(old.text), let b = Int(t), abs(a - b) < step { continue }
            }
            said[k] = (t, now)
            out.append(.fact(k, t))
        }
        return out
    }
}

public struct Listener: Equatable, Sendable {
    public let program: String, port: Int
    public init(program: String, port: Int) {
        self.program = program
        self.port = port
    }
}

public enum NodePicker {
    public static let least = 4, most = 12, mostPorts = 7

    /// Programs that listen and apps that run, no name twice, and some of each
    /// when there are enough. `spare`: other running programs, used only when
    /// there are fewer than four.
    public static func pick(listeners: [Listener], apps: [String], spare: [String], privacy: Privacy) -> [Node] {
        var seen = Set<String>()
        func fresh(_ name: String) -> Bool {
            /* "Google Chrome Helper" and "Google Chrome" are one to the owner */
            let k = Privacy.fold(name).replacingOccurrences(of: " helper", with: "").filter { $0.isLetter || $0.isNumber }
            return seen.insert(k.isEmpty ? name : k).inserted
        }
        var ports: [Node] = [], open: [Node] = [], more: [Node] = []
        for l in listeners.sorted(by: { ($0.port, $0.program) < ($1.port, $1.program) }) where (1...65535).contains(l.port) {
            if let n = privacy.program(l.program), fresh(n) { ports.append(Node(kind: .port, port: l.port, name: n)) }
        }
        for a in apps {
            if let n = privacy.program(a), fresh(n) { open.append(Node(kind: .app, port: 0, name: n)) }
        }
        let p = max(mostPorts, most - open.count)
        let chosen = Array(ports.prefix(p))
        let rest = Array(open.prefix(most - chosen.count))
        for s in spare where chosen.count + rest.count + more.count < least {
            if let n = privacy.program(s), fresh(n) { more.append(Node(kind: .app, port: 0, name: n)) }
        }
        /* one of each in turn, so that the order says nothing */
        var out: [Node] = []
        for i in 0..<max(chosen.count, rest.count) {
            if i < chosen.count { out.append(chosen[i]) }
            if i < rest.count { out.append(rest[i]) }
        }
        return out + more
    }
}

/// Reads this Mac. Called away from the main thread.
public protocol MacProfile: AnyObject {
    /// "MacBook Air": the kind of Mac, never its own name.
    var model: String { get }
    func facts() -> MacFacts
    func nodes() -> [Node]
}
