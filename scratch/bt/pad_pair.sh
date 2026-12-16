#!/bin/sh
# Flydigi APEX 5 (Xbox mode 98:B6:E7:.., Switch mode "Pro Controller" 98:B6:E9:..): the pad only stores the bond if the HID channels come up
# on the same connection right after pairing, so pair and connect back to back while the pairing link is still up.
M=${1:-98:B6:E9:C6:3F:71}
pkill -x btmon; btmon -w /root/pad_pair.btsnoop >/dev/null 2>&1 & BM=$!
bluetoothctl remove $M >/dev/null 2>&1
bluetoothctl --timeout 150 scan on >/dev/null 2>&1 & SC=$!
i=0; while [ $i -lt 150 ]; do bluetoothctl devices | grep -q "$M" && break; sleep 1; i=$((i+1)); done
echo "found after ${i}s"
kill $SC 2>/dev/null; bluetoothctl scan off >/dev/null 2>&1
bluetoothctl trust $M >/dev/null
bluetoothctl pair $M 2>&1 | grep -E "successful|Failed"
bluetoothctl connect $M 2>&1 | grep -E "successful|Failed"
for n in $(seq 10); do sleep 1; grep -qiE "Pro Controller|Nintendo|Xbox" /proc/bus/input/devices && break; done
bluetoothctl info $M | grep -E "Paired|Bonded|Connected"
grep -B1 -A5 -iE "Pro Controller|Nintendo|Xbox" /proc/bus/input/devices | grep -E "^N:|^H:"
dmesg | grep -iE "nintendo" | tail -4 | cut -c1-160
sleep 2; kill $BM
