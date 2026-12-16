#!/bin/sh
# gs_cost.sh <label> <gamescope args...> : vkcube inside gamescope for 15 s, report GPU load and vkcube fps (XDamage on :1)
label=$1; shift
H=/home/opd
su opd -c "export PATH=/opt/gamescope/bin:\$PATH DISPLAY=:0 XAUTHORITY=$H/.Xauthority XDG_RUNTIME_DIR=/run/user/\$(id -u) PANVK_KBASE_DRI3=1; setsid nohup gamescope $* -- vkcube > $H/gs.log 2>&1 &"
sleep 8
w=$(su opd -c "DISPLAY=:1 xdotool search --name Cube" | head -1)
su opd -c "DISPLAY=:1 xdamage_fps $w 12 > $H/fps.txt 2>&1" &
g=0; f=0; for i in 1 2 3 4; do sleep 3; g=$((g+$(cut -d' ' -f1 /sys/kernel/ged/hal/gpu_utilization))); f=$((f+$(awk '{print $2}' /sys/kernel/ged/hal/current_freqency)/1000)); done
wait
cpu=$(top -bn1 -d1 | awk '/Xorg|gamescope|vkcube|Xwayland/ {printf "%s %s%%  ", $12, $9}')
echo "$label: vkcube $(tail -1 $H/fps.txt) | GPU $((g/4))% $((f/4)) MHz | $cpu"
pkill -x gamescope-wl; sleep 3
