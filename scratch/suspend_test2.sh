#!/bin/bash
# usage: suspend_test2.sh [seconds] [keepwdt]
# s2idle test through systemd (sleep hooks run): temporarily allows suspend (runtime drop-in in /run),
# sets an RTC alarm $1 s ahead and suspends. Log: /root/suspend_test2.log
L=/root/suspend_test2.log
S=${1:-30}
{
echo "=== $(date '+%F %T') start, uptime $(cut -d' ' -f1 /proc/uptime), success=$(cat /sys/power/suspend_stats/success) fail=$(cat /sys/power/suspend_stats/fail)"
mkdir -p /run/systemd/sleep.conf.d
printf '[Sleep]\nAllowSuspend=yes\n' > /run/systemd/sleep.conf.d/zz-opd-test.conf
# console_suspend must stay Y: with N the PM core forces a VT switch (Xorg then re-enables the panel -> hang)
echo Y > /sys/module/printk/parameters/console_suspend
echo 1 > /sys/power/pm_print_times
echo 1 > /sys/power/pm_debug_messages
if [ "$2" = keepwdt ]; then touch /run/opd-sleep-keep-wdt; else rm -f /run/opd-sleep-keep-wdt; fi
dmesg -C
echo 0 > /sys/class/rtc/rtc0/wakealarm
echo +$S > /sys/class/rtc/rtc0/wakealarm
sync
n0=$(cat /sys/power/suspend_stats/success)$(cat /sys/power/suspend_stats/fail)
systemctl suspend
# systemctl only queues the job: wait for the suspend/resume cycle to finish
i=0
while [ "$(cat /sys/power/suspend_stats/success)$(cat /sys/power/suspend_stats/fail)" = "$n0" ] && [ $i -lt $((S + 60)) ]; do sleep 1; i=$((i + 1)); done
sleep 2
echo "=== $(date '+%F %T') done, success=$(cat /sys/power/suspend_stats/success) fail=$(cat /sys/power/suspend_stats/fail)"
} >> $L 2>&1
