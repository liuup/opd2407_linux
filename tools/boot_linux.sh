#!/bin/bash
# Boot the tablet from Android into native Linux (Debian over NBD) on slot B, once.
#
#   tools/boot_linux.sh                 # misc only: give slot B one more boot attempt
#   tools/boot_linux.sh --boot IMG      # also flash a new kernel image to boot_b first
#                                       # (raw mkboot output or an already spliced 64 MiB image)
#
# Slot A (Android) and userdata are never written. Slot B gets priority 15 / 1 try / not
# successful, so any reboot or failure falls back to Android automatically.
# Requires: tablet in Android with adb + Magisk root, Mac services (tools/install_services.sh).
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
BOOT_IMG=""
while [ $# -gt 0 ]; do
  case "$1" in
    --boot) BOOT_IMG="$2"; shift 2 ;;
    -h|--help) sed -n '2,12p' "$0"; exit 0 ;;
    *) echo "unknown argument: $1" >&2; exit 2 ;;
  esac
done

say() { printf '\033[1m==> %s\033[0m\n' "$*"; }
fail() { printf '\033[31mERROR: %s\033[0m\n' "$*" >&2; exit 1; }
wait_for() {  # wait_for SECONDS DESCRIPTION COMMAND...
  local t=$1 d=$2; shift 2
  for _ in $(seq 1 "$t"); do "$@" >/dev/null 2>&1 && return 0; sleep 1; done
  fail "timed out after ${t}s waiting for $d"
}

TS=$(date +%Y%m%d_%H%M%S)
VBMETA_OFF=17272832

# 0. Mac-side services
if ! lsof -nP -iTCP:10809 -sTCP:LISTEN >/dev/null 2>&1; then
  say "NBD server not running, installing launchd services"
  "$P/tools/install_services.sh" install
fi
lsof -nP -iTCP:10809 -sTCP:LISTEN >/dev/null 2>&1 || fail "NBD server is not listening on 10809"

# 1. optional kernel image -> spliced boot_b image
if [ -n "$BOOT_IMG" ]; then
  [ -f "$BOOT_IMG" ] || fail "no such file: $BOOT_IMG"
  sz=$(stat -f %z "$BOOT_IMG")
  if [ "$sz" -eq 67108864 ]; then
    FLASH_BOOT="$BOOT_IMG"
  else
    [ "$sz" -le $VBMETA_OFF ] || fail "boot image is $sz bytes, limit $VBMETA_OFF (stock vbmeta offset)"
    FLASH_BOOT="$P/out_boot/_flash_boot_b.img"
    python3 "$P/tools/splice_avb.py" "$P/backup_slot_b/boot_b.bak.img" "$BOOT_IMG" "$FLASH_BOOT" | tail -1
  fi
fi

# 2. read misc from Android (root) and patch the A/B control block
adb get-state 2>/dev/null | grep -q device || fail "tablet not in Android with adb (adb devices)"
SU=""
for c in su /debug_ramdisk/su; do
  if adb shell "$c -c id" 2>/dev/null | grep -q 'uid=0'; then SU=$c; break; fi
done
[ -n "$SU" ] || fail "no root shell over adb (check Magisk: Superuser > Shell)"
say "slot $(adb shell getprop ro.boot.slot_suffix | tr -d '\r'), root via $SU"

MISC_BAK="$P/backup_misc/misc.pre_$TS.img"
adb exec-out "$SU -c 'dd if=/dev/block/by-name/misc bs=4096 2>/dev/null'" > "$MISC_BAK"
[ "$(stat -f %z "$MISC_BAK")" -eq 524288 ] || fail "misc dump has unexpected size ($MISC_BAK)"
python3 - "$MISC_BAK" "$P/backup_misc/bc_new.bin" "$P/out_boot/_flash_misc.img" <<'PY'
import sys
d = bytearray(open(sys.argv[1], 'rb').read())
d[0x800:0x820] = open(sys.argv[2], 'rb').read()
open(sys.argv[3], 'wb').write(d)
PY
python3 "$P/tools/abctl.py" "$P/out_boot/_flash_misc.img" | grep -q "slot b: priority=15 tries=1" \
  || fail "patched misc does not look right"
say "misc backed up to ${MISC_BAK#$P/}, slot B armed for one boot"

# 3. fastboot: flash misc (+ boot_b)
adb reboot bootloader
wait_for 90 "fastboot" sh -c 'fastboot devices | grep -q .'
if [ -n "$BOOT_IMG" ]; then
  say "flashing boot_b"
  fastboot flash boot_b "$FLASH_BOOT"
fi
say "flashing misc"
fastboot flash misc "$P/out_boot/_flash_misc.img"
fastboot reboot

# 4. wait for Linux
say "waiting for the USB network (initramfs)"
wait_for 180 "192.168.7.2" ping -c1 -t1 192.168.7.2
say "waiting for Debian (ssh)"
wait_for 180 "ssh on 192.168.7.2" nc -z -G 1 192.168.7.2 22
say "Debian is up: ssh opd@192.168.7.2, VNC vnc://192.168.7.2 (password opd2407)"
"$P/tools/opd_ssh.sh" 'opd-status 2>/dev/null || true' 2>/dev/null | grep -v -e '^spawn' -e 'password:' || true
