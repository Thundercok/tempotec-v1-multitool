@testable import BreachCore
@testable import BreachMac
import BreachScene
import XCTest

final class ProfileTests: XCTestCase {
    private let owner = Privacy(names: ["Ánh Ngọc Example", "anhngoc", "Anhs-MacBook-Air.local"])

    func testTheOwnersNameStaysHome() {
        XCTAssertEqual(owner.scrub("Anh’s AirPods Pro", instead: "Headphones"), "AirPods Pro")
        XCTAssertEqual(owner.scrub("Loa của Ánh", instead: "Speaker"), "Speaker")
        XCTAssertEqual(owner.scrub("ANHNGOC speaker", instead: "Speaker"), "Speaker")
        XCTAssertEqual(owner.scrub("xanhngocx", instead: "Speaker"), "Speaker", "inside a word too")
        XCTAssertEqual(owner.scrub("MacBook Air Speakers", instead: "Speaker"), "MacBook Air Speakers", "the kind of Mac is no secret")
        XCTAssertEqual(owner.program("Anh's Notes"), nil)
        XCTAssertEqual(owner.program("Safari"), "Safari")
        XCTAssertNil(owner.program("/usr/bin/x"))
        XCTAssertNil(owner.program("someone@example.com"))
    }

    func testAddressesStayHome() {
        XCTAssertEqual(owner.scrub("Sonos One (192.168.1.7)", instead: "x"), "Sonos One")
        XCTAssertEqual(owner.scrub("TV 192.168.1.7:8080", instead: "x"), "TV")
        XCTAssertEqual(owner.scrub("Box aa:bb:cc:dd:ee:ff", instead: "x"), "Box")
        XCTAssertEqual(owner.scrub("TV fe80::1:2:3", instead: "x"), "TV")
        XCTAssertEqual(owner.scrub("someone@example.com", instead: "Player 1"), "Player 1")
    }

    func testNodesHaveVarietyAndNoTwins() {
        let l = (0..<20).map { Listener(program: "daemon\($0 % 10)", port: 3000 + $0) } + [Listener(program: "Safari", port: 99), Listener(program: "bad", port: 0)]
        let n = NodePicker.pick(listeners: l, apps: ["Safari", "Notes", "Notes", "Music", "Mail", "Maps", "Anh's Tool", "Calendar"], spare: ["Dock"], privacy: owner)
        XCTAssertEqual(n.count, 12)
        XCTAssertEqual(Set(n.map(\.name)).count, 12)
        XCTAssertGreaterThanOrEqual(n.filter { $0.kind == .app }.count, 5)
        XCTAssertFalse(n.contains { $0.name.contains("Anh") || $0.name == "Dock" || $0.name == "bad" })
        XCTAssertTrue(n.allSatisfy { ($0.kind == .port) == ($0.port > 0) })
    }

    func testFewNodesAreFilledUp() {
        XCTAssertEqual(NodePicker.pick(listeners: [], apps: ["Finder"], spare: ["Dock", "Siri", "Spotlight", "More"], privacy: owner).map(\.name),
                       ["Finder", "Dock", "Siri", "Spotlight"])
        XCTAssertEqual(NodePicker.pick(listeners: [], apps: (0..<30).map { "App \($0)" }, spare: [], privacy: owner).count, 12)
    }

    func testFactsAreSaidOnceAndWhenTheyChange() {
        var feed = FactFeed(), f = Sample.facts
        let first = feed.news(f, now: 0).flatMap(\.lines)
        XCTAssertEqual(first, ["fact os macOS 26.0", "fact chip Apple M9", "fact up 273840", "fact app Notes", "fact battery 82", "fact power battery",
                               "fact cpu 17", "fact mem 64", "fact disk 71", "fact vol 40", "fact mute 0", "fact out MacBook Air Speakers",
                               "fact net wifi", "fact procs 486", "fact firewall on", "fact encrypt on", "fact integrity on",
                               "fact ssh off", "fact screen off", "fact mic off", "fact cam off", "fact exposed 3", "fact local 4"])
        XCTAssertEqual(feed.news(f, now: 10), [])
        (f.vol, f.up, f.cpu) = (41, 273_850, 18)
        XCTAssertEqual(feed.news(f, now: 10), [.fact(.vol, "41")], "the clock and one per cent of load are no news")
        f.vol = 42
        XCTAssertEqual(feed.news(f, now: 10.5), [], "not twice in a second")
        XCTAssertEqual(feed.news(f, now: 11), [.fact(.vol, "42")])
        f.battery = nil
        XCTAssertEqual(feed.news(f, now: 13), [])
    }

    func testThePortsOfTheSystemCount() {
        let o = OpenPorts(netstat: """
            Active Internet connections (including servers)
            Proto Recv-Q Send-Q  Local Address          Foreign Address        (state)
            tcp4       0      0  *.5900                 *.*                    LISTEN
            tcp4       0      0  127.0.0.1.5900         *.*                    LISTEN
            tcp4       0      0  10.0.0.2.3000          *.*                    LISTEN
            tcp4       0      0  127.0.0.1.631          *.*                    LISTEN
            tcp6       0      0  ::1.631                *.*                    LISTEN
            tcp6       0      0  fe80::1%lo0.88         *.*                    LISTEN
            tcp4       0      0  10.0.0.2.22            10.0.0.9.50000         ESTABLISHED
            """)
        XCTAssertEqual(o?.exposed, [5900, 3000])
        XCTAssertEqual(o?.local, [631, 88])
        XCTAssertEqual(o?.has(22), false)
        XCTAssertEqual(o?.system(besides: []), [Listener(program: "Screen Sharing", port: 5900)])
        XCTAssertEqual(o?.system(besides: [Listener(program: "Other", port: 5900)]), [])
        XCTAssertNil(OpenPorts(netstat: ""), "not known is not the same as closed")
    }

    /// Only reads this Mac, and checks shapes: no value of it is written down here.
    func testThisMacCanBeRead() {
        let p = LiveProfile()
        _ = p.facts()
        usleep(300_000)
        let f = p.facts(), n = p.nodes()
        for k in [FactKey.os, .chip, .up, .cpu, .mem, .disk, .net, .procs, .ssh, .screen, .exposed, .local] { XCTAssertNotNil(f.text(k), k.rawValue) }
        for v in [f.cpu, f.mem, f.disk].compactMap({ $0 }) { XCTAssertTrue((0...100).contains(v)) }
        XCTAssertTrue(["wifi", "cable", "none"].contains(f.net ?? ""))
        XCTAssertTrue((NodePicker.least...NodePicker.most).contains(n.count))
        XCTAssertEqual(Set(n.map(\.name)).count, n.count)
        let all = (FactKey.allCases.compactMap(f.text) + n.map(\.name) + [p.model]).joined(separator: "\n")
        XCTAssertFalse(all.lowercased().contains(NSUserName().lowercased()))
        XCTAssertFalse(all.contains("/"))
        XCTAssertEqual(LiveProfile.plainModel("MacBookAir9,1"), "MacBook Air")
        XCTAssertEqual(LiveProfile.plainModel("Mac99,1"), "Mac")
    }
}
