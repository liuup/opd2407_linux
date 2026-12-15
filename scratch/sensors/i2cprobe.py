#!/usr/bin/env python3
# i2cprobe.py: look for the sensor chips (accel/gyro, magnetometer, light) on the AP I2C buses.
# For each bus/address: write register 0x00 (or the given id register) and read 4 bytes; report ACKs.
# Addresses already bound to a kernel driver are skipped.
import fcntl, os, ctypes, sys
I2C_RDWR = 0x0707; I2C_M_RD = 1
class Msg(ctypes.Structure):
    _fields_ = [('addr', ctypes.c_uint16), ('flags', ctypes.c_uint16), ('len', ctypes.c_uint16), ('buf', ctypes.c_void_p)]
class Data(ctypes.Structure):
    _fields_ = [('msgs', ctypes.c_void_p), ('nmsgs', ctypes.c_uint32)]
def rd(fd, addr, reg, n):
    w = (ctypes.c_uint8 * 1)(reg); r = (ctypes.c_uint8 * n)()
    msgs = (Msg * 2)(Msg(addr, 0, 1, ctypes.addressof(w)), Msg(addr, I2C_M_RD, n, ctypes.addressof(r)))
    fcntl.ioctl(fd, I2C_RDWR, Data(ctypes.addressof(msgs), 2))
    return bytes(r)
targets = {0x68: 0x00, 0x69: 0x00, 0x0c: 0x00, 0x0d: 0x00, 0x0e: 0x00, 0x30: 0x39, 0x39: 0x92, 0x48: 0x3e, 0x47: 0x3e, 0x29: 0x92, 0x44: 0x00, 0x18: 0x00, 0x19: 0x00, 0x1e: 0x4f}
buses = [int(b) for b in sys.argv[1:]] or [b for b in range(14)]
for b in buses:
    fd = os.open(f'/dev/i2c-{b}', os.O_RDWR)
    for a, reg in sorted(targets.items()):
        if os.path.exists(f'/sys/bus/i2c/devices/{b}-{a:04x}'):
            continue
        try:
            print(f'i2c-{b} 0x{a:02x}: ACK reg 0x{reg:02x} ->', rd(fd, a, reg, 4).hex(), flush=True)
        except OSError:
            pass
    os.close(fd)
print('scan done')
