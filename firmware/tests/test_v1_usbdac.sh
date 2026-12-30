#!/bin/sh
# firmware/tools/device/v1-usbdac (the part the player uses) against a fake
# configfs and /sys/class/udc: on, off, and that a failed bind is undone so ADB
# comes back. Says nothing about the V1's kernel; docs/hardware.md does.
#
#   sh firmware/tests/test_v1_usbdac.sh
here=$(cd "$(dirname "$0")" && pwd)
TOOL=$here/../tools/device/v1-usbdac
SH=${SH:-sh}
fails=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1 ($2)"; fails=$((fails + 1)); fi; }
TOP=$(mktemp -d)
trap 'rm -rf "$TOP"' EXIT

fresh() {
  R=$TOP/$1
  G=$R/cfg/adb_demo
  F=$G/functions/uac_sa.a
  L=$G/configs/c.1/uac_sa.a
  mkdir -p "$G/functions/ffs.adb" "$G/configs/c.1" "$G/strings/0x409" "$R/udc/13500000.otg_new"
  echo composite-adb > "$G/strings/0x409/product"
  ln -s "$G/functions/ffs.adb" "$G/configs/c.1/ffs.adb"
  echo 13500000.otg_new > "$G/UDC"
  echo 0x00 > "$G/bDeviceClass"; echo 0x00 > "$G/bDeviceSubClass"; echo 0x00 > "$G/bDeviceProtocol"
  export V1_CONFIGFS="$R/cfg" V1_UDC_CLASS="$R/udc" V1_SLEEP=true V1_USBDAC_STATE="$R/class" \
         V1_GADGET_LOCK="$R/gadget.lock" V1_LOCK_TRIES=2
}
name_is() { [ "$(cat "$G/strings/0x409/product")" = "$1" ]; }
run() { out=$($SH "$TOOL" "$@" --detached 2>&1); rc=$?; [ -n "$DEBUG" ] && echo "$out"; }

# configfs takes a function's attribute files along with it; a plain folder does not.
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

fresh ok
run gadget-on
check "on: exit 0, sound card linked" '[ $rc -eq 0 ] && [ -L "$L" ]'
check "on: ADB kept beside it" '[ -L "$G/configs/c.1/ffs.adb" ] && [ -n "$(cat "$G/UDC")" ]'
check "on: class for two functions" '[ "$(cat "$G/bDeviceClass")" = 0xEF ]'
check "on: the computer sees TempoTec V1" 'name_is "TempoTec V1"'
run gadget-on
check "on twice: already on" '[ $rc -eq 0 ] && echo "$out" | grep -q "already on"'
run gadget-off
check "off: sound card gone, ADB bound" '[ $rc -eq 0 ] && [ ! -e "$L" ] && [ ! -d "$F" ] && [ -n "$(cat "$G/UDC")" ]'
check "off: class as before" '[ "$(cat "$G/bDeviceClass")" = 0x00 ]'
check "off: name as before, nothing left behind" 'name_is composite-adb && [ ! -e "$R/class.name" ]'
run gadget-off
check "off twice: harmless" '[ $rc -eq 0 ]'

fresh half
mkdir "$F"
run gadget-on
check "half-made before: made again, not \"already on\"" '[ $rc -eq 0 ] && [ -L "$L" ]'
rm -f "$L"                              # cut off after the name was written, and on again
run gadget-on
run gadget-off
check "cut off half way, on, off: the old name is back" 'name_is composite-adb'

fresh storage
mkdir "$G/functions/mass_storage.0"
run gadget-on
check "USB storage on: refused, says why" '[ $rc -eq 1 ] && echo "$out" | grep -q "USB storage is on" && [ ! -d "$F" ]'

fresh nobind
rm -f "$G/UDC"; mkdir "$G/UDC"
run gadget-on
check "bind fails: exit 1, undone" '[ $rc -eq 1 ] && [ ! -e "$L" ] && [ ! -d "$F" ] && [ "$(cat "$G/bDeviceClass")" = 0x00 ]'
check "bind fails: name as before" 'name_is composite-adb'

fresh locked
mkdir "$R/gadget.lock"; echo $$ > "$R/gadget.lock/pid"
V1_SLEEP=true run gadget-on
check "lock held: refused, nothing made" '[ $rc -eq 1 ] && [ ! -d "$F" ]'

echo "test_v1_usbdac: $fails failed"
[ "$fails" -eq 0 ]
