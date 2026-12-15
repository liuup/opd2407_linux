#!/bin/bash
# Flash a boot image to slot B (keeping stock AVB footer), boot B once, auto-fallback to A, then fetch pstore log.
# usage: tools/test_boot_b.sh out_boot/boot_b_linux_vN.img
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"; IMG="$1"; TS=$(date +%m%d_%H%M%S)
python3 "$P/tools/splice_avb.py" "$P/backup_slot_b/boot_b.bak.img" "$IMG" "$P/out_boot/_flash_boot_b.img"
adb shell "su -c 'dd if=/dev/block/by-name/misc 2>/dev/null'" > "$P/backup_misc/misc.pre_$TS.img"
python3 - "$P" "$TS" <<'PY'
import sys; P,TS=sys.argv[1:3]
d=bytearray(open(f'{P}/backup_misc/misc.pre_{TS}.img','rb').read())
d[0x800:0x820]=open(f'{P}/backup_misc/bc_new.bin','rb').read()   # A prio14/succ, B prio15/1 try
open(f'{P}/out_boot/_flash_misc.img','wb').write(d)
PY
adb reboot bootloader
until fastboot devices | grep -q .; do sleep 2; done
fastboot flash boot_b "$P/out_boot/_flash_boot_b.img"
fastboot flash misc "$P/out_boot/_flash_misc.img"
fastboot reboot
echo "waiting for slot B run + fallback to A..."; sleep 20; adb wait-for-device
until [ "$(adb shell getprop sys.boot_completed | tr -d '\r')" = 1 ]; do sleep 2; done
mkdir -p "$P/logs"; adb shell 'su -c "cat /sys/fs/pstore/console-ramoops-0"' > "$P/logs/console_$TS.txt" || true
echo "slot: $(adb shell getprop ro.boot.slot_suffix)  log: logs/console_$TS.txt"
grep -m1 "Linux version" "$P/logs/console_$TS.txt" || echo "no kernel log captured"
