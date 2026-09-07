import AppKit
import V1Control

/// Settings, from `defaults write io.github.thundercok.v1quickpick KEY VALUE`
/// (or `-KEY VALUE` on the command line when run with `swift run`):
///   hotkey     "ctrl+opt+cmd+v" by default
///   adbPath    adb binary; default: Homebrew, /usr/local, Android SDK, PATH
///   adbSerial  `adb -s` serial; the V1 reports ingenic_2233
///   dryRun     YES: no adb, a fake player answers (to try the UI)
///   hidePlayerAtLaunch  YES: start with only the menu-bar item
struct Settings {
    static let defaultHotkey = "ctrl+opt+cmd+v"

    var hotkey: String
    var adbPath: String?
    var adbSerial: String?
    var dryRun: Bool

    init(_ d: UserDefaults = .standard) {
        hotkey = d.string(forKey: "hotkey") ?? Settings.defaultHotkey
        adbPath = d.string(forKey: "adbPath").flatMap { $0.isEmpty ? nil : $0 }
        adbSerial = d.string(forKey: "adbSerial").flatMap { $0.isEmpty ? nil : $0 }
        dryRun = d.bool(forKey: "dryRun")
    }

    func transport() -> V1Transport {
        if dryRun {
            var s = DeviceState()
            s.playback = .playing
            s.volume = 12
            s.volumeMax = 20
            s.track = "/usr/data/mnt/sd_0/Music/Example Artist/Example Album/01 Example Track.flac"
            s.title = "Example Track"
            s.artist = "Example Artist"
            s.album = "Example Album"
            s.codec = "FLAC"
            s.sampleRate = 96000
            s.positionMs = 61_000
            s.lengthMs = 245_000
            s.queueCount = 2
            s.eqProfiles = ["Example profile A", "Example profile B"]
            s.eqCount = 2
            return DryRunTransport(state: s)
        }
        return ADBTransport(config: ADBConfig(adbPath: adbPath, serial: adbSerial))
    }
}

@MainActor
final class AppDelegate: NSObject, NSApplicationDelegate {
    private var statusItem: NSStatusItem?
    private var hotKey: HotKey?
    private var palette: PaletteController?
    private var player: PlayerWindowController?

    func applicationDidFinishLaunching(_ notification: Notification) {
        let settings = Settings()
        let transport = settings.transport()
        let palette = PaletteController(transport: transport)
        self.palette = palette
        let player = PlayerWindowController(store: PlayerStore(transport: transport))
        self.player = player
        NSApp.mainMenu = Self.mainMenu()

        var hotkeyNote: String
        if let combo = HotKey.Combo(settings.hotkey) ?? HotKey.Combo(Settings.defaultHotkey) {
            hotKey = HotKey(combo) { [weak palette] in
                MainActor.assumeIsolated { palette?.toggle() }
            }
            hotkeyNote = hotKey == nil ? "\(combo.label) is taken by another app" : combo.label
            palette.hotkeyLabel = hotKey == nil ? "" : combo.label
        } else {
            hotkeyNote = "bad hotkey setting"
        }
        if settings.dryRun { hotkeyNote += "  (dry run)" }

        let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
        item.button?.title = hotKey == nil ? "V1!" : "V1"
        item.button?.toolTip = "V1 QuickPick: \(hotkeyNote)"
        let menu = NSMenu()
        let open = NSMenuItem(title: "Open Player", action: #selector(showPlayer), keyEquivalent: "")
        open.target = self
        menu.addItem(open)
        let show = NSMenuItem(title: "Show palette", action: #selector(showPalette), keyEquivalent: "")
        show.target = self
        menu.addItem(show)
        let note = NSMenuItem(title: "Hotkey: \(hotkeyNote)", action: nil, keyEquivalent: "")
        note.isEnabled = false
        menu.addItem(note)
        menu.addItem(.separator())
        let quit = NSMenuItem(title: "Quit QuickPick", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        menu.addItem(quit)
        item.menu = menu
        statusItem = item
        if !UserDefaults.standard.bool(forKey: "hidePlayerAtLaunch") { player.show() }
    }

    @objc private func showPlayer() {
        player?.show()
    }

    /// Only while the player window is open does the app have a menu bar;
    /// these give it ⌘W, ⌘M and ⌘Q.
    private static func mainMenu() -> NSMenu {
        let main = NSMenu()
        let appItem = NSMenuItem()
        let appMenu = NSMenu()
        appMenu.addItem(NSMenuItem(title: "Quit QuickPick", action: #selector(NSApplication.terminate(_:)),
                                   keyEquivalent: "q"))
        appItem.submenu = appMenu
        main.addItem(appItem)
        let windowItem = NSMenuItem()
        let windowMenu = NSMenu(title: "Window")
        windowMenu.addItem(NSMenuItem(title: "Close", action: #selector(NSWindow.performClose(_:)), keyEquivalent: "w"))
        windowMenu.addItem(NSMenuItem(title: "Minimize", action: #selector(NSWindow.performMiniaturize(_:)),
                                      keyEquivalent: "m"))
        windowItem.submenu = windowMenu
        main.addItem(windowItem)
        return main
    }

    @objc private func showPalette() {
        palette?.show()
    }
}

let app = NSApplication.shared
app.setActivationPolicy(.accessory)   /* no Dock icon; LSUIElement in the bundle does the same */
let delegate = MainActor.assumeIsolated { AppDelegate() }
app.delegate = delegate
app.run()
