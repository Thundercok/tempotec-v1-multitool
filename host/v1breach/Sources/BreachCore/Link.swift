import Foundation

public enum LinkEvent: Equatable, Sendable {
    case up
    case line(String)
    /// The player closed its FIFOs, or made new ones: what was won before is over.
    case left
    case down(String)
}

/// A way to the V1 that carries lines. Events come on the main thread.
public protocol LinkTransport: AnyObject {
    var onEvent: (LinkEvent) -> Void { get set }
    func start()
    func send(_ line: String)
    /// The V1 went silent: drop this way and make a new one.
    func relink()
    /// For good. Nothing it started is left when this returns.
    func stop()
}

/// One `adb shell` that copies its input to the player's FIFO and the other
/// FIFO to its output. Ends and starts again, every 2 s, until the player is
/// there, and when the player makes new FIFOs.
public final class ADBLink: LinkTransport {
    public struct Config: Sendable {
        public var adb: String
        public var serial = "ingenic_2233"          /* docs/hardware.md */
        public var toV1 = "/tmp/v1mac.in", fromV1 = "/tmp/v1mac.out"
        public var retry: TimeInterval = 2
        public init(adb: String) { self.adb = adb }
    }

    static let ready = "v1breach-ready", left = "v1breach-left"

    public var onEvent: (LinkEvent) -> Void = { _ in }
    private let config: Config
    private let queue = DispatchQueue(label: "v1breach.adb")
    private var child: Process?, input: FileHandle?
    private var buffer = LineBuffer()
    private var up = false, wanted = false
    private var lastWhy = ""

    public init(config: Config) { self.config = config }

    /// Places adb usually lives on a Mac.
    public static func locate(environment: [String: String] = ProcessInfo.processInfo.environment,
                              isExecutable: (String) -> Bool = { FileManager.default.isExecutableFile(atPath: $0) }) -> String? {
        var c = (environment["PATH"] ?? "").split(separator: ":").map { String($0) + "/adb" }
        c += ["/opt/homebrew/bin/adb", "/usr/local/bin/adb"]
        if let h = environment["HOME"] { c.append(h + "/Library/Android/sdk/platform-tools/adb") }
        if let s = environment["ANDROID_HOME"] { c.append(s + "/platform-tools/adb") }
        return c.first(where: isExecutable)
    }

    /// What runs on the V1, seen on its real cable: a terminal is in between, which
    /// echoes and wraps the command itself until `stty` has run. So the marker words
    /// are never in the command as such, and all before the ready word is dropped.
    ///
    /// Only real FIFOs are touched (a plain `>` would make a file). `<>` opens one
    /// without waiting for its other end. Once a second it looks whether they are
    /// still the same two: a FIFO the player has replaced would stay silent for ever.
    static func script(_ c: Config) -> String {
        "stty -echo 2>/dev/null; PS1=; M=v1breach; I=\(c.toV1); O=\(c.fromV1); "
            + "if [ -p $I ] && [ -p $O ]; then N=$(ls -i $I $O 2>/dev/null); exec 3<&0; echo $M-ready; "
            + "cat <>$O & C=$!; while read -r l; do echo \"$l\"; done <&3 >$I & W=$!; "
            + "trap 'kill $C $W 2>/dev/null; exit 0' 1 2 15; "
            + "while [ -p $I ] && [ \"$(ls -i $I $O 2>/dev/null)\" = \"$N\" ] && kill -0 $C 2>/dev/null && kill -0 $W 2>/dev/null; "
            + "do sleep 1 & wait $!; done; "
            + "[ \"$(ls -i $I $O 2>/dev/null)\" = \"$N\" ] || echo $M-left; kill $C $W 2>/dev/null; fi; exit 0"
    }

    static func arguments(_ c: Config) -> [String]? {
        let ok = CharacterSet(charactersIn: "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/._:-")
        guard [c.serial, c.toV1, c.fromV1].allSatisfy({ !$0.isEmpty && !$0.hasPrefix("-") && $0.unicodeScalars.allSatisfy(ok.contains) })
        else { return nil }
        return ["-s", c.serial, "shell", script(c)]
    }

    private func tell(_ e: LinkEvent) { DispatchQueue.main.async { self.onEvent(e) } }

    public func start() {
        queue.async {
            self.wanted = true
            self.attempt()
        }
    }

    private func attempt() {
        guard wanted, child == nil, let args = ADBLink.arguments(config) else { return }
        let p = Process(), i = Pipe(), o = Pipe()
        p.executableURL = URL(fileURLWithPath: config.adb)
        p.arguments = args
        p.standardInput = i
        p.standardOutput = o
        p.standardError = o                         /* "error: no devices": not the ready word, so dropped */
        buffer = LineBuffer()
        o.fileHandleForReading.readabilityHandler = { [weak self, weak p] h in
            let d = h.availableData
            if d.isEmpty { h.readabilityHandler = nil }
            self?.queue.async { if let p, self?.child === p { self?.got(d) } }
        }
        p.terminationHandler = { [weak self] p in
            self?.queue.async { self?.ended(p) }
        }
        do { try p.run() } catch {
            o.fileHandleForReading.readabilityHandler = nil
            return again("adb does not start")
        }
        child = p
        input = i.fileHandleForWriting
        _ = fcntl(i.fileHandleForWriting.fileDescriptor, F_SETFL, O_NONBLOCK)
        _ = fcntl(i.fileHandleForWriting.fileDescriptor, F_SETNOSIGPIPE, 1)
    }

    private func got(_ d: Data) {
        for l in buffer.feed(d) {
            if up, l.hasSuffix(ADBLink.left) {     /* the player's last line may be in front of it */
                tell(.left)
            } else if up {
                tell(.line(l))
            } else if l.hasSuffix(ADBLink.ready) { /* a prompt may be in front of it */
                up = true
                lastWhy = ""
                tell(.up)
            }
        }
    }

    private func ended(_ p: Process) {
        guard child === p else { return }
        child = nil
        input = nil
        again("the V1 or its Profiler is not there")
    }

    private func again(_ why: String) {
        if up || why != lastWhy { tell(.down(why)) }
        up = false
        lastWhy = why
        queue.asyncAfter(deadline: .now() + config.retry) { [weak self] in self?.attempt() }
    }

    public func send(_ line: String) {
        queue.async {
            guard self.up, let fd = self.input?.fileDescriptor else { return }
            let b = Array((line + "\n").utf8)
            if write(fd, b, b.count) != b.count { self.kill() }     /* full or broken: a new one is better */
        }
    }

    /// Ends the child; `ended` then makes the next one.
    private func kill() {
        guard let p = child else { return }
        try? input?.close()
        input = nil
        if p.isRunning { p.terminate() }
        queue.asyncAfter(deadline: .now() + 1) { if p.isRunning { Darwin.kill(p.processIdentifier, SIGKILL) } }
    }

    public func relink() { queue.async { self.kill() } }

    public func stop() {
        queue.sync {
            wanted = false
            guard let p = child else { return }
            child = nil
            try? input?.close()
            input = nil
            up = false
            if p.isRunning { p.terminate() }
            let end = Date().addingTimeInterval(1)
            while p.isRunning, Date() < end { usleep(10_000) }
            if p.isRunning { Darwin.kill(p.processIdentifier, SIGKILL) }
            while p.isRunning, Date() < end.addingTimeInterval(1) { usleep(10_000) }
        }
    }
}

/// The same lines on stdin and stdout, for trying the player's side without a V1.
public final class StdioLink: LinkTransport {
    public var onEvent: (LinkEvent) -> Void = { _ in }
    private var buffer = LineBuffer()
    private let input: FileHandle, output: Int32

    public init(input: FileHandle = .standardInput, output: Int32 = STDOUT_FILENO) {
        self.input = input
        self.output = output
    }

    public func start() {
        DispatchQueue.main.async { self.onEvent(.up) }
        input.readabilityHandler = { [weak self] h in
            let d = h.availableData
            if d.isEmpty { h.readabilityHandler = nil }
            DispatchQueue.main.async {
                guard let self else { return }
                self.buffer.feed(d).forEach { self.onEvent(.line($0)) }
                if d.isEmpty { self.onEvent(.down("the input ended")) }
            }
        }
    }

    public func send(_ line: String) {
        let b = Array((line + "\n").utf8)
        var at = 0
        while at < b.count {
            let n = b.withUnsafeBytes { write(output, $0.baseAddress! + at, b.count - at) }
            if n <= 0 { return }
            at += n
        }
    }

    public func relink() {}
    public func stop() { input.readabilityHandler = nil }
}
