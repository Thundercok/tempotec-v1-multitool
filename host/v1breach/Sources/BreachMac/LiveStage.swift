import AppKit
import BreachCore
import BreachScene
import Carbon.HIToolbox

/// The takeover's windows and the defender's panel. The windows take the keys
/// while they are up, so that nothing is typed blindly into a program below; Esc,
/// a click, Cmd-Tab, the end of the 90 s and a watchdog all take them down.
public final class LiveStage: NSObject, Stage {
    /// Tells the session why the show must end.
    public var onEnd: (Show.End) -> Void = { _ in }

    final class Window: NSPanel {
        var end: (Show.End) -> Void = { _ in }
        override var canBecomeKey: Bool { true }
        override var canBecomeMain: Bool { false }
        override func constrainFrameRect(_ f: NSRect, to s: NSScreen?) -> NSRect { f }     /* over the menu bar too */
        override func keyDown(with e: NSEvent) { if e.keyCode == UInt16(kVK_Escape) { end(.escape) } }
        override func cancelOperation(_ sender: Any?) { end(.escape) }
        override func mouseDown(with e: NSEvent) { end(.clicked) }
        override func rightMouseDown(with e: NSEvent) { end(.clicked) }
    }

    private struct Pane { let window: Window, picture: CALayer, w: Int, h: Int, main: Bool }
    private var panes: [Pane] = []
    private var model: SceneModel?
    private var act: SceneAct?
    private var corner: NSPanel?, cornerPicture: CALayer?
    private var hotKey: EventHotKeyRef?, handler: EventHandlerRef?
    private var watchdog: DispatchSourceTimer?

    /// A hard end 5 s after the show's own: for a main thread that hangs.
    public var hardEnd: () -> Void = { _exit(3) }

    /// A view, and in it the picture: from the top left corner, `size` points large
    /// (up to one of our pixels past the screen's edge).
    static func view(_ frame: NSSize, picture size: NSSize) -> (NSView, CALayer) {
        let v = NSView(frame: NSRect(origin: .zero, size: frame)), back = CALayer(), l = CALayer()
        l.magnificationFilter = .nearest
        l.minificationFilter = .nearest
        l.contentsGravity = .resize
        l.frame = CGRect(x: 0, y: frame.height - size.height, width: size.width, height: size.height)
        back.masksToBounds = true
        back.addSublayer(l)
        v.layer = back
        v.wantsLayer = true
        return (v, l)
    }

    private static func put(_ p: Pixels, on l: CALayer, fade: Bool) {
        guard let image = p.image else { return }
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        if fade {                                  /* one act gives way to the next, once */
            let t = CATransition()
            t.type = .fade
            t.duration = 0.35
            l.add(t, forKey: "act")
        }
        l.contents = image
        CATransaction.commit()
    }

    // MARK: the show

    public func openShow(_ m: SceneModel) -> Bool {
        guard panes.isEmpty, !NSScreen.screens.isEmpty, !LiveSystem.isLocked,
              CGDisplayIsAsleep(CGMainDisplayID()) == 0 else { return false }
        model = m
        act = nil
        for (i, s) in NSScreen.screens.enumerated() {      /* the first has the menu bar */
            let pw = Int(s.frame.width * s.backingScaleFactor), ph = Int(s.frame.height * s.backingScaleFactor)
            let u = i == 0 ? Scene.unit(pw, ph) : max(1, min(pw, ph) / 360)
            let w = Window(contentRect: s.frame, styleMask: [.borderless, .nonactivatingPanel], backing: .buffered, defer: false)
            w.end = { [weak self] why in self?.onEnd(why) }
            w.level = .screenSaver
            w.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .stationary, .ignoresCycle]
            w.isReleasedWhenClosed = false
            w.hidesOnDeactivate = false
            w.animationBehavior = .none
            w.backgroundColor = NSColor(srgbRed: 240 / 255, green: 240 / 255, blue: 232 / 255, alpha: 1)
            let cw = (pw + u - 1) / u, ch = (ph + u - 1) / u, k = CGFloat(u) / s.backingScaleFactor
            let (v, l) = LiveStage.view(s.frame.size, picture: NSSize(width: CGFloat(cw) * k, height: CGFloat(ch) * k))
            w.contentView = v
            w.setFrame(s.frame, display: false)
            panes.append(Pane(window: w, picture: l, w: cw, h: ch, main: i == 0))
        }
        let n = NotificationCenter.default, ws = NSWorkspace.shared.notificationCenter
        n.addObserver(self, selector: #selector(screensChanged), name: NSApplication.didChangeScreenParametersNotification, object: nil)
        ws.addObserver(self, selector: #selector(otherApp), name: NSWorkspace.didActivateApplicationNotification, object: nil)
        ws.addObserver(self, selector: #selector(screensChanged), name: NSWorkspace.screensDidSleepNotification, object: nil)
        ws.addObserver(self, selector: #selector(screensChanged), name: NSWorkspace.sessionDidResignActiveNotification, object: nil)
        catchEsc()
        let t = DispatchSource.makeTimerSource(queue: .global())
        t.schedule(deadline: .now() + Show.limit + 5)
        t.setEventHandler { [hardEnd] in hardEnd() }
        t.resume()
        watchdog = t
        return true
    }

    @objc private func screensChanged() { onEnd(.screens) }
    @objc private func otherApp(_ n: Notification) {
        let a = n.userInfo?[NSWorkspace.applicationUserInfoKey] as? NSRunningApplication
        if a?.processIdentifier != getpid() { onEnd(.otherApp) }
    }

    /// Esc works even when another window has the keys. A hot key needs no
    /// permission, and it is only held while the show is up.
    private func catchEsc() {
        var kind = EventTypeSpec(eventClass: OSType(kEventClassKeyboard), eventKind: UInt32(kEventHotKeyPressed))
        InstallEventHandler(GetApplicationEventTarget(), { _, _, me in
            let s = Unmanaged<LiveStage>.fromOpaque(me!).takeUnretainedValue()
            DispatchQueue.main.async { s.onEnd(.escape) }
            return noErr
        }, 1, &kind, Unmanaged.passUnretained(self).toOpaque(), &handler)
        RegisterEventHotKey(UInt32(kVK_Escape), 0, EventHotKeyID(signature: 0x56314252, id: 1), GetApplicationEventTarget(), 0, &hotKey)
    }

    public func draw(_ a: SceneAct, step: Int) {
        guard let m = model else { return }
        let first = act == nil, new = a != act
        let still = NSWorkspace.shared.accessibilityDisplayShouldReduceMotion
        act = a
        for p in panes where p.main || new {
            let pic = p.main ? Scene.draw(a, step: still ? a.steps(m) : step, m, w: p.w, h: p.h) : Scene.companion(a, m, w: p.w, h: p.h)
            LiveStage.put(pic, on: p.picture, fade: new && !first && !still)
        }
        if first {                                 /* up only once there is something on them */
            panes.forEach { $0.window.orderFrontRegardless() }
            panes.first?.window.makeKey()
        }
    }

    public func closeShow() {
        watchdog?.cancel()
        watchdog = nil
        if let k = hotKey { UnregisterEventHotKey(k) }
        if let h = handler { RemoveEventHandler(h) }
        hotKey = nil
        handler = nil
        NotificationCenter.default.removeObserver(self)
        NSWorkspace.shared.notificationCenter.removeObserver(self)
        panes.forEach { $0.window.orderOut(nil) }
        panes = []
        model = nil
        act = nil
    }

    // MARK: the defender's panel

    /// Small, in the lower right corner; it takes neither the mouse nor the keys.
    public func panel(_ s: DefenderState?) {
        guard let s, let screen = NSScreen.screens.first else {
            corner?.orderOut(nil)
            corner = nil
            cornerPicture = nil
            return
        }
        let unit = max(1, Int((1.5 * screen.backingScaleFactor).rounded(.down)))
        let size = NSSize(width: CGFloat(Scene.panelSize.w * unit) / screen.backingScaleFactor,
                          height: CGFloat(Scene.panelSize.h * unit) / screen.backingScaleFactor)
        if corner == nil {
            let f = screen.visibleFrame
            let w = NSPanel(contentRect: NSRect(x: f.maxX - size.width - 20, y: f.minY + 20, width: size.width, height: size.height),
                            styleMask: [.borderless, .nonactivatingPanel], backing: .buffered, defer: false)
            w.level = .floating
            w.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .stationary, .ignoresCycle]
            w.isReleasedWhenClosed = false
            w.hidesOnDeactivate = false
            w.ignoresMouseEvents = true
            w.animationBehavior = .none
            w.hasShadow = true
            let (v, l) = LiveStage.view(size, picture: size)
            w.contentView = v
            corner = w
            cornerPicture = l
        }
        if let l = cornerPicture { LiveStage.put(Scene.panel(s), on: l, fade: false) }
        corner?.orderFrontRegardless()
    }
}
