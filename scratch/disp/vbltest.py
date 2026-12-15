#!/usr/bin/env python3
# DRM_IOCTL_WAIT_VBLANK test: wait N relative vblanks on crtc 0 of /dev/dri/cardX, report rate.
import fcntl, struct, sys, time, os, errno
dev = sys.argv[1] if len(sys.argv) > 1 else '/dev/dri/card1'
n = int(sys.argv[2]) if len(sys.argv) > 2 else 60
fd = os.open(dev, os.O_RDWR)
IOC = 0xC018643A
t0 = time.monotonic(); first = None
for i in range(n):
    buf = bytearray(struct.pack('<IIQQ', 1, 1, 0, 0))  # RELATIVE, +1
    try:
        fcntl.ioctl(fd, IOC, buf, True)
    except OSError as e:
        print(f'wait {i}: {e}'); sys.exit(1)
    _, seq, sec, usec = struct.unpack('<IIqq', buf)
    if first is None: first = seq
dt = time.monotonic() - t0
print(f'{n} vblanks in {dt:.3f}s -> {n/dt:.1f} Hz, seq {first}..{seq}')
