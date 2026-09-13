@testable import BreachCore
import BreachScene
import XCTest

/// Does the work at once, or keeps it until `finish()`.
final class HandWork: Work {
    var holds = false
    private var held: [() -> Void] = []
    private(set) var remote: [Bool] = []
    func run(remote r: Bool, _ job: @escaping () -> Void, done: @escaping () -> Void) {
        remote.append(r)
        if holds { held.append { job(); done() } } else { job(); done() }
    }
    func finish() {
        let h = held
        held = []
        h.forEach { $0() }
    }
}

/// A session with a made-up Mac, a clock that is moved by hand, and all it said.
final class Bench {
    let mac = PretendMac(), stage = PretendStage(), work = HandWork()
    let profile = FixedProfile(model: "MacBook Air", facts: Sample.facts, nodes: Sample.nodes)
    let session: Session
    var said: [String] = [], relinks = 0, now: TimeInterval = 1000

    init(home: HomeDevices? = nil) {
        session = Session(profile: profile, engine: ActionEngine(mac: mac, home: home), work: work, stage: stage, seed: { 77 })
        session.send = { [unowned self] in said.append($0) }
        session.relink = { [unowned self] in relinks += 1 }
    }

    /// What was said since the last look.
    func news() -> [String] {
        defer { said = [] }
        return said
    }

    func v1(_ lines: String...) { lines.forEach { session.receive($0, now: now) } }

    /// Time goes by; the player gives its sign of life unless `quiet`.
    func pass(_ s: TimeInterval, quiet: Bool = false) {
        let end = now + s
        while now < end - 0.001 {
            now += 0.25
            if !quiet, now.truncatingRemainder(dividingBy: 2) == 0 { v1("alive") }
            session.tick(now: now)
        }
    }

    func up() {
        session.linkUp(now: now)
        v1("hi 1")                                  /* the player says it on every new way */
    }

    func won() {
        up()
        v1("breach start", "breach won")
        _ = news()
    }

    func showing() {
        won()
        v1("show start")
        XCTAssertEqual(news(), ["show on"])
        XCTAssertTrue(stage.isOpen)
    }
}

extension Array where Element == String {
    func starting(_ p: String) -> [String] { filter { $0.hasPrefix(p) } }
}
