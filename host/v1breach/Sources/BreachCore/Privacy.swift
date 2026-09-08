import Foundation

/// Names that come from the system can hold the owner's: "Anna's AirPods Pro",
/// "Sonos (192.168.1.7)". They are taken out before anything is said or drawn.
public struct Privacy: Sendable {
    private let words: Set<String>      /* whole words */
    private let anywhere: [String]      /* long enough to look for inside words */

    /// Words of a host name that say nothing about its owner.
    private static let plain: Set<String> = ["macbook", "mac", "macbookair", "macbookpro", "air", "pro", "max", "mini", "imac",
                                             "studio", "book", "local", "lan", "home", "the", "of", "s", "de", "la", "van", "von"]

    public init(names: [String]) {
        var w = Set<String>(), a: [String] = []
        for n in names {
            for part in Privacy.split(Privacy.fold(n)) where part.count >= 2 && !Privacy.plain.contains(part) {
                if part.allSatisfy(\.isNumber) { continue }
                w.insert(part)
                if part.hasSuffix("s"), part.count > 3 { w.insert(String(part.dropLast())) }   /* "Annas-MacBook" */
                if part.count >= 5 { a.append(part) }
            }
        }
        words = w
        anywhere = a
    }

    static func fold(_ s: String) -> String {
        s.replacingOccurrences(of: "đ", with: "d").replacingOccurrences(of: "Đ", with: "D")
            .folding(options: [.diacriticInsensitive, .caseInsensitive, .widthInsensitive], locale: nil)
    }

    private static func split(_ s: String) -> [String] {
        s.split(whereSeparator: { !$0.isLetter && !$0.isNumber }).map(String.init)
    }

    public func tells(_ s: String) -> Bool {
        let f = Privacy.fold(s)
        return Privacy.split(f).contains(where: words.contains) || anywhere.contains(where: f.contains)
    }

    /// `s` without a "Someone's" in front and without addresses; `instead` when
    /// what is left still tells who the owner is, or nothing is left.
    public func scrub(_ s: String, instead: String) -> String {
        var t = s
        for (pattern, with) in [
            ("[\\w.+-]+@[\\w-]+(\\.[\\w-]+)+", ""),                                      /* mail */
            ("\\b\\d{1,3}(\\.\\d{1,3}){3}(:\\d+)?\\b", ""),                             /* IPv4 */
            ("\\b[0-9A-Fa-f]{2}([:-][0-9A-Fa-f]{2}){5}\\b", ""),                        /* MAC */
            ("\\b[0-9A-Fa-f]{0,4}(:[0-9A-Fa-f]{0,4}){3,7}\\b", ""),                     /* IPv6 */
            ("[\\(\\[]\\s*[\\)\\]]", ""),
            ("^.{1,40}?['’]s?\\s+(?=\\S)", ""),
            ("\\s*[-–:]\\s*$|^\\s*[-–:]\\s*", ""),
        ] {
            t = t.replacingOccurrences(of: pattern, with: with, options: .regularExpression)
        }
        t = Wire.clean(t, bytes: 60)
        return t.isEmpty || tells(t) ? instead : t
    }

    /// For the name of a program, which must not become something else: nil when it tells.
    public func program(_ s: String) -> String? {
        let t = Wire.clean(s, bytes: 60)
        return t.isEmpty || tells(t) || t.contains("/") || t.contains("@") ? nil : t
    }
}
