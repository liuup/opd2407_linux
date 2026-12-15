#!/usr/bin/env python3
"""Run commands on the OPD2407 rescue shell over USB ACM. usage: rescue_cmd.py 'cmd1' ['cmd2' ...]"""
import os, sys, glob, termios, time, select
port = (glob.glob('/dev/cu.usbmodemOPD2407RESCUE*') or sys.exit('rescue port not found'))[0]
fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
a = termios.tcgetattr(fd); a[0] = 0; a[1] = 0; a[3] = 0; a[2] |= termios.CLOCAL | termios.CREAD
termios.tcsetattr(fd, termios.TCSANOW, a)
def drain(t):
    out = b''; end = time.time() + t
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.2)
        if r:
            try: out += os.read(fd, 65536); end = max(end, time.time() + 0.5)
            except BlockingIOError: pass
    return out.decode(errors='replace')
os.write(fd, b'\n'); drain(1)
for c in sys.argv[1:]:
    os.write(fd, (c + '\n').encode()); print(drain(float(os.environ.get('WAIT', '2'))), end='')
os.close(fd)
