import Foundation

/// nil: done. A text: why not, in plain words for the V1's screen.
public typealias Refusal = String

/// One line of a `pick`. `token` is what the Mac knows it by (a process, a sound
/// device); the V1 only ever sees the index.
public struct Choice: Equatable, Sendable {
    public let token: Int
    public let title: String
    public init(token: Int, title: String) {
        self.token = token
        self.title = title
    }
}

public enum MediaKey: Sendable { case playPause, next, previous }

/// Everything the actions need from the Mac. The tests give a fake one, and
/// `v1breach --pretend` too. Called from one background queue.
public protocol MacSystem: AnyObject {
    var volume: Int? { get }                       /* nil: this output has none */
    func setVolume(_ v: Int) -> Refusal?
    var muted: Bool? { get }
    func setMuted(_ on: Bool) -> Refusal?
    var outputs: [Choice] { get }
    var output: Int? { get }                       /* the token in use */
    func setOutput(_ token: Int) -> Refusal?

    var mayPressKeys: Bool { get }                 /* asks the system, never the owner */
    func press(_ k: MediaKey) -> Refusal?

    var dockApps: [Choice] { get }
    var frontApp: Int? { get }
    func bringToFront(_ token: Int) -> Refusal?
    func hideOthers() -> Refusal?

    func speak(_ sentence: String) -> Refusal?
    func playSound() -> Refusal?

    var brightness: Int? { get }                   /* nil: cannot be set here */
    func setBrightness(_ v: Int) -> Refusal?
    var awake: Bool { get }
    func setAwake(_ on: Bool) -> Refusal?
    func screenToSleep() -> Refusal?
    var canLock: Bool { get }
    func lock() -> Refusal?

    /// The V1 is gone: what would bother the owner goes back (the screen's light).
    func letGo()

    var wifiOn: Bool? { get }
    func setWifi(_ on: Bool) -> Refusal?
}

public extension MacSystem {
    var wifiOn: Bool? { nil }
    func setWifi(_ on: Bool) -> Refusal? { "Not supported here" }
}

/// One thing the V1 can make the Mac do. All of them are in `Actions.table`.
public struct ActionSpec {
    let id: String, kind: ActKind, title: String
    var there: (MacSystem) -> Bool = { _ in true }
    var choices: (MacSystem) -> [Choice] = { _ in [] }
    var stands: (MacSystem) -> Int? = { _ in nil }        /* a token, for a pick */
    let run: (MacSystem, Int) -> Refusal?                 /* 0 for a tap, a token for a pick */
}

public enum Actions {
    /// What the Mac can be made to say. Text from the V1 is never spoken.
    public static let sentences = [
        "Hello. The V1 is in control.",
        "I can see you.",
        "The back door was open.",
        "Your music player says hello.",
        "Step away from the keyboard.",
        "Nothing was changed. Probably.",
    ]

    public static let table: [ActionSpec] = [
        ActionSpec(id: "volume", kind: .level, title: "Volume", there: { $0.volume != nil },
                   stands: { $0.volume }, run: { $0.setVolume($1) }),
        ActionSpec(id: "mute", kind: .flip, title: "Mute", there: { $0.muted != nil },
                   stands: { $0.muted.map { $0 ? 1 : 0 } }, run: { $0.setMuted($1 == 1) }),
        ActionSpec(id: "output", kind: .pick, title: "Sound output", there: { $0.outputs.count > 1 },
                   choices: { $0.outputs }, stands: { $0.output }, run: { $0.setOutput($1) }),
        ActionSpec(id: "play", kind: .tap, title: "Play or pause", there: { $0.mayPressKeys }, run: { m, _ in m.press(.playPause) }),
        ActionSpec(id: "next", kind: .tap, title: "Next song", there: { $0.mayPressKeys }, run: { m, _ in m.press(.next) }),
        ActionSpec(id: "prev", kind: .tap, title: "Previous song", there: { $0.mayPressKeys }, run: { m, _ in m.press(.previous) }),
        ActionSpec(id: "front", kind: .pick, title: "Bring to the front", there: { !$0.dockApps.isEmpty },
                   choices: { $0.dockApps }, stands: { $0.frontApp }, run: { $0.bringToFront($1) }),
        ActionSpec(id: "hide", kind: .tap, title: "Hide all the others", run: { m, _ in m.hideOthers() }),
        ActionSpec(id: "wifi", kind: .flip, title: "Wi-Fi", there: { $0.wifiOn != nil },
                   stands: { $0.wifiOn.map { $0 ? 1 : 0 } }, run: { $0.setWifi($1 == 1) }),
        ActionSpec(id: "walkaway", kind: .tap, title: "Walk-away (lock + mute)", run: { m, _ in
            _ = m.setMuted(true)
            if m.mayPressKeys { _ = m.press(.playPause) }
            _ = m.screenToSleep()
            return m.canLock ? m.lock() : nil
        }),
        ActionSpec(id: "bright", kind: .level, title: "Screen light", there: { $0.brightness != nil },
                   stands: { $0.brightness }, run: { $0.setBrightness($1) }),
        ActionSpec(id: "awake", kind: .flip, title: "Keep it awake",
                   stands: { $0.awake ? 1 : 0 }, run: { $0.setAwake($1 == 1) }),
        ActionSpec(id: "dark", kind: .tap, title: "Screen to sleep", run: { m, _ in m.screenToSleep() }),
        ActionSpec(id: "lock", kind: .tap, title: "Lock the Mac", there: { $0.canLock }, run: { m, _ in m.lock() }),
    ]
}

/// What the V1 is told it can do, and where each thing stands.
public struct Catalog: Equatable, Sendable {
    public var acts: [Act] = []
    public var opts: [String: [String]] = [:]
    public var vals: [String: Int] = [:]
    public init() {}

    /// Only what is new since `old`, in an order the V1 can use at once.
    public func news(since old: Catalog?) -> [ToV1] {
        var out: [ToV1] = []
        let all = old?.acts != acts
        if all { out.append(.acts(acts)) }
        for a in acts {
            if let o = opts[a.id], all || old?.opts[a.id] != o { out.append(.opts(a.id, o)) }
            if let v = vals[a.id], all || old?.vals[a.id] != v { out.append(.val(a.id, v)) }
        }
        return out
    }
}

/// Finds an action by its id, checks its value, does it. Used from one queue.
public final class ActionEngine {
    public static let mostActs = 32, mostOptions = 16
    private let mac: MacSystem
    private let home: HomeDevices?
    private var offered: [String: [Choice]] = [:]      /* what the indexes of the last list mean */

    public init(mac: MacSystem, home: HomeDevices? = nil) {
        self.mac = mac
        self.home = home
    }

    public func catalog() -> Catalog {
        var c = Catalog()
        for a in Actions.table where a.there(mac) {
            c.acts.append(Act(id: a.id, kind: a.kind, title: a.title))
            var at = a.stands(mac)
            if a.kind == .pick {
                let list = Array(a.choices(mac).prefix(ActionEngine.mostOptions))
                offered[a.id] = list
                c.opts[a.id] = list.map(\.title)
                at = at.flatMap { t in list.firstIndex { $0.token == t } }
            }
            if let at { c.vals[a.id] = at }
        }
        if let home {
            for (act, val) in home.acts() where c.acts.count < ActionEngine.mostActs {
                c.acts.append(act)
                if let val { c.vals[act.id] = val }
            }
        }
        return c
    }

    /// True for an action that goes over the network and may be slow.
    public func isRemote(_ id: String) -> Bool { !Actions.table.contains { $0.id == id } }

    /// A level comes again and again while a key is held: only the last one counts.
    public func isLevel(_ id: String) -> Bool {
        Actions.table.first { $0.id == id }.map { $0.kind == .level } ?? (home?.knows(id) == true && id.hasSuffix("vol"))
    }

    public func perform(_ id: String, _ value: Int?) -> Refusal? {
        guard let a = Actions.table.first(where: { $0.id == id }) else {
            if let home, home.knows(id) { return home.perform(id, value) }
            return "This Mac does not know that"
        }
        guard a.there(mac) else {
            return ["play", "next", "prev"].contains(id) ? "The Mac does not let v1breach press keys" : "Not possible on this Mac now"
        }
        switch a.kind {
        case .tap:
            return a.run(mac, 0)
        case .level:
            guard let v = value, (0...100).contains(v) else { return "It takes 0 to 100" }
            return a.run(mac, v)
        case .flip:
            guard let v = value, v == 0 || v == 1 else { return "It is on or off" }
            return a.run(mac, v)
        case .pick:
            let list = offered[id] ?? []
            guard let v = value, list.indices.contains(v) else { return "That is not on the list" }
            guard a.choices(mac).contains(where: { $0.token == list[v].token }) else { return "It is not there any more" }
            return a.run(mac, list[v].token)
        }
    }

    public func letGo() { mac.letGo() }
}
