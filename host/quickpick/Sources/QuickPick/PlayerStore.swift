import AppKit
import SwiftUI
import V1Control

/// What the player window shows: the last `status` answer, a clock that
/// moves the position between answers, the cover, and short-lived errors.
/// Polls once a second while the window is open; stops when it closes.
@MainActor
final class PlayerStore: ObservableObject {
    enum Link: Equatable {
        case connecting
        case online
        case offline(String)
    }

    @Published private(set) var state = DeviceState()
    @Published private(set) var link: Link = .connecting
    @Published private(set) var clock = PlaybackClock()
    @Published private(set) var art: NSImage?
    @Published private(set) var tint: NSColor = PlayerStore.defaultTint
    @Published private(set) var toast: String?

    nonisolated static var defaultTint: NSColor {
        NSColor(calibratedHue: 0.62, saturation: 0.45, brightness: 0.45, alpha: 1)
    }

    private let transport: V1Transport
    private var pollTask: Task<Void, Never>?
    private var polling = false
    private var artKey: String?
    private var toastTask: Task<Void, Never>?

    init(transport: V1Transport) {
        self.transport = transport
    }

    nonisolated static func now() -> TimeInterval { ProcessInfo.processInfo.systemUptime }

    var hasTrack: Bool { !state.track.isEmpty }
    var isPlaying: Bool { state.playback == .playing }
    var isDACMode: Bool { state.usb == "dac" }
    var isCardOnUSB: Bool { state.usb == "storage" }

    // MARK: Polling

    func start() {
        guard pollTask == nil else { return }
        pollTask = Task { [weak self] in
            while !Task.isCancelled {
                guard let store = self else { return }
                await store.poll()
                try? await Task.sleep(nanoseconds: 1_000_000_000)
            }
        }
    }

    func stop() {
        pollTask?.cancel()
        pollTask = nil
    }

    func poll() async {
        if polling { return }
        polling = true
        defer { polling = false }
        do {
            let reply = try await transport.send(.status)
            apply(reply, quiet: true)
        } catch {
            link = .offline(Self.describe(error))
        }
    }

    // MARK: Commands

    func perform(_ command: CtlCommand) {
        Task { await run(command) }
    }

    func togglePlay() { perform(.toggle) }
    func next() { perform(.next) }
    func previous() { perform(.prev) }
    func volumeUp() { perform(.volumeUp) }
    func volumeDown() { perform(.volumeDown) }

    func setVolume(_ v: Int) {
        guard let cmd = CtlCommand.volume(max(0, min(v, state.volumeMax))) else { return }
        state.volume = max(0, min(v, state.volumeMax))   /* the slider stays where it was let go */
        perform(cmd)
    }

    /// `fraction` of the track, 0...1.
    func seek(toFraction fraction: Double) {
        guard state.lengthMs > 0, state.playback != .stopped else { return }
        let ms = Int(Double(state.lengthMs) * min(max(fraction, 0), 1))
        guard let cmd = CtlCommand.seek(seconds: min(ms / 1000, 9999)) else { return }
        clock.seeked(to: ms, at: Self.now())
        perform(cmd)
    }

    private func run(_ command: CtlCommand) async {
        do {
            let reply = try await transport.send(command)
            apply(reply, quiet: false)
        } catch {
            show(toast: Self.describe(error))
        }
    }

    private func apply(_ reply: CtlReply, quiet: Bool) {
        guard let s = reply.state else {
            /* No state: the player is not there ("player not running",
             * "player not installed ..."). */
            link = .offline(reply.error ?? "no answer")
            return
        }
        state = s
        clock.update(with: s, at: Self.now())
        link = .online
        if !reply.ok, let e = reply.error, !quiet { show(toast: e) }
        refreshArtIfNeeded()
    }

    // MARK: Cover

    private func refreshArtIfNeeded() {
        let key = state.track
        guard key != artKey else { return }
        artKey = key
        guard !key.isEmpty else {
            setArt(nil)
            return
        }
        Task {
            do {
                let data = try await transport.fetchArt()
                guard artKey == key else { return }   /* the track changed meanwhile */
                setArt(data.flatMap { NSImage(data: $0) })
            } catch {
                if artKey == key { artKey = nil }    /* adb failed: try again at the next poll */
            }
        }
    }

    private func setArt(_ image: NSImage?) {
        art = image
        if let image, let t = Self.tint(of: image) {
            tint = t
        } else {
            tint = Self.defaultTint
        }
    }

    /// The window colour from a 12x12 thumbnail of the cover (ArtTint).
    nonisolated static func tint(of image: NSImage) -> NSColor? {
        guard let cg = image.cgImage(forProposedRect: nil, context: nil, hints: nil) else { return nil }
        let side = 12
        var px = [UInt8](repeating: 0, count: side * side * 4)
        let drawn = px.withUnsafeMutableBytes { buf -> Bool in
            guard let ctx = CGContext(data: buf.baseAddress, width: side, height: side, bitsPerComponent: 8,
                                      bytesPerRow: side * 4, space: CGColorSpaceCreateDeviceRGB(),
                                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)
            else { return false }
            ctx.interpolationQuality = .medium
            ctx.draw(cg, in: CGRect(x: 0, y: 0, width: side, height: side))
            return true
        }
        guard drawn, let hsb = ArtTint.pick(rgba: px) else { return nil }
        return NSColor(calibratedHue: hsb.hue, saturation: hsb.saturation, brightness: hsb.brightness, alpha: 1)
    }

    // MARK: Errors

    private func show(toast text: String) {
        toast = text
        toastTask?.cancel()
        toastTask = Task { [weak self] in
            try? await Task.sleep(nanoseconds: 3_500_000_000)
            guard !Task.isCancelled else { return }
            self?.toast = nil
        }
    }

    static func describe(_ error: Error) -> String {
        if let t = error as? TransportError { return t.description }
        return error.localizedDescription
    }
}
