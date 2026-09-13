import Foundation

/// A Mac that only remembers what it was told: for the tests and `--pretend`.
public final class PretendMac: MacSystem {
    public private(set) var did: [String] = []
    public var onDid: (String) -> Void = { _ in }
    public var volume: Int? = 40, muted: Bool? = false, output: Int? = 71, brightness: Int? = 80, awake = false
    public var wifiOn: Bool? = true
    public var outputs = [Choice(token: 71, title: "Built-in Speakers"), Choice(token: 88, title: "Headphones")]
    public var dockApps = [Choice(token: 501, title: "Safari"), Choice(token: 502, title: "Notes"), Choice(token: 503, title: "Music")]
    public var frontApp: Int? = 502
    public var mayPressKeys = true, canLock = true
    /// Every action answers this when it is set.
    public var refuses: Refusal?
    public init() {}

    private func note(_ s: String, _ then: () -> Void = {}) -> Refusal? {
        if let r = refuses { return r }
        did.append(s)
        onDid(s)
        then()
        return nil
    }

    public func setVolume(_ v: Int) -> Refusal? { note("volume \(v)") { volume = v } }
    public func setMuted(_ on: Bool) -> Refusal? { note("mute \(on)") { muted = on } }
    public func setOutput(_ t: Int) -> Refusal? { note("output \(t)") { output = t } }
    public func press(_ k: MediaKey) -> Refusal? { note("press \(k)") }
    public func bringToFront(_ t: Int) -> Refusal? { note("front \(t)") { frontApp = t } }
    public func hideOthers() -> Refusal? { note("hide") }
    public func speak(_ s: String) -> Refusal? { note("speak \(s)") }
    public func playSound() -> Refusal? { note("sound") }
    public func setBrightness(_ v: Int) -> Refusal? { note("light \(v)") { brightness = v } }
    public func setAwake(_ on: Bool) -> Refusal? { note("awake \(on)") { awake = on } }
    public func screenToSleep() -> Refusal? { note("dark") }
    public func lock() -> Refusal? { note("lock") }
    public func setWifi(_ on: Bool) -> Refusal? { note("wifi \(on)") { wifiOn = on } }
    public func letGo() { _ = note("let go") }
}

/// Windows that are not there.
public final class PretendStage: Stage {
    public private(set) var isOpen = false, drawn: [String] = [], panels: [DefenderState?] = []
    public var canOpen = true
    public var onChange: (String) -> Void = { _ in }
    public init() {}

    public func openShow(_ m: SceneModel) -> Bool {
        isOpen = canOpen
        if isOpen { onChange("takeover up, \(m.nodes.count) nodes") }
        return isOpen
    }
    public func draw(_ act: SceneAct, step: Int) {
        drawn.append("\(act) \(step)")
        if step == 0 { onChange("act \(act)") }
    }
    public func closeShow() {
        isOpen = false
        onChange("takeover down")
    }
    public func panel(_ s: DefenderState?) {
        panels.append(s)
        onChange(s.map { "panel: \($0.taken) of \($0.of), trace \($0.trace)" } ?? "panel gone")
    }
}

public final class FixedProfile: MacProfile {
    public let model: String
    public var now: MacFacts, list: [Node]
    public init(model: String, facts: MacFacts, nodes: [Node]) {
        self.model = model
        now = facts
        list = nodes
    }
    public func facts() -> MacFacts { now }
    public func nodes() -> [Node] { list }
}

/// Two queues: one for this Mac, one for what is slow on the network.
public final class QueueWork: Work {
    private let mac = DispatchQueue(label: "v1breach.mac"), net = DispatchQueue(label: "v1breach.net")
    public init() {}
    public func run(remote: Bool, _ job: @escaping () -> Void, done: @escaping () -> Void) {
        (remote ? net : mac).async {
            job()
            DispatchQueue.main.async(execute: done)
        }
    }
}
