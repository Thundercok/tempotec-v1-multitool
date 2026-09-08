import AudioToolbox
import CoreAudio
import Foundation

/// The Mac's sound output, through Core Audio.
enum Audio {
    private static func address(_ s: AudioObjectPropertySelector, _ scope: AudioObjectPropertyScope = kAudioObjectPropertyScopeGlobal)
        -> AudioObjectPropertyAddress {
        AudioObjectPropertyAddress(mSelector: s, mScope: scope, mElement: kAudioObjectPropertyElementMain)
    }

    private static func read<T>(_ o: AudioObjectID, _ a: AudioObjectPropertyAddress, _ zero: T) -> T? {
        var a = a, v = zero, n = UInt32(MemoryLayout<T>.size)
        guard AudioObjectHasProperty(o, &a) else { return nil }
        return withUnsafeMutablePointer(to: &v) { AudioObjectGetPropertyData(o, &a, 0, nil, &n, $0) } == noErr ? v : nil
    }

    private static func set<T>(_ o: AudioObjectID, _ a: AudioObjectPropertyAddress, _ v: T) -> Bool {
        var a = a, v = v
        return withUnsafePointer(to: &v) { AudioObjectSetPropertyData(o, &a, 0, nil, UInt32(MemoryLayout<T>.size), $0) } == noErr
    }

    private static func settable(_ o: AudioObjectID, _ a: AudioObjectPropertyAddress) -> Bool {
        var a = a, yes = DarwinBoolean(false)
        return AudioObjectHasProperty(o, &a) && AudioObjectIsPropertySettable(o, &a, &yes) == noErr && yes.boolValue
    }

    private static func size(_ o: AudioObjectID, _ a: AudioObjectPropertyAddress) -> Int {
        var a = a, n: UInt32 = 0
        return AudioObjectGetPropertyDataSize(o, &a, 0, nil, &n) == noErr ? Int(n) : 0
    }

    private static let system = AudioObjectID(kAudioObjectSystemObject)
    private static let level = address(kAudioHardwareServiceDeviceProperty_VirtualMainVolume, kAudioDevicePropertyScopeOutput)
    private static let mute = address(kAudioDevicePropertyMute, kAudioDevicePropertyScopeOutput)
    private static let current = address(kAudioHardwarePropertyDefaultOutputDevice)

    static var output: AudioObjectID? {
        read(system, current, AudioObjectID(0)).flatMap { $0 == kAudioObjectUnknown ? nil : $0 }
    }

    static func setOutput(_ d: AudioObjectID) -> Bool { set(system, current, d) }

    /// nil when the output has no volume of its own (many HDMI screens).
    static var volume: Int? {
        guard let d = output, settable(d, level), let v = read(d, level, Float32(0)) else { return nil }
        return Int((v * 100).rounded())
    }

    static func setVolume(_ v: Int) -> Bool {
        guard let d = output else { return false }
        return set(d, level, Float32(min(100, max(0, v))) / 100)
    }

    static var muted: Bool? {
        guard let d = output, settable(d, mute) else { return nil }
        return read(d, mute, UInt32(0)).map { $0 != 0 }
    }

    static func setMuted(_ on: Bool) -> Bool {
        guard let d = output else { return false }
        return set(d, mute, UInt32(on ? 1 : 0))
    }

    /// What it is called when its name must not be told.
    static func plainName(_ d: AudioObjectID) -> String {
        switch read(d, address(kAudioDevicePropertyTransportType), UInt32(0)) {
        case kAudioDeviceTransportTypeBuiltIn: return "Built-in sound"
        case kAudioDeviceTransportTypeBluetooth, kAudioDeviceTransportTypeBluetoothLE: return "Bluetooth sound"
        case kAudioDeviceTransportTypeUSB: return "USB sound"
        case kAudioDeviceTransportTypeHDMI, kAudioDeviceTransportTypeDisplayPort: return "Screen speakers"
        case kAudioDeviceTransportTypeAirPlay: return "AirPlay"
        default: return "Sound output"
        }
    }

    static func name(_ d: AudioObjectID) -> String {
        var a = address(kAudioObjectPropertyName), n = UInt32(MemoryLayout<CFString?>.size), s: Unmanaged<CFString>?
        guard withUnsafeMutablePointer(to: &s, { AudioObjectGetPropertyData(d, &a, 0, nil, &n, $0) }) == noErr, let s else { return "" }
        return s.takeRetainedValue() as String
    }

    /// True if any audio input device (microphone) is actively capturing.
    static var micActive: Bool {
        let a = address(kAudioHardwarePropertyDevices)
        var all = [AudioObjectID](repeating: 0, count: size(system, a) / MemoryLayout<AudioObjectID>.size)
        var n = UInt32(all.count * MemoryLayout<AudioObjectID>.size), b = a
        guard AudioObjectGetPropertyData(system, &b, 0, nil, &n, &all) == noErr else { return false }
        let run = address(kAudioDevicePropertyDeviceIsRunningSomewhere)
        return all.prefix(Int(n) / MemoryLayout<AudioObjectID>.size).contains { d in
            size(d, address(kAudioDevicePropertyStreams, kAudioDevicePropertyScopeInput)) > 0
                && (read(d, run, UInt32(0)) ?? 0) != 0
        }
    }

    /// Everything the owner could pick in the sound menu.
    static var outputs: [AudioObjectID] {
        let a = address(kAudioHardwarePropertyDevices)
        var all = [AudioObjectID](repeating: 0, count: size(system, a) / MemoryLayout<AudioObjectID>.size)
        var n = UInt32(all.count * MemoryLayout<AudioObjectID>.size), b = a
        guard AudioObjectGetPropertyData(system, &b, 0, nil, &n, &all) == noErr else { return [] }
        return all.prefix(Int(n) / MemoryLayout<AudioObjectID>.size).filter { d in
            size(d, address(kAudioDevicePropertyStreams, kAudioDevicePropertyScopeOutput)) > 0
                && read(d, address(kAudioDevicePropertyDeviceCanBeDefaultDevice, kAudioDevicePropertyScopeOutput), UInt32(1)) != 0
                && (read(d, address(kAudioDevicePropertyIsHidden), UInt32(0)) ?? 0) == 0
        }
    }
}
