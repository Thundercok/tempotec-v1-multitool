import Carbon.HIToolbox
import Foundation

/// A system-wide hotkey through Carbon's RegisterEventHotKey. Unlike a
/// CGEventTap or NSEvent global monitor, it needs no Accessibility or Input
/// Monitoring permission, and the key press is not passed to other apps.
final class HotKey {
    struct Combo: Equatable, CustomStringConvertible {
        var keyCode: UInt32
        var modifiers: UInt32      /* Carbon: cmdKey, optionKey, controlKey, shiftKey */
        var label: String

        /// "ctrl+opt+cmd+v", "cmd+shift+space"... Letters, digits and space.
        init?(_ text: String) {
            var mods: UInt32 = 0
            var key: UInt32?
            var parts: [String] = []
            for raw in text.lowercased().split(separator: "+") {
                let t = raw.trimmingCharacters(in: .whitespaces)
                switch t {
                case "cmd", "command": mods |= UInt32(cmdKey); parts.append("⌘")
                case "opt", "option", "alt": mods |= UInt32(optionKey); parts.append("⌥")
                case "ctrl", "control": mods |= UInt32(controlKey); parts.append("⌃")
                case "shift": mods |= UInt32(shiftKey); parts.append("⇧")
                default:
                    guard key == nil, let k = HotKey.keyCodes[t] else { return nil }
                    key = k
                    parts.append(t == "space" ? "Space" : t.uppercased())
                }
            }
            /* A bare key would fire while typing anywhere. */
            guard let key, mods & UInt32(cmdKey | optionKey | controlKey) != 0 else { return nil }
            keyCode = key
            modifiers = mods
            label = parts.joined()
        }

        var description: String { label }
    }

    /// ANSI layout virtual key codes (Carbon kVK_*).
    static let keyCodes: [String: UInt32] = [
        "a": UInt32(kVK_ANSI_A), "b": UInt32(kVK_ANSI_B), "c": UInt32(kVK_ANSI_C), "d": UInt32(kVK_ANSI_D),
        "e": UInt32(kVK_ANSI_E), "f": UInt32(kVK_ANSI_F), "g": UInt32(kVK_ANSI_G), "h": UInt32(kVK_ANSI_H),
        "i": UInt32(kVK_ANSI_I), "j": UInt32(kVK_ANSI_J), "k": UInt32(kVK_ANSI_K), "l": UInt32(kVK_ANSI_L),
        "m": UInt32(kVK_ANSI_M), "n": UInt32(kVK_ANSI_N), "o": UInt32(kVK_ANSI_O), "p": UInt32(kVK_ANSI_P),
        "q": UInt32(kVK_ANSI_Q), "r": UInt32(kVK_ANSI_R), "s": UInt32(kVK_ANSI_S), "t": UInt32(kVK_ANSI_T),
        "u": UInt32(kVK_ANSI_U), "v": UInt32(kVK_ANSI_V), "w": UInt32(kVK_ANSI_W), "x": UInt32(kVK_ANSI_X),
        "y": UInt32(kVK_ANSI_Y), "z": UInt32(kVK_ANSI_Z),
        "0": UInt32(kVK_ANSI_0), "1": UInt32(kVK_ANSI_1), "2": UInt32(kVK_ANSI_2), "3": UInt32(kVK_ANSI_3),
        "4": UInt32(kVK_ANSI_4), "5": UInt32(kVK_ANSI_5), "6": UInt32(kVK_ANSI_6), "7": UInt32(kVK_ANSI_7),
        "8": UInt32(kVK_ANSI_8), "9": UInt32(kVK_ANSI_9), "space": UInt32(kVK_Space),
    ]

    private var ref: EventHotKeyRef?
    private var handler: EventHandlerRef?
    private let action: () -> Void

    /// Registers the combo; nil when another app already owns it.
    init?(_ combo: Combo, action: @escaping () -> Void) {
        self.action = action
        var spec = EventTypeSpec(eventClass: OSType(kEventClassKeyboard), eventKind: UInt32(kEventHotKeyPressed))
        let me = Unmanaged.passUnretained(self).toOpaque()
        let installed = InstallEventHandler(GetApplicationEventTarget(), { _, _, userData in
            guard let userData else { return OSStatus(eventNotHandledErr) }
            let hk = Unmanaged<HotKey>.fromOpaque(userData).takeUnretainedValue()
            DispatchQueue.main.async { hk.action() }
            return noErr
        }, 1, &spec, me, &handler)
        guard installed == noErr else { return nil }
        let id = EventHotKeyID(signature: OSType(0x5631_5150) /* 'V1QP' */, id: 1)
        let status = RegisterEventHotKey(combo.keyCode, combo.modifiers, id, GetApplicationEventTarget(), 0, &ref)
        guard status == noErr, ref != nil else {
            if let handler { RemoveEventHandler(handler) }
            handler = nil
            return nil
        }
    }

    deinit {
        if let ref { UnregisterEventHotKey(ref) }
        if let handler { RemoveEventHandler(handler) }
    }
}
