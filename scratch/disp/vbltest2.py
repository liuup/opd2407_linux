#!/usr/bin/env python3
# absolute vblank waits: shows whether each counter step is a distinct frame (timestamps from the kernel)
import fcntl, struct, sys, os, time
fd = os.open(sys.argv[1] if len(sys.argv) > 1 else '/dev/dri/card1', os.O_RDWR)
IOC = 0xC018643A
def wait(typ, seq):
    b = bytearray(struct.pack('<IIQQ', typ, seq, 0, 0)); fcntl.ioctl(fd, IOC, b, True)
    _, s, sec, us = struct.unpack('<IIqq', b); return s, sec + us / 1e6
cur, _ = wait(1, 0)
ts = []; late = 0
for k in range(1, 241):
    s, t = wait(0, cur + k)
    if s != cur + k: late += 1
    ts.append((s, t))
d = [round((b[1] - a[1]) * 1000, 2) for a, b in zip(ts, ts[1:])]
print('seq', ts[0][0], '..', ts[-1][0], 'late', late, 'span %.3fs' % (ts[-1][1] - ts[0][1]))
print('frame deltas ms (first 30):', d[:30])
print('min %.2f max %.2f' % (min(d), max(d)))
