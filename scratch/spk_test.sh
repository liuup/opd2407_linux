#!/bin/bash
# OPD2407 speaker bring-up test: route DL0 -> I2SOUT4 (4ch: L R L R), play a quiet tone,
# sample AW882xx status registers during playback. usage: spk_test.sh [amp_db_attn_x10] [dev]
VOL=${1:-300}; DEV=${2:-hw:0,0}
systemctl --user -M opd@ stop pipewire pipewire-pulse wireplumber pipewire.socket pipewire-pulse.socket 2>/dev/null
a() { amixer -q -c0 cset name="$1" "$2" || echo "cset failed: $1"; }
a "I2SOUT4_CH1 DL0_CH1" on; a "I2SOUT4_CH2 DL0_CH2" on
a "I2SOUT4_CH3 DL0_CH1" on; a "I2SOUT4_CH4 DL0_CH2" on
a I2SOUT4_CH_NUM 4CH
for i in 0 1 2 3; do a aw_dev_${i}_volume $VOL; a aw_dev_${i}_switch Enable; done
python3 - <<'PY'
import math, struct, wave
w = wave.open('/run/tone.wav', 'wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(48000)
A = int(32767 * 10 ** (-24 / 20))   # -24 dBFS
w.writeframes(b''.join(struct.pack('<hh', int(A*math.sin(2*math.pi*1000*n/48000)), int(A*math.sin(2*math.pi*1000*n/48000))) for n in range(48000*4)))
PY
dmesg -C
aplay -D $DEV /run/tone.wav & P=$!
sleep 1.5
for d in 34 35 36 37; do echo "amp $d: $(head -c 400 /sys/bus/i2c/devices/6-00$d/reg | tr '\n' ' ' | cut -c1-200)"; done
cat /proc/asound/card0/pcm*p/sub0/hw_params 2>/dev/null | grep -E "format|channels|rate" | head -3
wait $P; echo "aplay exit $?"
dmesg | grep -vE "wdtk|Awinic.*(monitor|get_.*volume)" | tail -40
