@testable import BreachCore
import XCTest

final class SessionTests: XCTestCase {
    func testTheFirstWords() {
        let b = Bench()
        b.session.linkUp(now: b.now)
        let s = b.news()
        XCTAssertEqual(s.first, "hello 1 77 MacBook Air")
        XCTAssertEqual(s[1], "gate shut")
        XCTAssertEqual(s.starting("fact ").count, FactKey.allCases.count)
        XCTAssertEqual(s.starting("nodes "), ["nodes 12"])
        XCTAssertEqual(s.starting("node ").count, 12)
        XCTAssertEqual(s.starting("acts "), ["acts \(Actions.table.count)"])
        XCTAssertEqual(s.starting("act ").count, Actions.table.count)
        XCTAssertTrue(s.contains("val volume 40"))
        XCTAssertFalse(s.contains { $0.hasPrefix("did") || $0.hasPrefix("show") })
    }

    func testNothingIsSaidWithoutALink() {
        let b = Bench()
        b.v1("hi 1", "breach start", "breach won", "do lock", "show start")
        b.pass(20)
        XCTAssertEqual(b.said, [])
        XCTAssertEqual(b.mac.did, [])
    }

    func testAliveEveryTwoSeconds() {
        let b = Bench()
        b.up()
        _ = b.news()
        b.pass(20)
        XCTAssertEqual(b.news().filter { $0 == "alive" }.count, 10)
    }

    func testAChangeIsTold() {
        let b = Bench()
        b.up()
        _ = b.news()
        b.profile.now.app = "Safari"
        b.mac.volume = 55
        b.mac.dockApps.append(Choice(token: 504, title: "Mail"))
        b.pass(1.25)
        let s = b.news()
        XCTAssertTrue(s.contains("fact app Safari"))
        XCTAssertTrue(s.contains("val volume 55"))
        XCTAssertTrue(s.contains("opts front 4") && s.contains("opt front 3 Mail"))
        XCTAssertFalse(s.contains { $0.hasPrefix("acts") || $0.hasPrefix("nodes") })
    }

    // MARK: the gate

    func testNoActionBeforeTheGateIsOpen() {
        let b = Bench()
        b.up()
        _ = b.news()
        b.v1("do lock", "do volume 5")
        XCTAssertEqual(b.news(), ["did lock no Break in first", "did volume no Break in first"])
        b.v1("breach start", "breach node 1 12 adb", "do lock", "show start")
        XCTAssertEqual(b.news(), ["did lock no Break in first", "show off"])
        XCTAssertEqual(b.mac.did, [])
        XCTAssertFalse(b.stage.isOpen)
    }

    func testWonOpensIt() {
        let b = Bench()
        b.up()
        _ = b.news()
        b.v1("breach start", "breach won")
        XCTAssertEqual(b.news(), ["gate open"])
        b.v1("do lock")
        XCTAssertEqual(b.news(), ["did lock ok"])
        XCTAssertEqual(b.mac.did, ["lock"])
    }

    func testWonOutOfNowhereDoesNot() {
        let b = Bench()
        b.up()
        _ = b.news()
        b.v1("breach won")
        XCTAssertEqual(b.news(), ["gate shut"])
        b.v1("breach start", "breach quit", "breach won", "do lock")
        XCTAssertEqual(b.news(), ["gate shut", "did lock no Break in first"])
    }

    func testANewAttemptShutsIt() {
        let b = Bench()
        b.won()
        b.v1("breach start", "do lock")
        XCTAssertEqual(b.news(), ["gate shut", "did lock no Break in first"])
    }

    func testLostMeansHalfAMinute() {
        let b = Bench()
        b.up()
        b.v1("breach start")
        _ = b.news()
        b.v1("breach lost")
        XCTAssertEqual(b.news(), ["gate wait 30"])
        b.pass(10)
        _ = b.news()
        b.v1("breach start", "breach won", "do lock")
        XCTAssertEqual(b.news(), ["gate wait 20", "gate wait 20", "did lock no Break in first"])
        b.v1("hi 1")
        XCTAssertEqual(b.news().starting("gate"), ["gate wait 20"], "starting anew does not help")
        b.pass(20)
        XCTAssertEqual(b.news().starting("gate"), ["gate shut"])
        b.v1("breach start", "breach won")
        XCTAssertEqual(b.news(), ["gate open"])
    }

    // MARK: silence, restarts, gaps

    func testSixSecondsOfSilenceShutTheGate() {
        let b = Bench()
        b.won()
        b.pass(5.75, quiet: true)
        XCTAssertTrue(b.session.gateOpen)
        XCTAssertEqual(b.relinks, 0)
        b.pass(0.25, quiet: true)
        XCTAssertFalse(b.session.gateOpen)
        XCTAssertEqual(b.mac.did, ["let go"], "a dimmed screen gets its light back")
        XCTAssertEqual(b.relinks, 1)
        XCTAssertEqual(b.news().starting("gate"), ["gate shut"])
        b.pass(6, quiet: true)
        XCTAssertEqual(b.relinks, 2, "and again while it stays quiet")
    }

    func testAnyLineIsASignOfLife() {
        let b = Bench()
        b.won()
        for _ in 0..<5 {
            b.pass(5, quiet: true)
            b.v1("nonsense")
        }
        XCTAssertTrue(b.session.gateOpen)
    }

    func testHiStartsAnew() {
        let b = Bench()
        b.showing()
        b.v1("hi 1")
        let s = b.news()
        XCTAssertEqual(Array(s.prefix(3)), ["show off", "hello 1 77 MacBook Air", "gate shut"])
        XCTAssertEqual(s.starting("nodes "), ["nodes 12"])
        XCTAssertEqual(s.starting("fact ").count, 14)
        XCTAssertFalse(b.stage.isOpen)
        b.v1("do lock")
        XCTAssertEqual(b.news(), ["did lock no Break in first"])
    }

    func testAShortGapKeepsTheGate() {
        let b = Bench()
        b.won()
        b.session.linkDown(now: b.now)
        b.v1("do lock")
        b.pass(3, quiet: true)
        XCTAssertEqual(b.said, [])
        b.session.linkUp(now: b.now)
        XCTAssertEqual(b.news()[1], "gate open")
        b.v1("do lock")
        XCTAssertEqual(b.mac.did, ["lock"])
    }

    func testALongGapDoesNot() {
        let b = Bench()
        b.won()
        b.session.linkDown(now: b.now)
        b.pass(7, quiet: true)
        b.session.linkUp(now: b.now)
        XCTAssertEqual(b.news()[1], "gate shut")
    }

    func testAnswersFromBeforeARestartAreDropped() {
        let b = Bench()
        b.won()
        b.work.holds = true
        b.v1("do sound", "hi 1")
        _ = b.news()
        b.work.finish()
        XCTAssertFalse(b.news().contains { $0.hasPrefix("did") })
    }

    func testAFloodIsRefused() {
        let b = Bench()
        b.won()
        b.work.holds = true
        for _ in 0..<12 { b.v1("do sound") }
        XCTAssertEqual(b.news(), Array(repeating: "did sound no The Mac is busy", count: 4))
        b.work.finish()
        XCTAssertEqual(b.news().filter { $0 == "did sound ok" }.count, 8)
        b.v1("do sound")
        XCTAssertEqual(b.mac.did.count, 8)
    }

    func testShutdownLetsGo() {
        let b = Bench()
        b.showing()
        b.session.shutdown(now: b.now)
        XCTAssertFalse(b.stage.isOpen)
        XCTAssertEqual(b.session.show.lastEnd, .quit)
        XCTAssertEqual(b.news(), ["show off"])
        XCTAssertEqual(b.mac.did, ["let go"])
    }

    // MARK: the defender's panel

    func testThePanelFollowsThePuzzle() {
        let b = Bench()
        b.up()
        b.v1("breach start", "breach node 1 12 Safari", "breach trace 35", "breach trace 35", "breach won")
        XCTAssertEqual(b.stage.panels.count, 4, "nothing is drawn twice")
        XCTAssertEqual(b.stage.panels[2]?.taken, 1)
        XCTAssertEqual(b.stage.panels[2]?.trace, 35)
        XCTAssertEqual(b.stage.panels[2]?.last, "Safari")
        XCTAssertEqual(b.stage.panels[3]?.end, .won)
        b.pass(4.75)
        XCTAssertEqual(b.stage.panels.count, 4)
        b.pass(0.5)
        XCTAssertEqual(b.stage.panels.last, .some(nil))
    }

    func testThePanelGoesWhenTheV1Does() {
        let b = Bench()
        b.up()
        b.v1("breach start")
        b.pass(6.25, quiet: true)
        XCTAssertEqual(b.stage.panels.last, .some(nil))
    }
}
