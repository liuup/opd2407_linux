#!/usr/bin/env python3
# wavstat.py WAV [TONE_HZ]: per-channel DC, RMS (dBFS), peak, and the strongest spectral peaks
import sys, wave, numpy as np
w = wave.open(sys.argv[1]); ch = w.getnchannels(); sr = w.getframerate()
x = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2').reshape(-1, ch).astype(np.float64) / 32768
x = x[sr // 4:]  # skip the first 250 ms (ADC settling)
tone = float(sys.argv[2]) if len(sys.argv) > 2 else None
for c in range(ch):
    s = x[:, c]; dc = s.mean(); a = s - dc
    rms = np.sqrt((a ** 2).mean()); pk = np.abs(a).max()
    spec = np.abs(np.fft.rfft(a * np.hanning(len(a)))); f = np.fft.rfftfreq(len(a), 1 / sr)
    spec[f < 40] = 0
    top = np.argsort(spec)[-4:][::-1]
    line = f'ch{c}: dc {dc:+.4f} rms {20*np.log10(rms+1e-12):6.1f} dBFS peak {20*np.log10(pk+1e-12):6.1f} dBFS  top ' + \
        ' '.join(f'{f[i]:.0f}Hz' for i in top)
    if tone:
        band = (f > tone - 20) & (f < tone + 20)
        line += f'  tone/median {20*np.log10(spec[band].max() / (np.median(spec) + 1e-12)):.0f} dB'
    print(line)
