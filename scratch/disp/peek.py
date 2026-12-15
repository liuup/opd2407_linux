#!/usr/bin/env python3
# peek.py ADDR [COUNT]: read 32-bit MMIO words via /dev/mem
import mmap, os, struct, sys
addr = int(sys.argv[1], 0); n = int(sys.argv[2]) if len(sys.argv) > 2 else 1
base = addr & ~0xfff
fd = os.open('/dev/mem', os.O_RDONLY | os.O_SYNC)
m = mmap.mmap(fd, 0x2000, mmap.MAP_SHARED, mmap.PROT_READ, offset=base)
for i in range(n):
    o = addr - base + 4 * i
    print('%08x: %08x' % (addr + 4 * i, struct.unpack('<I', m[o:o + 4])[0]))
