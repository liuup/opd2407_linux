#!/bin/sh
# Run as root on the tablet: gs_bench.sh <label> [gamescope args...]   (no args after label -> no gamescope)
# Starts Stardew (title screen), waits, measures game-window fps (XDamage) + GPU load for 15 s, kills it.
label=$1; shift
D="/home/opd/.local/share/Steam/steamapps/common/Stardew Valley"
U=opd; H=/home/opd
run() { su $U -c "export PATH=/opt/gamescope/bin:\$PATH DISPLAY=:0 XAUTHORITY=$H/.Xauthority XDG_RUNTIME_DIR=/run/user/\$(id -u) PANVK_KBASE_DRI3=1; cd \"$D\"; $1"; }
if [ $# -gt 0 ]; then
	run "setsid nohup gamescope $* -- env SteamAppId=413150 ./StardewValley > $H/gs.log 2>&1 &"; disp=:1
else
	run "setsid nohup env SteamAppId=413150 ./StardewValley > $H/sv.log 2>&1 &"; disp=:0
fi
sleep 40
w=$(su $U -c "DISPLAY=$disp XAUTHORITY=$H/.Xauthority xdotool search --name '^Stardew Valley$'" | head -1)
su $U -c "DISPLAY=$disp XAUTHORITY=$H/.Xauthority xdamage_fps $w 15 > $H/fps.txt 2>&1" &
g=0; f=0; for i in 1 2 3 4 5; do sleep 3; g=$((g+$(cut -d' ' -f1 /sys/kernel/ged/hal/gpu_utilization))); f=$((f+$(awk '{print $2}' /sys/kernel/ged/hal/current_freqency)/1000)); done
wait
cpu=$(top -bn1 -d1 | awk '/Xorg|gamescope|Stardew|Xwayland/ {printf "%s %s%%  ", $12, $9}')
echo "$label: $(tail -1 $H/fps.txt) | GPU $((g/5))% $((f/5)) MHz | $cpu"
pkill -f 'Stardew Valley' ; pkill -x gamescope-wl; sleep 3
