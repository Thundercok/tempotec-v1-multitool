import Foundation

/// The TVs and speakers at home that can be told to play, pause, stop and be
/// quiet. Looks for them on a queue of its own; the session only reads what is here.
public final class HomeDevices {
    public static let most = 3                     /* five actions each: the V1's list stays short */
    public static let lookEvery: TimeInterval = 60, readEvery: TimeInterval = 10
    private static let verbs: [(id: String, kind: ActKind, title: String)] = [
        ("play", .tap, "Play"), ("pause", .tap, "Pause"), ("stop", .tap, "Stop"), ("vol", .level, "Volume"), ("mute", .flip, "Mute"),
    ]

    private struct Device {
        var r: Renderer
        var top = 100
        var volume: Int?, muted: Bool?
        var missed = 0
    }

    private let http = HTTP()
    private let privacy: Privacy
    private let targets: () -> [SSDP.Target]
    private let seconds: TimeInterval
    private let lock = NSLock()
    private var slots: [Int: Device] = [:]          /* slot 1...most; a device keeps its own */
    private let queue = DispatchQueue(label: "v1breach.home")
    private var timer: DispatchSourceTimer?
    private var looked = Date.distantPast

    public init(privacy: Privacy, targets: @escaping () -> [SSDP.Target] = SSDP.networks, seconds: TimeInterval = 3) {
        self.privacy = privacy
        self.targets = targets
        self.seconds = seconds
    }

    public func start() {
        let t = DispatchSource.makeTimerSource(queue: queue)
        t.schedule(deadline: .now(), repeating: HomeDevices.readEvery)
        t.setEventHandler { [weak self] in
            guard let self else { return }
            if Date().timeIntervalSince(self.looked) >= HomeDevices.lookEvery { self.look() } else { self.readAll() }
        }
        t.resume()
        timer = t
    }

    public func stop() {
        timer?.cancel()
        timer = nil
    }

    private func with<T>(_ f: () -> T) -> T {
        lock.lock()
        defer { lock.unlock() }
        return f()
    }

    /// One search. A device that misses two of them is gone.
    public func look() {
        looked = Date()
        var found: [Renderer] = []
        for t in targets() {
            for u in SSDP.search(t, seconds: seconds) {
                guard let d = http.get(u), let r = Renderer(description: d, from: u),
                      !found.contains(where: { $0.udn == r.udn }) else { continue }
                found.append(r)
            }
        }
        var new: [Int] = []
        with {
            for (i, d) in slots {
                if let r = found.first(where: { $0.udn == d.r.udn }) {
                    slots[i]?.r = r
                    slots[i]?.missed = 0
                } else if d.missed >= 1 {
                    slots[i] = nil
                } else {
                    slots[i]?.missed += 1
                }
            }
            for r in found where !slots.values.contains(where: { $0.r.udn == r.udn }) {
                guard let i = (1...HomeDevices.most).first(where: { slots[$0] == nil }) else { break }
                slots[i] = Device(r: r)
                new.append(i)
            }
        }
        for i in new {
            guard let r = with({ slots[i]?.r }) else { continue }
            let top = Renderer.volumeTop(scpd: r.scpd.flatMap(http.get))
            with { slots[i]?.top = top }
        }
        readAll()
    }

    private func readAll() {
        for i in with({ Array(slots.keys) }) { read(i) }
    }

    private func read(_ i: Int) {
        guard let d = with({ slots[i] }), let s = d.r.rendering else { return }
        let v = call(s, "GetVolume", [("Channel", "Master")]), m = call(s, "GetMute", [("Channel", "Master")])
        with {
            if case .success(let a) = v { slots[i]?.volume = a["CurrentVolume"].flatMap(Int.init).map { min(100, max(0, ($0 * 100 + d.top / 2) / d.top)) } }
            if case .success(let a) = m { slots[i]?.muted = a["CurrentMute"].map { $0 == "1" || $0.lowercased() == "true" } }
        }
    }

    private func call(_ s: Renderer.Service, _ action: String, _ args: [(String, String)] = []) -> Result<[String: String], SOAP.Trouble> {
        SOAP.read(http.ask(SOAP.request(s, action, args)))
    }

    private func split(_ id: String) -> (slot: Int, verb: String)? {
        guard id.first == "d", let i = id.dropFirst().first?.wholeNumberValue, (1...HomeDevices.most).contains(i) else { return nil }
        let v = String(id.dropFirst(2))
        return HomeDevices.verbs.contains { $0.id == v } ? (i, v) : nil
    }

    private func has(_ d: Device, _ verb: String) -> Bool {
        switch verb {
        case "vol": return d.volume != nil
        case "mute": return d.muted != nil
        default: return d.r.transport != nil
        }
    }

    // MARK: for the engine

    func acts() -> [(Act, Int?)] {
        with {
            slots.keys.sorted().flatMap { i -> [(Act, Int?)] in
                let d = slots[i]!, name = privacy.scrub(d.r.name, instead: "Player \(i)")
                return HomeDevices.verbs.filter { has(d, $0.id) }.map { v in
                    (Act(id: "d\(i)\(v.id)", kind: v.kind, title: "\(Wire.cut(name, bytes: 30)): \(v.title)"),
                     v.id == "vol" ? d.volume : v.id == "mute" ? d.muted.map { $0 ? 1 : 0 } : nil)
                }
            }
        }
    }

    func knows(_ id: String) -> Bool { split(id) != nil }

    func perform(_ id: String, _ value: Int?) -> Refusal? {
        guard let (i, verb) = split(id), let d = with({ slots[i] }) else { return "It is not there any more" }
        guard has(d, verb) else { return "It cannot do that" }
        let done: Result<[String: String], SOAP.Trouble>
        switch verb {
        case "play": done = call(d.r.transport!, "Play", [("Speed", "1")])
        case "pause": done = call(d.r.transport!, "Pause")
        case "stop": done = call(d.r.transport!, "Stop")
        case "vol":
            guard let v = value, (0...100).contains(v) else { return "It takes 0 to 100" }
            done = call(d.r.rendering!, "SetVolume", [("Channel", "Master"), ("DesiredVolume", String((v * d.top + 50) / 100))])
            if case .success = done { with { slots[i]?.volume = v } }
        default:
            guard let v = value, v == 0 || v == 1 else { return "It is on or off" }
            done = call(d.r.rendering!, "SetMute", [("Channel", "Master"), ("DesiredMute", String(v))])
            if case .success = done { with { slots[i]?.muted = v == 1 } }
        }
        if case .failure(let t) = done { return t.text }
        return nil
    }
}
