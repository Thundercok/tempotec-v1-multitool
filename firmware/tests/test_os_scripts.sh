#!/bin/sh
# Tests for the start-up scripts of our own OS image (firmware/os/rootfs), run
# on the host in a fake root: fake insmod scripts, fake ubiattach, fake mount.
#
#   sh firmware/tests/test_os_scripts.sh
#
# SH picks the shell the scripts run in (SH="busybox ash" in a Linux container
# is the closest to the V1).
here=$(cd "$(dirname "$0")" && pwd)
OS=$here/../os/rootfs
SH=${SH:-sh}
fails=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1 ($2)"; fails=$((fails + 1)); fi; }
order() { # $1 before $2 in the call log
  a=$(grep -n -- "$1" "$T/calls" | head -n 1 | cut -d: -f1)
  b=$(grep -n -- "$2" "$T/calls" | head -n 1 | cut -d: -f1)
  [ -n "$a" ] && [ -n "$b" ] && [ "$a" -lt "$b" ]
}

# Wait up to 5 s until the call log has $2 (default 1) lines matching $1.
seen() {
  k=0
  while [ "$(grep -c -- "$1" "$T/calls")" -lt "${2:-1}" ]; do
    [ $k -ge 100 ] && return 1
    sleep 0.05; k=$((k + 1))
  done
}

# One script stands in for every command: it logs its name and arguments, then
# reads $T/do/<name> if a test put something there. One shared file, because
# macOS takes long over the first run of each new executable.
F=$(mktemp -d)       # holds every case, too
trap 'rm -rf "$F"' EXIT
cat > "$F/fake" <<'EOS'
#!/bin/sh
n=${0##*/}
echo "$n${*:+ $*}" >> "$T/calls"
if [ -e "$T/do/$n" ]; then . "$T/do/$n"; fi
EOS
chmod +x "$F/fake"
fake() { ln -sf "$F/fake" "$T/bin/$1"; echo "${2:-:}" > "$T/do/$1"; }   # $2: shell to run
script() { ln -sf "$F/fake" "$T/$1"; echo "${2:-:}" > "$T/do/${1##*/}"; }

sel() { printf '%-256s' "$1" > "$T/selector"; }
setup() {
  T=$(mktemp -d "$F/XXXXXX")
  export T
  mkdir -p "$T/do" "$T/bin" "$T/etc/init.d" "$T/usr/bin" "$T/usr/sbin" "$T/usr/libexec/v1os" "$T/sbin" \
    "$T/module_driver" "$T/run" "$T/tmp" "$T/dev" "$T/proc" "$T/usr/data" "$T/sys/class/net" \
    "$T/sys/class/backlight/backlight_pwm0" "$T/sys/kernel/config" "$T/sys/class/udc/x.otg"
  : > "$T/calls"
  for f in etc/init.d usr/bin usr/libexec/v1os; do ln -s "$OS/$f"/* "$T/$f/"; done
  # The image carries v1-sync; the OS tests only need to see that rcS starts it.
  rm -f "$T/usr/bin/v1-sync"
  printf '%s\n' '#!/bin/sh' 'echo "v1-sync${*:+ $*}" >> "$T/calls"' > "$T/usr/bin/v1-sync"
  chmod +x "$T/usr/bin/v1-sync"
  echo 'export TEST_PROFILE=1' > "$T/etc/profile"
  echo "9.99 1.0" > "$T/proc/uptime"
  printf '%s\n' 'mtd2: 02d00000 00020000 "rootfs"' 'mtd5: 00080000 00020000 "ota"' \
    'mtd6: 02d00000 00020000 "userdata"' > "$T/proc/mtd"
  touch "$T/dev/mtd5"
  sel "ota:kernel"                              # as the recovery system leaves it
  touch "$T/dev/fb0" "$T/dev/mtd6" "$T/dev/ubi_ctrl" "$T/calls"
  for m in $(sed -n 's/^MODULES="\(.*\)"$/\1/p' "$OS/etc/init.d/rcS") cywdhd; do
    echo "echo insmod $m >> $T/calls" > "$T/module_driver/$m.sh"
  done
  # Loading the Wi-Fi driver makes wlan0.
  echo "mkdir -p $T/sys/class/net/wlan0" >> "$T/module_driver/cywdhd.sh"
  for c in start-stop-daemon cmd_jpeg_display ifconfig ip killall sync umount \
           ubimkvol ubiformat reboot chown; do fake $c; done
  fake nanddump 'cat "$T/selector"'
  fake flash_erase ': > "$T/selector"'
  fake nandwrite 'cat > "$T/selector"'
  fake flock
  fake setsid 'exec "$@"'
  fake pidof 'exit 1'
  fake ubiattach "touch $T/dev/ubi1_0"
  fake mount
  script etc/init.d/S43wifi_bcm_init_config
  script etc/init.d/S30dbus
  script usr/bin/bt_init 'touch "$T/tmp/bt_init_ok"'
  script sbin/adbserver.sh
  script usr/sbin/wpa_supplicant
  script usr/bin/bluetoothctl 'cat >> "$T/btctl_stdin"'
  export V1_ROOT=$T V1_WAIT=5
  PATH=$T/bin:$SAVED_PATH; export PATH
}
SAVED_PATH=$PATH
run() { $SH "$T$1" $2 $3 $4 < "${IN:-/dev/null}" > "$T/out" 2>&1; }

# ---- syntax ----
for f in "$OS"/etc/init.d/* "$OS"/usr/bin/* "$OS"/usr/libexec/v1os/*; do
  check "syntax_${f##*/}" "$SH -n '$f'"
done

# ---- v1-data: never erases, falls back to RAM ----
setup; run /usr/bin/v1-data mount
check data_mounts_userdata 'grep -q "^ubiattach -m 6 -d 1" $T/calls && grep -q "^mount .*-t ubifs.*ubi1_0" $T/calls'
check data_no_tmpfs_when_ok '! grep -q "tmpfs" $T/calls'

setup; fake ubiattach 'exit 1'; run /usr/bin/v1-data mount
check data_attach_failure_uses_ram 'grep -q "^mount -t tmpfs" $T/calls && [ -e $T/run/v1-data-failed ]'
check data_attach_failure_never_erases '! grep -qE "^(flash_erase|ubimkvol|ubiformat)" $T/calls'

setup; fake mount 'case "$*" in *ubifs*) exit 1;; esac'; run /usr/bin/v1-data mount
check data_mount_failure_tries_read_only 'grep -q "^mount -t ubifs -o ro" $T/calls'
check data_mount_failure_uses_ram 'grep -q "^mount -t tmpfs" $T/calls'
check data_mount_failure_never_erases '! grep -qE "^(flash_erase|ubimkvol|ubiformat)" $T/calls'

setup; fake ubiattach; run /usr/bin/v1-data mount
check data_missing_volume_uses_ram 'grep -q "^mount -t tmpfs" $T/calls && ! grep -q "^ubimkvol" $T/calls'

check only_guard_writes_flash '[ "$(grep -lE "^[^#]*(flash_erase|nandwrite|ubimkvol|ubiformat|mtd_debug|bootmode)" -r "$OS")" = "$OS/usr/bin/v1-guard" ]'

# ---- v1-guard: the boot selector ----
is_sel() { case "$(cat "$T/selector")" in "$1 "*) true ;; *) false ;; esac; }
writes() { grep -cE "^(flash_erase|nandwrite)" "$T/calls"; }
alive() { fake pidof 'echo 77'; mkdir -p "$T/sys/kernel/config/usb_gadget/adb_demo"; echo x.otg > "$T/sys/kernel/config/usb_gadget/adb_demo/UDC"; }
export V1_PROVE=0.2

setup; run /usr/bin/v1-guard arm
check guard_new_image_arms 'is_sel "ota:kernel2 armed"'
check guard_writes_first_block_of_ota_only 'grep -qx "flash_erase $T/dev/mtd5 0 1" $T/calls && grep -qx "nandwrite -s 0 -p $T/dev/mtd5 -" $T/calls && [ "$(writes)" = 2 ]'
alive; run /usr/bin/v1-guard confirm
check guard_running_system_is_proven 'is_sel "ota:kernel proven"'
: > "$T/calls"; run /usr/bin/v1-guard arm; run /usr/bin/v1-guard confirm; run /usr/bin/v1-guard cancel
check guard_proven_image_writes_nothing '[ "$(writes)" = 0 ] && is_sel "ota:kernel proven"'

setup; sel "ota:kernel2 armed"; alive; rm "$T/sys/kernel/config/usb_gadget/adb_demo/UDC"
run /usr/bin/v1-guard confirm & w=$!; sleep 1
check guard_no_adb_stays_armed 'is_sel "ota:kernel2 armed"'
touch "$T/run/v1-stopping"; wait $w
check guard_shutdown_ends_the_wait 'is_sel "ota:kernel2 armed"'
setup; sel "ota:kernel2 armed"; alive; fake pidof 'case "$1" in player) date +%s%N; echo $$ ;; *) echo 5 ;; esac'
run /usr/bin/v1-guard confirm & w=$!; sleep 1
check guard_restarting_player_stays_armed 'is_sel "ota:kernel2 armed"'
touch "$T/run/v1-stopping"; wait $w

setup; sel "ota:kernel2 armed"; alive; run /usr/bin/v1-guard cancel
check guard_clean_power_off_disarms 'is_sel "ota:kernel"'
setup; sel "ota:kernel2 armed"; run /usr/bin/v1-guard cancel
check guard_dead_player_keeps_the_way_back 'is_sel "ota:kernel2 armed" && [ "$(writes)" = 0 ]'
setup; sel "ota:kernel2"; alive; run /usr/bin/v1-guard cancel; run /usr/bin/v1-guard confirm
check guard_wanted_recovery_is_kept 'is_sel "ota:kernel2" && [ "$(writes)" = 0 ]'
setup; sed -i.bak '/"ota"/d' "$T/proc/mtd"; run /usr/bin/v1-guard arm; r1=$?
check guard_no_ota_partition_writes_nothing '[ $r1 != 0 ] && [ "$(writes)" = 0 ]'
setup; echo 'mtd7: 00080000 00020000 "ota"' >> "$T/proc/mtd"; run /usr/bin/v1-guard arm
check guard_two_ota_partitions_writes_nothing '[ "$(writes)" = 0 ]'

# ---- v1-adb ----
setup; run /usr/bin/v1-adb start
G=$T/sys/kernel/config/usb_gadget/adb_demo
check adb_ids '[ "$(cat $G/idVendor $G/idProduct | tr "\n" " ")" = "0x18d1 0xd002 " ]'
check adb_product_probe_looks_for '[ "$(cat $G/strings/0x409/product)" = composite-adb ]'
check adb_serial_fixed '[ "$(cat $G/strings/0x409/serialnumber)" = ingenic_2233 ]'
check adb_function_linked '[ -L $G/configs/c.1/ffs.adb ]'
check adb_server_started 'seen "^adbserver.sh 440"'
run /usr/bin/v1-adb start; sleep 0.2
check adb_second_start_does_nothing '[ "$(grep -c "^adbserver" $T/calls)" = 1 ]'

# ---- v1-radio and the two shims ----
setup; run /usr/bin/v1-radio load; r1=$?; run /usr/bin/v1-radio load
check radio_load_once '[ $r1 = 0 ] && [ "$(grep -c "insmod cywdhd" $T/calls)" = 1 ] && [ "$(grep -c "^S43wifi_bcm_init_config start" $T/calls)" = 1 ]'
check radio_load_leaves_bluetooth_alone '! grep -qE "bt_init|S30dbus" $T/calls'

setup; echo : > "$T/module_driver/cywdhd.sh"; run /usr/bin/v1-radio load
check radio_load_reports_failure '[ $? != 0 ]'

setup; run /usr/libexec/v1os/wpa_supplicant -B -i wlan0
check wifi_shim_loads_then_runs 'order "insmod cywdhd" "^ip link set wlan0 up" && order "^ip link" "^wpa_supplicant -B -i wlan0"'

setup; echo "power on" > "$T/in"; IN=$T/in run /usr/libexec/v1os/bluetoothctl; IN=; seen "^bt_init"
check bt_shim_starts_radio_once 'order "insmod cywdhd" "^S30dbus start" && [ "$(grep -c "^bt_init" $T/calls)" = 1 ]'
check bt_shim_keeps_stdin 'grep -q "power on" $T/btctl_stdin'
run /usr/libexec/v1os/bluetoothctl show
check bt_shim_second_use_is_plain '[ "$(grep -c "^bt_init" $T/calls)" = 1 ] && grep -q "^bluetoothctl show" $T/calls'

setup; script usr/bin/bt_init 'sleep 1; touch "$T/tmp/bt_init_ok"'
s=$(date +%s); run /usr/libexec/v1os/bluetoothctl show; e=$(date +%s)
check bt_shim_one_shot_waits_until_ready '[ -e $T/tmp/bt_init_ok ] && [ $((e - s)) -le 5 ]'

setup; script usr/bin/bt_init 'exit 1'
run /usr/bin/v1-radio bt; seen "^bt_init"; sleep 0.3; run /usr/bin/v1-radio bt
check bt_failed_start_is_tried_again 'seen "^bt_init" 2'

# ---- v1-ui: which player ----
launcher() { # fake launcher: records PL_BIN, logs the exit code $1
  rm -f "$T/usr/bin/hiby_player.sh"
  cat > "$T/usr/bin/hiby_player.sh" <<EOS
echo "ui \$PL_BIN" >> $T/calls
echo "\$PATH" > $T/ui_path
echo "v1-player-launcher: player exited with $1; the V1 stays up" >> $T/tmp/v1-player-launcher.log
EOS
}
player() { mkdir -p "$T/usr/data/player/bin"; echo x > "$T/usr/data/player/bin/player"; chmod +x "$T/usr/data/player/bin/player"; }
spare() { echo x > "$T/usr/bin/v1-player"; chmod +x "$T/usr/bin/v1-player"; }
uis() { grep "^ui" "$T/calls" | sed "s#$T##" | tr '\n' ' '; }

setup; launcher 0; player; spare; run /usr/bin/v1-ui
check ui_runs_installed_player '[ "$(uis)" = "ui /usr/data/player/bin/player " ]'
check ui_puts_shims_first 'case "$(cat $T/ui_path)" in "$T/usr/libexec/v1os:"*) true;; *) false;; esac'
setup; launcher 0; spare; run /usr/bin/v1-ui
check ui_missing_player_runs_spare '[ "$(uis)" = "ui /usr/bin/v1-player " ]'
setup; launcher 139; player; spare; run /usr/bin/v1-ui
check ui_crash_runs_spare_once '[ "$(uis)" = "ui /usr/data/player/bin/player ui /usr/bin/v1-player " ]'
setup; launcher 143; player; spare; run /usr/bin/v1-ui
check ui_killed_player_stays_down '[ "$(uis)" = "ui /usr/data/player/bin/player " ]'
setup; launcher 139; player; spare; touch "$T/run/v1-stopping"; run /usr/bin/v1-ui
check ui_no_spare_at_shutdown '[ "$(uis)" = "ui /usr/data/player/bin/player " ]'

# ---- rcS ----
setup; launcher 0; player
s=$(date +%s); run /etc/init.d/rcS; e=$(date +%s); seen "^ui "; seen "^adbserver"
check rcs_guard_before_everything 'order "^nandwrite" "^start-stop-daemon.*mdev"'
check rcs_returns '[ $((e - s)) -le 5 ]'
check rcs_order 'order "^start-stop-daemon.*mdev" "insmod utils" && order "insmod x1600_tempotec_v1_sound_card" "^ui " && order "^ubiattach" "^ui "'
check rcs_adb_up 'grep -q "^adbserver.sh 440" $T/calls'
check rcs_no_radio_before_player 'order "^ui " "insmod cywdhd" || ! grep -q cywdhd $T/calls'
seen "^v1-sync loop"
check rcs_sync_after_radio 'order "insmod cywdhd" "^v1-sync loop"'
check rcs_no_bluetooth '! grep -qE "bt_init|S30dbus" $T/calls'
check rcs_backlight '[ "$(cat $T/sys/class/backlight/backlight_pwm0/brightness)" = 60 ]'
check rcs_log_has_times 'grep -q "^9.99 player" $T/run/v1-boot.log'

setup; launcher 0; player; fake ubiattach 'exit 1'; run /etc/init.d/rcS
check rcs_bad_userdata_still_has_adb 'seen "^adbserver.sh 440" && seen "^ui "'

setup; launcher 0; player; fake cmd_jpeg_display 'sleep 30'
s=$(date +%s); run /etc/init.d/rcS; e=$(date +%s); seen "^ui "; seen "^adbserver"
check rcs_stuck_splash_does_not_hold_player '[ $((e - s)) -le 6 ] && seen "^ui "'

setup; launcher 0; player; echo "sleep 4" > "$T/module_driver/soc_i2c.sh"
V1_LATE=1; export V1_LATE; run /etc/init.d/rcS & w=$!
check rcs_hung_driver_still_gets_adb 'seen "^adbserver.sh 440" && ! grep -q "^ui " $T/calls'
wait $w; unset V1_LATE

# ---- the picture at start-up: v1-boot, really built and run ----
if command -v cc > /dev/null 2>&1; then
  cc -O1 -Wall -Wextra -Werror -o "$F/v1-boot" "$here/../os/v1-boot.c" || exit 1
  px() { od -An -tx1 -j $((($2 * 240 + $1) * 2)) -N 2 "$T/dev/fb0" | tr -d ' '; }
  boot() { rm -f "$T/bin/v1-boot"; cp "$F/v1-boot" "$T/usr/bin/v1-boot"; launcher 0; player; cp "$OS/etc/v1-boot.raw" "$T/etc/"; }
  # a picture of one colour, with the colour of the line behind it
  saved() { mkdir -p "$T/usr/data/player"; { head -c 153600 /dev/zero | tr '\0' '\125'; printf '\252\273'; } > "$T/usr/data/player/boot.raw"; }

  setup; boot; saved; run /etc/init.d/rcS; seen "^ui "
  check boot_shows_the_saved_home '[ "$(px 10 10)" = 5555 ] && [ "$(px 239 319)" = 5555 ]'
  check boot_line_is_full_when_the_player_starts '[ "$(px 0 294)" = aabb ] && [ "$(px 239 295)" = aabb ] && [ "$(px 0 296)" = 5555 ]'
  check boot_tells_the_player '[ -e $T/run/v1-picture ]'
  check boot_no_logo '! grep -q cmd_jpeg_display $T/calls'
  check boot_backlight '[ "$(cat $T/sys/class/backlight/backlight_pwm0/brightness)" = 60 ]'

  setup; boot; run /etc/init.d/rcS; seen "^ui "
  check boot_first_start_shows_the_empty_home '[ "$(px 1 40)" = "$(od -An -tx1 -j $(((40 * 240 + 1) * 2)) -N 2 "$OS/etc/v1-boot.raw" | tr -d " ")" ] && [ -e $T/run/v1-picture ]'

  setup; boot; saved; head -c 1000 "$T/usr/data/player/boot.raw" > "$T/short"; mv "$T/short" "$T/usr/data/player/boot.raw"
  run /etc/init.d/rcS; seen "^ui "
  check boot_broken_picture_is_not_shown '[ "$(px 10 10)" != 5555 ] && [ -e $T/run/v1-picture ]'

  setup; boot; saved; mv "$T/usr/data/player/boot.raw" "$T/late"
  fake ubiattach 'sleep 2; mv "$T/late" "$T/usr/data/player/boot.raw"; touch "$T/dev/ubi1_0"'; s=$(date +%s); run /etc/init.d/rcS; e=$(date +%s); seen "^ui "
  check boot_slow_userdata_is_not_waited_for '[ "$(px 10 10)" != 5555 ] && [ $((e - s)) -le 6 ]'

  setup; boot; saved; mkdir -p "$T/half"; echo "3 10" > "$T/run/v1-step"; touch "$T/run/v1-data-done"
  V1_ROOT=$T "$F/v1-boot" /usr/data/player/boot.raw /etc/v1-boot.raw & w=$!
  k=0; while [ "$(px 0 294)" != aabb ] && [ $k -lt 100 ]; do sleep 0.05; k=$((k + 1)); done; sleep 0.1
  check boot_line_grows '[ "$(px 71 294)" = aabb ] && [ "$(px 72 294)" = 5555 ]'
  echo "10 10" > "$T/run/v1-step"; wait $w
  check boot_ends_with_the_last_step '[ $? = 0 ] && [ "$(px 239 294)" = aabb ]'
else
  echo "SKIP v1-boot: no C compiler"
fi

# ---- rcK ----
setup; run /etc/init.d/rcK
check rck_order 'order "^killall.*player" "^umount .*sd_0" && order "^umount .*sd_0" "^umount .*usr/data$"'
check rck_guard_before_player_stops 'order "^nanddump" "^killall.*player"'
check rck_marks_stopping '[ -e $T/run/v1-stopping ]'
check rck_bluetooth_not_touched_if_never_used '! grep -q "bluetoothd" $T/calls'
check rck_stops_a_music_sync_before_the_card 'order "^killall -TERM v1-sync" "^umount .*sd_0"'

setup; echo 'case "$*" in *sd_0) exit 1 ;; esac' > "$T/do/umount"; run /etc/init.d/rcK
check rck_busy_card_goes_read_only 'grep -q "^mount -o remount,ro .*sd_0" $T/calls'

PATH=$SAVED_PATH
[ "$fails" = 0 ] && echo "all passed" || { echo "$fails failed"; exit 1; }
