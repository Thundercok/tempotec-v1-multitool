#!/bin/sh
# Runs ON THE V1, detached. Temporary USB DAC test: add uac_sa to ADB's gadget,
# watch /dev/uac_sa for WINDOW seconds, then remove it and give ADB back.
G=/sys/kernel/config/usb_gadget/adb_demo
F=$G/functions/uac_sa.a
L=/tmp/uac-spike.log
WINDOW=${1:-90}
exec >$L 2>&1
log() { echo "[$(cut -d' ' -f1 /proc/uptime)] $*"; }

rebind() {
  udc=$(ls /sys/class/udc/)
  echo "" > $G/UDC 2>/dev/null
  for i in 1 2 3 4 5; do sleep 1; [ -n "$(cat $G/UDC)" ] && return 0; done
  echo $udc > $G/UDC
}

OLD_CLASS="$(cat $G/bDeviceClass) $(cat $G/bDeviceSubClass) $(cat $G/bDeviceProtocol)"
log "start, old class $OLD_CLASS"
mkdir $F || { log "mkdir uac_sa.a failed"; exit 1; }
log "function attrs:"; for a in $F/*; do echo "  $(basename $a)=$(cat $a 2>&1)"; done
echo 0x03  > $F/c_chmask
echo 2     > $F/c_ssize
echo 48000 > $F/c_srate
# Composite with an audio function: IAD device class, as the stock script does.
echo 0xEF > $G/bDeviceClass; echo 0x02 > $G/bDeviceSubClass; echo 0x01 > $G/bDeviceProtocol
ln -s $F $G/configs/c.1/
rebind
log "bound UDC=$(cat $G/UDC) state=$(cat /sys/class/udc/*/state)"
ls -l /dev/uac_sa /dev/hidg* 2>&1
grep -i uac /proc/devices
dmesg | tail -15

# Reader: does data arrive without any ioctl?
( n=0; while [ $n -lt $WINDOW ]; do
    dd if=/dev/uac_sa of=/tmp/uac-cap.raw bs=4096 count=256 2>/tmp/uac-dd.err
    err=$(tr '\n' ' ' </tmp/uac-dd.err)
    [ -s /tmp/uac-cap.raw ] && { log "dd got data after ${n}s: $err"; break; }
    [ $n -eq 0 ] && { log "dd first try: $err"; dmesg | tail -3; }
    sleep 1; n=$((n+1))
  done; log "reader loop ended n=$n last: $err" ) &
RD=$!

t=0
while [ $t -lt $WINDOW ]; do
  sleep 5; t=$((t+5))
  log "t=$t state=$(cat /sys/class/udc/*/state) cap=$(wc -c </tmp/uac-cap.raw 2>/dev/null)"
done

log "revert"
kill $RD 2>/dev/null; killall dd 2>/dev/null
rm -f $G/configs/c.1/uac_sa.a
rmdir $F
set -- $OLD_CLASS
echo $1 > $G/bDeviceClass; echo $2 > $G/bDeviceSubClass; echo $3 > $G/bDeviceProtocol
rebind
log "reverted UDC=$(cat $G/UDC)"
dmesg | tail -10
[ -s /tmp/uac-cap.raw ] && { log "first bytes:"; hexdump -C /tmp/uac-cap.raw | head -8; }
log "done"
