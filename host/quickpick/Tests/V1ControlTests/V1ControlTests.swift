import XCTest
@testable import V1Control

final class ProtocolTests: XCTestCase {
    func testParseAcceptsPlayerGrammar() {
        for line in ["toggle", "play", "pause", "next", "prev", "now", "status",
                     "vol +", "vol -", "vol 0", "vol 9999", "eq off", "eq 3",
                     "xf off", "xf high", "xf 2", "rg album", "screen toggle"] {
            XCTAssertNotNil(CtlCommand(parsing: line), line)
        }
    }

    func testParseRefusesEverythingElse() {
        for line in ["", "jump", "vol", "vol 10000", "vol -5", "vol 1;reboot", "xf 4", "rg loud",
                     "next now", "eq", "screen dim", "toggle extra", "vol 1 2", "status #12"] {
            XCTAssertNil(CtlCommand(parsing: line), line)
        }
    }

    func testRangeChecks() {
        XCTAssertNil(CtlCommand.volume(-1))
        XCTAssertNil(CtlCommand.volume(10000))
        XCTAssertEqual(CtlCommand.volume(25)?.description, "vol 25")
        XCTAssertEqual(CtlCommand.eq(profile: 0)?.description, "eq 0")
        XCTAssertEqual(CtlCommand.crossfeed(.medium).description, "xf medium")
        XCTAssertEqual(CtlCommand.replayGain(.track).description, "rg track")
    }

    /* The format player/src/remote.c writes (rc_format_state). */
    static let sampleState = """
    req=1234567
    ok=1
    err=
    state=playing
    vol=42
    vol_max=100
    track=/media/sd/Music/Artist - Song.flac
    eq_on=1
    eq_name=Prof B
    xf=2
    rg=1
    screen=0
    usb=off
    eq.count=2
    eq.0=Prof A
    eq.1=Prof B
    """

    func testStateParsing() {
        let s = DeviceState(parsing: Self.sampleState)
        XCTAssertEqual(s.playback, .playing)
        XCTAssertEqual(s.volume, 42)
        XCTAssertEqual(s.volumeMax, 100)
        XCTAssertEqual(s.trackTitle, "Artist - Song")
        XCTAssertTrue(s.eqOn)
        XCTAssertEqual(s.eqName, "Prof B")
        XCTAssertEqual(s.crossfeed, .medium)
        XCTAssertEqual(s.replayGain, .track)
        XCTAssertFalse(s.screenOn)
        XCTAssertEqual(s.eqProfiles, ["Prof A", "Prof B"])
    }

    func testReplyParsing() {
        let ok = CtlReply(parsing: "ok\n" + Self.sampleState)
        XCTAssertEqual(ok?.ok, true)
        XCTAssertEqual(ok?.state?.volume, 42)
        let refused = CtlReply(parsing: "err card is on USB\n" + Self.sampleState)
        XCTAssertEqual(refused?.ok, false)
        XCTAssertEqual(refused?.error, "card is on USB")
        let notRunning = CtlReply(parsing: "err player not running\n")
        XCTAssertEqual(notRunning?.error, "player not running")
        XCTAssertNil(notRunning?.state)
        XCTAssertEqual(CtlReply(parsing: "ok\r\n")?.ok, true)
        XCTAssertNil(CtlReply(parsing: "error: no devices/emulators found"))
    }
}

final class ActionTests: XCTestCase {
    func testCatalogWithoutState() {
        let rows = ActionCatalog.actions(for: nil)
        XCTAssertEqual(rows.first?.title, "Play")
        XCTAssertFalse(rows.contains { $0.id.hasPrefix("eq-") && $0.id != "eq-off" })
        XCTAssertEqual(Set(rows.map(\.id)).count, rows.count, "ids are unique")
    }

    func testCatalogMarksCurrentValues() {
        let s = DeviceState(parsing: ProtocolTests.sampleState)
        let rows = ActionCatalog.actions(for: s)
        XCTAssertEqual(rows.first?.title, "Pause")
        XCTAssertEqual(rows.filter(\.isCurrent).map(\.id).sorted(), ["eq-1", "rg-track", "xf-medium"])
        XCTAssertEqual(rows.first { $0.id == "screen" }?.command, .screenOn)
        XCTAssertEqual(rows.first { $0.id == "eq-1" }?.command, CtlCommand.eq(profile: 1))
    }

    func testMatcher() {
        let rows = ActionCatalog.actions(for: DeviceState(parsing: ProtocolTests.sampleState))
        XCTAssertEqual(Matcher.filter(rows, query: "").map(\.id), rows.map(\.id))
        XCTAssertEqual(Matcher.filter(rows, query: "next").first?.id, "next")
        XCTAssertEqual(Matcher.filter(rows, query: "vu").first?.id, "vol+")
        XCTAssertEqual(Matcher.filter(rows, query: "xf hi").first?.id, "xf-high")
        XCTAssertEqual(Matcher.filter(rows, query: "skip").first?.id, "next")
        XCTAssertEqual(Matcher.filter(rows, query: "NÉXT").first?.id, "next")
        XCTAssertTrue(Matcher.filter(rows, query: "qqqq").isEmpty)
        XCTAssertNil(Matcher.score("ba", in: "ab"))
    }
}

final class TransportTests: XCTestCase {
    func testArguments() {
        var c = ADBConfig(serial: "ingenic_2233")
        XCTAssertEqual(ADBTransport.arguments(for: .volumeUp, config: c),
                       ["-s", "ingenic_2233", "shell", "/usr/data/player/bin/player",
                        "--ctl", "--timeout", "1500", "vol", "+"])
        c.serial = "x; reboot"
        XCTAssertNil(ADBTransport.arguments(for: .next, config: c))
        c.serial = nil
        c.playerPath = "player"
        XCTAssertNil(ADBTransport.arguments(for: .next, config: c))
        c.playerPath = "/usr/data/player/bin/player"
        c.playerTimeoutMs = 10
        XCTAssertNil(ADBTransport.arguments(for: .next, config: c))
    }

    func testInterpret() throws {
        XCTAssertEqual(try ADBTransport.interpret(status: 0, stdout: "ok\nreq=1\nvol=3\n", stderr: "").state?.volume, 3)
        let missing = try ADBTransport.interpret(
            status: 0, stdout: "/usr/data/player/bin/player: not found\n", stderr: "")
        XCTAssertFalse(missing.ok)
        XCTAssertThrowsError(try ADBTransport.interpret(
            status: 1, stdout: "", stderr: "error: no devices/emulators found")) { e in
            guard case TransportError.noDevice = e else { return XCTFail("\(e)") }
        }
        XCTAssertThrowsError(try ADBTransport.interpret(
            status: 1, stdout: "", stderr: "error: device 'ingenic_2233' not found")) { e in
            guard case TransportError.noDevice = e else { return XCTFail("\(e)") }
        }
        XCTAssertThrowsError(try ADBTransport.interpret(status: 0, stdout: "garbage", stderr: ""))
    }

    func testLocateADB() {
        let env = ["HOME": "/Users/u", "PATH": "/a:/b"]
        XCTAssertEqual(ADBTransport.locateADB(environment: env, isExecutable: { $0 == "/b/adb" }), "/b/adb")
        XCTAssertEqual(ADBTransport.locateADB(environment: env, isExecutable: { $0.hasPrefix("/opt/homebrew") }),
                       "/opt/homebrew/bin/adb")
        XCTAssertNil(ADBTransport.locateADB(environment: env, isExecutable: { _ in false }))
    }

    func testDryRun() async throws {
        var s = DeviceState()
        s.volumeMax = 10
        s.eqProfiles = ["A"]
        let t = DryRunTransport(state: s)
        _ = try await t.send(.volumeUp)
        let r = try await t.send(CtlCommand.eq(profile: 0)!)
        XCTAssertEqual(r.state?.volume, 1)
        XCTAssertEqual(r.state?.eqName, "A")
        let bad = try await t.send(CtlCommand.eq(profile: 5)!)
        XCTAssertFalse(bad.ok)
        let sentCount = await t.sent.count
        XCTAssertEqual(sentCount, 3)
    }

    func testDryRunConcurrentSends() async throws {
        var s = DeviceState()
        s.volumeMax = 100
        let t = DryRunTransport(state: s)
        try await withThrowingTaskGroup(of: Void.self) { group in
            for _ in 0..<50 {
                group.addTask { _ = try await t.send(.volumeUp) }
            }
            try await group.waitForAll()
        }
        let r = try await t.send(.status)
        XCTAssertEqual(r.state?.volume, 50)
        let sentCount = await t.sent.count
        XCTAssertEqual(sentCount, 51)
    }
}
