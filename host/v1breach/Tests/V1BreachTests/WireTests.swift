@testable import BreachCore
import XCTest

final class WireTests: XCTestCase {
    func testEveryLineOfTheV1() {
        let good: [(String, FromV1)] = [
            ("hi 1", .hi), ("alive", .alive), ("breach start", .breachStart), ("breach won", .breachWon),
            ("breach lost", .breachLost), ("breach quit", .breachQuit),
            ("breach node 3 12 Visual Studio Code", .breachNode(taken: 3, of: 12, name: "Visual Studio Code")),
            ("breach node 0 4 adb", .breachNode(taken: 0, of: 4, name: "adb")),
            ("breach trace 0", .breachTrace(0)), ("breach trace 100", .breachTrace(100)),
            ("do lock", .act("lock", nil)), ("do volume 40", .act("volume", 40)), ("do d1vol 7", .act("d1vol", 7)),
            ("show start", .showStart), ("show next", .showNext), ("show end", .showEnd),
        ]
        for (l, m) in good { XCTAssertEqual(FromV1(line: l), m, l) }
    }

    func testBadLinesAreNothing() {
        for l in ["", " ", "hi", "hi 2", "hi 11", "hi 1 ", " hi 1", "HI 1", "alive now", "breach", "breach WON", "breach won ", "breach wonder",
                  "breach node 1 12", "breach node 5 4 adb", "breach node 1 13 adb", "breach node 1 0 adb", "breach node -1 4 adb",
                  "breach node 1 4 ", "breach node x 4 adb", "breach trace", "breach trace 101", "breach trace -1", "breach trace 1 2", "breach trace +5",
                  "breach trace 5.0", "do", "do ", "do  volume 4", "do Volume 4", "do vol;ls", "do ../x", "do volume -4", "do volume 1000",
                  "do volume 99999999999999999999", "do volume 4 5", "do thisistoolong1", "do say hello", "do lock\u{1}", "do volume ４",
                  "show", "show me", "gate open", "gate shut", "did volume ok", "$(reboot)", "alive\r"] {
            XCTAssertNil(FromV1(line: l), "\"\(l)\"")
        }
        XCTAssertNil(FromV1(line: "breach node 1 4 " + String(repeating: "a", count: 184)), "200 bytes with its end is the most")
        XCTAssertNotNil(FromV1(line: "breach node 1 4 " + String(repeating: "a", count: 183)))
    }

    func testBytesBecomeLines() {
        var b = LineBuffer()
        XCTAssertEqual(b.feed(Data("hi".utf8)), [])
        XCTAssertEqual(b.feed(Data(" 1\r\nalive\n\n\r\nshow".utf8)), ["hi 1", "alive"])
        XCTAssertEqual(b.feed(Data(" end\r\r\n".utf8)), ["show end"])
        /* a letter of three bytes, cut by the wire */
        let u = Array("breach node 1 4 Thế\n".utf8)
        XCTAssertEqual(b.feed(Data(u[..<20])), [])
        XCTAssertEqual(b.feed(Data(u[20...])), ["breach node 1 4 Thế"])
    }

    func testBadBytesTakeOnlyTheirOwnLine() {
        var b = LineBuffer()
        XCTAssertEqual(b.feed(Data([0xFF, 0xFE, 0x0A] + Array("alive\n".utf8))), ["alive"])
        XCTAssertEqual(b.feed(Data([0xC3, 0x0A])), [], "half a letter")
        let nul = b.feed(Data(Array("alive".utf8) + [0, 0x0A] + Array("hi 1\n".utf8)))
        XCTAssertEqual(nul.compactMap(FromV1.init(line:)), [.hi], "a NUL does not make \"alive\"")
    }

    func testOverlongLines() {
        var b = LineBuffer()
        XCTAssertEqual(b.feed(Data((String(repeating: "x", count: 199) + "\n").utf8)).map(\.count), [199])
        XCTAssertEqual(b.feed(Data((String(repeating: "x", count: 200) + "\nalive\n").utf8)), ["alive"])
        for _ in 0..<50 { XCTAssertEqual(b.feed(Data(repeating: 0x61, count: 10_000)), []) }       /* does not grow */
        XCTAssertEqual(b.feed(Data("do lock\nshow end\n".utf8)), ["show end"], "the tail of a long line is no command")
    }

    func testNoiseNeverPasses() {
        var g = SystemRandomNumberGenerator(), b = LineBuffer()
        for _ in 0..<300 {
            let d = Data((0..<400).map { _ in UInt8.random(in: 0...255, using: &g) })
            for l in b.feed(d) { XCTAssertLessThan(l.utf8.count, Wire.maxLine); _ = FromV1(line: l) }
        }
    }

    func testWhatTheMacSays() {
        XCTAssertEqual(ToV1.hello(seed: 9, model: "MacBook Air").lines, ["hello 1 9 MacBook Air"])
        XCTAssertEqual(ToV1.fact(.power, "cable").lines, ["fact power cable"])
        XCTAssertEqual(ToV1.nodes([Node(kind: .port, port: 5000, name: "ControlCenter"), Node(kind: .app, port: 7, name: "Safari")]).lines,
                       ["nodes 2", "node port 5000 ControlCenter", "node app 0 Safari"])
        XCTAssertEqual(ToV1.acts([Act(id: "lock", kind: .tap, title: "Lock the Mac")]).lines, ["acts 1", "act lock tap Lock the Mac"])
        XCTAssertEqual(ToV1.opts("front", ["Safari", "Notes"]).lines, ["opts front 2", "opt front 0 Safari", "opt front 1 Notes"])
        XCTAssertEqual(ToV1.val("volume", 40).lines, ["val volume 40"])
        XCTAssertEqual([ToV1.gate(.shut), .gate(.open), .gate(.wait(30))].flatMap(\.lines), ["gate shut", "gate open", "gate wait 30"])
        XCTAssertEqual([ToV1.did("lock", no: nil), .did("lock", no: "Not\nnow")].flatMap(\.lines), ["did lock ok", "did lock no Not now"])
        XCTAssertEqual([ToV1.show(true), .show(false), .alive].flatMap(\.lines), ["show on", "show off", "alive"])
    }

    func testNothingTheMacSaysIsTooLongOrTwoLines() {
        for evil in [String(repeating: "ế", count: 400), "a\nb\rgate open", String(repeating: "👩‍👩‍👧‍👦", count: 90), "e" + String(repeating: "\u{301}", count: 500)] {
            let all: [ToV1] = [.hello(seed: .max, model: evil), .fact(.battery, evil), .nodes([Node(kind: .port, port: 65535, name: evil)]),
                               .acts([Act(id: "abcdefghijkl", kind: .level, title: evil)]), .opts("abcdefghijkl", [evil]), .did("abcdefghijkl", no: evil)]
            for l in all.flatMap(\.lines) {
                XCTAssertLessThan(l.utf8.count, Wire.maxLine)
                XCTAssertFalse(l.unicodeScalars.contains { $0.value < 32 || $0.value == 127 }, l)
            }
        }
    }

    func testNodeNamesFit() {
        XCTAssertEqual(Node(kind: .app, port: 0, name: "Visual Studio Code").name, "Visual Studio Code")
        XCTAssertEqual(Node(kind: .app, port: 0, name: "Cài đặt hệ thống").name, "Cài đặt hệ", "whole words")
        XCTAssertEqual(Node(kind: .port, port: 1, name: "logioptionsplus_agent_helper").name, "logioptionsplus_agent_h")
        for s in [String(repeating: "ế", count: 30), "abế" + String(repeating: "ệ", count: 30), String(repeating: "👩‍👩‍👧‍👦", count: 3), String(repeating: "aạ", count: 20)] {
            let n = Node(kind: .app, port: 0, name: s).name
            XCTAssertTrue((1...Wire.maxNodeName).contains(n.utf8.count), "\(n.utf8.count)")
            XCTAssertFalse(n.contains("\u{FFFD}"))
        }
    }
}
