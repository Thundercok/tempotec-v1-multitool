#!/bin/sh
# v1_wifi_sync.sh — Sync user-maintained ~/.config/v1/wifi.txt to V1 over ADB.
set -eu

LOCAL_FILE="${V1_WIFI_LOCAL:-$HOME/.config/v1/wifi.txt}"
REMOTE_FILE="/usr/data/player/wifi.txt"
REMOTE_TMP="/usr/data/player/wifi.txt.tmp"
PLIST_PATH="$HOME/Library/LaunchAgents/com.tempotec.v1.wifi-sync.plist"
LABEL="com.tempotec.v1.wifi-sync"

install_agent() {
    mkdir -p "$(dirname "$LOCAL_FILE")" "$HOME/Library/LaunchAgents"
    if [ ! -f "$LOCAL_FILE" ]; then
        printf "# Add SSID=password lines below (one per line)\n" > "$LOCAL_FILE"
        chmod 600 "$LOCAL_FILE"
    fi
    script_abs="$(cd "$(dirname "$0")" && pwd)/$(basename "$0")"
    cat > "$PLIST_PATH" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>Label</key>
    <string>$LABEL</string>
    <key>ProgramArguments</key>
    <array>
        <string>/bin/sh</string>
        <string>$script_abs</string>
    </array>
    <key>EnvironmentVariables</key>
    <dict>
        <key>PATH</key>
        <string>/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin</string>
    </dict>
    <key>WatchPaths</key>
    <array>
        <string>$LOCAL_FILE</string>
    </array>
    <key>LaunchEvents</key>
    <dict>
        <key>com.apple.iokit.matching</key>
        <dict>
            <key>v1-usb-attach</key>
            <dict>
                <key>IOProviderClass</key>
                <string>IOUSBHostDevice</string>
                <key>idVendor</key>
                <integer>6353</integer>
                <key>idProduct</key>
                <integer>53250</integer>
            </dict>
        </dict>
    </dict>
    <key>StandardOutPath</key>
    <string>/tmp/v1_wifi_sync.log</string>
    <key>StandardErrorPath</key>
    <string>/tmp/v1_wifi_sync.log</string>
</dict>
</plist>
EOF
    uid="$(id -u)"
    launchctl bootout "gui/$uid/$LABEL" >/dev/null 2>&1 || true
    launchctl bootstrap "gui/$uid" "$PLIST_PATH"
    echo "Installed LaunchAgent: $PLIST_PATH"
    echo "Edit $LOCAL_FILE with SSID=password lines; it will auto-sync on USB plug-in."
}

uninstall_agent() {
    uid="$(id -u)"
    launchctl bootout "gui/$uid/$LABEL" >/dev/null 2>&1 || true
    rm -f "$PLIST_PATH"
    echo "Removed LaunchAgent: $PLIST_PATH"
}

case "${1:-}" in
    --install)
        install_agent
        exit 0
        ;;
    --uninstall)
        uninstall_agent
        exit 0
        ;;
esac

[ -f "$LOCAL_FILE" ] || exit 0
command -v adb >/dev/null 2>&1 || exit 0

# Wait briefly for ADB enumeration on USB attach.
tries=0
while [ "$tries" -lt 6 ]; do
    if adb get-state >/dev/null 2>&1; then
        break
    fi
    tries=$((tries + 1))
    sleep 1
done
adb get-state >/dev/null 2>&1 || exit 0

local_hash="$(shasum -a 256 "$LOCAL_FILE" | awk '{print $1}')"
remote_hash="$(adb shell "sha256sum '$REMOTE_FILE' 2>/dev/null | awk '{print \$1}'" | tr -d '\r\n')"

if [ "$local_hash" = "$remote_hash" ]; then
    exit 0
fi

adb shell "mkdir -p /usr/data/player"
adb push "$LOCAL_FILE" "$REMOTE_TMP" >/dev/null
adb shell "chmod 600 '$REMOTE_TMP' && mv '$REMOTE_TMP' '$REMOTE_FILE'"
adb shell sync
# This runs unattended (LaunchAgent: on every edit and every plug-in), so it
# does not reboot the V1 under a playing track. The player reads wifi.txt
# each time it joins: picking the network in Wi-Fi uses the new password now,
# and the next boot joins on its own. V1_WIFI_SYNC_REBOOT=1 reboots at once
# (a reboot is the only safe restart, CONTRIBUTING.md).
if [ "${V1_WIFI_SYNC_REBOOT:-0}" = 1 ]; then
    adb reboot
    echo "Synced $LOCAL_FILE to $REMOTE_FILE; the V1 reboots to join."
else
    echo "Synced $LOCAL_FILE to $REMOTE_FILE; pick the network in Wi-Fi on the V1, or it joins on its next boot."
fi
