@testable import BreachCore
import XCTest

/// SSDP and SOAP against a made-up TV on 127.0.0.1.
final class HomeTests: XCTestCase {
    private var tv: FakeRenderer!, home: HomeDevices!

    override func setUp() {
        tv = FakeRenderer()
        let t = SSDP.Target(host: "127.0.0.1", port: tv.udp)
        home = HomeDevices(privacy: Privacy(names: ["Example Owner"]), targets: { [t] }, seconds: 0.4)
    }
    override func tearDown() { tv.off() }

    func testFoundAndPlayedWith() {
        tv.name = "Salon TV (192.168.1.9)"
        home.look()
        let b = Bench(home: home)
        b.session.linkUp(now: b.now)
        let s = b.news()
        XCTAssertEqual(s.starting("act d1"), ["act d1play tap Salon TV: Play", "act d1pause tap Salon TV: Pause", "act d1stop tap Salon TV: Stop",
                                              "act d1vol level Salon TV: Volume", "act d1mute flip Salon TV: Mute"])
        XCTAssertTrue(s.contains("val d1vol 50"), "10 of its 20")
        XCTAssertTrue(s.contains("val d1mute 0"))
        b.v1("breach start", "breach won", "do d1play", "do d1pause", "do d1stop", "do d1vol 75", "do d1mute 1")
        XCTAssertEqual(b.news().starting("did"), ["did d1play ok", "did d1pause ok", "did d1stop ok", "did d1vol ok", "did d1mute ok"])
        XCTAssertEqual(tv.calls, ["/ctl/av Play", "/ctl/av Pause", "/ctl/av Stop", "/ctl/rc SetVolume", "/ctl/rc SetMute"])
        XCTAssertEqual(tv.volume, 15)
        XCTAssertTrue(tv.muted)
        XCTAssertTrue(b.work.remote.contains(true), "the network has its own queue")
        XCTAssertEqual(b.mac.did, [], "the Mac itself did nothing")
        b.v1("do d1vol 101", "do d1mute", "do d2play", "do d1eject")
        XCTAssertEqual(b.news().starting("did").filter { $0.contains(" no ") }.count, 4)
        XCTAssertEqual(tv.calls.count, 5)
    }

    func testTheEnvelope() {
        home.look()
        XCTAssertNil(home.perform("d1vol", 50))
        XCTAssertTrue(tv.lastBody.contains("<u:SetVolume xmlns:u=\"urn:schemas-upnp-org:service:RenderingControl:1\"><InstanceID>0</InstanceID><Channel>Master</Channel><DesiredVolume>10</DesiredVolume></u:SetVolume>"))
        XCTAssertNil(home.perform("d1play", nil))
        XCTAssertTrue(tv.lastBody.contains("<Speed>1</Speed>"))
    }

    func testItSaysNo() {
        home.look()
        tv.fault = "701"
        XCTAssertEqual(home.perform("d1play", nil), "It has nothing to play")
        tv.fault = "501"
        XCTAssertEqual(home.perform("d1stop", nil), "It said no")
        tv.off()
        XCTAssertEqual(home.perform("d1stop", nil), "It does not answer")
        tv = FakeRenderer()
    }

    func testGoneAfterTwoSearches() {
        home.look()
        tv.searchAnswers = false
        home.look()
        XCTAssertEqual(home.acts().count, 5)
        home.look()
        XCTAssertEqual(home.acts().count, 0)
        XCTAssertEqual(home.perform("d1play", nil), "It is not there any more")
        tv.searchAnswers = true
        home.look()
        XCTAssertEqual(home.acts().count, 5)
    }

    func testTheOwnersNameIsNotOnTheList() {
        tv.name = "Owner bedroom"
        home.look()
        XCTAssertEqual(home.acts().first?.0.title, "Player 1: Play")
    }

    func testADeviceCannotPointElsewhere() {
        tv.location = "http://192.0.2.1/desc.xml"
        XCTAssertEqual(SSDP.search(SSDP.Target(host: "127.0.0.1", port: tv.udp), seconds: 0.3), [])
        let l = URL(string: "http://127.0.0.1:80/desc.xml")!
        func desc(_ control: String, _ base: String = "") -> Data {
            Data("<root>\(base)<device><deviceType>urn:x:device:MediaRenderer:1</deviceType><UDN>u</UDN><serviceList><service><serviceType>urn:x:service:AVTransport:1</serviceType><controlURL>\(control)</controlURL></service></serviceList></device></root>".utf8)
        }
        XCTAssertNotNil(Renderer(description: desc("/c"), from: l))
        XCTAssertNil(Renderer(description: desc("http://192.0.2.1/c"), from: l))
        XCTAssertNil(Renderer(description: desc("file:///etc/passwd"), from: l))
        XCTAssertNil(Renderer(description: desc("/c", "<URLBase>http://192.0.2.1/</URLBase>"), from: l))
    }

    func testBadAnswers() {
        let l = URL(string: "http://127.0.0.1/d")!
        for s in ["", "<root>", "not xml", "<root><device><deviceType>urn:x:device:MediaServer:1</deviceType><UDN>u</UDN></device></root>",
                  String(repeating: "<a>", count: 5000), "<!DOCTYPE r [<!ENTITY x SYSTEM \"file:///etc/passwd\">]><root>&x;</root>"] {
            XCTAssertNil(Renderer(description: Data(s.utf8), from: l))
        }
        for s in ["", "HTTP/1.1 404 No\r\n\r\n", "NOTIFY * HTTP/1.1\r\nLOCATION: http://127.0.0.1/\r\n\r\n",
                  "HTTP/1.1 200 OK\r\nST: urn:schemas-upnp-org:device:MediaRenderer:1\r\nLOCATION: https://127.0.0.1/\r\n\r\n"] {
            XCTAssertNil(SSDP.location(Data(s.utf8), sender: "127.0.0.1"))
        }
        XCTAssertEqual(Renderer.volumeTop(scpd: Data("<x/>".utf8)), 100)
    }
}
