import Foundation

/// A small XML tree: UPnP answers are short, and the namespaces do not matter.
final class XMLNode: NSObject, XMLParserDelegate {
    var name = "", text = "", kids: [XMLNode] = []
    private var stack: [XMLNode] = []

    static func parse(_ d: Data) -> XMLNode? {
        guard d.count <= HTTP.mostBytes else { return nil }
        let root = XMLNode(), p = XMLParser(data: d)
        root.stack = [root]
        p.delegate = root
        p.shouldResolveExternalEntities = false
        return p.parse() ? root : nil
    }

    func parser(_ p: XMLParser, didStartElement e: String, namespaceURI: String?, qualifiedName: String?, attributes: [String: String]) {
        guard stack.count < 32 else { return p.abortParsing() }
        let n = XMLNode()
        n.name = e.split(separator: ":").last.map(String.init) ?? e
        stack.last?.kids.append(n)
        stack.append(n)
    }

    func parser(_ p: XMLParser, foundCharacters s: String) { stack.last?.text += s }
    func parser(_ p: XMLParser, didEndElement e: String, namespaceURI: String?, qualifiedName: String?) { stack.removeLast() }

    func value(_ name: String) -> String? {
        kids.first { $0.name == name }?.text.trimmingCharacters(in: .whitespacesAndNewlines)
    }

    /// Every element of that name below this one, outside in.
    func all(_ name: String) -> [XMLNode] {
        kids.flatMap { ($0.name == name ? [$0] : []) + $0.all(name) }
    }
}

/// Plain HTTP to one device at home: short, small, and never sent elsewhere.
final class HTTP: NSObject, URLSessionTaskDelegate {
    static let mostBytes = 256 << 10
    private lazy var session: URLSession = {
        let c = URLSessionConfiguration.ephemeral
        c.timeoutIntervalForRequest = 2          /* the V1 waits 3 s for an answer */
        c.timeoutIntervalForResource = 2
        c.connectionProxyDictionary = [:]
        c.httpShouldSetCookies = false
        return URLSession(configuration: c, delegate: self, delegateQueue: nil)
    }()

    func urlSession(_ s: URLSession, task: URLSessionTask, willPerformHTTPRedirection r: HTTPURLResponse,
                    newRequest: URLRequest, completionHandler: @escaping (URLRequest?) -> Void) {
        completionHandler(nil)
    }

    /// Waits for the answer; not for the main thread.
    func ask(_ r: URLRequest) -> (status: Int, body: Data)? {
        let done = DispatchSemaphore(value: 0)
        var got: (Int, Data)?
        session.dataTask(with: r) { d, a, _ in
            if let a = a as? HTTPURLResponse, let d, d.count <= HTTP.mostBytes { got = (a.statusCode, d) }
            done.signal()
        }.resume()
        done.wait()
        return got
    }

    func get(_ u: URL) -> Data? {
        guard let a = ask(URLRequest(url: u)), a.status == 200 else { return nil }
        return a.body
    }
}

/// A TV or a speaker that plays what it is told (UPnP MediaRenderer).
public struct Renderer: Equatable, Sendable {
    public struct Service: Equatable, Sendable {
        public let type: String, control: URL
    }
    public let udn: String, name: String
    public let transport: Service?, rendering: Service?
    public let scpd: URL?                          /* of rendering: says how far its volume goes */

    /// Reads a device description. All its addresses must be on the device itself.
    public init?(description d: Data, from location: URL) {
        guard let root = XMLNode.parse(d),
              let dev = root.all("device").first(where: { $0.value("deviceType")?.contains(":MediaRenderer:") == true }),
              let udn = dev.value("UDN"), !udn.isEmpty else { return nil }
        let given = root.all("URLBase").first?.text.trimmingCharacters(in: .whitespacesAndNewlines)
        let base = given.flatMap { URL(string: $0) } ?? location
        func here(_ s: String?) -> URL? {
            guard let s, !s.isEmpty, let u = URL(string: s, relativeTo: base)?.absoluteURL,
                  u.scheme == "http", u.host == location.host else { return nil }
            return u
        }
        func service(_ kind: String) -> (Service, URL?)? {
            for s in dev.kids.filter({ $0.name == "serviceList" }).flatMap(\.kids) {
                if let t = s.value("serviceType"), t.contains(":service:\(kind):"), let c = here(s.value("controlURL")) {
                    return (Service(type: t, control: c), here(s.value("SCPDURL")))
                }
            }
            return nil
        }
        self.udn = udn
        name = Wire.clean(dev.value("friendlyName") ?? "")
        transport = service("AVTransport")?.0
        let r = service("RenderingControl")
        rendering = r?.0
        scpd = r?.1
        if transport == nil && rendering == nil { return nil }
    }

    /// The top of its volume, from the service's own description; 100 when it does not say.
    static func volumeTop(scpd: Data?) -> Int {
        guard let scpd, let root = XMLNode.parse(scpd),
              let v = root.all("stateVariable").first(where: { $0.value("name") == "Volume" }),
              let top = v.all("maximum").first.flatMap({ Int($0.text.trimmingCharacters(in: .whitespacesAndNewlines)) }),
              (1...10000).contains(top) else { return 100 }
        return top
    }
}

enum SOAP {
    static func request(_ s: Renderer.Service, _ action: String, _ args: [(String, String)]) -> URLRequest {
        func esc(_ t: String) -> String {
            t.replacingOccurrences(of: "&", with: "&amp;").replacingOccurrences(of: "<", with: "&lt;")
        }
        let body = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n"
            + "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
            + "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>"
            + "<u:\(action) xmlns:u=\"\(esc(s.type))\"><InstanceID>0</InstanceID>"
            + args.map { "<\($0.0)>\(esc($0.1))</\($0.0)>" }.joined()
            + "</u:\(action)></s:Body></s:Envelope>"
        var r = URLRequest(url: s.control)
        r.httpMethod = "POST"
        r.setValue("text/xml; charset=\"utf-8\"", forHTTPHeaderField: "Content-Type")
        r.setValue("\"\(s.type)#\(action)\"", forHTTPHeaderField: "SOAPACTION")
        r.httpBody = Data(body.utf8)
        return r
    }

    /// The answer's fields, or why not.
    static func read(_ a: (status: Int, body: Data)?) -> Result<[String: String], Trouble> {
        guard let a else { return .failure(Trouble(text: "It does not answer")) }
        let root = XMLNode.parse(a.body)
        if a.status == 200, let body = root?.all("Body").first, let r = body.kids.first, r.name != "Fault" {
            return .success(Dictionary(r.kids.map { ($0.name, $0.text) }, uniquingKeysWith: { x, _ in x }))
        }
        switch root?.all("errorCode").first?.text {
        case "701", "716", "702": return .failure(Trouble(text: "It has nothing to play"))
        case "401", "602": return .failure(Trouble(text: "It cannot do that"))
        default: return .failure(Trouble(text: "It said no"))
        }
    }

    struct Trouble: Error { let text: Refusal }
}

/// The search: one question to the network, and who answers.
public enum SSDP {
    public static let what = "urn:schemas-upnp-org:device:MediaRenderer:1"

    public struct Target: Sendable {
        public let host: String, port: UInt16
        /// The interface's own address and mask; nil in the tests, which ask one host.
        public let from: in_addr?, mask: in_addr?
        public init(host: String, port: UInt16, from: in_addr? = nil, mask: in_addr? = nil) {
            self.host = host
            self.port = port
            self.from = from
            self.mask = mask
        }
    }

    /// One for each network this Mac is on: not the loopback, not a tunnel.
    public static func networks() -> [Target] {
        var list: UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&list) == 0 else { return [] }
        defer { freeifaddrs(list) }
        var out: [Target] = []
        for p in sequence(first: list, next: { $0?.pointee.ifa_next }) {
            guard let i = p?.pointee, let a = i.ifa_addr, let m = i.ifa_netmask, a.pointee.sa_family == UInt8(AF_INET) else { continue }
            let f = Int32(bitPattern: i.ifa_flags)
            guard f & IFF_UP != 0, f & IFF_RUNNING != 0, f & IFF_MULTICAST != 0, f & (IFF_LOOPBACK | IFF_POINTOPOINT) == 0 else { continue }
            func v4(_ s: UnsafeMutablePointer<sockaddr>) -> in_addr {
                s.withMemoryRebound(to: sockaddr_in.self, capacity: 1) { $0.pointee.sin_addr }
            }
            out.append(Target(host: "239.255.255.250", port: 1900, from: v4(a), mask: v4(m)))
        }
        return out
    }

    static func question(_ t: Target) -> Data {
        Data("M-SEARCH * HTTP/1.1\r\nHOST: \(t.host):\(t.port)\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: \(what)\r\n\r\n".utf8)
    }

    /// Where the description is; only when it is on the device that answered.
    static func location(_ answer: Data, sender: String) -> URL? {
        guard let t = String(data: answer, encoding: .utf8) else { return nil }
        let lines = t.split(whereSeparator: \.isNewline)
        guard let first = lines.first, first.hasPrefix("HTTP/1."), first.contains(" 200") else { return nil }
        var h: [String: String] = [:]
        for l in lines.dropFirst() {
            guard let c = l.firstIndex(of: ":") else { continue }
            h[l[..<c].trimmingCharacters(in: .whitespaces).lowercased()] = l[l.index(after: c)...].trimmingCharacters(in: .whitespaces)
        }
        guard h["st"]?.contains(":MediaRenderer:") == true, let u = h["location"].flatMap({ URL(string: $0) }),
              u.scheme == "http", u.host == sender else { return nil }
        return u
    }

    /// Asks and listens for `seconds`. Not for the main thread.
    public static func search(_ t: Target, seconds: TimeInterval = 3) -> [URL] {
        let s = socket(AF_INET, SOCK_DGRAM, 0)
        guard s >= 0 else { return [] }
        defer { close(s) }
        if var from = t.from {
            var hops: UInt8 = 2
            setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, &from, socklen_t(MemoryLayout<in_addr>.size))
            setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, &hops, 1)
        }
        var wait = timeval(tv_sec: 0, tv_usec: 200_000)
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, socklen_t(MemoryLayout<timeval>.size))
        var to = sockaddr_in()
        to.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
        to.sin_family = sa_family_t(AF_INET)
        to.sin_port = t.port.bigEndian
        guard inet_pton(AF_INET, t.host, &to.sin_addr) == 1 else { return [] }
        let q = question(t)
        func ask() -> Bool {
            q.withUnsafeBytes { b in
                withUnsafePointer(to: &to) {
                    $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                        sendto(s, b.baseAddress, b.count, 0, $0, socklen_t(MemoryLayout<sockaddr_in>.size)) == b.count
                    }
                }
            }
        }
        guard ask() else { return [] }
        var out: [URL] = [], buf = [UInt8](repeating: 0, count: 4096)
        let start = Date(), end = start.addingTimeInterval(seconds)
        var again = true
        while Date() < end {
            if again, Date().timeIntervalSince(start) > seconds / 3 {      /* a datagram may be lost */
                again = false
                _ = ask()
            }
            var who = sockaddr_in(), len = socklen_t(MemoryLayout<sockaddr_in>.size)
            let n = withUnsafeMutablePointer(to: &who) {
                $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { recvfrom(s, &buf, buf.count, 0, $0, &len) }
            }
            guard n > 0 else { continue }
            if let f = t.from, let m = t.mask, (who.sin_addr.s_addr ^ f.s_addr) & m.s_addr != 0 { continue }
            var name = [CChar](repeating: 0, count: Int(INET_ADDRSTRLEN))
            inet_ntop(AF_INET, &who.sin_addr, &name, socklen_t(name.count))
            if let u = location(Data(buf[0..<n]), sender: String(cString: name)), !out.contains(u), out.count < 16 { out.append(u) }
        }
        return out
    }
}
