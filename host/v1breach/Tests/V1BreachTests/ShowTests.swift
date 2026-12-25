@testable import BreachCore
import XCTest

/// Every way the takeover ends: the windows go, the V1 hears "show off" once, and nothing comes back.
final class ShowTests: XCTestCase {
    private func ends(_ why: Show.End, says: Bool = true, _ f: (Bench) -> Void, line: UInt = #line) {
        let b = Bench()
        b.showing()
        f(b)
        XCTAssertFalse(b.stage.isOpen, line: line)
        XCTAssertFalse(b.session.show.on, line: line)
        XCTAssertEqual(b.session.show.lastEnd, why, line: line)
        XCTAssertEqual(b.news().starting("show"), says ? ["show off"] : [], line: line)
        let drawn = b.stage.drawn.count
        b.pass(5)
        XCTAssertEqual(b.stage.drawn.count, drawn, line: line)
        XCTAssertEqual(b.mac.did.filter { $0 != "let go" }, [], "the show itself does nothing", line: line)
    }

    func testTheV1EndsIt() { ends(.v1Said) { $0.v1("show end") } }
    func testNextAfterTheLastAct() { ends(.finished) { b in SceneAct.allCases.forEach { _ in b.v1("show next") } } }
    func testEsc() { ends(.escape) { $0.session.endShow(.escape, $0.now) } }
    func testAClick() { ends(.clicked) { $0.session.endShow(.clicked, $0.now) } }
    func testAnotherProgram() { ends(.otherApp) { $0.session.endShow(.otherApp, $0.now) } }
    func testTheScreensChange() { ends(.screens) { $0.session.endShow(.screens, $0.now) } }
    func testNinetySeconds() {
        ends(.timeUp) { b in
            b.pass(89.75)
            XCTAssertTrue(b.stage.isOpen)
            b.pass(0.5)
        }
    }
    func testSilence() { ends(.silence) { $0.pass(6, quiet: true) } }
    func testTheCable() { ends(.cableOut, says: false) { $0.session.linkDown(now: $0.now) } }
    func testARestart() { ends(.restarted) { $0.v1("hi 1") } }
    func testANewAttempt() { ends(.restarted) { $0.v1("breach start") } }
    func testTheHelperEnds() { ends(.quit) { $0.session.shutdown(now: $0.now) } }

    func testActsBuildUpSlowlyAndStandStill() {
        let b = Bench()
        b.showing()
        b.pass(5)
        XCTAssertEqual(b.stage.drawn, (0...6).map { "target \($0)" }, "then nothing moves until the V1 says so")
        b.v1("show next")
        b.pass(1)
        XCTAssertEqual(Array(b.stage.drawn.suffix(3)), ["map 0", "map 1", "map 2"])
        for _ in 0..<4 { b.v1("show next") }
        XCTAssertEqual(b.session.show.act, .reveal)
        XCTAssertTrue(b.stage.isOpen)
        XCTAssertEqual(b.news().starting("show"), [])
    }

    func testItCanComeAgain() {
        let b = Bench()
        b.showing()
        b.v1("show start", "show end", "show end", "show start")
        XCTAssertEqual(b.news(), ["show on", "show off", "show on"])
        XCTAssertEqual(b.session.show.act, .target)
    }

    func testNobodyThereToSeeIt() {
        let b = Bench()
        b.won()
        b.stage.canOpen = false
        b.v1("show start", "show next")
        XCTAssertEqual(b.news(), ["show off", "show off"])
        XCTAssertEqual(b.stage.drawn, [])
    }

    func testThePanelMakesRoom() {
        let b = Bench()
        b.showing()
        XCTAssertEqual(b.stage.panels.last, .some(nil))
    }
}
