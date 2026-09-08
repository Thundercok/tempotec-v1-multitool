import AppKit
@testable import BreachCore
@testable import BreachMac
@testable import BreachScene
import XCTest

/// The pictures, off screen. No window is ever shown here.
final class SceneTests: XCTestCase {
    func testEveryActOnEveryScreen() {
        var bare = Sample.model
        bare.facts = MacFacts()
        bare.nodes = Array(bare.nodes.prefix(4))
        var odd = Sample.model
        odd.facts.app = String(repeating: "Ế", count: 90)
        odd.facts.procs = 9000
        let models = [Sample.model, bare, odd], sizes = [(640, 400), (735, 478), (1280, 360), (360, 640)]
        let all = SceneAct.allCases.flatMap { a in models.flatMap { m in sizes.map { (a, m, $0.0, $0.1) } } }
        let lock = NSLock()
        var wrong: [String] = []
        DispatchQueue.concurrentPerform(iterations: all.count) { i in
            let (a, m, w, h) = all[i]
            func check(_ ok: Bool, _ what: String) { if !ok { lock.withLock { wrong.append("\(a) \(w)x\(h) \(what)") } } }
            var last: [UInt32] = []
            for s in 0...a.steps(m) {
                let p = Scene.draw(a, step: s, m, w: w, h: h)
                check(p.px.count == w * h, "size")
                if m == Sample.model, w == 640 { check(p.px != last, "step \(s) adds nothing") }
                last = p.px
            }
            check(Scene.draw(a, step: a.steps(m) + 3, m, w: w, h: h).px == last, "does not stand still")
            check(Set(Scene.companion(a, m, w: w, h: h).px).count > 1, "empty second screen")
        }
        XCTAssertEqual(wrong, [])
    }

    /// No flashes: from one step to the next only a small part changes, and most of the screen never turns.
    func testStepsAreCalm() {
        let m = Sample.model
        for a in SceneAct.allCases {
            for s in 1...a.steps(m) {
                let x = Scene.draw(a, step: s - 1, m, w: 640, h: 400).px, y = Scene.draw(a, step: s, m, w: 640, h: 400).px
                let part = Double(zip(x, y).filter { $0 != $1 }.count) / Double(x.count)
                XCTAssertLessThan(part, 0.25, "\(a) step \(s)")
            }
        }
    }

    func testThePanel() {
        var d = DefenderState()
        d.of = 12
        let empty = Scene.panel(d)
        XCTAssertEqual([empty.w, empty.h], [Scene.panelSize.w, Scene.panelSize.h])
        (d.taken, d.last, d.trace) = (5, "Visual Studio Code", 60)
        let some = Scene.panel(d)
        XCTAssertNotEqual(some.px, empty.px)
        for e in [DefenderState.End.won, .lost, .quit] {
            d.end = e
            XCTAssertNotEqual(Scene.panel(d).px, some.px)
        }
        d.of = 0
        _ = Scene.panel(d)
    }

    func testPicturesAreWritten() throws {
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("v1breach-\(UUID().uuidString)")
        defer { try? FileManager.default.removeItem(at: dir) }
        let files = try Pictures.write(Sample.model, to: dir)
        XCTAssertEqual(files.count, 21)
        for f in files { XCTAssertNotNil(NSImage(contentsOf: f)) }
    }

    /// The picture sits in the window from its top left corner, the right way up.
    func testTheViewShowsThePictureTheRightWayUp() throws {
        var p = Pixels(10, 5, Ink.paper)
        p.rect(0, 0, 3, 1, Ink.red)
        let (v, l) = LiveStage.view(NSSize(width: 38, height: 20), picture: NSSize(width: 40, height: 20))
        l.contents = p.image
        let c = try XCTUnwrap(CGContext(data: nil, width: 38, height: 20, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                        bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue))
        try XCTUnwrap(v.layer).render(in: c)
        let b = NSBitmapImageRep(cgImage: try XCTUnwrap(c.makeImage()))
        func red(_ x: Int, _ y: Int) -> Bool { (b.colorAt(x: x, y: y)?.greenComponent ?? 1) < 0.5 }
        XCTAssertTrue(red(1, 1) && red(10, 2))
        XCTAssertFalse(red(14, 1) || red(1, 6) || red(1, 18))
    }
}
