/* A stand-in bluetoothctl and bluealsa-cli, for test_bthp.c and render_ui.c. */
#ifndef BTHP_STUB_H
#define BTHP_STUB_H

#define A "02:00:00:00:00:03"
#define PHONE "02:00:00:00:00:02"

/* Answers as the real one does. Files in $BTHP_TMP steer it: `off` the
 * headphones do not answer, `known` they are paired, `nopair` they refuse. */
static const char stub[] =
"#!/bin/sh\n"
"D=$BTHP_TMP; M=" A "; E=$(printf '\\033')\n"
"p() { printf '%s\\n' \"$E[0;94m[bluetooth]$E[0m# $E[K$*\"; }\n"
"echo 'Agent registered'\n"
"while read -r c m; do\n"
"  echo \"$c $m\" >> $D/said\n"
"  [ -e $D/die ] && exit 1\n"
"  case \"$c $m\" in\n"
"  'power on') p 'Changing power on succeeded'; p '[CHG] Controller 02:00:00:00:00:01 Powered: yes' ;;\n"
"  'power off') p 'Changing power off succeeded'; p '[CHG] Controller 02:00:00:00:00:01 Powered: no' ;;\n"
"  'devices '*) echo 'Device " PHONE " h'; [ -e $D/known ] && echo \"Device $M HOCO BS61\" ;;\n"
"  'info " PHONE "') printf 'Device " PHONE " (public)\\n\\tName: h\\n\\tClass: 0x007a020c\\n\\tIcon: phone\\n\\tPaired: yes\\n\\tUUID: Audio Source              (0000110a-0000-1000-8000-00805f9b34fb)\\n' ;;\n"
"  \"info $M\") [ -e $D/slow ] && sleep 0.3; printf \"Device $M (public)\\n\\tName: HOCO BS61\\n\\tClass: 0x00240418\\n\\tIcon: audio-card\\n\\tPaired: $([ -e $D/known ] && echo yes || echo no)\\n\\tConnected: no\\n\" ;;\n"
"  'scan on') p 'Discovery started'; p \"[NEW] Device $M 02-00-00-00-00-03\" ;;\n"
"  \"pair $M\") echo \"Attempting to pair with $M\"\n"
"    if [ -e $D/nopair ]; then echo 'Failed to pair: org.bluez.Error.AuthenticationFailed'; else\n"
"    p \"[CHG] Device $M Connected: yes\"; printf '[agent] Authorize service 0000110d-0000-1000-8000-00805f9b34fb (yes/no): '\n"
"    read -r a; echo \"answer $a\" >> $D/said\n"
"    echo; p \"[CHG] Device $M Paired: yes\"; echo 'Pairing successful'; : > $D/known; fi ;;\n"
"  \"connect $M\") if [ -e $D/off ]; then echo 'Failed to connect: org.bluez.Error.Failed'; else\n"
"    p \"[CHG] Device $M Connected: yes\"; echo 'Connection successful'; : > $D/linked; fi ;;\n"
"  \"disconnect $M\") rm -f $D/linked; p \"[CHG] Device $M Connected: no\" ;;\n"
"  'lose '*) rm -f $D/linked; p \"[CHG] Device $M Connected: no\" ;;\n"
"  'come '*) : > $D/linked; p \"[CHG] Device $M Connected: yes\" ;;\n"
"  'quit '*) exit 0 ;;\n"
"  esac\n"
"done\n";

static const char cli[] =
"#!/bin/sh\n"
"[ \"$1 $2\" = 'info /org/bluealsa/hci0/dev_02_00_00_00_00_03/a2dpsrc/sink' ] || exit 1\n"
"[ -e $BTHP_TMP/linked ] && [ ! -e $BTHP_TMP/mute ] || exit 1\n"
"printf 'Device: /org/bluez/hci0/dev_02_00_00_00_00_03\\nFormat: S16_LE\\nChannels: 2\\nSampling: 48000 Hz\\nAvailable codecs: SBC AAC\\nSelected codec: AAC\\n'\n";

#endif
