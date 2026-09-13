/// The TCP ports this Mac listens on, read from `netstat -anW -p tcp`. It shows
/// those of the system too (Screen Sharing, SSH), which libproc hides from the owner.
public struct OpenPorts: Equatable, Sendable {
    public var exposed = Set<Int>(), local = Set<Int>()        /* a port open both ways is exposed */
    public init() {}

    /// nil: that was not netstat's answer. Not known is not the same as closed.
    public init?(netstat: String) {
        guard netstat.contains("Local Address") else { return nil }
        for l in netstat.split(whereSeparator: \.isNewline) {
            let w = l.split(separator: " ", omittingEmptySubsequences: true)
            guard w.count >= 6, w[0].hasPrefix("tcp"), w[5] == "LISTEN",
                  let dot = w[3].lastIndex(of: "."), let port = Int(w[3][w[3].index(after: dot)...]) else { continue }
            let host = w[3][..<dot]
            let loop = host.hasPrefix("127.") || host == "::1" || host.hasPrefix("::ffff:127.") || host.hasSuffix("%lo0")
            if loop { local.insert(port) } else { exposed.insert(port) }
        }
        local.subtract(exposed)
    }

    public func has(_ port: Int) -> Bool { exposed.contains(port) || local.contains(port) }

    /// The system's own doors, by the name the owner knows. No program of the owner's holds them.
    public static let known = [22: "Remote Login", 445: "File Sharing", 5900: "Screen Sharing"]

    public func system(besides l: [Listener]) -> [Listener] {
        let told = Set(l.map(\.port))
        return OpenPorts.known.keys.sorted().filter { has($0) && !told.contains($0) }
            .map { Listener(program: OpenPorts.known[$0]!, port: $0) }
    }
}
