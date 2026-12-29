#!/bin/sh
# tools/device/v1-hid against a fake configfs, /sys/class/udc and /dev/hidg0:
# on, off, and that a failed bind or a missing /dev/hidg0 is undone so ADB
# comes back. Says nothing about the V1's kernel (usb_f_hid is not known).
#
#   sh tests/test_v1_hid.sh
here=$(cd "$(dirname "$0")" && pwd)
TOOL=$here/../tools/device/v1-hid
SH=${SH:-sh}
fails=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1 ($2)"; fails=$((fails + 1)); fi; }
TOP=$(mktemp -d)
trap 'rm -rf "$TOP"' EXIT

# A fake machine: ADB's gadget bound to the one UDC. The tick stands in for
# each sleep and plays the kernel: /dev/hidg0 appears once hid.usb0 is linked
# and bound, unless $R/no-hidg exists.
fresh() {
  R=$TOP/$1
  G=$R/cfg/adb_demo
  mkdir -p "$G/functions/ffs.adb" "$G/configs/c.1" "$R/udc/13500000.otg_new" "$R/dev"
  ln -s "$G/functions/ffs.adb" "$G/configs/c.1/ffs.adb"
  echo 13500000.otg_new > "$G/UDC"
  cat > "$R/tick" <<EOS
#!/bin/sh
if [ -e "$G/configs/c.1/hid.usb0" ] && [ -n "\$(cat "$G/UDC" 2>/dev/null)" ] && [ ! -e "$R/no-hidg" ]; then
  : > "$R/dev/hidg0"
fi
[ -e "$G/configs/c.1/hid.usb0" ] || rm -f "$R/dev/hidg0"
EOS
  chmod +x "$R/tick"
  export V1_CONFIGFS="$R/cfg" V1_UDC_CLASS="$R/udc" V1_HIDG="$R/dev/hidg0" \
         V1_HID_LOG="$R/log" V1_SLEEP="$R/tick" V1_GADGET_LOCK="$R/gadget.lock" V1_LOCK_TRIES=2
}
run() { out=$($SH "$TOOL" "$@" --detached 2>&1); rc=$?; [ -n "$DEBUG" ] && echo "$out"; }

# configfs lets rmdir take a function directory with its attribute files in
# it; a plain directory does not, so rmdir under the fake configfs empties it first.
mkdir -p "$TOP/bin"
cat > "$TOP/bin/rmdir" <<'EOS'
#!/bin/sh
for d in "$@"; do
  case "$d" in "$TOP"/*/cfg/*) rm -f "$d"/* 2>/dev/null ;; esac
  command -p rmdir "$d" || exit 1
done
EOS
chmod +x "$TOP/bin/rmdir"
export TOP PATH="$TOP/bin:$PATH"

# The tool tests for a character device; a plain file stands in for it here.
sed 's/\[ -c \$HIDG \]/[ -e $HIDG ]/g' "$TOOL" > "$TOP/v1-hid"
TOOL=$TOP/v1-hid

fresh ok
run on
check "on: exit 0, keyboard ready" '[ $rc -eq 0 ] && echo "$out" | grep -q "on: .*hidg0 ready"'
check "on: boot keyboard set up" '[ "$(cat "$G/functions/hid.usb0/protocol")" = 1 ] && [ "$(cat "$G/functions/hid.usb0/report_length")" = 8 ]'
check "on: ADB kept beside it" '[ -L "$G/configs/c.1/ffs.adb" ] && [ -L "$G/configs/c.1/hid.usb0" ]'
run on
check "on twice: already on" '[ $rc -eq 0 ] && echo "$out" | grep -q "already on"'
run key
check "key: takes the keyboard's place, 64-byte reports" '[ $rc -eq 0 ] && [ "$(cat "$G/functions/hid.usb0/report_length")" = 64 ] && [ "$(cat "$G/functions/hid.usb0/protocol")" = 0 ] && [ -n "$(cat "$G/UDC")" ]'
check "key: says it is one (usage page F1D0)" '[ "$(od -An -tx1 -N3 "$G/functions/hid.usb0/report_desc" | tr -d " \n")" = 06d0f1 ] && [ "$(wc -c < "$G/functions/hid.usb0/report_desc" | tr -d " ")" = 34 ]'
run key
check "key twice: already on" '[ $rc -eq 0 ] && echo "$out" | grep -q "already on"'
run on
check "and back to a keyboard" '[ $rc -eq 0 ] && [ "$(cat "$G/functions/hid.usb0/report_length")" = 8 ]'
run off
check "off: function gone, bound" '[ $rc -eq 0 ] && [ ! -e "$G/configs/c.1/hid.usb0" ] && [ ! -d "$G/functions/hid.usb0" ] && [ -n "$(cat "$G/UDC")" ]'

fresh nohidg
: > "$R/no-hidg"
run on
check "no /dev/hidg0: exit 1, undone" '[ $rc -eq 1 ] && echo "$out" | grep -q "undoing" && [ ! -e "$G/configs/c.1/hid.usb0" ] && [ ! -d "$G/functions/hid.usb0" ]'
check "no /dev/hidg0: ADB bound again" '[ "$(cat "$G/UDC")" = 13500000.otg_new ] && [ -L "$G/configs/c.1/ffs.adb" ]'

fresh nobind
rm -f "$G/UDC"; mkdir "$G/UDC"
run on
check "bind fails: exit 1, function taken out" '[ $rc -eq 1 ] && echo "$out" | grep -q "did not bind" && [ ! -e "$G/configs/c.1/hid.usb0" ]'

fresh noudc
rmdir "$R/udc/13500000.otg_new"
run on
check "no UDC: exit 1, function taken out" '[ $rc -eq 1 ] && [ ! -e "$G/configs/c.1/hid.usb0" ]'

# one change to the gadget at a time
fresh locked
mkdir "$R/gadget.lock"; echo $$ > "$R/gadget.lock/pid"     # held by a live process (this test)
run on
check "lock held: refused, nothing made" '[ $rc -eq 1 ] && echo "$out" | grep -q "another USB mode change" && [ ! -d "$G/functions/hid.usb0" ]'
echo 999999 > "$R/gadget.lock/pid"                          # its owner died
run on
check "stale lock: taken over, on works" '[ $rc -eq 0 ] && [ -L "$G/configs/c.1/hid.usb0" ]'
check "lock released after" '[ ! -e "$R/gadget.lock" ]'

echo "test_v1_hid: $fails failed"
[ "$fails" -eq 0 ]
