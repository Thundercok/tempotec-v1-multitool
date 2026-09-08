import BreachCore
@testable import v1breach
import XCTest

/// The built command with a scripted player on its stdin and stdout. Always with
/// `--pretend`: nothing is done to this Mac.
final class CommandTests: XCTestCase {
    private var p: Process!, input: Pipe!
    private var said: [String] = [], notes = ""
    private let lock = NSLock()

    private func run(_ args: [String]) throws {
        p = Process()
        input = Pipe()
        let o = Pipe(), e = Pipe()
        p.executableURL = Bundle(for: CommandTests.self).bundleURL.deletingLastPathComponent().appendingPathComponent("v1breach")
        p.arguments = args
        (p.standardInput, p.standardOutput, p.standardError) = (input, o, e)
        var b = LineBuffer()
        o.fileHandleForReading.readabilityHandler = { [self] h in
            let l = b.feed(h.availableData)
            lock.withLock { said += l }
        }
        e.fileHandleForReading.readabilityHandler = { [self] h in
            let t = String(decoding: h.availableData, as: UTF8.self)
            lock.withLock { notes += t }
        }
        try p.run()
    }

    override func tearDown() {
        if let p, p.isRunning { p.terminate() }
    }

    private func say(_ l: String...) { input.fileHandleForWriting.write(Data(l.map { $0 + "\n" }.joined().utf8)) }

    /// Waits for a line after the ones already looked at.
    private var at = 0
    @discardableResult
    private func hear(_ l: String, _ s: TimeInterval = 5, line: UInt = #line) -> Bool {
        let end = Date().addingTimeInterval(s)
        while Date() < end {
            let all = lock.withLock { said }
            if let i = all[at...].firstIndex(where: { $0 == l || (l.hasSuffix("*") && $0.hasPrefix(l.dropLast())) }) {
                at = i + 1
                return true
            }
            usleep(10_000)
        }
        XCTFail("never said: \(l)", line: line)
        return false
    }

    func testTheFirstWordsAndARestart() throws {
        try run(["--stdio", "--pretend"])
        hear("hello 1 *")
        hear("gate shut")
        hear("fact os *")
        hear("nodes 12")
        hear("acts \(Actions.table.count)")
        say("hi 1")
        hear("hello 1 *")
        hear("gate shut")
        hear("nodes 12")
    }

    func testTheWholeGame() throws {
        try run(["--stdio", "--pretend"])
        hear("hello 1 *")
        hear("gate shut")
        hear("act volume level Volume")
        say("alive", "do lock")
        hear("did lock no Break in first")
        say("breach start", "breach node 1 12 Safari", "breach trace 20", "garbage \u{7}", String(repeating: "x", count: 5000), "breach won")
        hear("gate open")
        say("do volume 25")
        hear("did volume ok")
        hear("val volume 25")
        say("do say 0")
        hear("did say ok")
        say("show start")
        hear("show on")
        for _ in SceneAct.allCases { say("show next") }
        hear("show off")
        hear("alive")
        say("do sound")
        try input.fileHandleForWriting.close()
        hear("did sound ok")
        p.waitUntilExit()
        XCTAssertEqual(p.terminationStatus, 0)
        let n = lock.withLock { notes }
        for t in ["pretend: volume 25", "pretend: speak \(Actions.sentences[0])", "pretend: takeover up, 12 nodes", "pretend: act reveal", "pretend: takeover down"] {
            XCTAssertTrue(n.contains(t), t)
        }
        XCTAssertFalse(n.contains("pretend: lock"))
        XCTAssertTrue(lock.withLock { said }.allSatisfy { $0.utf8.count < Wire.maxLine })
    }

    func testASignalEndsItCleanly() throws {
        try run(["--stdio", "--pretend"])
        hear("acts *")
        say("breach start", "breach won", "show start")
        hear("show on")
        p.terminate()
        p.waitUntilExit()
        XCTAssertEqual(p.terminationReason, .exit)
        XCTAssertEqual(p.terminationStatus, 0)
        hear("show off")
    }

    func testTheOptions() {
        XCTAssertNil(Options(["--what"]))
        XCTAssertNil(Options(["--serial"]))
        XCTAssertEqual(Options(["--serial", "x", "--stdio"])?.serial, "x")
        let o = Options([])!
        XCTAssertFalse(o.looksAtHome([:], root: false))
        XCTAssertTrue(o.looksAtHome(["TERM_PROGRAM": "Apple_Terminal"], root: false))
        XCTAssertTrue(o.looksAtHome(["SSH_CONNECTION": "x"], root: false))
        XCTAssertTrue(Options(["--home"])!.looksAtHome([:], root: false))
        XCTAssertFalse(Options(["--no-home"])!.looksAtHome(["SSH_CONNECTION": "x"], root: true))
    }
}
