#!/bin/bash
# s2idle test: suspend for $1 s with an RTC alarm, log everything to /root/suspend_test.log
L=/root/suspend_test.log
S=${1:-20}
{
echo "=== $(date '+%F %T') start, uptime $(cut -d' ' -f1 /proc/uptime)"
cat /sys/power/suspend_stats/success /sys/power/suspend_stats/fail 2>/dev/null | tr '\n' ' '; echo
dmesg -c > /dev/null
sync
rtcwake -m mem -s "$S"
echo "rtcwake exit $? at $(date '+%F %T'), uptime $(cut -d' ' -f1 /proc/uptime)"
dmesg | grep -iE "PM:|suspend|resume|freez|wake|error|fail|timeout|mtu3|usb|drm|dsi" | head -150
} >> $L 2>&1
sync
