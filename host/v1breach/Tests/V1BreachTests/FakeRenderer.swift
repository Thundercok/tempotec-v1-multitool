import Foundation

/// A TV on 127.0.0.1: answers the search over UDP, and HTTP for its description
/// and its actions. Nothing leaves this Mac.
final class FakeRenderer {
    let udp: UInt16, http: UInt16
    var searchAnswers = true
    var name = "Example TV (192.168.1.9)", location: String?
    var fault: String?                             /* a UPnP error code for every action */
    private(set) var volume = 10, muted = false
    private let us: Int32, hs: Int32, lock = NSLock()
    private var log: [String] = [], bodies: [String] = []

    var calls: [String] { lock.lock(); defer { lock.unlock() }; return log }
    var lastBody: String { lock.lock(); defer { lock.unlock() }; return bodies.last ?? "" }

    private static func bound(_ kind: Int32) -> (Int32, UInt16) {
        let s = socket(AF_INET, kind, 0)
        var a = sockaddr_in(), n = socklen_t(MemoryLayout<sockaddr_in>.size)
        a.sin_family = sa_family_t(AF_INET)
        a.sin_addr.s_addr = inet_addr("127.0.0.1")
        withUnsafeMutablePointer(to: &a) {
            $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                precondition(bind(s, $0, n) == 0)
                getsockname(s, $0, &n)
            }
        }
        return (s, UInt16(bigEndian: a.sin_port))
    }

    init() {
        (us, udp) = FakeRenderer.bound(SOCK_DGRAM)
        (hs, http) = FakeRenderer.bound(SOCK_STREAM)
        listen(hs, 8)
        Thread.detachNewThread { [self] in
            var b = [UInt8](repeating: 0, count: 2048)
            while true {
                var from = sockaddr_in(), n = socklen_t(MemoryLayout<sockaddr_in>.size)
                let got = withUnsafeMutablePointer(to: &from) { $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { recvfrom(us, &b, b.count, 0, $0, &n) } }
                if got <= 0 { return }
                let q = String(decoding: b[0..<got], as: UTF8.self)
                guard searchAnswers, q.hasPrefix("M-SEARCH * HTTP/1.1\r\n"), q.contains("MAN: \"ssdp:discover\""), q.contains("MediaRenderer:1") else { continue }
                let at = location ?? "http://127.0.0.1:\(http)/tv/desc.xml"
                for a in ["HTTP/1.1 200 OK\r\nST: upnp:rootdevice\r\nLOCATION: http://127.0.0.1:1/no\r\n\r\n",
                          "HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=1800\r\nLocation: \(at)\r\nST: urn:schemas-upnp-org:device:MediaRenderer:1\r\nUSN: uuid:x\r\n\r\n"] {
                    let d = Array(a.utf8)
                    _ = withUnsafePointer(to: &from) { $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { sendto(us, d, d.count, 0, $0, n) } }
                }
            }
        }
        Thread.detachNewThread { [self] in
            while true {
                let c = accept(hs, nil, nil)
                if c < 0 { return }
                serve(c)
                close(c)
            }
        }
    }

    func off() {
        shutdown(us, SHUT_RDWR)
        close(us)
        shutdown(hs, SHUT_RDWR)
        close(hs)
    }

    private func serve(_ c: Int32) {
        var all = Data(), b = [UInt8](repeating: 0, count: 8192), wait = timeval(tv_sec: 1, tv_usec: 0)
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &wait, socklen_t(MemoryLayout<timeval>.size))
        var head = "", body = ""
        while true {
            let n = read(c, &b, b.count)
            if n <= 0 { break }
            all.append(contentsOf: b[0..<n])
            guard let e = all.range(of: Data("\r\n\r\n".utf8)) else { continue }
            head = String(decoding: all[..<e.lowerBound], as: UTF8.self)
            let want = head.split(separator: "\r\n").first { $0.lowercased().hasPrefix("content-length:") }
                .flatMap { Int($0.split(separator: ":")[1].trimmingCharacters(in: .whitespaces)) } ?? 0
            body = String(decoding: all[e.upperBound...], as: UTF8.self)
            if body.utf8.count >= want { break }
        }
        let (status, text) = answer(head, body), d = Array(text.utf8)
        let out = Array("HTTP/1.1 \(status) X\r\nContent-Type: text/xml\r\nContent-Length: \(d.count)\r\nConnection: close\r\n\r\n".utf8) + d
        _ = write(c, out, out.count)
    }

    private func answer(_ head: String, _ body: String) -> (Int, String) {
        let path = head.split(separator: " ").dropFirst().first ?? ""
        if head.hasPrefix("GET") {
            if path == "/tv/desc.xml" { return (200, description) }
            if path == "/tv/rc.xml" {
                return (200, "<scpd><serviceStateTable><stateVariable><name>Volume</name><allowedValueRange><minimum>0</minimum><maximum>20</maximum></allowedValueRange></stateVariable></serviceStateTable></scpd>")
            }
            return (404, "")
        }
        let act = head.split(separator: "\r\n").first { $0.lowercased().hasPrefix("soapaction:") }
            .flatMap { $0.split(separator: "#").last }.map { $0.replacingOccurrences(of: "\"", with: "") } ?? "?"
        lock.lock()
        defer { lock.unlock() }
        bodies.append(body)
        if !act.hasPrefix("Get") { log.append("\(path) \(act)") }
        if let fault, !act.hasPrefix("Get") {
            return (500, "<s:Envelope xmlns:s=\"x\"><s:Body><s:Fault><detail><UPnPError><errorCode>\(fault)</errorCode></UPnPError></detail></s:Fault></s:Body></s:Envelope>")
        }
        func field(_ f: String) -> String? { body.components(separatedBy: "<\(f)>").dropFirst().first?.components(separatedBy: "<").first }
        if act == "SetVolume" { volume = Int(field("DesiredVolume") ?? "") ?? -1 }
        if act == "SetMute" { muted = field("DesiredMute") == "1" }
        let r = act == "GetVolume" ? "<CurrentVolume>\(volume)</CurrentVolume>" : act == "GetMute" ? "<CurrentMute>\(muted ? 1 : 0)</CurrentMute>" : ""
        return (200, "<s:Envelope xmlns:s=\"x\"><s:Body><u:\(act)Response xmlns:u=\"y\">\(r)</u:\(act)Response></s:Body></s:Envelope>")
    }

    private var description: String {
        """
        <?xml version="1.0"?><root xmlns="urn:schemas-upnp-org:device-1-0"><device><deviceType>urn:schemas-upnp-org:device:Box:1</deviceType>
        <UDN>uuid:box</UDN><deviceList><device><deviceType>urn:schemas-upnp-org:device:MediaRenderer:1</deviceType>
        <friendlyName>\(name)</friendlyName><UDN>uuid:tv</UDN><serviceList>
        <service><serviceType>urn:schemas-upnp-org:service:RenderingControl:1</serviceType><SCPDURL>rc.xml</SCPDURL><controlURL>/ctl/rc</controlURL></service>
        <service><serviceType>urn:schemas-upnp-org:service:AVTransport:1</serviceType><SCPDURL>av.xml</SCPDURL><controlURL>/ctl/av</controlURL></service>
        </serviceList></device></deviceList></device></root>
        """
    }
}
