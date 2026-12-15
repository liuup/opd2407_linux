#!/bin/bash
# Diagnostic: run playback briefly, inspect pinctrl state and dmesg during playback.
echo "=== controls before ==="
for n in "I2SOUT4_CH1 DL0_CH1" "I2SOUT4_CH2 DL0_CH2" "I2SOUT4_CH3 DL0_CH1" "I2SOUT4_CH4 DL0_CH2"; do
  amixer -D hw:0 cget name="$n" | tail -1
done

echo "=== start playback ==="
speaker-test -D hw:0,0 -c 2 -r 48000 -t sine -l 3 >/dev/null 2>&1 &
SPID=$!
sleep 1

echo "=== pinctrl current states (audio) ==="
sed -n '/11050000.mt6897-afe-pcm/,/^device:/p' /sys/kernel/debug/pinctrl/pinctrl-handles | grep -E '^device:|current state' | head -5
echo "--- i2sout4/i2sin4 current mux ---"
for g in 62 65 4 5; do
  grep -n "GPIO$g " /sys/kernel/debug/pinctrl/pinctrl-maps 2>/dev/null | head -2
done

echo "=== dmesg tail ==="
dmesg | tail -80

wait $SPID 2>/dev/null || true
echo "=== done ==="
