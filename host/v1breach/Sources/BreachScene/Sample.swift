import BreachCore

/// A Mac that does not exist, for the tests, the pictures and `--pretend`.
public enum Sample {
    public static var facts: MacFacts {
        var f = MacFacts()
        (f.os, f.chip, f.up, f.app) = ("macOS 26.0", "Apple M9", 273_840, "Notes")
        (f.battery, f.onCable, f.cpu, f.mem, f.disk) = (82, false, 17, 64, 71)
        (f.vol, f.mute, f.out, f.net, f.procs) = (40, false, "MacBook Air Speakers", "wifi", 486)
        (f.firewall, f.encrypt, f.integrity, f.ssh, f.screen) = ("on", "on", "on", "off", "off")
        (f.mic, f.cam, f.exposed, f.local) = ("off", "off", 3, 4)
        return f
    }

    public static let nodes: [Node] = [
        Node(kind: .port, port: 5000, name: "ControlCenter"), Node(kind: .app, port: 0, name: "Safari"),
        Node(kind: .port, port: 49152, name: "rapportd"), Node(kind: .app, port: 0, name: "Notes"),
        Node(kind: .port, port: 5432, name: "postgres"), Node(kind: .app, port: 0, name: "Music"),
        Node(kind: .port, port: 5037, name: "adb"), Node(kind: .app, port: 0, name: "Visual Studio Code"),
        Node(kind: .port, port: 8080, name: "node"), Node(kind: .app, port: 0, name: "Terminal"),
        Node(kind: .port, port: 11434, name: "ollama"), Node(kind: .app, port: 0, name: "Finder"),
    ]

    public static var model: SceneModel { SceneModel(model: "MacBook Air", facts: facts, nodes: nodes) }
}
