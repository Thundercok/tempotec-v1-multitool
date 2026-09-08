import Foundation

/// What the takeover is made of: this very Mac.
public struct SceneModel: Equatable, Sendable {
    public var model: String
    public var facts: MacFacts
    public var nodes: [Node]
    public init(model: String, facts: MacFacts, nodes: [Node]) {
        self.model = model
        self.facts = facts
        self.nodes = nodes
    }
}

/// The acts, in their order. Each builds up in a few steps and then stands still.
public enum SceneAct: Int, CaseIterable, Sendable {
    case target, map, taken, dials, crowd, reveal

    /// Steps until all of it is there; step 0 is the first picture.
    public func steps(_ m: SceneModel) -> Int {
        switch self {
        case .target: return 6
        case .map, .taken: return m.nodes.count
        case .dials: return 5
        case .crowd: return 2
        case .reveal: return 3
        }
    }
}

/// The defender's side, while the puzzle is played on the V1.
public struct DefenderState: Equatable, Sendable {
    public enum End: Sendable { case won, lost, quit }
    public var taken = 0, of = 0, last = "", trace = 0
    public var end: End?
    public init() {}
}

/// The windows. Called on the main thread only.
public protocol Stage: AnyObject {
    /// false: nobody could see it (the screen is locked, or there is none).
    func openShow(_ m: SceneModel) -> Bool
    func draw(_ act: SceneAct, step: Int)
    func closeShow()
    func panel(_ s: DefenderState?)        /* nil: gone */
}

/// The takeover's clock: which act, how much of it, and every way it ends.
public final class Show {
    public enum End: Equatable, Sendable {
        case v1Said, finished, escape, clicked, otherApp, screens, timeUp, silence, cableOut, restarted, quit
    }
    public static let limit: TimeInterval = 90
    /// Slow on purpose: at most two or three small things a second.
    public static let stepEvery: TimeInterval = 0.45

    private let stage: Stage
    private var model: SceneModel?
    private var began: TimeInterval = 0, stepped: TimeInterval = 0
    public private(set) var act = SceneAct.target
    public private(set) var step = 0
    public private(set) var lastEnd: End?
    public var on: Bool { model != nil }

    public init(stage: Stage) { self.stage = stage }

    public func start(_ m: SceneModel, now: TimeInterval) -> Bool {
        if on { return true }
        guard stage.openShow(m) else { return false }
        model = m
        began = now
        go(.target, now)
        return true
    }

    private func go(_ a: SceneAct, _ now: TimeInterval) {
        act = a
        step = 0
        stepped = now
        stage.draw(a, step: 0)
    }

    public func next(now: TimeInterval) {
        guard on else { return }
        if let a = SceneAct(rawValue: act.rawValue + 1) { go(a, now) } else { end(.finished) }
    }

    public func tick(now: TimeInterval) {
        guard let m = model else { return }
        if now - began >= Show.limit { return end(.timeUp) }
        if step < act.steps(m), now - stepped >= Show.stepEvery {
            step += 1
            stepped = now
            stage.draw(act, step: step)
        }
    }

    public func end(_ why: End) {
        guard on else { return }
        model = nil
        lastEnd = why
        stage.closeShow()
    }
}
