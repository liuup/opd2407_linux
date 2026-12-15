#!/usr/bin/env python3
# mixed test: relative +1 waits, then absolute waits for the next sequence numbers; prints raw results
import fcntl, struct, os, time
fd = os.open('/dev/dri/card1', os.O_RDWR)
def wait(typ, seq):
    b = bytearray(struct.pack('<IIQQ', typ, seq, 0, 0)); t = time.monotonic()
    fcntl.ioctl(fd, 0xC018643A, b, True)
    _, s, sec, us = struct.unpack('<IIqq', b); return s, round((time.monotonic() - t) * 1000, 2)
for i in range(3): print('rel+1', wait(1, 1))
s, _ = wait(1, 1)
for k in range(1, 6): print('abs', s + k, wait(0, s + k))
for i in range(3): print('rel+2', wait(1, 2))
