import AppKit
import SwiftUI
import V1Control

/// The player window: the cover large on a backdrop blurred from it, the
/// track, a live scrubber, transport, volume, and the sound settings.
struct NowPlayingView: View {
    @ObservedObject var store: PlayerStore
    @State private var scrub: Double?          /* 0...1 while the scrubber is held */
    @State private var volumeDraft: Double?
    @State private var openChip: Chip?

    enum Chip: Hashable { case eq, crossfeed, replayGain }

    private var tint: Color { Color(nsColor: store.tint) }

    var body: some View {
        ZStack {
            Backdrop(art: store.art, tint: tint)
            VStack(spacing: 0) {
                LinkPill(link: store.link, state: store.state)
                    .padding(.top, 34)
                Spacer(minLength: 16)
                Artwork(image: store.art, tint: tint, playing: store.isPlaying)
                Spacer(minLength: 22)
                titles
                Spacer(minLength: 18)
                timeline
                Spacer(minLength: 14)
                transport
                Spacer(minLength: 16)
                volume
                Spacer(minLength: 18)
                chips
                    .padding(.bottom, 22)
            }
            .padding(.horizontal, 30)
            .opacity(store.link == .online ? 1 : 0.55)
            .animation(.easeInOut(duration: 0.3), value: store.link)

            if case .offline(let why) = store.link {
                OfflineCard(reason: why) { Task { await store.poll() } }
            }
            if let toast = store.toast {
                VStack {
                    Spacer()
                    Text(toast)
                        .font(.callout.weight(.medium))
                        .padding(.horizontal, 14).padding(.vertical, 8)
                        .background(.ultraThinMaterial, in: Capsule())
                        .padding(.bottom, 74)
                }
                .transition(.move(edge: .bottom).combined(with: .opacity))
            }
        }
        .animation(.spring(response: 0.35, dampingFraction: 0.8), value: store.toast)
        .frame(minWidth: 380, minHeight: 680)
        .foregroundStyle(.white)
        .environment(\.colorScheme, .dark)
    }

    // MARK: Parts

    private var titles: some View {
        VStack(spacing: 6) {
            Text(store.hasTrack ? store.state.displayTitle : "Nothing playing")
                .font(.system(size: 22, weight: .bold, design: .rounded))
                .lineLimit(2)
                .multilineTextAlignment(.center)
            let sub = [store.state.artist, store.state.album].filter { !$0.isEmpty }.joined(separator: " — ")
            Text(sub.isEmpty ? (store.hasTrack ? " " : "Start a track on the V1") : sub)
                .font(.system(size: 14, weight: .medium))
                .foregroundStyle(.white.opacity(0.7))
                .lineLimit(1)
            HStack(spacing: 6) {
                if !store.state.formatLabel.isEmpty { Badge(text: store.state.formatLabel) }
                if store.state.isCue { Badge(text: "CUE") }
                if store.isDACMode { Badge(text: "USB DAC") }
                if store.isCardOnUSB { Badge(text: "CARD ON USB") }
                if store.state.queueCount > 0 { Badge(text: "\(store.state.queueCount) QUEUED") }
            }
            .padding(.top, 4)
        }
        .frame(maxWidth: .infinity)
        .help(store.state.track)
    }

    private var timeline: some View {
        TimelineView(.periodic(from: .now, by: 0.25)) { _ in
            let now = PlayerStore.now()
            let len = store.state.lengthMs
            let fraction = scrub ?? store.clock.fraction(at: now)
            let pos = scrub.map { Int(Double(len) * $0) } ?? store.clock.position(at: now)
            VStack(spacing: 6) {
                Scrubber(fraction: fraction, enabled: len > 0 && store.state.playback != .stopped,
                         onScrub: { scrub = $0 },
                         onCommit: { f in
                             store.seek(toFraction: f)
                             scrub = nil
                         })
                HStack {
                    Text(TimeText.clock(ms: pos))
                    Spacer()
                    Text(len > 0 ? TimeText.remaining(positionMs: pos, lengthMs: len) : "--:--")
                }
                .font(.system(size: 11, weight: .medium).monospacedDigit())
                .foregroundStyle(.white.opacity(0.6))
            }
        }
    }

    private var transport: some View {
        HStack(spacing: 34) {
            RoundButton(symbol: "backward.fill", size: 22, action: store.previous)
                .keyboardShortcut(.leftArrow, modifiers: .command)
                .help("Previous (⌘←)")
            RoundButton(symbol: store.isPlaying ? "pause.fill" : "play.fill", size: 30, filled: true,
                        action: store.togglePlay)
                .keyboardShortcut(.space, modifiers: [])
                .help("Play / pause (Space)")
            RoundButton(symbol: "forward.fill", size: 22, action: store.next)
                .keyboardShortcut(.rightArrow, modifiers: .command)
                .help("Next (⌘→)")
        }
        .disabled(store.link != .online || store.isCardOnUSB || store.isDACMode)
    }

    private var volume: some View {
        HStack(spacing: 10) {
            RoundButton(symbol: "speaker.fill", size: 12, action: store.volumeDown)
                .keyboardShortcut(.downArrow, modifiers: .command)
                .help("Volume down (⌘↓)")
            Slider(value: Binding(get: { volumeDraft ?? Double(store.state.volume) },
                                  set: { volumeDraft = $0 }),
                   in: 0...Double(max(1, store.state.volumeMax)), step: 1,
                   onEditingChanged: { editing in
                       guard !editing, let v = volumeDraft else { return }
                       store.setVolume(Int(v.rounded()))
                       volumeDraft = nil
                   })
                .tint(.white)
                .controlSize(.small)
                .disabled(store.isDACMode)   /* the DAC takes only + and - */
            RoundButton(symbol: "speaker.wave.3.fill", size: 12, action: store.volumeUp)
                .keyboardShortcut(.upArrow, modifiers: .command)
                .help("Volume up (⌘↑)")
            Text("\(Int((volumeDraft ?? Double(store.state.volume)).rounded()))")
                .font(.system(size: 11, weight: .semibold).monospacedDigit())
                .foregroundStyle(.white.opacity(0.6))
                .frame(width: 26, alignment: .trailing)
        }
        .disabled(store.link != .online)
    }

    private var chips: some View {
        HStack(spacing: 8) {
            chip(.eq, icon: "slider.vertical.3",
                 text: store.state.eqOn ? (store.state.eqName.isEmpty ? "EQ on" : store.state.eqName) : "EQ off",
                 active: store.state.eqOn) {
                OptionRow(title: "Off", selected: !store.state.eqOn) { pick(.eqOff) }
                ForEach(Array(store.state.eqProfiles.enumerated()), id: \.offset) { i, name in
                    OptionRow(title: name, selected: store.state.eqOn && store.state.eqName == name) {
                        if let c = CtlCommand.eq(profile: i) { pick(c) }
                    }
                }
                if store.state.eqCount > store.state.eqProfiles.count {
                    Text("+\(store.state.eqCount - store.state.eqProfiles.count) more on the card")
                        .font(.caption).foregroundStyle(.secondary).padding(.horizontal, 10).padding(.top, 4)
                }
            }
            chip(.crossfeed, icon: "headphones", text: "XF \(store.state.crossfeed.title)",
                 active: store.state.crossfeed != .off) {
                ForEach(Crossfeed.allCases, id: \.self) { level in
                    OptionRow(title: level.title, selected: store.state.crossfeed == level) {
                        pick(.crossfeed(level))
                    }
                }
            }
            chip(.replayGain, icon: "waveform", text: "RG \(store.state.replayGain.title)",
                 active: store.state.replayGain != .off) {
                ForEach(ReplayGain.allCases, id: \.self) { mode in
                    OptionRow(title: mode.title, selected: store.state.replayGain == mode) {
                        pick(.replayGain(mode))
                    }
                }
            }
        }
        .disabled(store.link != .online)
    }

    private func pick(_ command: CtlCommand) {
        store.perform(command)
        openChip = nil
    }

    private func chip<Content: View>(_ which: Chip, icon: String, text: String, active: Bool,
                                     @ViewBuilder options: @escaping () -> Content) -> some View {
        Button { openChip = which } label: {
            HStack(spacing: 5) {
                Image(systemName: icon).font(.system(size: 11, weight: .semibold))
                Text(text).font(.system(size: 12, weight: .semibold)).lineLimit(1)
            }
            .padding(.horizontal, 11).padding(.vertical, 7)
            .background(active ? AnyShapeStyle(tint.opacity(0.85)) : AnyShapeStyle(Color.white.opacity(0.12)),
                        in: Capsule())
            .overlay(Capsule().strokeBorder(.white.opacity(active ? 0.35 : 0.12)))
        }
        .buttonStyle(.plain)
        .popover(isPresented: Binding(get: { openChip == which },
                                      set: { if !$0 && openChip == which { openChip = nil } }),
                 arrowEdge: .bottom) {
            ScrollView {
                VStack(alignment: .leading, spacing: 2) { options() }
                    .padding(6)
            }
            .frame(width: 240)
            .frame(maxHeight: 320)
        }
    }
}

// MARK: - Pieces

private struct Backdrop: View {
    let art: NSImage?
    let tint: Color

    var body: some View {
        ZStack {
            LinearGradient(colors: [tint, Color.black], startPoint: .top, endPoint: .bottom)
            if let art {
                Color.clear
                    .overlay(Image(nsImage: art).resizable().aspectRatio(contentMode: .fill))
                    .blur(radius: 80)
                    .saturation(1.4)
                    .opacity(0.8)
                    .clipped()
                    .transition(.opacity)
            }
            LinearGradient(colors: [.black.opacity(0.05), .black.opacity(0.35), .black.opacity(0.75)],
                           startPoint: .top, endPoint: .bottom)
        }
        .animation(.easeInOut(duration: 0.9), value: art)
        .ignoresSafeArea()
    }
}

private struct Artwork: View {
    let image: NSImage?
    let tint: Color
    let playing: Bool
    @State private var hover = false

    var body: some View {
        ZStack {
            if let image {
                Image(nsImage: image).resizable().aspectRatio(contentMode: .fill)
            } else {
                LinearGradient(colors: [tint.opacity(0.9), tint.opacity(0.35)],
                               startPoint: .topLeading, endPoint: .bottomTrailing)
                Image(systemName: "music.note")
                    .font(.system(size: 72, weight: .ultraLight))
                    .foregroundStyle(.white.opacity(0.55))
            }
        }
        .frame(width: 300, height: 300)
        .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 16, style: .continuous).strokeBorder(.white.opacity(0.12)))
        .shadow(color: .black.opacity(0.45), radius: 24, y: 14)
        .shadow(color: tint.opacity(playing ? 0.6 : 0.2), radius: 40, y: 10)
        .scaleEffect(playing ? (hover ? 1.02 : 1) : 0.84)
        .animation(.spring(response: 0.5, dampingFraction: 0.68), value: playing)
        .animation(.easeOut(duration: 0.2), value: hover)
        .onHover { hover = $0 }
    }
}

/// A thin bar that thickens under the pointer; drag anywhere on it to seek.
private struct Scrubber: View {
    let fraction: Double
    let enabled: Bool
    let onScrub: @MainActor (Double) -> Void
    let onCommit: @MainActor (Double) -> Void
    @State private var dragging = false
    @State private var hover = false

    var body: some View {
        GeometryReader { geo in
            let w = max(geo.size.width, 1)
            let f = min(max(fraction, 0), 1)
            let thick: CGFloat = dragging || hover ? 8 : 5
            ZStack(alignment: .leading) {
                Capsule().fill(.white.opacity(0.18))
                Capsule().fill(.white.opacity(0.92)).frame(width: max(thick, w * f))
                if dragging || hover {
                    Circle().fill(.white).frame(width: 14, height: 14)
                        .shadow(radius: 3)
                        .offset(x: w * f - 7)
                }
            }
            .frame(height: thick)
            .frame(maxHeight: .infinity)
            .contentShape(Rectangle())
            .gesture(
                DragGesture(minimumDistance: 0)
                    .onChanged { v in
                        dragging = true
                        onScrub(min(max(v.location.x / w, 0), 1))
                    }
                    .onEnded { v in
                        dragging = false
                        onCommit(min(max(v.location.x / w, 0), 1))
                    }
            )
            .onHover { hover = $0 }
            .animation(.easeOut(duration: 0.15), value: dragging || hover)
        }
        .frame(height: 18)
        .opacity(enabled ? 1 : 0.35)
        .allowsHitTesting(enabled)
    }
}

private struct RoundButton: View {
    let symbol: String
    var size: CGFloat
    var filled = false
    let action: @MainActor () -> Void

    var body: some View {
        Button { action() } label: {
            Image(systemName: symbol)
                .font(.system(size: size, weight: .bold))
                .frame(width: filled ? 70 : size * 1.9, height: filled ? 70 : size * 1.9)
                .background(filled ? AnyShapeStyle(Color.white) : AnyShapeStyle(Color.clear), in: Circle())
                .foregroundStyle(filled ? AnyShapeStyle(Color.black) : AnyShapeStyle(Color.white))
                .contentShape(Circle())
        }
        .buttonStyle(PressScale())
    }
}

private struct PressScale: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        PressScaleBody(configuration: configuration)
    }

    private struct PressScaleBody: View {
        let configuration: ButtonStyleConfiguration
        @Environment(\.isEnabled) private var enabled

        var body: some View {
            configuration.label
                .scaleEffect(configuration.isPressed ? 0.88 : 1)
                .opacity(enabled ? 1 : 0.35)
                .animation(.spring(response: 0.25, dampingFraction: 0.6), value: configuration.isPressed)
        }
    }
}

private struct Badge: View {
    let text: String
    var body: some View {
        Text(text)
            .font(.system(size: 10, weight: .bold, design: .rounded))
            .tracking(0.6)
            .padding(.horizontal, 7).padding(.vertical, 3)
            .background(.white.opacity(0.14), in: Capsule())
            .foregroundStyle(.white.opacity(0.85))
    }
}

private struct OptionRow: View {
    let title: String
    let selected: Bool
    let action: @MainActor () -> Void
    @State private var hover = false

    var body: some View {
        Button { action() } label: {
            HStack {
                Text(title).lineLimit(1)
                Spacer()
                if selected { Image(systemName: "checkmark").font(.system(size: 11, weight: .bold)) }
            }
            .padding(.horizontal, 10).padding(.vertical, 6)
            .background(hover ? Color.accentColor.opacity(0.25) : Color.clear,
                        in: RoundedRectangle(cornerRadius: 6, style: .continuous))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hover = $0 }
    }
}

private struct LinkPill: View {
    let link: PlayerStore.Link
    let state: DeviceState

    var body: some View {
        HStack(spacing: 6) {
            Circle().fill(color).frame(width: 7, height: 7)
            Text(label).font(.system(size: 11, weight: .semibold))
        }
        .padding(.horizontal, 10).padding(.vertical, 5)
        .background(.black.opacity(0.25), in: Capsule())
        .foregroundStyle(.white.opacity(0.8))
    }

    private var color: Color {
        switch link {
        case .connecting: return .yellow
        case .online: return .green
        case .offline: return .red
        }
    }

    private var label: String {
        switch link {
        case .connecting: return "Connecting to V1…"
        case .online:
            switch state.playback {
            case .playing: return "V1 · playing"
            case .paused: return "V1 · paused"
            case .stopped: return "V1 · connected"
            }
        case .offline: return "V1 offline"
        }
    }
}

private struct OfflineCard: View {
    let reason: String
    let retry: @MainActor () -> Void

    var body: some View {
        VStack(spacing: 10) {
            Image(systemName: "cable.connector.slash").font(.system(size: 28, weight: .light))
            Text("Can't reach the player").font(.headline)
            Text(reason)
                .font(.caption)
                .multilineTextAlignment(.center)
                .foregroundStyle(.white.opacity(0.7))
                .lineLimit(4)
            Button("Try again") { retry() }
                .buttonStyle(.borderedProminent)
                .tint(.white.opacity(0.25))
        }
        .padding(22)
        .frame(maxWidth: 300)
        .background(.ultraThinMaterial, in: RoundedRectangle(cornerRadius: 16, style: .continuous))
    }
}
