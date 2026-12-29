// Mac side of uaccheck.c: plays a frame counter to the output whose name contains NAME, and only
// there; the Mac's own output is not touched.   count NAME SECONDS
import CoreAudio
import Foundation
setvbuf(stdout, nil, _IOLBF, 0)
func addr(_ s: AudioObjectPropertySelector, _ c: AudioObjectPropertyScope = kAudioObjectPropertyScopeGlobal) -> AudioObjectPropertyAddress {
    AudioObjectPropertyAddress(mSelector: s, mScope: c, mElement: kAudioObjectPropertyElementMain)
}
func list<T>(_ id: AudioObjectID, _ a0: AudioObjectPropertyAddress) -> [T] {
    var a = a0; var n: UInt32 = 0
    guard AudioObjectGetPropertyDataSize(id, &a, 0, nil, &n) == noErr, n > 0 else { return [] }
    let p = UnsafeMutableRawPointer.allocate(byteCount: Int(n), alignment: 16); defer { p.deallocate() }
    guard AudioObjectGetPropertyData(id, &a, 0, nil, &n, p) == noErr else { return [] }
    return (0..<Int(n) / MemoryLayout<T>.stride).map { p.load(fromByteOffset: $0 * MemoryLayout<T>.stride, as: T.self) }
}
func name(_ id: AudioObjectID) -> String {
    var a = addr(kAudioObjectPropertyName); var s = "" as CFString; var n = UInt32(MemoryLayout<CFString>.size)
    AudioObjectGetPropertyData(id, &a, 0, nil, &n, &s); return s as String
}
func defaultOut() -> String {
    let d: [AudioObjectID] = list(AudioObjectID(kAudioObjectSystemObject), addr(kAudioHardwarePropertyDefaultOutputDevice))
    return d.first.map(name) ?? "?"
}
let want = CommandLine.arguments[1], secs = Double(CommandLine.arguments[2])!
let devs: [AudioObjectID] = list(AudioObjectID(kAudioObjectSystemObject), addr(kAudioHardwarePropertyDevices))
if want == "?" { devs.forEach { print(name($0)) }; print("default: \(defaultOut())"); exit(0) }
guard let dev = devs.first(where: { d in let s: [AudioStreamID] = list(d, addr(kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput)); return name(d).contains(want) && !s.isEmpty }) else { print("no output named \(want)"); exit(1) }
let stream: AudioStreamID = list(dev, addr(kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput)).first!
let fmts: [AudioStreamRangedDescription] = list(stream, addr(kAudioStreamPropertyAvailablePhysicalFormats))
let cur: [Float64] = list(dev, addr(kAudioDevicePropertyNominalSampleRate))
if var f = fmts.map({ $0.mFormat }).first(where: { $0.mBitsPerChannel == 24 && $0.mSampleRate == cur[0] }) {
    var a = addr(kAudioStreamPropertyPhysicalFormat)
    print("24-bit: status \(AudioObjectSetPropertyData(stream, &a, 0, nil, UInt32(MemoryLayout.size(ofValue: f)), &f))")
    sleep(1)
}
let now: [AudioStreamBasicDescription] = list(stream, addr(kAudioStreamPropertyPhysicalFormat))
print("\(name(dev)): \(now[0].mBitsPerChannel)-bit @ \(Int(now[0].mSampleRate)); default output: \(defaultOut())")
// macOS makes a sound output that has just come the default one: give the Mac its own back.
if CommandLine.arguments.count > 3, defaultOut() == name(dev), var old = devs.first(where: { name($0) == CommandLine.arguments[3] }) {
    var a = addr(kAudioHardwarePropertyDefaultOutputDevice)
    AudioObjectSetPropertyData(AudioObjectID(kAudioObjectSystemObject), &a, 0, nil, 4, &old)
    print("default output given back: \(defaultOut())")
}
var count: UInt32 = 1
var over = 0
var oa = addr(kAudioDeviceProcessorOverload)
AudioObjectAddPropertyListenerBlock(dev, &oa, nil) { _, _ in over += 1; print("\(Date()) the Mac was too busy (overload \(over))") }
var proc: AudioDeviceIOProcID?
AudioDeviceCreateIOProcIDWithBlock(&proc, dev, nil) { _, _, _, out, _ in
    let b = UnsafeMutableAudioBufferListPointer(out)[0]
    let p = b.mData!.assumingMemoryBound(to: Float32.self), ch = Int(b.mNumberChannels)
    for i in 0..<Int(b.mDataByteSize) / 4 / ch {
        p[i * ch] = Float32(count & 255) / 8388608
        p[i * ch + 1] = Float32(count >> 8 & 255) / 8388608
        count &+= 1
    }
}
print("\(Date()) start: \(AudioDeviceStart(dev, proc))")
Thread.sleep(forTimeInterval: secs)
AudioDeviceStop(dev, proc)
print("\(Date()) stop, frames \(count), overloads \(over), default output: \(defaultOut())")
