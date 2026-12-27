#!/bin/sh
# v1_wifi_dialog.sh — Native macOS popup dialog to configure V1 Wi-Fi over ADB.
set -eu

REMOTE_FILE="/usr/data/player/wifi.txt"
REMOTE_TMP="/usr/data/player/wifi.txt.tmp"
PLIST_PATH="$HOME/Library/LaunchAgents/com.tempotec.v1.wifi-dialog.plist"
OLD_PLIST="$HOME/Library/LaunchAgents/com.tempotec.v1.wifi-sync.plist"
LABEL="com.tempotec.v1.wifi-dialog"

# The text goes in as an argument, never into the script: an SSID is
# whatever a nearby access point broadcasts.
notify() {
    osascript -e 'on run argv' \
              -e 'display notification (item 1 of argv) with title "TempoTec V1 Wi-Fi"' \
              -e 'end run' "$1" >/dev/null 2>&1 || true
}

install_agent() {
    mkdir -p "$HOME/Library/LaunchAgents"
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
        <string>--on-attach</string>
    </array>
    <key>EnvironmentVariables</key>
    <dict>
        <key>PATH</key>
        <string>/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin</string>
    </dict>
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
    <string>/tmp/v1_wifi_dialog.log</string>
    <key>StandardErrorPath</key>
    <string>/tmp/v1_wifi_dialog.log</string>
</dict>
</plist>
EOF
    uid="$(id -u)"
    launchctl bootout "gui/$uid/com.tempotec.v1.wifi-sync" >/dev/null 2>&1 || true
    rm -f "$OLD_PLIST"
    launchctl bootout "gui/$uid/$LABEL" >/dev/null 2>&1 || true
    launchctl bootstrap "gui/$uid" "$PLIST_PATH"
    echo "Installed LaunchAgent: $PLIST_PATH"
}

uninstall_agent() {
    uid="$(id -u)"
    launchctl bootout "gui/$uid/$LABEL" >/dev/null 2>&1 || true
    rm -f "$PLIST_PATH"
    echo "Removed LaunchAgent: $PLIST_PATH"
}

ON_ATTACH=0
case "${1:-}" in
    --install)
        install_agent
        exit 0
        ;;
    --uninstall)
        uninstall_agent
        exit 0
        ;;
    --on-attach)
        ON_ATTACH=1
        ;;
esac

command -v adb >/dev/null 2>&1 || exit 0
command -v osascript >/dev/null 2>&1 || exit 0

tries=0
while [ "$tries" -lt 6 ]; do
    if adb get-state >/dev/null 2>&1; then
        break
    fi
    tries=$((tries + 1))
    sleep 1
done
if ! adb get-state >/dev/null 2>&1; then
    [ "$ON_ATTACH" -eq 1 ] && exit 0
    osascript -e 'display alert "TempoTec V1 not connected" message "Plug in the V1 in Dock/ADB mode and try again."' >/dev/null
    exit 1
fi

if [ "$ON_ATTACH" -eq 1 ]; then
    has_saved="$(adb shell "grep -qE '^[^#[:space:]][^=]*=' '$REMOTE_FILE' 2>/dev/null && echo 1 || echo 0" | tr -d '\r\n')"
    [ "$has_saved" = "1" ] && exit 0
fi

# Scan nearby networks on the V1 so user can pick instead of typing SSID.
adb shell "ifconfig wlan0 up 2>/dev/null || true; wpa_cli -i wlan0 scan >/dev/null 2>&1 || true" >/dev/null
sleep 2
ssids="$(adb shell "wpa_cli -i wlan0 scan_results 2>/dev/null" | tr -d '\r' | awk -F'\t' 'NR>1 && NF>=5 && $5!="" {if (!seen[$5]++) print $5}')"

pick_ssid() {
    osascript - "$1" <<'APPLESCRIPT'
on run argv
    set rawList to item 1 of argv
    set AppleScript's text item delimiters to linefeed
    set ssidItems to {}
    repeat with s in (text items of rawList)
        if (s as text) is not "" then set end of ssidItems to (s as text)
    end repeat
    set end of ssidItems to "Other (type SSID)..."
    set chosen to choose from list ssidItems with title "TempoTec V1 Wi-Fi" with prompt "Select a Wi-Fi network for your V1:" default items {item 1 of ssidItems}
    if chosen is false then return ""
    set picked to item 1 of chosen
    if picked is "Other (type SSID)..." then
        set resp to display dialog "Enter Wi-Fi network name (SSID):" default answer "" with title "TempoTec V1 Wi-Fi"
        return text returned of resp
    end if
    return picked
end run
APPLESCRIPT
}

prompt_pass() {
    osascript - "$1" <<'APPLESCRIPT'
on run argv
    set netName to item 1 of argv
    set resp to display dialog "Enter Wi-Fi password for \"" & netName & "\" (leave blank if open):" default answer "" with hidden answer with title "TempoTec V1 Wi-Fi"
    return text returned of resp
end run
APPLESCRIPT
}

ssid="$(pick_ssid "$ssids")" || exit 0
[ -n "$ssid" ] || exit 0

pass="$(prompt_pass "$ssid")" || exit 0

case "$ssid" in
    *=*)
        osascript -e 'display alert "Invalid SSID" message "SSID cannot contain =."' >/dev/null
        exit 1
        ;;
esac

if [ -n "$pass" ]; then
    if [ "${#pass}" -lt 8 ] || [ "${#pass}" -gt 63 ]; then
        osascript -e 'display alert "Invalid Password" message "Password must be 8–63 characters (or blank for open)."' >/dev/null
        exit 1
    fi
    if ! printf '%s\n' "$pass" | awk '/[\x27\x22\x5c\x24\x60]/{exit 1}'; then
        osascript -e 'display alert "Invalid Password" message "Password cannot contain quotes, backslash, $, or backtick."' >/dev/null
        exit 1
    fi
    # The player reads only printable ASCII (wifi_creds_safe in wifi_ui.c).
    if printf '%s' "$pass" | LC_ALL=C grep -q '[^ -~]'; then
        osascript -e 'display alert "Invalid Password" message "Password must be plain ASCII (no accents or emoji): the V1 skips it otherwise."' >/dev/null
        exit 1
    fi
fi

tmp_local="$(mktemp /tmp/v1_wifi_dialog.XXXXXX)"
trap 'rm -f "$tmp_local"' EXIT

adb shell "mkdir -p /usr/data/player"
if adb shell "test -f '$REMOTE_FILE'" >/dev/null 2>&1; then
    adb shell "cat '$REMOTE_FILE'" | tr -d '\r' | awk -v ssid="$ssid" -F= '
        $1 == ssid { next }
        { print }
    ' > "$tmp_local"
fi
printf "%s=%s\n" "$ssid" "$pass" >> "$tmp_local"

adb push "$tmp_local" "$REMOTE_TMP" >/dev/null
adb shell "chmod 600 '$REMOTE_TMP' && mv '$REMOTE_TMP' '$REMOTE_FILE'"
# You asked to join now: a reboot is the only safe restart (CONTRIBUTING.md).
adb shell sync
adb reboot
notify "Saved $ssid; V1 is rebooting to auto-join."
