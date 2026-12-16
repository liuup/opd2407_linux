#!/bin/sh
# Flydigi APEX 5, Xbox (PC) Bluetooth mode ("Xbox Wireless Controller", classic BT, 045e:02e0).
# The pad must open the HID L2CAP channels itself (a host-initiated HID connection makes it open a second set with a
# clashing source CID -> refused), and it does so only while the link from pairing is still up; the host normally
# drops an idle pairing link after ~2 s. So: pair (bond) + trust, then hold the ACL with l2ping and let the pad connect.
M=${1:-98:B6:E7:C6:3F:71}
echo Y > /sys/module/bluetooth/parameters/disable_ertm
pkill -x btmon; btmon -w /root/xbox4.btsnoop >/dev/null 2>&1 & BM=$!
bluetoothctl remove $M >/dev/null 2>&1
bluetoothctl --timeout 150 scan on >/dev/null 2>&1 & SC=$!
i=0; while [ $i -lt 150 ]; do bluetoothctl devices | grep -q "$M" && break; sleep 1; i=$((i+1)); done
echo "found after ${i}s"
kill $SC 2>/dev/null; bluetoothctl scan off >/dev/null 2>&1
bluetoothctl trust $M
l2ping -c 90 -d 1 $M > /root/l2ping.txt 2>&1 & LP=$!   # opens the ACL; pairing runs on top of it
sleep 1
bluetoothctl pair $M
for n in $(seq 60); do sleep 2; grep -qiE "xbox|flydigi" /proc/bus/input/devices && { echo "input device after $((n*2))s"; break; }; done
kill $LP 2>/dev/null
bluetoothctl info $M | grep -E "Paired|Bonded|Trusted|Connected"
grep -B1 -A5 -iE "xbox|flydigi" /proc/bus/input/devices | grep -E "^N:|^H:"
tail -2 /root/l2ping.txt
sleep 2; kill $BM
