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

/// For the UI without a V1: answers like a player would.
public final class DryRunTransport: V1Transport, @unchecked Sendable {
    private let lock = NSLock()
    private var state = DeviceState()
    public private(set) var sent: [CtlCommand] = []

    public init(state: DeviceState = DeviceState()) { self.state = state }

    public func send(_ command: CtlCommand) async throws -> CtlReply {
        lock.lock()
        defer { lock.unlock() }
        sent.append(command)
        switch command.words.first {
        case "toggle": state.playback = state.playback == .playing ? .paused : .playing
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
