// Mac side: list or set the rates of a CoreAudio output whose name contains NAME.
//   swift coreaudio.swift NAME            list rates and stream formats
//   swift coreaudio.swift NAME 96000      set nominal rate
import CoreAudio
import Foundation

func prop<T>(_ id: AudioObjectID, _ sel: AudioObjectPropertySelector,
             _ scope: AudioObjectPropertyScope = kAudioObjectPropertyScopeGlobal) -> [T] {
    var a = AudioObjectPropertyAddress(mSelector: sel, mScope: scope, mElement: kAudioObjectPropertyElementMain)
    var size: UInt32 = 0
    guard AudioObjectGetPropertyDataSize(id, &a, 0, nil, &size) == noErr, size > 0 else { return [] }
    let n = Int(size) / MemoryLayout<T>.stride
    let p = UnsafeMutableRawPointer.allocate(byteCount: Int(size), alignment: 16)
    defer { p.deallocate() }
    guard AudioObjectGetPropertyData(id, &a, 0, nil, &size, p) == noErr else { return [] }
    return (0..<n).map { p.load(fromByteOffset: $0 * MemoryLayout<T>.stride, as: T.self) }
}
func name(_ id: AudioObjectID) -> String {
    var a = AudioObjectPropertyAddress(mSelector: kAudioObjectPropertyName, mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
    var s: CFString = "" as CFString; var size = UInt32(MemoryLayout<CFString>.size)
    AudioObjectGetPropertyData(id, &a, 0, nil, &size, &s)
    return s as String
}

let args = CommandLine.arguments
let want = args.count > 1 ? args[1] : "composite-adb"
let devs: [AudioObjectID] = prop(AudioObjectID(kAudioObjectSystemObject), kAudioHardwarePropertyDevices)
guard let dev = devs.first(where: { name($0).contains(want) }) else { print("no device named \(want)"); exit(1) }

if args.count > 2, let hz = Double(args[2]) {
    var a = AudioObjectPropertyAddress(mSelector: kAudioDevicePropertyNominalSampleRate, mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
    var v = hz
    let st = AudioObjectSetPropertyData(dev, &a, 0, nil, UInt32(MemoryLayout<Double>.size), &v)
    print("set \(hz): status \(st)")
    usleep(300_000)
}
let cur: [Float64] = prop(dev, kAudioDevicePropertyNominalSampleRate)
print("\(name(dev)): nominal \(cur.first ?? 0)")
let ranges: [AudioValueRange] = prop(dev, kAudioDevicePropertyAvailableNominalSampleRates)
print("rates: " + ranges.map { $0.mMinimum == $0.mMaximum ? "\(Int($0.mMinimum))" : "\(Int($0.mMinimum))-\(Int($0.mMaximum))" }.joined(separator: " "))
let streams: [AudioStreamID] = prop(dev, kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput)
for s in streams {
    let fmts: [AudioStreamRangedDescription] = prop(s, kAudioStreamPropertyAvailablePhysicalFormats)
    var seen = Set<String>()
    for f in fmts {
        let d = f.mFormat
        let k = "\(d.mBitsPerChannel)-bit in \(d.mBytesPerFrame / max(d.mChannelsPerFrame, 1) * 8)-bit slots, \(d.mChannelsPerFrame) ch"
        if seen.insert(k).inserted { print("format: \(k)") }
    }
    let phys: [AudioStreamBasicDescription] = prop(s, kAudioStreamPropertyPhysicalFormat)
    if let p = phys.first { print("current: \(p.mBitsPerChannel)-bit @ \(Int(p.mSampleRate))") }
}
