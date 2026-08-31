// swift-tools-version:5.9
// QuickPick: a global-hotkey palette on the Mac that sends one command to the
// V1's player over ADB (`player --ctl ...`, player/src/remote.h).
//
// V1Control has no AppKit dependency, so `swift test` covers the protocol,
// the action list, the matcher and the adb command line without a V1.
import PackageDescription

let package = Package(
    name: "QuickPick",
    platforms: [.macOS(.v13)],
    products: [
        .executable(name: "QuickPick", targets: ["QuickPick"]),
        .library(name: "V1Control", targets: ["V1Control"]),
    ],
    targets: [
        .target(name: "V1Control"),
        .executableTarget(
            name: "QuickPick",
            dependencies: ["V1Control"],
            linkerSettings: [.linkedFramework("AppKit"), .linkedFramework("Carbon")]
        ),
        .testTarget(name: "V1ControlTests", dependencies: ["V1Control"]),
    ]
)
