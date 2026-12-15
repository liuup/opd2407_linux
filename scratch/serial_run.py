#!/usr/bin/env python3
# run one shell line on the tablet's ACM console and print output. usage: serial_run.py 'cmd' [wait_s]
import os, sys, time, select, glob, termios
fd = os.open(glob.glob('/dev/cu.usbmodemOPD2407RESCUE*')[0], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
a = termios.tcgetattr(fd); a[0] = 0; a[1] = 0; a[3] = 0; a[2] |= termios.CLOCAL | termios.CREAD
termios.tcsetattr(fd, termios.TCSANOW, a)
def drain(t):
    out = b''; end = time.time() + t
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.2)
        if r:
            try: out += os.read(fd, 65536); end = max(end, time.time() + 0.7)
            except BlockingIOError: pass
    return out
drain(0.5)
os.write(fd, (sys.argv[1] + '\r').encode())
print(drain(float(sys.argv[2]) if len(sys.argv) > 2 else 3).decode(errors='replace'))
