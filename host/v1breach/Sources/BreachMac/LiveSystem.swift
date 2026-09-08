import AppKit
import ApplicationServices
import AVFoundation
import BreachCore
import IOKit.graphics
import IOKit.pwr_mgt

/// The real Mac behind the actions. Nothing here asks for a permission: what is
/// not allowed yet is left out (README.md says how to allow it).
public final class LiveSystem: MacSystem {
    private let privacy: Privacy
    private let voice = AVSpeechSynthesizer()
    private var assertion: IOPMAssertionID?
    private var light = 100                        /* of the dimmed picture, when the panel itself cannot be set */

    public init(privacy: Privacy) { self.privacy = privacy }

    // MARK: sound

    public var volume: Int? { Audio.volume }
    public func setVolume(_ v: Int) -> Refusal? { Audio.setVolume(v) ? nil : "This output has no volume" }
    public var muted: Bool? { Audio.muted }
    public func setMuted(_ on: Bool) -> Refusal? { Audio.setMuted(on) ? nil : "This output cannot be muted" }
    public var outputs: [Choice] {
        Audio.outputs.map { Choice(token: Int($0), title: privacy.scrub(Audio.name($0), instead: Audio.plainName($0))) }
    }
    public var output: Int? { Audio.output.map(Int.init) }
    public func setOutput(_ token: Int) -> Refusal? { Audio.setOutput(AudioObjectID(token)) ? nil : "The Mac did not take it" }

    // MARK: keys

    public var mayPressKeys: Bool { CGPreflightPostEventAccess() }

    public func press(_ k: MediaKey) -> Refusal? {
        guard mayPressKeys else { return "The Mac does not let v1breach press keys" }
        let code: Int = k == .playPause ? 16 : k == .next ? 17 : 18            /* NX_KEYTYPE_PLAY, _NEXT, _PREVIOUS */
        for down in [true, false] {
            let state = down ? 0xA : 0xB
            NSEvent.otherEvent(with: .systemDefined, location: .zero, modifierFlags: NSEvent.ModifierFlags(rawValue: UInt(state << 8)),
                               timestamp: 0, windowNumber: 0, context: nil, subtype: 8, data1: code << 16 | state << 8, data2: -1)?
                .cgEvent?.post(tap: .cghidEventTap)
        }
        return nil
    }

    // MARK: programs

    private var regular: [NSRunningApplication] {
        NSWorkspace.shared.runningApplications.filter { $0.activationPolicy == .regular && !$0.isTerminated }
    }

    public var dockApps: [Choice] {
        regular.compactMap { a in
            a.localizedName.flatMap(privacy.program).map { Choice(token: Int(a.processIdentifier), title: $0) }
        }.sorted { ($0.title.lowercased(), $0.token) < ($1.title.lowercased(), $1.token) }
    }

    public var frontApp: Int? { NSWorkspace.shared.frontmostApplication.map { Int($0.processIdentifier) } }

    /// A program in the background may not simply push another one forward, so
    /// this goes through LaunchServices, as a click in the Dock does.
    public func bringToFront(_ token: Int) -> Refusal? {
        guard let a = regular.first(where: { Int($0.processIdentifier) == token }) else { return "It is not running any more" }
        a.unhide()
        guard let url = a.bundleURL else { return a.activate(options: []) ? nil : "It did not come" }
        let c = NSWorkspace.OpenConfiguration(), done = DispatchSemaphore(value: 0)
        var failed = false
        c.activates = true
        c.addsToRecentItems = false
        c.promptsUserIfNeeded = false
        NSWorkspace.shared.openApplication(at: url, configuration: c) { _, e in
            failed = e != nil
            done.signal()
        }
        return done.wait(timeout: .now() + 2) == .timedOut || failed ? "It did not come" : nil
    }

    public func hideOthers() -> Refusal? {
        let front = frontApp
        let others = regular.filter { Int($0.processIdentifier) != front && !$0.isHidden }
        others.forEach { $0.hide() }
        return others.isEmpty ? "There are no others" : nil
    }

    // MARK: voice and sound

    public func speak(_ sentence: String) -> Refusal? {
        if muted == true { return "The Mac is muted" }
        DispatchQueue.main.async {
            self.voice.stopSpeaking(at: .immediate)
            let u = AVSpeechUtterance(string: sentence)
            u.voice = AVSpeechSynthesisVoice(language: "en-US")
            self.voice.speak(u)
        }
        return nil
    }

    public func playSound() -> Refusal? {
        if muted == true { return "The Mac is muted" }
        guard let s = NSSound(named: "Submarine") ?? NSSound(named: "Ping") else { return "It has no such sound" }
        DispatchQueue.main.async { s.play() }
        return nil
    }

    // MARK: the screen

    /// The panel's own light, where the public call still reaches it (Intel Macs).
    private func panel<T>(_ f: (io_service_t) -> T?) -> T? {
        var it: io_iterator_t = 0
        guard IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IODisplayConnect"), &it) == KERN_SUCCESS else { return nil }
        defer { IOObjectRelease(it) }
        while case let s = IOIteratorNext(it), s != 0 {
            defer { IOObjectRelease(s) }
            if let v = f(s) { return v }
        }
        return nil
    }

    private var panelLight: Int? {
        panel { s in
            var v: Float = 0
            return IODisplayGetFloatParameter(s, 0, kIODisplayBrightnessKey as CFString, &v) == kIOReturnSuccess ? Int((v * 100).rounded()) : nil
        }
    }

    public var brightness: Int? { panelLight ?? light }

    /// Elsewhere the picture is dimmed instead (CGSetDisplayTransferByFormula, public).
    /// macOS takes that back by itself when v1breach ends, however it ends.
    public func setBrightness(_ v: Int) -> Refusal? {
        let v = max(15, v)                         /* never black */
        if panelLight != nil {
            let ok = panel { IODisplaySetFloatParameter($0, 0, kIODisplayBrightnessKey as CFString, Float(v) / 100) == kIOReturnSuccess ? true : nil }
            return ok == true ? nil : "The screen did not take it"
        }
        light = v
        if v >= 100 {
            CGDisplayRestoreColorSyncSettings()
            return nil
        }
        var ids = [CGDirectDisplayID](repeating: 0, count: 8), n: UInt32 = 0
        CGGetActiveDisplayList(8, &ids, &n)
        let top = CGGammaValue(v) / 100
        let ok = ids.prefix(Int(n)).filter { CGSetDisplayTransferByFormula($0, 0, top, 1, 0, top, 1, 0, top, 1) == .success }
        return ok.isEmpty ? "The screen did not take it" : nil
    }

    public func letGo() {
        if light < 100 {
            light = 100
            CGDisplayRestoreColorSyncSettings()
        }
        DispatchQueue.main.async { self.voice.stopSpeaking(at: .immediate) }
    }

    public var awake: Bool { assertion != nil }

    /// Ends with v1breach at the latest.
    public func setAwake(_ on: Bool) -> Refusal? {
        if on, assertion == nil {
            var id: IOPMAssertionID = 0
            guard IOPMAssertionCreateWithName(kIOPMAssertPreventUserIdleDisplaySleep as CFString, IOPMAssertionLevel(kIOPMAssertionLevelOn),
                                              "The V1 keeps this Mac awake" as CFString, &id) == kIOReturnSuccess else { return "The Mac said no" }
            assertion = id
        } else if !on, let id = assertion {
            IOPMAssertionRelease(id)
            assertion = nil
        }
        return nil
    }

    public func screenToSleep() -> Refusal? {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/usr/bin/pmset")
        p.arguments = ["displaysleepnow"]
        p.standardOutput = FileHandle.nullDevice
        p.standardError = FileHandle.nullDevice
        do { try p.run() } catch { return "The Mac said no" }
        p.waitUntilExit()
        return p.terminationStatus == 0 ? nil : "The Mac said no"
    }

    // MARK: the lock

    /// macOS has no public call to lock at once. This one is looked up by name and
    /// checked, so the day it is gone the action is just not there.
    private static let lockNow: (@convention(c) () -> Int32)? = {
        guard let h = dlopen("/System/Library/PrivateFrameworks/login.framework/Versions/Current/login", RTLD_LAZY),
              let f = dlsym(h, "SACLockScreenImmediate") else { return nil }
        return unsafeBitCast(f, to: (@convention(c) () -> Int32).self)
    }()

    public static var isLocked: Bool {
        (CGSessionCopyCurrentDictionary() as? [String: Any])?["CGSSessionScreenIsLocked"] as? Bool ?? false
    }

    public var canLock: Bool { LiveSystem.lockNow != nil }

    public var wifiOn: Bool? {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/usr/sbin/networksetup")
        p.arguments = ["-getairportpower", "en0"]
        let out = Pipe()
        p.standardOutput = out
        p.standardError = FileHandle.nullDevice
        do { try p.run() } catch { return nil }
        p.waitUntilExit()
        guard p.terminationStatus == 0 else { return nil }
        let s = String(data: out.fileHandleForReading.readDataToEndOfFile(), encoding: .utf8)?.lowercased() ?? ""
        if s.contains(": on") { return true }
        if s.contains(": off") { return false }
        return nil
    }

    public func setWifi(_ on: Bool) -> Refusal? {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/usr/sbin/networksetup")
        p.arguments = ["-setairportpower", "en0", on ? "on" : "off"]
        p.standardOutput = FileHandle.nullDevice
        p.standardError = FileHandle.nullDevice
        do { try p.run() } catch { return "The Mac said no" }
        p.waitUntilExit()
        return p.terminationStatus == 0 ? nil : "The Mac said no"
    }

    public func lock() -> Refusal? {
        if LiveSystem.isLocked { return "It is locked already" }
        guard let f = LiveSystem.lockNow else { return "Not possible on this Mac now" }
        _ = f()
        for _ in 0..<20 {                          /* say "ok" only when it is true */
            if LiveSystem.isLocked { return nil }
            usleep(100_000)
        }
        return "The Mac did not lock"
    }
}
