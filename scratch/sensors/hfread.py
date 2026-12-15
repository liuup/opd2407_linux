#!/usr/bin/env python3
# hfread.py TYPE [SECONDS] [DELAY_MS]: enable one MTK sensor-hub sensor through /dev/hf_manager and print events.
# Types (from /proc/hf_manager): 1 acc, 2 mag, 4 gyro, 5 als, 9 gravity, 27 dev_orient, 28 cct ...
# Values are int32 words; divide by the sensor's gain (/proc/hf_manager "info:[gain,...]").
import os, struct, sys, time, select
typ = int(sys.argv[1]); secs = float(sys.argv[2]) if len(sys.argv) > 2 else 2; delay_ms = float(sys.argv[3]) if len(sys.argv) > 3 else 20
EV = struct.Struct('<qBBBx16i')  # 76 bytes
def cmd(action, delay_ns=0, latency_ns=0):
    data = struct.pack('<qq', delay_ns, latency_ns).ljust(48, b'\0')
    return struct.pack('<BBBx', typ, action & 0xf, 16) + data
fd = os.open('/dev/hf_manager', os.O_RDWR)
os.write(fd, cmd(1, int(delay_ms * 1e6), 0))
end = time.monotonic() + secs; n = 0
try:
    while time.monotonic() < end:
        r, _, _ = select.select([fd], [], [], 0.5)
        if not r: continue
        buf = os.read(fd, EV.size * 32)
        for off in range(0, len(buf) - EV.size + 1, EV.size):
            ts, t, acc, act, *w = EV.unpack_from(buf, off)
            if act == 0 and t == typ:
                n += 1
                if n <= 5 or n % 25 == 0:
                    print(f'{ts/1e9:.3f} type {t} acc {acc}: {w[:4]}', flush=True)
finally:
    os.write(fd, cmd(0))
    os.close(fd)
print(f'{n} events in {secs}s')
