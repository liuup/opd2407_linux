#!/bin/bash
# run inside the colima VM as root: reset nbd1, attach to the Mac test server, start the watcher
D=$(dirname "$0")
for p in $(pgrep -x nbd-attach); do kill $p; done
umount -l /mnt/t 2>/dev/null
$D/nbd-attach -d /dev/nbd1 2>/dev/null; sleep 1
$D/nbd-attach 192.168.5.2 10810 /dev/nbd1 || exit 1
mkdir -p /mnt/t; mount /dev/nbd1 /mnt/t || exit 1
echo before > /mnt/t/a; sync
NBD_ATTACH_DEBUG=1 setsid $D/nbd-attach -w 192.168.5.2 10810 /dev/nbd1 5 120 </dev/null >/dev/null 2>&1 &
sleep 1; dmesg | tail -4
