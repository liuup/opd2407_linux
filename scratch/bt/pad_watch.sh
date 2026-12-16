#!/bin/sh
# Wait for a paired pad to page us (press HOME) and immediately connect its profiles (auth + HID channels), because
# the Flydigi APEX 5 brings the ACL up and then waits for the host; Linux would drop the idle link after ~4 s.
M=${1:-98:B6:E9:C6:3F:71}; T=${2:-150}
end=$(( $(date +%s) + T ))
while [ $(date +%s) -lt $end ]; do
	if hcitool con | grep -qi "$M"; then
		echo "pad connected at $(date +%T), connecting profiles"
		bluetoothctl connect $M 2>&1 | sed "s/\x1b\[[0-9;]*m//g" | tail -2
		sleep 4; break
	fi
	sleep 0.2
done
bluetoothctl info $M | grep -E "Paired|Trusted|Connected"
grep -B1 -A5 -iE "Pro Controller|Nintendo|Xbox|Flydigi" /proc/bus/input/devices | grep -E "^N:|^H:"
dmesg | grep -iE "nintendo" | tail -4 | cut -c1-160
