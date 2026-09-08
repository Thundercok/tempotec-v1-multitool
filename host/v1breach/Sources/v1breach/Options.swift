import Foundation

struct Options {
    var serial: String?, adb: String?
    var stdio = false, pretend = false, facts = false, allowKeys = false, help = false
    var home: Bool?
    var pictures: String?, sample = false

    static let usage = """
    v1breach: the Mac's side of Breach on the V1. Runs until Ctrl-C.

      --serial S       the V1's ADB serial (ingenic_2233)
      --adb PATH       the adb to use (searched)
      --home           look for TVs and speakers at home; macOS may ask about
                       the local network, so without this it only looks when
                       started from Terminal or over SSH, where it does not ask
      --no-home        never look
      --stdio          talk on stdin and stdout, not to a V1. Still the real Mac!
      --pretend        a made-up Mac: nothing is done, nothing is shown
      --facts          print what the V1 would be told, and end
      --pictures DIR   write the takeover as PNG files, and end
      --sample         ... of the made-up Mac
      --allow-keys     ask macOS for the permission that play, next and previous need
    """

    init?(_ args: [String]) {
        var it = args.makeIterator()
        while let a = it.next() {
            switch a {
            case "--serial": guard let v = it.next() else { return nil }; serial = v
            case "--adb": guard let v = it.next() else { return nil }; adb = v
            case "--pictures": guard let v = it.next() else { return nil }; pictures = v
            case "--stdio": stdio = true
            case "--pretend": pretend = true
            case "--facts": facts = true
            case "--sample": sample = true
            case "--allow-keys": allowKeys = true
            case "--home": home = true
            case "--no-home": home = false
            case "--help", "-h": help = true
            default: return nil
            }
        }
    }

    /// macOS lets programs from Terminal, SSH and root on the local network
    /// without asking (Apple TN3179). Anywhere else the owner has to say so.
    func looksAtHome(_ env: [String: String] = ProcessInfo.processInfo.environment, root: Bool = geteuid() == 0) -> Bool {
        home ?? (root || env["SSH_CONNECTION"] != nil || env["TERM_PROGRAM"] == "Apple_Terminal")
    }
}
