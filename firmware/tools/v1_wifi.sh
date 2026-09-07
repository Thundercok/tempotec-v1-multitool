#!/bin/sh
# v1_wifi.sh — Put a Wi-Fi network in /usr/data/player/wifi.txt on the V1 over ADB.
#
#   v1_wifi.sh --mac            use the Mac's current Wi-Fi (macOS asks to allow Keychain)
#   v1_wifi.sh -s SSID          password from $V1_WIFI_PASS, else prompted (hidden)
#   v1_wifi.sh                  prompt for SSID and password
#   add -r to reboot the V1 afterwards so it joins (a reboot is the safe restart)
set -eu

REMOTE_FILE="/usr/data/player/wifi.txt"
REMOTE_TMP="/usr/data/player/wifi.txt.tmp"
ssid="" ; pass="" ; have_pass=0 ; mac=0 ; reboot=0

while [ $# -gt 0 ]; do
    case "$1" in
        --mac) mac=1 ;;
        -s) shift; ssid="${1:-}" ;;
        -r) reboot=1 ;;
        *) echo "usage: $0 [--mac | -s SSID] [-r]" >&2; exit 2 ;;
    esac
    shift
done

command -v adb >/dev/null 2>&1 || { echo "error: adb not found in PATH" >&2; exit 1; }
adb get-state >/dev/null 2>&1 || { echo "error: V1 not detected over ADB" >&2; exit 1; }

if [ "$mac" = 1 ]; then
    dev=$(networksetup -listallhardwareports | awk '/Wi-Fi/{getline; print $2; exit}')
    ssid=$(networksetup -getairportnetwork "$dev" | sed 's/^Current Wi-Fi Network: //')
    case "$ssid" in
        *"not associated"*|"") echo "error: Mac is not on Wi-Fi" >&2; exit 1 ;;
    esac
    pass=$(security find-generic-password -D "AirPort network password" -a "$ssid" -w) \
        || { echo "error: no password from Keychain for $ssid" >&2; exit 1; }
    have_pass=1
elif [ -n "${V1_WIFI_PASS+x}" ]; then
    pass="$V1_WIFI_PASS"; have_pass=1
fi

if [ -z "$ssid" ]; then
    printf "SSID: "
    IFS= read -r ssid
fi
if [ "$have_pass" = 0 ]; then
    printf "Password (leave empty for open network): "
    stty -echo
    IFS= read -r pass
    stty echo
    printf "\n"
fi

[ -n "$ssid" ] || { echo "error: SSID cannot be empty" >&2; exit 1; }
case "$ssid" in
    *=*) echo "error: SSID cannot contain '='" >&2; exit 1 ;;
    "<"*">") echo "error: '$ssid' is a placeholder, use the real SSID" >&2; exit 1 ;;
esac

if [ -n "$pass" ]; then
    if [ "${#pass}" -lt 8 ] || [ "${#pass}" -gt 63 ]; then
        echo "error: password must be 8-63 characters (or empty for open)" >&2
        exit 1
    fi
    case "$pass" in
        *[\'\"\\$\`]*)
            echo "error: password cannot contain ', \", \\, \$, or \`" >&2
            exit 1
            ;;
    esac
    # The player reads only printable ASCII (wifi_creds_safe in wifi_ui.c)
    # and skips any other line without a word.
    if printf '%s' "$pass" | LC_ALL=C grep -q '[^ -~]'; then
        echo "error: password must be plain ASCII (no accents, emoji or tabs); the V1 skips it otherwise" >&2
        exit 1
    fi
fi

tmp_local="$(mktemp /tmp/v1_wifi.XXXXXX)"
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
echo "Saved $ssid to $REMOTE_FILE on V1."

if [ "$reboot" = 1 ]; then
    adb shell sync
    adb reboot
    echo "Rebooting; the V1 will auto-join $ssid."
else
    echo "Reboot the V1 (or open Wi-Fi in Settings) to join. Use -r to reboot."
fi
