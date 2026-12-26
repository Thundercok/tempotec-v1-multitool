@testable import BreachCore
import XCTest

final class ActionTests: XCTestCase {

    func testEveryActionReachesTheMac() {
        let b = Bench()
        b.won()
        let all: [(String, String)] = [
            ("volume 33", "volume 33"), ("mute 1", "mute true"), ("mute 0", "mute false"), ("output 1", "output 88"),
            ("play", "press playPause"), ("next", "press next"), ("prev", "press previous"), ("front 0", "front 501"), ("hide", "hide"),
            ("bright 60", "light 60"), ("awake 1", "awake true"), ("awake 0", "awake false"),
            ("dark", "dark"), ("lock", "lock"), ("wifi 0", "wifi false"), ("wifi 1", "wifi true"),
        ]
        let walk = ["mute true", "press playPause", "dark", "lock"]
        XCTAssertEqual(Set(all.map { $0.0.split(separator: " ")[0] }).count, Actions.table.count - 1, "only walkaway is left out here")
        for (line, _) in all {
            b.v1("do " + line)
            XCTAssertEqual(b.news().starting("did"), ["did \(line.split(separator: " ")[0]) ok"])
        }
        b.v1("do walkaway")
        XCTAssertEqual(b.news().starting("did"), ["did walkaway ok"])
        XCTAssertEqual(b.mac.did, all.map(\.1) + walk)
    }

    func testAReasonIsPassedOn() {
        let b = Bench()
        b.won()
        b.mac.refuses = "The Mac said no"
        for a in Actions.table {
            b.v1(a.kind == .tap ? "do \(a.id)" : "do \(a.id) 1")
            XCTAssertEqual(b.news().starting("did"), ["did \(a.id) no The Mac said no"])
        }
    }

    func testBadValues() {
        let b = Bench()
        b.won()
        for l in ["volume", "volume 101", "mute", "mute 2", "front", "front 3", "output 2", "wifi", "wifi 2", "say 0", "sound", "bright 999", "nothing", "d9play", "rm"] {
            b.v1("do " + l)
            XCTAssertEqual(b.news().starting("did \(l.split(separator: " ")[0]) no ").count, 1, l)
        }
        XCTAssertEqual(b.mac.did, [])
    }

    func testTheNewValueFollows() {
        let b = Bench()
        b.won()
        b.v1("do volume 12", "do output 1", "do front 2")
        b.pass(0.25)
        XCTAssertEqual(b.news(), ["did volume ok", "did output ok", "did front ok", "val output 1", "val front 2"], "a level rests: the key may still be held")
        b.pass(1.5)
        XCTAssertEqual(b.news().starting("val"), ["val volume 12"])
    }

    func testWhatIsNotAllowedIsNotOnTheList() {
        let b = Bench()
        b.mac.mayPressKeys = false
        (b.mac.volume, b.mac.brightness, b.mac.canLock) = (nil, nil, false)
        b.mac.outputs.removeLast()
        let ids = b.engineCatalog.acts.map(\.id)
        for id in ["play", "next", "prev", "volume", "bright", "lock", "output"] { XCTAssertFalse(ids.contains(id), id) }
        b.won()
        b.v1("do play", "do lock")
        XCTAssertEqual(b.news(), ["did play no The Mac does not let v1breach press keys", "did lock no Not possible on this Mac now"])
        XCTAssertEqual(b.mac.did, [])
    }

    /// The V1 picks from the list it was shown; a program that came or went since does not shift it.
    func testAPickMeansWhatWasShown() {
        let b = Bench()
        b.won()
        b.mac.dockApps.remove(at: 0)
        b.v1("do front 1")
        XCTAssertEqual(b.mac.did, ["front 502"])
        b.v1("do front 0")
        XCTAssertEqual(b.news().last, "did front no It is not there any more")
    }

    func testTheListIsWellFormed() {
        let b = Bench()
        b.mac.dockApps = (0..<40).map { Choice(token: $0, title: "Program \($0)") }
        let c = b.engineCatalog
        XCTAssertEqual(c.opts["front"]?.count, ActionEngine.mostOptions)
        XCTAssertEqual(Set(c.acts.map(\.id)).count, c.acts.count)
        for a in c.acts {
            XCTAssertTrue(Wire.isID(a.id))
            XCTAssertEqual(a.kind == .pick, c.opts[a.id] != nil)
            if a.kind == .level || a.kind == .flip { XCTAssertNotNil(c.vals[a.id], a.id) }
            if a.kind == .tap { XCTAssertNil(c.vals[a.id]) }
        }
    }

    func testANewListBringsItsOptionsAndValues() {
        let b = Bench()
        let old = b.engineCatalog
        XCTAssertEqual(old.news(since: old), [])
        b.mac.canLock = false
        let s = b.engineCatalog.news(since: old).flatMap(\.lines)
        XCTAssertEqual(s.first, "acts \(Actions.table.count - 1)")
        XCTAssertTrue(s.contains("val volume 40") && s.contains("opts front 3"))
    }
}

private extension Bench {
    var engineCatalog: Catalog { ActionEngine(mac: mac).catalog() }
}
