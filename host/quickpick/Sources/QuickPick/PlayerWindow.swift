import AppKit
import SwiftUI

/// The player window. The app is a menu-bar app; while this window is open
/// it also shows in the Dock and the app switcher, so ⌘Tab reaches it.
@MainActor
final class PlayerWindowController: NSObject, NSWindowDelegate {
    let store: PlayerStore
    private var window: NSWindow?

    init(store: PlayerStore) {
        self.store = store
    }

    var isVisible: Bool { window?.isVisible ?? false }

    func show() {
        if window == nil {
            let w = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 420, height: 740),
                             styleMask: [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView],
                             backing: .buffered, defer: false)
            w.title = "V1"
            w.titleVisibility = .hidden
            w.titlebarAppearsTransparent = true
            w.isReleasedWhenClosed = false
            w.isMovableByWindowBackground = false   /* dragging the scrubber must not move the window */
            w.backgroundColor = .black
            w.contentView = NSHostingView(rootView: NowPlayingView(store: store))
            w.contentMinSize = NSSize(width: 380, height: 680)
            w.delegate = self
            if !w.setFrameUsingName("V1PlayerWindow") { w.center() }
            w.setFrameAutosaveName("V1PlayerWindow")
            window = w
        }
        NSApp.setActivationPolicy(.regular)
        NSApp.activate(ignoringOtherApps: true)
        window?.makeKeyAndOrderFront(nil)
        store.start()
    }

    func windowWillClose(_ notification: Notification) {
        store.stop()
        NSApp.setActivationPolicy(.accessory)
    }
}
