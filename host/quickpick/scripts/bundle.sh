#!/bin/sh
# Builds QuickPick.app (menu-bar only, ad-hoc signed) into build/.
# Usage: scripts/bundle.sh [debug|release]   (default release)
set -eu
cd "$(dirname "$0")/.."
CONF=${1:-release}
swift build -c "$CONF"
BIN=$(swift build -c "$CONF" --show-bin-path)/QuickPick
APP=build/QuickPick.app
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS"
cp "$BIN" "$APP/Contents/MacOS/QuickPick"
cat > "$APP/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleIdentifier</key><string>io.github.thundercok.v1quickpick</string>
  <key>CFBundleName</key><string>QuickPick</string>
  <key>CFBundleExecutable</key><string>QuickPick</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>0.1</string>
  <key>CFBundleVersion</key><string>1</string>
  <key>LSMinimumSystemVersion</key><string>13.0</string>
  <key>LSUIElement</key><true/>
</dict>
</plist>
PLIST
codesign --force --sign - "$APP"
echo "built $APP"
