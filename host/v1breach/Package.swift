// swift-tools-version:5.9
// v1breach: the Mac's side of Breach (docs/breach.md). It tells the V1 about
// this Mac, does what the V1 asks once the puzzle is won, and shows the takeover.
//
// BreachCore   the protocol, the session, the actions, UPnP: no AppKit
// BreachScene  draws the takeover and the defender's panel into plain pixels
// BreachMac    the real Mac behind BreachCore's protocols
// v1breach     the command
import PackageDescription

let package = Package(
    name: "V1Breach",
    platforms: [.macOS(.v13)],
    products: [
        .executable(name: "v1breach", targets: ["v1breach"]),
        .library(name: "BreachCore", targets: ["BreachCore"]),
    ],
    targets: [
        .target(name: "BreachCore"),
        .target(name: "BreachScene", dependencies: ["BreachCore"]),
        .target(name: "BreachMac", dependencies: ["BreachCore", "BreachScene"]),
        .executableTarget(name: "v1breach", dependencies: ["BreachCore", "BreachScene", "BreachMac"]),
        .testTarget(name: "V1BreachTests", dependencies: ["BreachCore", "BreachScene", "BreachMac", "v1breach"]),
    ]
)
