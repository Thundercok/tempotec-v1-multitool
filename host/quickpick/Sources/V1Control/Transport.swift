import Foundation

public enum TransportError: Error, Equatable, CustomStringConvertible {
    case adbNotFound
    case noDevice(String)           /* adb's own message */
    case timedOut
    case unexpectedOutput(String)
    case launchFailed(String)

    public var description: String {
        switch self {
        case .adbNotFound: return "adb not found (set adbPath, see host/quickpick/README.md)"
        case .noDevice(let m): return "V1 not reachable over ADB: \(m)"
        case .timedOut: return "no answer from the V1 in time"
        case .unexpectedOutput(let o): return "unexpected output: \(o.prefix(120))"
        case .launchFailed(let m): return "could not run adb: \(m)"
        }
    }
}

/// Sends one command and returns the player's reply. A reply with ok=false
/// (the player refused, or is not running) is a value, not a thrown error.
public protocol V1Transport: Sendable {
    func send(_ command: CtlCommand) async throws -> CtlReply
    /// The loaded track's cover (JPEG or PNG bytes), nil when it has none.
    func fetchArt() async throws -> Data?
}

/// What `art` leaves on the V1 (player/src/remote.h, RC_ART_PATH).
public enum CoverArt {
    public static let devicePath = "/tmp/v1ctl.art"
    public static let maxBytes = 4 << 20

    /// JPEG or PNG by their first bytes; anything else is not shown.
    public static func looksLikeImage(_ d: Data) -> Bool {
        let b = [UInt8](d.prefix(8))
        if b.count >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF { return true }
        return b == [0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]
    }
}

public struct ADBConfig: Equatable, Sendable {
    /// adb binary; nil: look in the usual places.
    public var adbPath: String?
    /// `adb -s SERIAL`; the V1's ADB serial is ingenic_2233 (docs/hardware.md).
    public var serial: String?
    /// Where the player is installed on the V1 (firmware/tools/device/v1-player-launcher).
    public var playerPath = "/usr/data/player/bin/player"
    /// The client's wait for the player, in ms (`--timeout`).
    public var playerTimeoutMs = 1500
    /// Our own limit on the whole adb call.
    public var processTimeout: TimeInterval = 5

    public init(adbPath: String? = nil, serial: String? = nil) {
        self.adbPath = adbPath
        self.serial = serial
    }
}

public struct ADBTransport: V1Transport {
    public let config: ADBConfig

    public init(config: ADBConfig) { self.config = config }

    /// Places adb usually lives on a Mac; a GUI app does not get the shell's PATH.
    public static func locateADB(environment: [String: String] = ProcessInfo.processInfo.environment,
                                 isExecutable: (String) -> Bool = { FileManager.default.isExecutableFile(atPath: $0) })
        -> String? {
        var candidates = ["/opt/homebrew/bin/adb", "/usr/local/bin/adb"]
        if let home = environment["HOME"] {
            candidates.append(home + "/Library/Android/sdk/platform-tools/adb")
        }
        if let sdk = environment["ANDROID_HOME"] ?? environment["ANDROID_SDK_ROOT"] {
            candidates.append(sdk + "/platform-tools/adb")
        }
        for dir in (environment["PATH"] ?? "").split(separator: ":") {
            candidates.append(String(dir) + "/adb")
        }
        return candidates.first(where: isExecutable)
    }

    /// The adb argument list. `adb shell` hands its arguments to the V1's
    /// shell as one line; CtlCommand only holds [a-z0-9+-] words, and the
    /// player path is checked, so nothing needs quoting.
    public static func arguments(for command: CtlCommand, config: ADBConfig) -> [String]? {
        let safe = CharacterSet(charactersIn: "abcdefghijklmnopqrstuvwxyz0123456789+-")
        let pathSafe = CharacterSet(charactersIn: "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/._-")
        guard command.words.allSatisfy({ !$0.isEmpty && $0.unicodeScalars.allSatisfy(safe.contains) }),
              config.playerPath.hasPrefix("/"),
              config.playerPath.unicodeScalars.allSatisfy(pathSafe.contains),
              (50...30000).contains(config.playerTimeoutMs)
        else { return nil }
        var args: [String] = []
        if let s = config.serial, !s.isEmpty {
            guard s.unicodeScalars.allSatisfy(pathSafe.contains) else { return nil }
            args += ["-s", s]
        }
        args += ["shell", config.playerPath, "--ctl", "--timeout", String(config.playerTimeoutMs)]
        args += command.words
        return args
    }

    public func send(_ command: CtlCommand) async throws -> CtlReply {
        guard let adb = config.adbPath ?? ADBTransport.locateADB() else { throw TransportError.adbNotFound }
        guard let args = ADBTransport.arguments(for: command, config: config) else {
            throw TransportError.launchFailed("refused to build the adb command")
        }
        let (status, out, err) = try await ADBTransport.run(adb, args, timeout: config.processTimeout)
        return try ADBTransport.interpret(status: status, stdout: out, stderr: err)
    }

    /// `adb pull` of the cover file into `localPath`. pull is binary-safe
    /// on any adbd (exec-out needs a newer one than the V1 may have).
    public static func artPullArguments(localPath: String, config: ADBConfig) -> [String]? {
        let pathSafe = CharacterSet(charactersIn: "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/._-")
        guard localPath.hasPrefix("/") else { return nil }
        var args: [String] = []
        if let s = config.serial, !s.isEmpty {
            guard s.unicodeScalars.allSatisfy(pathSafe.contains) else { return nil }
            args += ["-s", s]
        }
        return args + ["pull", CoverArt.devicePath, localPath]
    }

    public func fetchArt() async throws -> Data? {
        let reply = try await send(.art)
        guard reply.ok else { return nil }   /* "no cover", "nothing loaded" */
        guard let adb = config.adbPath ?? ADBTransport.locateADB() else { throw TransportError.adbNotFound }
        let local = FileManager.default.temporaryDirectory
            .appendingPathComponent("v1art-\(UUID().uuidString)").path
        defer { try? FileManager.default.removeItem(atPath: local) }
        guard let args = ADBTransport.artPullArguments(localPath: local, config: config) else {
            throw TransportError.launchFailed("refused to build the adb command")
        }
        let (status, out, err) = try await ADBTransport.run(adb, args, timeout: max(config.processTimeout, 15))
        guard status == 0 else {
            let msg = (err.isEmpty ? out : err).trimmingCharacters(in: .whitespacesAndNewlines)
            throw TransportError.noDevice(msg.isEmpty ? "adb pull exit \(status)" : msg)
        }
        guard let attrs = try? FileManager.default.attributesOfItem(atPath: local),
              let size = attrs[.size] as? NSNumber, size.intValue > 0, size.intValue <= CoverArt.maxBytes,
              let data = FileManager.default.contents(atPath: local),
              CoverArt.looksLikeImage(data)
        else { return nil }
        return data
    }

    /// Old Ingenic adbd does not pass the remote exit code back (shell v1),
    /// so the player's first output line decides; adb's own failures show up
    /// as a non-zero adb exit with a message on stderr.
    public static func interpret(status: Int32, stdout: String, stderr: String) throws -> CtlReply {
        if let reply = CtlReply(parsing: stdout) { return reply }
        let msg = (stderr.isEmpty ? stdout : stderr).trimmingCharacters(in: .whitespacesAndNewlines)
        if status != 0 || msg.hasPrefix("error:") || msg.contains("no devices") || msg.contains("not found") {
            if msg.contains("not found") && !msg.contains("device") {
                /* "/usr/data/player/bin/player: not found" from the V1's shell */
                return CtlReply(ok: false, error: "player not installed on the V1 (\(msg))", state: nil)
            }
            throw TransportError.noDevice(msg.isEmpty ? "adb exit \(status)" : msg)
        }
        throw TransportError.unexpectedOutput(msg)
    }

    /// Resumes a continuation once, from whichever side ends first.
    private final class Once: @unchecked Sendable {
        private let lock = NSLock()
        private var done = false
        func claim() -> Bool {
            lock.lock()
            defer { lock.unlock() }
            if done { return false }
            done = true
            return true
        }
    }

    static func run(_ exe: String, _ args: [String], timeout: TimeInterval) async throws
        -> (Int32, String, String) {
        try await withCheckedThrowingContinuation { (cont: CheckedContinuation<(Int32, String, String), Error>) in
            let p = Process()
            p.executableURL = URL(fileURLWithPath: exe)
            p.arguments = args
            let outPipe = Pipe(), errPipe = Pipe()
            p.standardOutput = outPipe
            p.standardError = errPipe
            p.standardInput = FileHandle.nullDevice
            let once = Once()
            /* The replies are a few KB, well under a pipe buffer, so reading
             * after exit cannot deadlock. */
            p.terminationHandler = { proc in
                let o = outPipe.fileHandleForReading.readDataToEndOfFile()
                let e = errPipe.fileHandleForReading.readDataToEndOfFile()
                if once.claim() {
                    cont.resume(returning: (proc.terminationStatus,
                                            String(decoding: o, as: UTF8.self),
                                            String(decoding: e, as: UTF8.self)))
                }
            }
            do {
                try p.run()
            } catch {
                if once.claim() {
                    cont.resume(throwing: TransportError.launchFailed(error.localizedDescription))
                }
                return
            }
            DispatchQueue.global().asyncAfter(deadline: .now() + timeout) {
                if once.claim() {
                    p.terminate()
                    cont.resume(throwing: TransportError.timedOut)
                }
            }
        }
    }
}

/// For the UI without a V1: answers like a player would. An actor, so
/// concurrent sends are serialised without a lock held in async code.
public actor DryRunTransport: V1Transport {
    private var state = DeviceState()
    public private(set) var sent: [CtlCommand] = []
    private let clock: @Sendable () -> TimeInterval
    private var lastTick: TimeInterval

    /// `clock`: seconds; while "playing", the position moves on with it.
    public init(state: DeviceState = DeviceState(),
                clock: @escaping @Sendable () -> TimeInterval = { ProcessInfo.processInfo.systemUptime }) {
        self.state = state
        self.clock = clock
        self.lastTick = clock()
    }

    private func tick() {
        let now = clock()
        if state.playback == .playing {
            state.positionMs += Int(max(0, now - lastTick) * 1000)
            if state.lengthMs > 0 && state.positionMs >= state.lengthMs { state.positionMs = 0 }
        }
        lastTick = now
    }

    public func fetchArt() async throws -> Data? { nil }

    public func send(_ command: CtlCommand) async throws -> CtlReply {
        sent.append(command)
        tick()
        switch command.words.first {
        case "toggle": state.playback = state.playback == .playing ? .paused : .playing
        case "seek":
            guard state.playback != .stopped, let sec = Int(command.words[1]) else {
                return CtlReply(ok: false, error: "nothing playing", state: state)
            }
            state.positionMs = state.lengthMs > 0 ? min(sec * 1000, max(0, state.lengthMs - 1000)) : sec * 1000
        case "vol":
            if command.words[1] == "+" { state.volume = min(state.volume + 1, state.volumeMax) }
            else if command.words[1] == "-" { state.volume = max(state.volume - 1, 0) }
            else if let v = Int(command.words[1]) { state.volume = min(v, state.volumeMax) }
        case "xf": state.crossfeed = Crossfeed(wire: command.words[1]) ?? state.crossfeed
        case "rg": state.replayGain = ReplayGain(wire: command.words[1]) ?? state.replayGain
        case "screen":
            state.screenOn = command.words[1] == "on" ? true : command.words[1] == "off" ? false : !state.screenOn
        case "eq":
            if command.words[1] == "off" { state.eqOn = false }
            else if let i = Int(command.words[1]), i < state.eqProfiles.count {
                state.eqOn = true
                state.eqName = state.eqProfiles[i]
            } else { return CtlReply(ok: false, error: "no such EQ profile", state: state) }
        default: break
        }
        return CtlReply(ok: true, error: nil, state: state)
    }
}
