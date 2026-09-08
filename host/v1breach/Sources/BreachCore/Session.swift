import Foundation

/// Where slow work goes. The tests do it at once.
public protocol Work: AnyObject {
    /// `job` on the queue for the Mac, or the one for the network; `done` on the main thread after it.
    func run(remote: Bool, _ job: @escaping () -> Void, done: @escaping () -> Void)
}

/// The Mac's end of the talk: who is there, the gate, the puzzle, the show.
/// All of it on the main thread; `now` is any clock that only goes forward.
public final class Session {
    public static let aliveEvery: TimeInterval = 2
    public static let silence: TimeInterval = 6
    public static let waitAfterLoss: TimeInterval = 30
    public static let readEvery: TimeInterval = 1
    public static let nodesEvery: TimeInterval = 60
    public static let panelStays: TimeInterval = 5
    /// The V1 waits 3 s for the answer to a `do`.
    public static let answerWithin: TimeInterval = 2.5
    /// So long after the last `do` of a level its value is not told: an old one
    /// would push back what the V1 already shows while a key is held.
    public static let levelRests: TimeInterval = 0.6

    private let profile: MacProfile
    private let engine: ActionEngine
    private let work: Work
    private let stage: Stage
    public let show: Show
    private let seed: () -> UInt32

    /// One line for the V1, without "\n".
    public var send: (String) -> Void = { _ in }
    /// The V1 went silent: a fresh link, please.
    public var relink: () -> Void = {}
    /// For the owner's terminal.
    public var log: (String) -> Void = { _ in }

    public private(set) var linked = false          /* the way is there */
    public private(set) var present = false         /* and the V1 was heard on it */
    public private(set) var gateOpen = false
    private var waitUntil: TimeInterval?
    private var playing = false
    private var defender: DefenderState?
    private var panelGoes: TimeInterval?

    private var heard: TimeInterval = 0, linkedAt: TimeInterval = 0, spoke: TimeInterval = 0, lastRead = -TimeInterval.infinity
    private var nodesRead = -TimeInterval.infinity
    private var reading = false
    private var doing: [Int: (id: String, since: TimeInterval)] = [:], doings = 0
    private var nextLevel: [String: Int?] = [:]    /* came while that level was being set */
    private var levelAt: [String: TimeInterval] = [:]
    private var fresh = false                      /* the way is new, and the player has not said hi on it */
    private var round = 0                          /* counts the hellos: an answer to an old one is dropped */
    private var feed = FactFeed()
    private var toldCatalog: Catalog?, toldNodes: [Node]?
    private var facts = MacFacts(), nodes: [Node] = []

    public init(profile: MacProfile, engine: ActionEngine, work: Work, stage: Stage,
                seed: @escaping () -> UInt32 = { UInt32.random(in: 1...UInt32.max) }) {
        self.profile = profile
        self.engine = engine
        self.work = work
        self.stage = stage
        self.show = Show(stage: stage)
        self.seed = seed
    }

    private func say(_ m: ToV1, _ now: TimeInterval) {
        guard linked else { return }
        m.lines.forEach(send)
        spoke = now
    }

    // MARK: the link

    /// The way to the V1 is there. A gap shorter than the silence rule (the V1's
    /// adbd drops a long shell now and then) leaves the gate as it was.
    public func linkUp(now: TimeInterval) {
        linked = true
        fresh = true
        linkedAt = now
        hello(now)
    }

    public func linkDown(now: TimeInterval) {
        guard linked else { return }
        linked = false
        endShow(.cableOut, now)
        log("the V1 is not reachable, trying again")
    }

    /// The player closed Profiler, or started anew: nothing before counts.
    public func playerLeft(now: TimeInterval) {
        if present { gone(now) }
    }

    /// From the first line again.
    private func hello(_ now: TimeInterval) {
        round += 1
        reading = false
        nextLevel = [:]
        doing = [:]
        feed = FactFeed()
        toldCatalog = nil
        toldNodes = nil
        nodesRead = -.infinity
        lastRead = -.infinity
        var s = seed()
        if s == 0 { s = 1 }
        gateOpen = true
        say(.hello(seed: s, model: profile.model), now)
        sayGate(now)
        read(now)
    }

    /// Nobody there: everything the V1 held is let go.
    private func gone(_ now: TimeInterval) {
        present = false
        endShow(.silence, now)
        gateOpen = false
        endPuzzle(nil, now)
        sayGate(now)
        let e = engine
        work.run(remote: false, { e.letGo() }, done: {})
        log("the V1 is gone: the gate is shut")
    }

    public func tick(now: TimeInterval) {
        if show.on {
            show.tick(now: now)
            if !show.on { say(.show(false), now) }
        }
        if present, now - heard >= Session.silence { gone(now) }
        if linked, now - max(heard, linkedAt) >= Session.silence {
            linkedAt = now                         /* once per silence */
            relink()
        }
        for (k, d) in doing where now - d.since >= Session.answerWithin {
            doing[k] = nil
            say(.did(d.id, no: "It takes too long"), now)
        }
        if let t = waitUntil, now >= t {
            waitUntil = nil
            say(.gate(.shut), now)
        }
        if let t = panelGoes, now >= t {
            panelGoes = nil
            defender = nil
            stage.panel(nil)
        }
        guard linked else { return }
        if now - lastRead >= Session.readEvery { read(now) }
        if now - spoke >= Session.aliveEvery { say(.alive, now) }
    }

    /// The helper ends: nothing stays on the screen.
    public func shutdown(now: TimeInterval) {
        endShow(.quit, now)
        gateOpen = false
        stage.panel(nil)
        engine.letGo()
        linked = false
    }

    // MARK: reading this Mac

    private func read(_ now: TimeInterval) {
        guard linked, !reading else { return }
        reading = true
        lastRead = now
        let r = round, p = profile, e = engine
        let wantNodes = !playing && now - nodesRead >= Session.nodesEvery
        if wantNodes { nodesRead = now }
        var f = MacFacts(), n: [Node]?, c = Catalog()
        work.run(remote: false, {
            f = p.facts()
            if wantNodes { n = p.nodes() }
            c = e.catalog()
        }, done: { [weak self] in
            guard let self, r == self.round else { return }
            self.reading = false
            self.facts = f
            self.feed.news(f, now: now).forEach { self.say($0, now) }
            if let n, n.count >= NodePicker.least {
                self.nodes = n
                if self.toldNodes != n {
                    self.toldNodes = n
                    self.say(.nodes(n), now)
                }
            }
            for (id, t) in self.levelAt where now - t < Session.levelRests { c.vals[id] = self.toldCatalog?.vals[id] }
            c.news(since: self.toldCatalog).forEach { self.say($0, now) }
            self.toldCatalog = c
        })
    }

    // MARK: the gate

    private func sayGate(_ now: TimeInterval) {
        if let t = waitUntil, now < t {
            say(.gate(.wait(Int((t - now).rounded(.up)))), now)
        } else {
            say(.gate(gateOpen ? .open : .shut), now)
        }
    }

    // MARK: what the V1 says

    public func receive(_ line: String, now: TimeInterval) {
        guard linked else { return }
        let back = !present
        present = true
        heard = now
        guard let m = FromV1(line: line) else { return }
        if back { log("the V1 is here") }
        switch m {
        case .hi:
            if !fresh {
                endShow(.restarted, now)
                endPuzzle(nil, now)
            }
            fresh = false
            hello(now)
        case .alive:
            break
        case .breachStart:
            if let t = waitUntil, now < t { return sayGate(now) }
            endShow(.restarted, now)
            if gateOpen {
                gateOpen = false
                sayGate(now)
            }
            playing = true
            var d = DefenderState()
            d.of = nodes.count
            setPanel(d, stays: true, now)
            log("somebody is breaking in")
        case .breachNode(let k, let n, let name):
            guard playing, var d = defender else { return }
            (d.taken, d.of, d.last) = (k, n, name)
            setPanel(d, stays: true, now)
        case .breachTrace(let p):
            guard playing, var d = defender else { return }
            d.trace = p
            setPanel(d, stays: true, now)
        case .breachWon:
            guard playing else { return sayGate(now) }
            gateOpen = true
            endPuzzle(.won, now)
            sayGate(now)
            log("the V1 got in: the gate is open")
        case .breachLost:
            guard playing else { return sayGate(now) }
            waitUntil = now + Session.waitAfterLoss
            endPuzzle(.lost, now)
            sayGate(now)
            log("the V1 was found out")
        case .breachQuit:
            guard playing else { return }
            endPuzzle(.quit, now)
        case .act(let id, let value):
            act(id, value, now)
        case .showStart:
            guard gateOpen, !nodes.isEmpty else { return say(.show(false), now) }
            endPanel()
            let up = show.start(SceneModel(model: profile.model, facts: facts, nodes: nodes), now: now)
            say(.show(up), now)
        case .showNext:
            show.next(now: now)
            if !show.on { say(.show(false), now) }
        case .showEnd:
            endShow(.v1Said, now)
        }
    }

    private func act(_ id: String, _ value: Int?, _ now: TimeInterval) {
        guard gateOpen else { return say(.did(id, no: "Break in first"), now) }
        if engine.isLevel(id) {
            levelAt[id] = now
            if doing.values.contains(where: { $0.id == id }) {
                nextLevel[id] = .some(value)
                return
            }
        }
        guard doing.count < 8 else { return say(.did(id, no: "The Mac is busy"), now) }
        doings += 1
        let e = engine, k = doings
        doing[k] = (id, now)
        var no: Refusal?
        work.run(remote: e.isRemote(id), { no = e.perform(id, value) }, done: { [weak self] in
            guard let self else { return }
            self.log(no.map { "\(id): \($0)" } ?? "\(id): done")
            self.lastRead = -.infinity             /* its new value goes with the next tick */
            guard self.doing.removeValue(forKey: k) != nil else { return }     /* answered already, or before a restart */
            if let v = self.nextLevel.removeValue(forKey: id) {
                self.act(id, v, max(now, self.spoke))      /* one answer, for the last */
            } else {
                self.say(.did(id, no: no), now)
            }
        })
    }

    // MARK: the puzzle and its panel

    private func endPuzzle(_ how: DefenderState.End?, _ now: TimeInterval) {
        playing = false
        guard var d = defender else { return }
        guard let how else { return endPanel() }
        d.end = how
        if how == .won { d.taken = d.of }
        setPanel(d, stays: false, now)
    }

    private func setPanel(_ d: DefenderState, stays: Bool, _ now: TimeInterval) {
        panelGoes = stays ? nil : now + Session.panelStays
        if d != defender { stage.panel(d) }
        defender = d
    }

    private func endPanel() {
        panelGoes = nil
        if defender != nil { stage.panel(nil) }
        defender = nil
    }

    // MARK: the takeover

    /// From the windows too: Esc, a click, another app, the screens changed.
    public func endShow(_ why: Show.End, _ now: TimeInterval) {
        guard show.on else { return }
        show.end(why)
        say(.show(false), now)
    }
}
