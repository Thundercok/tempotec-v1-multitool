import BreachCore
import Foundation

/// The takeover as files, to look at without any window.
public enum Pictures {
    public static func write(_ m: SceneModel, to dir: URL) throws -> [URL] {
        try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        var out: [URL] = []
        func put(_ p: Pixels, _ name: String, _ scale: Int) throws {
            let u = dir.appendingPathComponent(name + ".png")
            try p.writePNG(u, scale: scale)
            out.append(u)
        }
        for a in SceneAct.allCases {
            let n = a.rawValue + 1, last = a.steps(m)
            try put(Scene.draw(a, step: last, m, w: 640, h: 400), "act\(n)-\(a)", 4)
            try put(Scene.draw(a, step: last / 2, m, w: 640, h: 400), "act\(n)-\(a)-halfway", 2)
            try put(Scene.companion(a, m, w: 640, h: 360), "act\(n)-\(a)-second-screen", 2)
        }
        var d = DefenderState()
        (d.taken, d.of, d.last, d.trace) = (min(3, m.nodes.count), m.nodes.count, m.nodes.dropFirst(2).first?.name ?? "", 35)
        try put(Scene.panel(d), "panel-playing", 3)
        d.end = .lost
        d.trace = 100
        try put(Scene.panel(d), "panel-lost", 3)
        d.end = .won
        (d.taken, d.trace) = (d.of, 60)
        try put(Scene.panel(d), "panel-won", 3)
        return out
    }
}
