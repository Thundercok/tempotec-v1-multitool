import AppKit
import BreachCore
import CoreMediaIO
import Darwin
import IOKit
import IOKit.ps
import Network

/// Reads this Mac: IOKit, Core Audio, Mach, libproc. Starts no other program.
public final class LiveProfile: MacProfile {
    public let privacy: Privacy
    public let model: String
    private let os: String, chip: String
    private let path = NWPathMonitor()
    private var lastLoad: (busy: UInt64, all: UInt64)?
    private var disk: (value: Int, at: Date)?
    private var postureCache: (at: Date, fw: String, enc: String, sip: String)?
    private var portCounts: (exposed: Int, local: Int, ssh: Bool, screen: Bool) = (0, 0, false, false)

    public init() {
        var host = [CChar](repeating: 0, count: 256)
        gethostname(&host, host.count)
        privacy = Privacy(names: [NSFullUserName(), NSUserName(), String(cString: host), Host.current().localizedName ?? ""])
        model = LiveProfile.readModel()
        let v = ProcessInfo.processInfo.operatingSystemVersion
        os = "macOS \(v.majorVersion).\(v.minorVersion)" + (v.patchVersion > 0 ? ".\(v.patchVersion)" : "")
        chip = LiveProfile.sysctlText("machdep.cpu.brand_string") ?? "Unknown"
        path.start(queue: DispatchQueue(label: "v1breach.path"))
    }

    static func sysctlText(_ name: String) -> String? {
        var n = 0
        guard sysctlbyname(name, nil, &n, nil, 0) == 0, n > 0 else { return nil }
        var b = [CChar](repeating: 0, count: n + 1)
        return sysctlbyname(name, &b, &n, nil, 0) == 0 ? String(cString: b) : nil
    }

    /// "MacBook Pro (13-inch, M1, 2020)" is a MacBook Pro.
    static func readModel() -> String {
        let e = IORegistryEntryFromPath(kIOMainPortDefault, "IODeviceTree:/product")
        if e != 0 {
            defer { IOObjectRelease(e) }
            if let d = IORegistryEntryCreateCFProperty(e, "product-name" as CFString, nil, 0)?.takeRetainedValue() as? Data {
                let s = String(decoding: d.prefix { $0 != 0 }, as: UTF8.self)
                let t = s.prefix { $0 != "(" }.trimmingCharacters(in: .whitespaces)
                if !t.isEmpty { return t }
            }
        }
        return plainModel(sysctlText("hw.model") ?? "")
    }

    /// Intel Macs only have "MacBookAir9,1".
    static func plainModel(_ id: String) -> String {
        for (k, v) in [("MacBookAir", "MacBook Air"), ("MacBookPro", "MacBook Pro"), ("MacBook", "MacBook"), ("Macmini", "Mac mini"),
                       ("iMacPro", "iMac Pro"), ("iMac", "iMac"), ("MacPro", "Mac Pro")] where id.hasPrefix(k) { return v }
        return "Mac"
    }

    public func facts() -> MacFacts {
        var f = MacFacts()
        f.os = os
        f.chip = chip
        var boot = timeval(), n = MemoryLayout<timeval>.size
        if sysctlbyname("kern.boottime", &boot, &n, nil, 0) == 0 { f.up = max(0, Int(Date().timeIntervalSince1970) - boot.tv_sec) }
        f.app = LiveSystem.isLocked ? "The lock screen"
            : NSWorkspace.shared.frontmostApplication?.localizedName.map { privacy.program($0) ?? "A program" }
        (f.battery, f.onCable) = power()
        f.cpu = cpu()
        f.mem = memory()
        f.disk = diskUse()
        f.vol = Audio.volume
        f.mute = Audio.muted
        f.out = Audio.output.map { privacy.scrub(Audio.name($0), instead: Audio.plainName($0)) }
        f.net = network()
        f.procs = pids().count
        let p = posture()
        f.firewall = p.fw
        f.encrypt = p.enc
        f.integrity = p.sip
        f.ssh = portCounts.ssh ? "on" : "off"
        f.screen = portCounts.screen ? "on" : "off"
        f.mic = Audio.micActive ? "on" : "off"
        f.cam = LiveProfile.camActive() ? "on" : "off"
        f.exposed = portCounts.exposed
        f.local = portCounts.local
        return f
    }

    /// Runs fixed read-only macOS posture tools at most every 30 s.
    private static func runFixed(_ path: String, _ args: [String]) -> String? {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: path)
        p.arguments = args
        let out = Pipe()
        p.standardOutput = out
        p.standardError = FileHandle.nullDevice
        do { try p.run() } catch { return nil }
        p.waitUntilExit()
        let data = out.fileHandleForReading.readDataToEndOfFile()
        return String(data: data, encoding: .utf8)?.lowercased()
    }

    private func posture() -> (fw: String, enc: String, sip: String) {
        if let c = postureCache, Date().timeIntervalSince(c.at) < 30 {
            return (c.fw, c.enc, c.sip)
        }
        let fwOut = LiveProfile.runFixed("/usr/libexec/ApplicationFirewall/socketfilterfw", ["--getglobalstate"]) ?? ""
        let fw = fwOut.contains("enabled") ? "on" : fwOut.contains("disabled") ? "off" : "unknown"
        let encOut = LiveProfile.runFixed("/usr/bin/fdesetup", ["status"]) ?? ""
        let enc = encOut.contains("filevault is on") ? "on" : encOut.contains("filevault is off") ? "off" : "unknown"
        let sipOut = LiveProfile.runFixed("/usr/bin/csrutil", ["status"]) ?? ""
        let sip = sipOut.contains("enabled") ? "on" : sipOut.contains("disabled") ? "off" : "unknown"
        postureCache = (Date(), fw, enc, sip)
        return (fw, enc, sip)
    }

    /// True if any CoreMediaIO camera device is currently streaming.
    private static func camActive() -> Bool {
        var addr = CMIOObjectPropertyAddress(
            mSelector: CMIOObjectPropertySelector(kCMIOHardwarePropertyDevices),
            mScope: CMIOObjectPropertyScope(kCMIOObjectPropertyScopeGlobal),
            mElement: CMIOObjectPropertyElement(kCMIOObjectPropertyElementMain)
        )
        var dataSize: UInt32 = 0
        guard CMIOObjectGetPropertyDataSize(CMIOObjectID(kCMIOObjectSystemObject), &addr, 0, nil, &dataSize) == noErr,
              dataSize > 0 else { return false }
        let count = Int(dataSize) / MemoryLayout<CMIODeviceID>.size
        var devices = [CMIODeviceID](repeating: 0, count: count)
        var used: UInt32 = 0
        guard CMIOObjectGetPropertyData(CMIOObjectID(kCMIOObjectSystemObject), &addr, 0, nil, dataSize, &used, &devices) == noErr else {
            return false
        }
        var runAddr = CMIOObjectPropertyAddress(
            mSelector: CMIOObjectPropertySelector(kCMIODevicePropertyDeviceIsRunningSomewhere),
            mScope: CMIOObjectPropertyScope(kCMIOObjectPropertyScopeGlobal),
            mElement: CMIOObjectPropertyElement(kCMIOObjectPropertyElementMain)
        )
        for d in devices.prefix(Int(used) / MemoryLayout<CMIODeviceID>.size) {
            var running: UInt32 = 0
            var rUsed: UInt32 = 0
            let rSize = UInt32(MemoryLayout<UInt32>.size)
            if CMIOObjectGetPropertyData(d, &runAddr, 0, nil, rSize, &rUsed, &running) == noErr, running != 0 {
                return true
            }
        }
        return false
    }

    private func power() -> (Int?, Bool?) {
        guard let all = IOPSCopyPowerSourcesInfo()?.takeRetainedValue(),
              let list = IOPSCopyPowerSourcesList(all)?.takeRetainedValue() as? [CFTypeRef] else { return (nil, nil) }
        for s in list {
            guard let d = IOPSGetPowerSourceDescription(all, s)?.takeUnretainedValue() as? [String: Any],
                  d[kIOPSTypeKey] as? String == kIOPSInternalBatteryType else { continue }
            let now = d[kIOPSCurrentCapacityKey] as? Int, top = d[kIOPSMaxCapacityKey] as? Int ?? 100
            return (now.map { $0 * 100 / max(1, top) }, d[kIOPSPowerSourceStateKey] as? String == kIOPSACPowerValue)
        }
        return (nil, true)                         /* no battery: it is on a cable */
    }

    private func cpu() -> Int? {
        var i = host_cpu_load_info(), n = mach_msg_type_number_t(MemoryLayout<host_cpu_load_info>.size / MemoryLayout<integer_t>.size)
        let port = mach_host_self()
        defer { mach_port_deallocate(mach_task_self_, port) }
        let k = withUnsafeMutablePointer(to: &i) {
            $0.withMemoryRebound(to: integer_t.self, capacity: Int(n)) { host_statistics(port, HOST_CPU_LOAD_INFO, $0, &n) }
        }
        guard k == KERN_SUCCESS else { return nil }
        let t = [i.cpu_ticks.0, i.cpu_ticks.1, i.cpu_ticks.2, i.cpu_ticks.3].map(UInt64.init)      /* user, system, idle, nice */
        let now = (busy: t[0] + t[1] + t[3], all: t.reduce(0, +))
        defer { lastLoad = now }
        guard let old = lastLoad, now.all > old.all, now.busy >= old.busy else { return nil }
        return Int((now.busy - old.busy) * 100 / (now.all - old.all))
    }

    /// As Activity Monitor counts it: programs, wired and compressed.
    private func memory() -> Int? {
        var v = vm_statistics64(), n = mach_msg_type_number_t(MemoryLayout<vm_statistics64>.size / MemoryLayout<integer_t>.size)
        let port = mach_host_self()
        defer { mach_port_deallocate(mach_task_self_, port) }
        let k = withUnsafeMutablePointer(to: &v) {
            $0.withMemoryRebound(to: integer_t.self, capacity: Int(n)) { host_statistics64(port, HOST_VM_INFO64, $0, &n) }
        }
        guard k == KERN_SUCCESS else { return nil }
        let own = UInt64(v.internal_page_count) - min(UInt64(v.internal_page_count), UInt64(v.purgeable_count))
        let used = (own + UInt64(v.wire_count) + UInt64(v.compressor_page_count)) * UInt64(vm_kernel_page_size)
        return Int(min(100, used * 100 / max(1, ProcessInfo.processInfo.physicalMemory)))
    }

    private func diskUse() -> Int? {
        if let d = disk, Date().timeIntervalSince(d.at) < 60 { return d.value }
        guard let v = try? URL(fileURLWithPath: "/System/Volumes/Data").resourceValues(forKeys: [.volumeTotalCapacityKey, .volumeAvailableCapacityKey]),
              let all = v.volumeTotalCapacity, let free = v.volumeAvailableCapacity, all > 0 else { return nil }
        disk = ((all - free) * 100 / all, Date())
        return disk?.value
    }

    private func network() -> String {
        let p = path.currentPath
        guard p.status == .satisfied else { return "none" }
        if p.usesInterfaceType(.wifi) { return "wifi" }
        if p.usesInterfaceType(.wiredEthernet) { return "cable" }
        return p.availableInterfaces.contains { $0.type == .wifi } ? "wifi" : "cable"      /* behind a tunnel */
    }

    // MARK: programs

    private func pids() -> [pid_t] {
        var p = [pid_t](repeating: 0, count: Int(max(0, proc_listallpids(nil, 0))) + 64)
        let n = proc_listallpids(&p, Int32(p.count * MemoryLayout<pid_t>.size))
        return p.prefix(Int(max(0, n))).filter { $0 > 0 }
    }

    private static func name(_ p: pid_t) -> String {
        var b = [CChar](repeating: 0, count: 256)
        return proc_name(p, &b, UInt32(b.count)) > 0 ? String(cString: b) : ""
    }

    /// The TCP ports a program listens on, with whether each is exposed off localhost.
    private static func listening(_ p: pid_t) -> [(port: Int, exposed: Bool)] {
        let one = MemoryLayout<proc_fdinfo>.size, need = proc_pidinfo(p, PROC_PIDLISTFDS, 0, nil, 0)
        guard need > 0 else { return [] }
        var fds = [proc_fdinfo](repeating: proc_fdinfo(), count: Int(need) / one + 16)
        let got = proc_pidinfo(p, PROC_PIDLISTFDS, 0, &fds, Int32(fds.count * one))
        var out: [(Int, Bool)] = []
        for f in fds.prefix(Int(max(0, got)) / one) where f.proc_fdtype == UInt32(PROX_FDTYPE_SOCKET) {
            var s = socket_fdinfo()
            let n = Int32(MemoryLayout<socket_fdinfo>.size)
            guard proc_pidfdinfo(p, f.proc_fd, PROC_PIDFDSOCKETINFO, &s, n) == n, s.psi.soi_kind == Int32(SOCKINFO_TCP) else { continue }
            let t = s.psi.soi_proto.pri_tcp
            if t.tcpsi_state == Int32(TSI_S_LISTEN) {
                let port = Int(UInt16(truncatingIfNeeded: t.tcpsi_ini.insi_lport).byteSwapped)
                let isLoop: Bool
                if t.tcpsi_ini.insi_vflag == UInt8(INI_IPV4) {
                    let a = UInt32(bigEndian: t.tcpsi_ini.insi_laddr.ina_46.i46a_addr4.s_addr)
                    isLoop = (a >> 24) == 127
                } else {
                    var addr = t.tcpsi_ini.insi_laddr.ina_6
                    isLoop = withUnsafeBytes(of: &addr) { b in
                        b.prefix(15).allSatisfy { $0 == 0 } && b[15] == 1
                    }
                }
                out.append((port, !isLoop))
            }
        }
        return out
    }

    public func nodes() -> [Node] {
        let me = getpid(), all = pids().filter { $0 != me }
        var l: [Listener] = [], spare: [String] = []
        var expSet = Set<Int>(), locSet = Set<Int>()
        for p in all {
            let ports = LiveProfile.listening(p)
            if !ports.isEmpty {
                let nm = LiveProfile.name(p)
                for item in ports {
                    if item.exposed { expSet.insert(item.port) } else { locSet.insert(item.port) }
                    l.append(Listener(program: nm, port: item.port))
                }
            } else if spare.count < 40 {
                spare.append(LiveProfile.name(p))
            }
        }
        portCounts = (expSet.count, locSet.count, expSet.contains(22) || locSet.contains(22), expSet.contains(5900) || locSet.contains(5900))
        let apps = NSWorkspace.shared.runningApplications.filter { $0.activationPolicy == .regular && $0.processIdentifier != me }
            .sorted { ($0.launchDate ?? .distantPast) > ($1.launchDate ?? .distantPast) }.compactMap(\.localizedName)
        return NodePicker.pick(listeners: l, apps: apps, spare: spare, privacy: privacy)
    }
}
