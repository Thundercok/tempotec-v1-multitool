#!/bin/sh
# shellcheck disable=SC2034  # rc is read inside check's eval
# Tests for firmware/tools/v1_wifi.sh and v1_wifi_sync.sh against a fake adb
# (a directory stands in for the V1's /usr/data). Run from anywhere:
#
#   sh firmware/tests/test_wifi_scripts.sh
here=$(cd "$(dirname "$0")" && pwd)
TOOLS=$here/../tools
fails=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1 ($2)"; fails=$((fails + 1)); fi; }

setup() {
  T=$(mktemp -d)
  mkdir -p "$T/bin" "$T/v1/usr/data" "$T/home"
  # Fake adb: get-state, push, reboot, and shell commands run by sh with
  # /usr/data mapped into $T/v1. Every call is logged.
  cat > "$T/bin/adb" <<FAKE
#!/bin/sh
echo "\$*" >> "$T/adb.log"
case "\$1" in
  get-state) echo device ;;
  push) cp "\$2" "$T/v1\$3" ;;
  reboot) echo reboot >> "$T/rebooted" ;;
  shell) shift
    # Only file commands run (on the fake /usr/data); anything else, such as
    # killall or start-stop-daemon, is only logged.
    case "\$1" in
      mkdir*|test*|cat*|chmod*|sha256sum*|sync) ;;
      *) exit 0 ;;
    esac
    cmd=\$(printf '%s' "\$*" | sed "s#/usr/data#$T/v1/usr/data#g"); sh -c "\$cmd" ;;
esac
FAKE
  chmod +x "$T/bin/adb"
}
wifi() { PATH="$T/bin:$PATH" HOME="$T/home" sh "$TOOLS/v1_wifi.sh" "$@" </dev/null >"$T/out" 2>&1; }
saved() { cat "$T/v1/usr/data/player/wifi.txt" 2>/dev/null; }

setup
V1_WIFI_PASS=hunter2hunter2 wifi -s Home; rc=$?
check saves_ssid_and_password '[ $rc = 0 ] && [ "$(saved)" = "Home=hunter2hunter2" ]'
check no_reboot_without_r '[ ! -f "$T/rebooted" ]'
V1_WIFI_PASS=newpassword1 wifi -s Home -r; rc=$?
check replaces_same_ssid '[ $rc = 0 ] && [ "$(saved)" = "Home=newpassword1" ]'
check r_reboots '[ -f "$T/rebooted" ]'
V1_WIFI_PASS='' wifi -s Cafe
check open_network_kept_beside '[ "$(saved | sort | tr "\n" " ")" = "Cafe= Home=newpassword1 " ]'

# Each refusal on a fresh V1: nothing may be written.
refused() { # name, ssid, password, text expected in the error
  setup
  V1_WIFI_PASS=$3 wifi -s "$2"; rc=$?
  check "$1" '[ $rc = 1 ] && [ -z "$(saved)" ] && grep -q "$4" "$T/out"'
}
refused short_password_refused Home short "8-63"
refused shell_char_refused Home 'pass$word1' "cannot contain"
refused non_ascii_refused Home 'mậtkhẩu123' "plain ASCII"
refused tab_refused Home 'tab	inside1' "plain ASCII"
refused equals_in_ssid_refused 'a=b' hunter2hunter2 "cannot contain '='"

setup
mkdir -p "$T/home/.config/v1"
printf 'Home=hunter2hunter2\n' > "$T/home/.config/v1/wifi.txt"
PATH="$T/bin:$PATH" HOME="$T/home" sh "$TOOLS/v1_wifi_sync.sh" >"$T/out" 2>&1; rc=$?
check sync_copies_file '[ $rc = 0 ] && [ "$(saved)" = "Home=hunter2hunter2" ]'
check sync_no_reboot_under_playback '[ ! -f "$T/rebooted" ] && ! grep -q start-stop-daemon "$T/adb.log" && grep -q "pick the network" "$T/out"'
printf 'Home=hunter2hunter2\nCafe=\n' > "$T/home/.config/v1/wifi.txt"
PATH="$T/bin:$PATH" HOME="$T/home" V1_WIFI_SYNC_REBOOT=1 sh "$TOOLS/v1_wifi_sync.sh" >"$T/out" 2>&1; rc=$?
check sync_reboot_when_asked '[ $rc = 0 ] && [ -f "$T/rebooted" ] && ! grep -q start-stop-daemon "$T/adb.log"'
rm -f "$T/rebooted"
PATH="$T/bin:$PATH" HOME="$T/home" sh "$TOOLS/v1_wifi_sync.sh" >"$T/out" 2>&1; rc=$?
check sync_same_file_does_nothing '[ $rc = 0 ] && [ ! -f "$T/rebooted" ]'

# The dialog's notify() passes the text to osascript as an argument, not as
# AppleScript source (an SSID is what a nearby access point says it is).
setup
cat > "$T/bin/osascript" <<FAKE
#!/bin/sh
for a in "\$@"; do printf '%s\n' "\$a"; done > "$T/osa.args"
FAKE
chmod +x "$T/bin/osascript"
sed -n '/^notify() {/,/^}/p' "$TOOLS/v1_wifi_dialog.sh" > "$T/notify.sh"
evil='"&(do shell script "touch pwned")&"'
PATH="$T/bin:$PATH" sh -c '. "$1"; notify "$2"' sh "$T/notify.sh" "$evil"
check dialog_notify_ssid_is_an_argument '[ "$(tail -n 1 "$T/osa.args")" = "$evil" ] && ! head -n 6 "$T/osa.args" | grep -q pwned'

if [ "$fails" = 0 ]; then echo "all passed"; else echo "$fails failed"; fi
[ "$fails" = 0 ]
