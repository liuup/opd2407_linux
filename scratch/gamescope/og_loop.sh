#!/bin/sh
# og_loop.sh <n>: start Stardew through FEXBash + opd-game n times, report segfaults
cd "/home/opd/.local/share/Steam/steamapps/common/Stardew Valley"
for i in $(seq "$1"); do
	su opd -c "export DISPLAY=:0 XAUTHORITY=/home/opd/.Xauthority XDG_RUNTIME_DIR=/run/user/\$(id -u) PANVK_KBASE_DRI3=1 SteamAppId=413150; setsid nohup /opt/fex/bin/FEXBash -c 'opd-game ./StardewValley' > /home/opd/og.$i.log 2>&1 &"
	sleep 45
	echo "run $i: segv=$(grep -c Segmentation /home/opd/og.$i.log) alive=$(ps -eo comm | grep -c '^Stardew Valley')"
	grep -B3 Segmentation /home/opd/og.$i.log | grep -vE "xkb|keycode|X11 cannot" | head -4
	pkill -x 'Stardew Valley'; pkill -x gamescope-wl; sleep 4
done
