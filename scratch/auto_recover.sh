#!/bin/bash
# Whenever the tablet shows up in Android (adb), boot it back into Linux. Log: logs/auto_recover.log
# Before that, save Android's view of pstore (= the console log of the Linux boot that just died)
# to logs/pstore/<time>/.
cd "$(dirname "$0")/.."
while :; do
  # touch scratch/auto_recover.pause to keep the tablet in Android
  if [ ! -e scratch/auto_recover.pause ] && [ "$(adb get-state 2>/dev/null)" = device ]; then
    echo "$(date +%H:%M:%S) android detected, running boot_linux.sh"
    sleep 20
    d=logs/pstore/$(date +%Y%m%d_%H%M%S); mkdir -p "$d"
    for f in $(adb shell su -c 'ls /sys/fs/pstore/' 2>/dev/null | tr -d '\r'); do
      adb exec-out su -c "cat /sys/fs/pstore/$f" > "$d/$f" 2>/dev/null
    done
    adb shell getprop 2>/dev/null | grep -iE "reason|wdt|rgu|reboot" > "$d/bootreason.txt"
    adb shell su -c 'cat /proc/cmdline; dmesg | grep -iE "rgu|wdt|boot.?reason|reboot" | head -40' > "$d/android_boot.txt" 2>/dev/null
    echo "$(date +%H:%M:%S) pstore saved: $(ls "$d" | tr '\n' ' ')"
    tools/boot_linux.sh >> logs/boot_linux_auto.log 2>&1
    echo "$(date +%H:%M:%S) boot_linux exit $?"
    sleep 60
  fi
  sleep 10
done
