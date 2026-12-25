@testable import BreachCore
import XCTest

/// The real ADBLink with a shell script in adb's place and FIFOs in a temporary
/// folder. The real adb is never started.
final class LinkTests: XCTestCase {
    private var dir: URL!, link: ADBLink!, events: [LinkEvent] = []
    private var toV1: String { dir.path + "/in" }
    private var fromV1: String { dir.path + "/out" }

    override func setUpWithError() throws {
        dir = URL(fileURLWithPath: "/tmp/v1breach-test-\(UUID().uuidString.prefix(8))")
        try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let adb = dir.appendingPathComponent("adb")
        /* "-s SERIAL shell SCRIPT", run by sh as the V1's would */
        try "#!/bin/sh\necho \"$1 $2 $3\" >> \"$(dirname \"$0\")/calls\"\nexec /bin/sh -c \"$4\"\n".write(to: adb, atomically: true, encoding: .utf8)
        chmod(adb.path, 0o755)
        var c = ADBLink.Config(adb: adb.path)
        (c.serial, c.toV1, c.fromV1, c.retry) = ("fake", toV1, fromV1, 0.2)
        link = ADBLink(config: c)
        link.onEvent = { [unowned self] in events.append($0) }
    }

    override func tearDownWithError() throws {
        link.stop()
        try FileManager.default.removeItem(at: dir)
    }

    private func wait(_ what: String, _ s: TimeInterval = 5, line: UInt = #line, _ ok: () -> Bool) {
        let end = Date().addingTimeInterval(s)
        while !ok(), Date() < end { RunLoop.main.run(until: Date().addingTimeInterval(0.02)) }
        XCTAssertTrue(ok(), what, line: line)
    }

    /// Processes that still hold this test's FIFOs.
    private func left() -> String {
        let p = Process(), o = Pipe()
        p.executableURL = URL(fileURLWithPath: "/usr/bin/pgrep")
        p.arguments = ["-f", dir.lastPathComponent]
        p.standardOutput = o
        try? p.run()
        let d = o.fileHandleForReading.readDataToEndOfFile()
        p.waitUntilExit()
        return String(decoding: d, as: UTF8.self)
    }

    /// The player's end: both FIFOs open, never blocking.
    private final class Player {
        let i: Int32, o: Int32
        private var b = LineBuffer()
        init(_ toV1: String, _ fromV1: String) {
            mkfifo(toV1, 0o600)
            mkfifo(fromV1, 0o600)
            i = open(toV1, O_RDWR | O_NONBLOCK)
            o = open(fromV1, O_RDWR | O_NONBLOCK)
        }
        func say(_ s: String) { _ = write(o, s, s.utf8.count) }
        func heard() -> [String] {
            var d = [UInt8](repeating: 0, count: 4096)
            let n = read(i, &d, d.count)
            return n > 0 ? b.feed(Data(d[0..<n])) : []
        }
        deinit { close(i); close(o) }
    }

    func testBothWaysAndNothingLeftBehind() {
        let p = Player(toV1, fromV1)
        link.start()
        wait("up") { events == [.up] }
        p.say("hi 1\r\nalive\n")
        wait("lines") { events == [.up, .line("hi 1"), .line("alive")] }
        link.send("hello 1 5 MacBook Air")
        link.send("alive")
        var got: [String] = []
        wait("heard") { got += p.heard(); return got.count == 2 }
        XCTAssertEqual(got, ["hello 1 5 MacBook Air", "alive"])
        XCTAssertNotEqual(left(), "")
        link.stop()
        wait("no cat, no sh") { left() == "" }
        XCTAssertEqual(try? String(contentsOf: dir.appendingPathComponent("calls"), encoding: .utf8), "-s fake shell\n", "one shell")
    }

    func testWaitsForThePlayer() {
        link.start()
        wait("nobody") { !events.isEmpty }
        wait("tried again") { ((try? String(contentsOf: dir.appendingPathComponent("calls"), encoding: .utf8)) ?? "").split(separator: "\n").count >= 3 }
        XCTAssertEqual(events.count, 1, "said once, not every time")
        let p = Player(toV1, fromV1)
        wait("up") { events.last == .up }
        p.say("alive\n")
        wait("line") { events.last == .line("alive") }
    }

    func testRelinkMakesAFreshOne() {
        let p = Player(toV1, fromV1)
        link.start()
        wait("up") { events.last == .up }
        link.relink()
        wait("down") { events.contains { if case .down = $0 { return true } else { return false } } }
        wait("up again") { events.last == .up }
        link.send("alive")
        var got: [String] = []
        wait("heard") { got += p.heard(); return got.contains("alive") }
        XCTAssertEqual(left().split(separator: "\n").count <= 4, true)
    }

    func testNoAdbAtAll() {
        var c = ADBLink.Config(adb: dir.path + "/missing")
        c.retry = 0.1
        let l = ADBLink(config: c)
        var e: [LinkEvent] = []
        l.onEvent = { e.append($0) }
        l.start()
        wait("told") { !e.isEmpty }
        RunLoop.main.run(until: Date().addingTimeInterval(0.4))
        XCTAssertEqual(e, [.down("adb does not start")])
        l.stop()
    }

    func testTheCommandLine() {
        var c = ADBLink.Config(adb: "adb")
        XCTAssertEqual(ADBLink.arguments(c).map { Array($0.prefix(3)) }, ["-s", "ingenic_2233", "shell"])
        XCTAssertTrue(ADBLink.script(c).hasPrefix("stty -echo"))
        for bad in ["", "-x", "a b", "$(reboot)", "a;b"] {
            c.serial = bad
            XCTAssertNil(ADBLink.arguments(c), bad)
        }
        XCTAssertEqual(ADBLink.locate(environment: ["PATH": "/a:/b"], isExecutable: { $0 == "/b/adb" }), "/b/adb")
        XCTAssertNil(ADBLink.locate(environment: [:], isExecutable: { _ in false }))
    }
}
