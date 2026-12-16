#!/bin/sh
# hud_try.sh <gamescope args...>: vkcube + mangoapp in gamescope, screenshot the top 120 px of the panel to /home/opd/hud.png
pkill -x gamescope-wl; sleep 3
su opd -c "export PATH=/opt/gamescope/bin:\$PATH DISPLAY=:0 XAUTHORITY=/home/opd/.Xauthority XDG_RUNTIME_DIR=/run/user/\$(id -u) PANVK_KBASE_DRI3=1; setsid nohup gamescope $* --mangoapp -- vkcube > /home/opd/gs.log 2>&1 &"
sleep 10
su opd -c "DISPLAY=:0 XAUTHORITY=/home/opd/.Xauthority scrot -o -a 0,0,2800,160 /home/opd/hud.png"
