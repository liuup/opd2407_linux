#!/usr/bin/python3
# Minimal kbase CSF smoke test: version check, create context (triggers CSF firmware load),
# then query the global firmware interface. Run as root on the tablet.
import fcntl, os, struct

def ioc(d, nr, size):
    return (d << 30) | (size << 16) | (0x80 << 8) | nr

IOW, IOWR = 1, 3
fd = os.open("/dev/mali0", os.O_RDWR)

buf = bytearray(struct.pack("<HH", 1, 21))
fcntl.ioctl(fd, ioc(IOWR, 52, 4), buf)
print("UK version (kernel):", struct.unpack("<HH", buf))

fcntl.ioctl(fd, ioc(IOW, 1, 4), struct.pack("<I", 0))
print("context created (SET_FLAGS ok)")

buf = bytearray(24)  # in: max_group_num=0, max_total_stream_num=0, ptrs=0 -> only counts returned
fcntl.ioctl(fd, ioc(IOWR, 51, 24), buf)
glb_version, features, group_num, prfcnt_size, total_stream_num, instr_features = \
    struct.unpack_from("<IIBBBB", buf)
print("GLB iface: version=0x%08x (%d.%d.%d) features=0x%x groups=%d streams=%d prfcnt=%d"
      % (glb_version, glb_version >> 24, (glb_version >> 16) & 0xff, glb_version & 0xffff,
         features, group_num, total_stream_num, prfcnt_size))
os.close(fd)
