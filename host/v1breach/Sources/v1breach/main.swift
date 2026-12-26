import AppKit
import BreachCore
import BreachMac
import BreachScene

func fail(_ s: String, _ code: Int32) -> Never {
    FileHandle.standardError.write(Data((s + "\n").utf8))
    exit(code)
}

setvbuf(stdout, nil, _IOLBF, 0)
guard let options = Options(Array(CommandLine.arguments.dropFirst())) else { fail(Options.usage, 2) }
if options.help {
    print(Options.usage)
    exit(0)
}
if options.allowKeys {
    print(CGRequestPostEventAccess() ? "Allowed: play, next and previous will be on the V1's list."
        : "Turn it on in System Settings > Privacy & Security > Accessibility, for the program you start v1breach from.")
    exit(0)
}

let live = options.pretend || options.sample ? nil : LiveProfile()
let profile: MacProfile = live ?? FixedProfile(model: Sample.model.model, facts: Sample.facts, nodes: Sample.nodes)

if options.facts || options.pictures != nil {
    _ = profile.facts()                            /* the load is a difference of two looks */
    usleep(500_000)
    let m = SceneModel(model: profile.model, facts: profile.facts(), nodes: profile.nodes())
    guard let dir = options.pictures else {
        print("model \(m.model)")
        var feed = FactFeed()
        (feed.news(m.facts, now: 0) + [.nodes(m.nodes)]).flatMap(\.lines).forEach { print($0) }
        exit(0)
    }
    do {
        try Pictures.write(m, to: URL(fileURLWithPath: dir, isDirectory: true)).forEach { print($0.path) }
        exit(0)
    } catch { fail("could not write the pictures: \(error.localizedDescription)", 1) }
}

// MARK: running

signal(SIGPIPE, SIG_IGN)
func tell(_ s: String) {                           /* stdout belongs to the V1 in --stdio */
    if options.stdio { FileHandle.standardError.write(Data((s + "\n").utf8)) } else { print(s) }
}

let link: LinkTransport
if options.stdio { link = StdioLink() } else {
    guard let adb = options.adb ?? ADBLink.locate() else { fail("adb not found: --adb PATH", 1) }
    var c = ADBLink.Config(adb: adb)
    if let s = options.serial { c.serial = s }
    let lock = open(NSTemporaryDirectory() + "v1breach.lock", O_CREAT | O_RDWR | O_CLOEXEC, 0o600)
    if lock >= 0, flock(lock, LOCK_EX | LOCK_NB) != 0 { fail("v1breach runs already", 1) }
    link = ADBLink(config: c)
}

let app = NSApplication.shared
app.setActivationPolicy(.accessory)                /* no Dock icon, no menu */

let mac: MacSystem, stage: Stage
let liveStage = LiveStage()
var home: HomeDevices?
if let live {
    mac = LiveSystem(privacy: live.privacy)
    stage = liveStage
    if options.looksAtHome() {
        home = HomeDevices(privacy: live.privacy)
    } else {
        tell("not looking for TVs and speakers: start it from Terminal, or with --home")
    }
    if !mac.mayPressKeys { tell("play, next and previous are left out: see --allow-keys") }
} else {
    let m = PretendMac(), s = PretendStage()
    m.onDid = { t in DispatchQueue.main.async { tell("pretend: \(t)") } }
    s.onChange = { tell("pretend: \($0)") }
    (mac, stage) = (m, s)
}

let session = Session(profile: profile, engine: ActionEngine(mac: mac, home: home), work: QueueWork(), stage: stage)
func now() -> TimeInterval { ProcessInfo.processInfo.systemUptime }
func leave(_ code: Int32) -> Never {
    session.shutdown(now: now())
    home?.stop()
    link.stop()
    exit(code)
}

session.send = link.send
session.relink = link.relink
session.log = tell
liveStage.onEnd = { session.endShow($0, now()) }
liveStage.hardEnd = {
    link.stop()
    _exit(3)
}
link.onEvent = { e in
    switch e {
    case .up: session.linkUp(now: now())
    case .line(let l): session.receive(l, now: now())
    case .left: session.playerLeft(now: now())
    case .down(let why):
        if options.stdio {                         /* what was asked last still gets its answer */
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) { leave(0) }
            return
        }
        session.linkDown(now: now())
        tell("waiting: \(why)")
    }
}

let signals = [SIGINT, SIGTERM, SIGHUP].map { s -> DispatchSourceSignal in
    signal(s, SIG_IGN)
    let d = DispatchSource.makeSignalSource(signal: s, queue: .main)
    d.setEventHandler { leave(0) }
    d.resume()
    return d
}
/* App Nap would stretch the 2 s between two signs of life */
let activity = ProcessInfo.processInfo.beginActivity(options: .userInitiatedAllowingIdleSystemSleep, reason: "talking to the V1")
let timer = Timer(timeInterval: 0.15, repeats: true) { _ in session.tick(now: now()) }
RunLoop.main.add(timer, forMode: .common)
home?.start()
link.start()
tell(options.pretend ? "pretending: nothing is done to this Mac" : "ready for the V1: open Profiler on it. Ctrl-C ends this.")
app.run()
withExtendedLifetime((signals, activity)) {}
