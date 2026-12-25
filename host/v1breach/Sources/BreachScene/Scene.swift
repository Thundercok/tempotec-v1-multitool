import BreachCore
import Foundation

/// The takeover's pictures: the V1's Paper look at the size of a wall. Every
/// picture is still; a step adds one thing, and it stays.
public enum Scene {
    /// Screen pixels in one of ours: at least 640 x 360 of them fit.
    public static func unit(_ pw: Int, _ ph: Int) -> Int { max(1, min(pw / 640, ph / 360)) }

    private struct Box {
        let l: Int, r: Int, t: Int, b: Int
        var w: Int { r - l }
        var h: Int { b - t }
        var mid: Int { (l + r) / 2 }
    }

    public static func draw(_ act: SceneAct, step: Int, _ m: SceneModel, w: Int, h: Int) -> Pixels {
        var p = Pixels(w, h, act == .crowd ? Ink.ink : Ink.paper)
        if act == .crowd {
            crowd(&p, step, m)
            return p
        }
        let cw = min(w - 48, 860), ch = min(h - 36, 520)
        let page = Box(l: (w - cw) / 2, r: (w + cw) / 2, t: (h - ch) / 2, b: (h + ch) / 2)
        let title: String, foot: String
        switch act {
        case .target: (title, foot) = ("TARGET", "What this Mac tells about itself")
        case .map:
            let doors = m.nodes.filter { $0.kind == .port }.count
            (title, foot) = ("WAYS IN", doors == 0 ? "Programs that run now" : "\(count(doors, "door")) listening for a knock, \(count(m.nodes.count - doors, "open program"))")
        case .taken: (title, foot) = ("TAKING OVER", "\(min(step, m.nodes.count)) of \(m.nodes.count) taken")
        case .dials: (title, foot) = ("WITHIN REACH", "Read from this Mac a moment ago")
        case .crowd, .reveal: (title, foot) = ("THE V1", "Esc, or Back on the V1, ends it")
        }
        frame(&p, page, act, title, foot)
        let body = Box(l: page.l, r: page.r, t: page.t + 34, b: page.b - 24)
        switch act {
        case .target: target(&p, body, step, m)
        case .map: map(&p, body, step, m)
        case .taken: taken(&p, body, step, m)
        case .dials: dials(&p, body, step, m)
        case .reveal: reveal(&p, body, step, m)
        case .crowd: break
        }
        return p
    }

    static func count(_ n: Int, _ s: String) -> String { "\(n) \(s)\(n == 1 ? "" : "s")" }

    static func long(_ s: Int) -> String {
        let m = s / 60, h = m / 60, d = h / 24
        return d > 0 ? "\(count(d, "day")) \(h % 24) h" : h > 0 ? "\(h) h \(m % 60) min" : "\(m) min"
    }

    private static func frame(_ p: inout Pixels, _ b: Box, _ act: SceneAct, _ title: String, _ foot: String) {
        p.tag(b.l, b.t, title)
        p.rect(b.l, b.t + 19, b.w, 1, Ink.ink)
        let n = SceneAct.allCases.count
        for i in 0..<n {
            let x = b.r - (n - i) * 11 + 3
            if i <= act.rawValue { p.rect(x, b.t + 6, 8, 8, i == act.rawValue ? Ink.red : Ink.ink) } else { p.outline(x, b.t + 6, 8, 8, Ink.border) }
        }
        p.rect(b.l, b.b - 16, b.w, 1, Ink.hair)
        p.text(.small, b.l, b.b - 9, foot, Ink.muted, most: b.w - 90)
        if act != .reveal { p.text(.small, b.r, b.b - 9, "Esc ends this", Ink.dim, side: .right) }
    }

    /// The red corners the V1 puts around what it looks at.
    private static func corners(_ p: inout Pixels, _ x: Int, _ y: Int, _ w: Int, _ h: Int, _ len: Int, _ t: Int) {
        for (cx, cy) in [(0, 0), (1, 0), (0, 1), (1, 1)] {
            p.rect(cx == 0 ? x : x + w - len, cy == 0 ? y : y + h - t, len, t, Ink.red)
            p.rect(cx == 0 ? x : x + w - t, cy == 0 ? y : y + h - len, t, len, Ink.red)
        }
    }

    private static func row(_ p: inout Pixels, _ b: Box, _ y: Int, _ what: String, _ val: String, _ c: UInt32 = Ink.ink) {
        p.text(.big, b.l, y, what, Ink.dim)
        p.text(.bold, b.r, y, val, c, side: .right, most: b.w - Font.big.width(what) - 14)
        p.rect(b.l, y + 17, b.w, 1, Ink.hair)
    }

    /// The largest size at which `s` fits.
    private static func size(_ s: String, _ w: Int, _ most: Int) -> Int {
        (1...most).last { Font.bold.width(s, $0) <= w } ?? 1
    }

    // MARK: 1. the Mac itself

    private static func target(_ p: inout Pixels, _ b: Box, _ step: Int, _ m: SceneModel) {
        let left = Box(l: b.l, r: b.l + b.w * 46 / 100, t: b.t, b: b.b), right = Box(l: b.l + b.w * 53 / 100, r: b.r, t: b.t, b: b.b)
        let lid = min(left.w - 44, (left.h - 60) * 3 / 2), lh = lid * 2 / 3
        let x = left.mid - lid / 2, laptop = m.model.contains("MacBook")
        let all = lh + (laptop ? 12 : 34), y = left.t + (left.h - all) / 2
        p.rect(x, y, lid, lh, Ink.ink)
        p.rect(x + 5, y + 5, lid - 10, lh - 10, Ink.well)
        p.shade(x + 5, y + 5, lid - 10, lh - 10, Ink.hair, every: 4)
        if laptop {
            p.rect(x - 16, y + lh + 2, lid + 32, 7, Ink.ink)
            p.rect(x - 12, y + lh + 9, lid + 24, 3, Ink.ink)
            p.rect(left.mid - 18, y + lh + 2, 36, 3, Ink.border)
        } else {
            p.rect(left.mid - 14, y + lh, 28, 26, Ink.ink)
            p.rect(left.mid - 40, y + lh + 26, 80, 6, Ink.ink)
        }
        let s = max(4, (lh - 40) / Creature.h), cx = left.mid - Creature.w * s / 2, cy = y + (lh - Creature.h * s) / 2
        p.creature(cx, cy, Creature.seed(m.model), scale: s, Ink.ink)
        corners(&p, cx - 12, cy - 10, Creature.w * s + 24, Creature.h * s + 20, 14, 3)

        let f = m.facts
        var rows: [(String, String)] = []
        if let v = f.chip { rows.append(("Chip", v)) }
        if let v = f.os { rows.append(("System", v)) }
        if let v = f.up { rows.append(("Awake for", long(v))) }
        if let v = f.app { rows.append(("In front now", v)) }
        if let v = f.out { rows.append(("Sound goes to", v)) }
        if let v = f.net { rows.append(("Network", v == "wifi" ? "Wi-Fi" : v == "cable" ? "Cable" : "None")) }
        if let v = f.procs { rows.append(("Running", count(v, "program"))) }
        rows = Array(rows.prefix(6))
        let k = size(m.model, right.w, 5), pitch = min(30, (right.h - 11 * k - 46) / 6)
        var at = right.t + (right.h - (11 * k + 40 + pitch * rows.count)) / 2
        p.text(.small, right.l, at, "FOUND ON THE OTHER END OF THE CABLE", Ink.muted, most: right.w)
        at += 18
        p.text(.bold, right.l, at, m.model, Ink.ink, scale: k)
        at += 11 * k + 22
        for (i, r) in rows.enumerated() where i < step { row(&p, right, at + i * pitch, r.0, r.1) }
    }

    // MARK: 2. what answers

    private static func map(_ p: inout Pixels, _ b: Box, _ step: Int, _ m: SceneModel) {
        let cx = b.mid, cy = (b.t + b.b) / 2, n = m.nodes.count
        let rx = max(100, min(b.w / 2 - 168, b.h * 3 / 4)), ry = b.h / 2 - 18
        for k in 1...3 {
            let dots = 36 * k
            for i in 0..<dots {
                let a = Double(i) * 2 * .pi / Double(dots)
                p.rect(cx + Int((cos(a) * Double(rx * k / 3)).rounded()), cy + Int((sin(a) * Double(ry * k / 3)).rounded()), 1, 1, Ink.border)
            }
        }
        var spots: [(Int, Int, Int)] = []                /* x, y, side */
        for i in 0..<n {
            let right = i % 2 == 0, k = i / 2, of = right ? (n + 1) / 2 : n / 2
            let v = of == 1 ? 0 : Double(2 * k + 1 - of) / Double(of) * 1.12     /* -1 the top, 1 the bottom */
            let y = max(-0.97, min(0.97, v)), x = (1 - y * y).squareRoot()
            spots.append((cx + (right ? 1 : -1) * Int(x * Double(rx)), cy + Int(y * Double(ry)), right ? 1 : -1))
        }
        for (i, s) in spots.enumerated() where i < step { p.line(cx, cy, s.0, s.1, Ink.ink, dash: 2) }
        for (i, s) in spots.enumerated() {
            guard i < step else {
                p.rect(s.0 - 1, s.1 - 1, 3, 3, Ink.border)
                continue
            }
            let node = m.nodes[i], z = 3, w = Creature.w * z, h = Creature.h * z
            p.rect(s.0 - w / 2 - 3, s.1 - h / 2 - 3, w + 6, h + 6, Ink.paper)
            p.creature(s.0 - w / 2, s.1 - h / 2, Creature.seed(node.name), scale: z, Ink.ink)
            let x = s.0 + s.2 * (w / 2 + 9), side: Side = s.2 > 0 ? .left : .right
            let room = s.2 > 0 ? b.r - x : x - b.l
            let tw = min(room, max(Font.bold.width(node.name), 62)) + 3
            p.rect(s.2 > 0 ? x - 3 : x - tw, s.1 - 13, tw + 3, 29, Ink.paper)      /* no ring through the words */
            p.text(.bold, x, s.1 - 11, node.name, Ink.ink, side: side, most: room)
            if node.kind == .port {
                p.rect(s.2 > 0 ? x : x - 5, s.1 + 6, 5, 5, Ink.red)
                p.text(.small, x + s.2 * 9, s.1 + 4, "port \(node.port)", Ink.muted, side: side, most: room - 9)
            } else {
                p.text(.small, x, s.1 + 4, "open", Ink.dim, side: side)
            }
        }
        p.rect(cx - 27, cy - 18, 54, 36, Ink.paper)
        p.rect(cx - 24, cy - 15, 48, 30, Ink.ink)
        p.rect(cx + 27, cy - 15, 4, 30, Ink.red)
        p.text(.bold, cx, cy - 11, "V1", Ink.onInk, scale: 2, side: .middle)
    }

    // MARK: 3. one by one

    private static func taken(_ p: inout Pixels, _ b: Box, _ step: Int, _ m: SceneModel) {
        let n = m.nodes.count, cols = n <= 4 ? 2 : n <= 9 ? 3 : 4, rows = (n + cols - 1) / cols
        let gap = 13, cw = (b.w - gap * (cols - 1) - 4) / cols, ch = min(112, (b.h - 6 - gap * (rows - 1) - 4) / rows)
        let top = b.t + (b.h - 6 - (ch * rows + gap * (rows - 1) + 4)) / 2
        for (i, node) in m.nodes.enumerated() {
            let last = i / cols == rows - 1 ? n - (rows - 1) * cols : cols
            let x = b.l + (b.w - 4 - last * cw - (last - 1) * gap) / 2 + i % cols * (cw + gap), y = top + i / cols * (ch + gap)
            let mine = i < step
            if mine {
                p.rect(x + 4, y + 4, cw, ch, Ink.red)
                p.rect(x, y, cw, ch, Ink.ink)
            } else {
                p.outline(x, y, cw, ch, Ink.border)
            }
            let z = max(2, (ch - 44) / Creature.h)
            p.creature(x + 10, y + 10, Creature.seed(node.name), scale: z, mine ? Ink.onInk : Ink.ink, asleep: mine)
            if mine {
                p.text(.bold, x + cw - 10, y + 10, "TAKEN", Ink.onRed, side: .right)
            } else {
                p.text(.small, x + cw - 10, y + 11, node.kind == .port ? "port \(node.port)" : "open", Ink.dim, side: .right)
            }
            let fits = Font.big.width(node.name) <= cw - 20
            p.text(fits ? .big : .small, x + 10, y + ch - (fits ? 20 : 19), node.name, mine ? Ink.onInk : Ink.ink, most: cw - 16)
        }
    }

    // MARK: 4. its dials

    private static func dials(_ p: inout Pixels, _ b: Box, _ step: Int, _ m: SceneModel) {
        let f = m.facts
        var d: [(String, Int, String)] = []
        if let v = f.vol { d.append(("VOLUME", v, f.mute == true ? "Muted" : f.out ?? "Sound output")) }
        if let v = f.battery { d.append(("BATTERY", v, f.onCable == true ? "On its cable" : "On its own")) }
        if let v = f.cpu { d.append(("PROCESSOR", v, f.procs.map { count($0, "program") } ?? "Busy")) }
        if let v = f.mem { d.append(("MEMORY", v, "In use")) }
        if let v = f.disk { d.append(("DISK", v, "Used")) }
        guard !d.isEmpty else { return }
        let gap = 18, cw = (b.w - gap * (d.count - 1)) / d.count, segs = max(8, (b.h - 100) / 8)
        let all = 33 + 14 + segs * 8 + 38, top = b.t + (b.h - all) / 2
        for (i, one) in d.enumerated() {
            let x = b.l + i * (cw + gap), lit = i < step, full = max(one.1 > 0 ? 1 : 0, (one.1 * segs + 50) / 100)
            let y = top + 47
            for s in 0..<segs {
                let at = segs - 1 - s, on = lit && at < full
                p.rect(x, y + s * 8, cw, 6, on ? (at == full - 1 ? Ink.red : Ink.ink) : Ink.grid)
            }
            p.text(.bold, x, y + segs * 8 + 8, one.0, Ink.ink, most: cw)
            guard lit else { continue }
            let tw = p.text(.bold, x, top, String(one.1), Ink.ink, scale: 3)
            p.text(.big, x + tw + 6, top + 22, "%", Ink.muted)
            p.text(.small, x, y + segs * 8 + 25, one.2, Ink.muted, most: cw)
        }
    }

    // MARK: 5. all of them

    /// One creature for each program that runs: the count is real.
    private static func crowd(_ p: inout Pixels, _ step: Int, _ m: SceneModel) {
        let words = "THIS MAC IS MINE", w = p.w, h = p.h
        let k = size(words, min(w - 100, 640), 6), bw = Font.bold.width(words, k) + 56, bh = 11 * k + 62
        let bx = (w - bw) / 2, by = (h - bh) / 2, total = max(m.nodes.count, m.facts.procs ?? m.nodes.count)
        var z = 1, cells: [(Int, Int)] = []
        search: for size in stride(from: 8, through: 1, by: -1) {      /* the largest at which all of them find room */
            for gap in stride(from: size * 6 + 8, through: max(2, size), by: -1) {
                let gx = Creature.w * size + gap, gy = Creature.h * size + gap, cols = (w - 8) / gx, rows = (h - 8) / gy
                let ox = (w - cols * gx + gap) / 2, oy = (h - rows * gy + gap) / 2
                z = size
                cells = []
                for r in 0..<rows {
                    for c in 0..<cols {
                        let x = ox + c * gx, y = oy + r * gy
                        if x + Creature.w * z + 6 > bx, x < bx + bw + 12, y + Creature.h * z + 6 > by, y < by + bh + 12 { continue }
                        cells.append((x, y))
                    }
                }
                if cells.count >= total { break search }
            }
        }
        let shown = cells.count, named = m.nodes.count          /* no holes: the figure is in the words */
        guard shown > 0 else { return }
        /* the known ones stand spread among the others */
        let share = max(1, shown / max(1, named))
        var known: [Int: Node] = [:]
        for (i, n) in m.nodes.enumerated() { known[i * share + Int(Creature.seed(n.name)) % share] = n }
        for i in 0..<shown {
            let c = cells[i]
            p.creature(c.0, c.1, Creature.seed(known[i]?.name ?? "program \(i)"), scale: z, known[i] == nil ? Ink.border : Ink.red)
        }
        guard step >= 1 else { return }
        p.rect(bx + 6, by + 6, bw, bh, Ink.red)
        p.rect(bx, by, bw, bh, Ink.paper)
        p.text(.bold, w / 2, by + 20, words, Ink.ink, scale: k, side: .middle)
        guard step >= 2 else { return }
        p.text(.big, w / 2, by + 20 + 11 * k + 18, "\(count(total, "program")) running. The red ones answered first.", Ink.muted, side: .middle, most: bw - 24)
    }

    // MARK: 6. it was the V1

    private static func reveal(_ p: inout Pixels, _ b: Box, _ step: Int, _ m: SceneModel) {
        let dh = min(b.h, 290), dw = dh * 58 / 100, x = b.l + b.w * 20 / 100 - dw / 2, y = b.t + (b.h - dh) / 2
        for i in 0..<3 {                                 /* its keys, on the side */
            p.rect(x + dw, y + 44 + i * 26, 4, 18, Ink.ink)
        }
        p.rect(x + 3, y, dw - 6, dh, Ink.ink)
        p.rect(x, y + 3, dw, dh - 6, Ink.ink)
        let sw = dw - 20, sh = sw * 4 / 3, sx = x + 10, sy = y + 12
        p.rect(sx, sy, sw, sh, Ink.paper)
        p.rect(sx, sy, 46, 13, Ink.ink)
        p.text(.tiny, sx + 5, sy + 3, "BREACH", Ink.onInk)
        p.rect(sx + 48, sy, 2, 13, Ink.red)
        p.rect(sx, sy + 13, sw, 1, Ink.ink)
        let z = max(3, sw / 16), cy = sy + 14 + (sh - 14 - 30 - Creature.h * z) / 2
        p.creature(sx + (sw - Creature.w * z) / 2, cy, Creature.seed(m.model), scale: z, Ink.ink)
        corners(&p, sx + (sw - Creature.w * z) / 2 - 8, cy - 7, Creature.w * z + 16, Creature.h * z + 14, 8, 2)
        p.rect(sx, sy + sh - 30, sw, 30, Ink.ink)
        p.rect(sx, sy + sh - 30, 3, 30, Ink.red)
        p.text(.small, sx + 9, sy + sh - 24, m.model, Ink.onInk, most: sw - 14)
        p.text(.tiny, sx + 9, sy + sh - 11, "It is yours again", Ink.onSoft, most: sw - 14)
        p.text(.tiny, x + dw / 2, y + dh - (dh - sh - 12) / 2 - 3, "TEMPOTEC V1", Ink.border, side: .middle)

        let r = Box(l: b.l + b.w * 44 / 100, r: b.r, t: b.t, b: b.b)
        let words = "It was the V1.", k = size(words, r.w, 5)
        let pitch = min(28, (b.h - 11 * k - 96) / 4), all = 11 * k + 40 + pitch * 4 + 40
        var at = r.t + max(0, (r.h - all) / 2)
        p.text(.bold, r.l, at, words, Ink.ink, scale: k)
        at += 11 * k + 14
        p.text(.big, r.l, at, "Every picture was drawn from what this Mac told.", Ink.muted, most: r.w)
        at += 28
        if step >= 1 {
            for (i, l) in [("Files touched", "None"), ("Programs closed", "None"), ("Settings changed by it", "None"), ("Kept or sent on", "Nothing")].enumerated() {
                row(&p, r, at + i * pitch, l.0, l.1)
            }
        }
        at += pitch * 4 + 10
        guard step >= 2 else { return }
        let n = m.nodes.count, one = min(36, r.w / max(1, n))
        for (i, node) in m.nodes.enumerated() {
            p.creature(r.l + i * one, at, Creature.seed(node.name), scale: 2, Ink.ink)
        }
        guard step >= 3 else { return }
        p.text(.small, r.l, at + 24, "All \(n) are back at work, and never stopped.", Ink.muted, most: r.w)
    }

    // MARK: other screens, and the defender

    /// A second screen does not repeat the first: one program, very large.
    public static func companion(_ act: SceneAct, _ m: SceneModel, w: Int, h: Int) -> Pixels {
        let dark = act == .crowd, end = act == .reveal
        var p = Pixels(w, h, dark ? Ink.ink : Ink.paper)
        let node = m.nodes.isEmpty ? nil : m.nodes[act.rawValue % m.nodes.count]
        let name = act == .target || end ? m.model : node?.name ?? m.model
        let z = max(4, min(w * 55 / 100 / Creature.w, h * 45 / 100 / Creature.h)), cw = Creature.w * z, ch = Creature.h * z
        let x = (w - cw) / 2, y = (h - ch) / 2 - 24
        p.creature(x, y, Creature.seed(name), scale: z, dark ? Ink.red : Ink.ink, asleep: act == .taken)
        if !dark { corners(&p, x - z * 2, y - z * 2, cw + z * 4, ch + z * 4, z * 2, max(3, z / 4)) }
        let k = min(3, size(name, w - 60, 3)), at = y + ch + z * 2 + 22
        p.text(.bold, w / 2, at, name, dark ? Ink.onInk : Ink.ink, scale: k, side: .middle, most: w - 40)
        let under = end ? "Yours again" : act == .target ? "Found" : act == .taken || dark ? "Taken" : node?.kind == .port ? "Port \(node!.port)" : "Open"
        p.text(.big, w / 2, at + 11 * k + 12, under, dark ? Ink.onSoft : Ink.muted, side: .middle)
        return p
    }

    public static let panelSize = (w: 212, h: 104)

    public static func panel(_ s: DefenderState) -> Pixels {
        let w = panelSize.w, h = panelSize.h
        var p = Pixels(w, h, Ink.paper)
        p.outline(0, 0, w, h, Ink.ink)
        let title: String, line: String
        switch s.end {
        case nil: (title, line) = ("BREAK-IN", s.taken == 0 ? "Somebody is at the door" : "Lost: \(s.last)")
        case .won: (title, line) = ("IT GOT IN", "The V1 has this Mac now")
        case .lost: (title, line) = ("FOUND IT", "The V1 was thrown out")
        case .quit: (title, line) = ("IT LEFT", "The V1 gave up")
        }
        p.tag(0, 0, title)
        p.rect(0, 19, w, 1, Ink.ink)
        p.text(.small, w - 10, 6, "\(s.taken) of \(s.of) lost", Ink.muted, side: .right)
        p.text(.big, 10, 29, line, Ink.ink, most: w - 20)
        let n = max(1, s.of), each = (w - 20 + 3) / n
        for i in 0..<n { p.rect(10 + i * each, 48, each - 3, 9, i < s.taken ? Ink.red : Ink.hair) }
        p.text(.small, 10, 70, "Trace", Ink.muted)
        p.text(.small, w - 10, 70, "\(s.trace) %", Ink.ink, side: .right)
        for i in 0..<32 { p.rect(10 + i * 6, 86, 4, 7, i * 100 < s.trace * 32 ? Ink.ink : Ink.hair) }
        return p
    }
}
