import AppKit

/// A floating panel that takes the keyboard without activating QuickPick:
/// the app you were in stays frontmost, and gets focus back on hide.
final class PalettePanel: NSPanel {
    var onCancel: (() -> Void)?
    var onResignKey: (() -> Void)?
    var onCommandDigit: ((Int) -> Void)?

    init(size: NSSize) {
        /* .nonactivatingPanel only works when given at init. */
        super.init(contentRect: NSRect(origin: .zero, size: size),
                   styleMask: [.nonactivatingPanel, .titled, .fullSizeContentView],
                   backing: .buffered, defer: true)
        isFloatingPanel = true
        level = .floating
        collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .transient, .ignoresCycle]
        titleVisibility = .hidden
        titlebarAppearsTransparent = true
        for b in [NSWindow.ButtonType.closeButton, .miniaturizeButton, .zoomButton] {
            standardWindowButton(b)?.isHidden = true
        }
        isMovableByWindowBackground = false
        hidesOnDeactivate = false
        becomesKeyOnlyIfNeeded = false
        isReleasedWhenClosed = false
        isOpaque = false
        backgroundColor = .clear
        hasShadow = true
        animationBehavior = .utilityWindow
    }

    override var canBecomeKey: Bool { true }
    override var canBecomeMain: Bool { false }

    /* Esc, from any control inside. */
    override func cancelOperation(_ sender: Any?) { onCancel?() }

    override func resignKey() {
        super.resignKey()
        onResignKey?()
    }

    /* ⌘1 ... ⌘9 pick a visible row. */
    override func performKeyEquivalent(with event: NSEvent) -> Bool {
        let mods = event.modifierFlags.intersection(.deviceIndependentFlagsMask)
        if mods == .command, let c = event.charactersIgnoringModifiers, c.count == 1,
           let d = Int(c), (1...9).contains(d) {
            onCommandDigit?(d)
            return true
        }
        return super.performKeyEquivalent(with: event)
    }
}
