#!/bin/bash
# Record AW882xx I/V feedback (I2SIN4 -> UL3) with and without a 1 kHz tone on the speakers.
a() { amixer -q -c0 cset name="$1" "$2" || echo "cset failed: $1"; }
a "UL3_CH1 I2SIN4_CH1" on; a "UL3_CH2 I2SIN4_CH2" on
for i in 0 1 2 3; do a aw_dev_${i}_iv_output 1 2>/dev/null; done
CAP=${CAP:-hw:0,15}
rms() { python3 - "$1" <<'PY'
import sys, wave, struct, math
w = wave.open(sys.argv[1]); n = w.getnframes(); ch = w.getnchannels(); sw = w.getsampwidth()
d = w.readframes(n); fmt = {2: 'h', 4: 'i'}[sw]; s = struct.unpack('<%d%s' % (len(d)//sw, fmt), d)
for c in range(ch):
    x = s[c::ch][n//4:]; m = sum(x)/len(x)
    # 1 kHz Goertzel
    k = 2*math.cos(2*math.pi*1000/w.getframerate()); a=b=0.0
    for v in x: a, b = v - m + k*a, a
    p = math.sqrt(max(a*a + b*b - k*a*b, 0))/len(x)
    print("  ch%d rms=%.0f 1kHz=%.0f" % (c, math.sqrt(sum((v-m)**2 for v in x)/len(x)), p))
PY
}
echo "silence:"; aplay -q -D hw:0,0 /run/silence.wav 2>/dev/null & arecord -q -D $CAP -c 2 -r 48000 -f S32_LE -d 2 /run/iv0.wav; wait; rms /run/iv0.wav
echo "tone:"; aplay -q -D hw:0,0 /run/tone.wav & sleep 0.5; arecord -q -D $CAP -c 2 -r 48000 -f S32_LE -d 2 /run/iv1.wav; wait; rms /run/iv1.wav
