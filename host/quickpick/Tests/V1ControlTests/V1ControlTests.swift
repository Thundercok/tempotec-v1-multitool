import XCTest
@testable import V1Control

final class ProtocolTests: XCTestCase {
    func testParseAcceptsPlayerGrammar() {
        for line in ["toggle", "play", "pause", "next", "prev", "now", "status",
                     "vol +", "vol -", "vol 0", "vol 9999", "eq off", "eq 3",
                     "xf off", "xf high", "xf 2", "rg album", "screen toggle", "art", "seek 0", "seek 9999"] {
            XCTAssertNotNil(CtlCommand(parsing: line), line)
        }
    }

    func testParseRefusesEverythingElse() {
        for line in ["", "jump", "vol", "vol 10000", "vol -5", "vol 1;reboot", "xf 4", "rg loud",
                     "next now", "eq", "screen dim", "toggle extra", "vol 1 2", "status #12",
                     "seek", "seek 10000", "seek -1", "seek 1:30", "art now"] {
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
        XCTAssertEqual(CtlCommand.seek(seconds: 61)?.description, "seek 61")
        XCTAssertNil(CtlCommand.seek(seconds: -1))
        XCTAssertNil(CtlCommand.seek(seconds: 10000))
        XCTAssertEqual(CtlCommand.art.description, "art")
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

    /* The fields player/src/remote.c added for the player window. */
    func testTimelineAndTagFields() {
        let text = Self.sampleState + """

        pos_ms=61234
        len_ms=245000
        rate=44100
        title=Tiếng = Biển
        artist=Sơn Tùng
        album=
        codec=FLAC
        cue=1
        qn=3
        """
        let s = DeviceState(parsing: text)
        XCTAssertEqual(s.positionMs, 61234)
        XCTAssertEqual(s.lengthMs, 245000)
        XCTAssertEqual(s.sampleRate, 44100)
        XCTAssertEqual(s.title, "Tiếng = Biển", "only the first '=' splits")
        XCTAssertEqual(s.displayTitle, "Tiếng = Biển")
        XCTAssertEqual(s.artist, "Sơn Tùng")
        XCTAssertEqual(s.album, "")
        XCTAssertTrue(s.isCue)
        XCTAssertEqual(s.queueCount, 3)
        XCTAssertEqual(s.formatLabel, "FLAC · 44.1 kHz")
        var t = s
        t.sampleRate = 96000
        XCTAssertEqual(t.formatLabel, "FLAC · 96 kHz")
        /* An older player has none of these: the file name stands in. */
        let old = DeviceState(parsing: Self.sampleState)
        XCTAssertEqual(old.positionMs, 0)
        XCTAssertEqual(old.lengthMs, 0)
        XCTAssertEqual(old.displayTitle, "Artist - Song")
        XCTAssertEqual(old.formatLabel, "")
        XCTAssertEqual(DeviceState(parsing: "pos_ms=-5\nlen_ms=x\n").positionMs, 0)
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

final class PlaybackTests: XCTestCase {
    private func state(_ p: DeviceState.Playback, pos: Int, len: Int) -> DeviceState {
        var s = DeviceState()
        s.playback = p
        s.positionMs = pos
        s.lengthMs = len
        return s
    }

    func testClockRunsWhilePlaying() {
        var c = PlaybackClock()
        c.update(with: state(.playing, pos: 10_000, len: 60_000), at: 100)
        XCTAssertEqual(c.position(at: 100), 10_000)
        XCTAssertEqual(c.position(at: 102.5), 12_500)
        XCTAssertEqual(c.position(at: 500), 60_000, "held at the length")
        XCTAssertEqual(c.fraction(at: 100), 10_000.0 / 60_000.0, accuracy: 1e-9)
    }

    func testClockStandsWhilePausedOrStopped() {
        var c = PlaybackClock()
        c.update(with: state(.paused, pos: 10_000, len: 60_000), at: 100)
        XCTAssertEqual(c.position(at: 130), 10_000)
        c.update(with: state(.stopped, pos: 10_000, len: 0), at: 130)
        XCTAssertEqual(c.position(at: 140), 0)
        XCTAssertEqual(c.fraction(at: 140), 0)
    }

    func testSeekIsHeldAgainstOlderAnswers() {
        var c = PlaybackClock()
        c.update(with: state(.playing, pos: 10_000, len: 60_000), at: 100)
        c.seeked(to: 40_000, at: 101)
        c.update(with: state(.playing, pos: 11_000, len: 60_000), at: 101.5)   /* written before the seek */
        XCTAssertEqual(c.position(at: 102), 41_000)
        c.update(with: state(.playing, pos: 41_600, len: 60_000), at: 103)    /* after the hold */
        XCTAssertEqual(c.position(at: 103), 41_600)
    }

    func testTimeText() {
        XCTAssertEqual(TimeText.clock(ms: 0), "0:00")
        XCTAssertEqual(TimeText.clock(ms: 7_999), "0:07")
        XCTAssertEqual(TimeText.clock(ms: 205_000), "3:25")
        XCTAssertEqual(TimeText.clock(ms: 3_729_000), "1:02:09")
        XCTAssertEqual(TimeText.clock(ms: -5), "0:00")
        XCTAssertEqual(TimeText.remaining(positionMs: 61_000, lengthMs: 245_000), "-3:04")
        XCTAssertEqual(TimeText.remaining(positionMs: 300_000, lengthMs: 245_000), "-0:00")
    }

    func testArtTint() {
        XCTAssertNil(ArtTint.pick(rgba: []))
        /* A red square on a white page: the red wins over the white. */
        var px: [UInt8] = []
        for i in 0..<16 { px += i < 4 ? [220, 30, 40, 255] : [250, 250, 250, 255] }
        let t = ArtTint.pick(rgba: px)!
        XCTAssertTrue(t.hue < 0.05 || t.hue > 0.95, "hue \(t.hue)")
        XCTAssertGreaterThanOrEqual(t.saturation, 0.30)
        XCTAssertLessThanOrEqual(t.brightness, 0.75)
        /* Pure grey still gives a usable colour within the ranges. */
        let g = ArtTint.pick(rgba: [128, 128, 128, 255])!
        XCTAssertEqual(g.saturation, 0.30, accuracy: 1e-9)
        XCTAssertEqual(g.brightness, 0.50, accuracy: 0.01)
        let hsb = ArtTint.hsbOf(r: 0, g: 0, b: 1)
        XCTAssertEqual(hsb.hue, 2.0 / 3.0, accuracy: 1e-9)
    }
}

final class CoverArtTests: XCTestCase {
    func testPullArguments() {
        XCTAssertEqual(ADBTransport.artPullArguments(localPath: "/tmp/x", config: ADBConfig(serial: "ingenic_2233")),
                       ["-s", "ingenic_2233", "pull", "/tmp/v1ctl.art", "/tmp/x"])
        XCTAssertEqual(ADBTransport.artPullArguments(localPath: "/tmp/x", config: ADBConfig()),
                       ["pull", "/tmp/v1ctl.art", "/tmp/x"])
        XCTAssertNil(ADBTransport.artPullArguments(localPath: "relative", config: ADBConfig()))
        XCTAssertNil(ADBTransport.artPullArguments(localPath: "/tmp/x", config: ADBConfig(serial: "a b")))
    }

    func testImageSniffing() {
        XCTAssertTrue(CoverArt.looksLikeImage(Data([0xFF, 0xD8, 0xFF, 0xE0, 0, 0x10])))
        XCTAssertTrue(CoverArt.looksLikeImage(Data([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0])))
        XCTAssertFalse(CoverArt.looksLikeImage(Data("err no cover".utf8)))
        XCTAssertFalse(CoverArt.looksLikeImage(Data()))
    }

    func testDryRunSeekAndTime() async throws {
        final class FakeClock: @unchecked Sendable {
            var now: TimeInterval = 1000
        }
        let clock = FakeClock()
        var s = DeviceState()
        s.playback = .playing
        s.positionMs = 1_000
        s.lengthMs = 60_000
        let t = DryRunTransport(state: s, clock: { clock.now })
        clock.now += 2
        let r1 = try await t.send(.status)
        XCTAssertEqual(r1.state?.positionMs, 3_000)
        let r2 = try await t.send(CtlCommand.seek(seconds: 59)!)
        XCTAssertEqual(r2.state?.positionMs, 59_000)
        let art = try await t.fetchArt()
        XCTAssertNil(art)
    }
}
