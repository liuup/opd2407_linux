#!/usr/bin/env python3
"""Extract vendor_boot v4 ramdisk fragments (lz4 legacy) to <outdir>/fragN.cpio"""
import struct, sys, os, lz4.block
img, out = sys.argv[1:3]; os.makedirs(out, exist_ok=True)
d = open(img, 'rb').read()
page, vrsize = struct.unpack_from('<I', d, 12)[0], struct.unpack_from('<I', d, 24)[0]
o = 28 + 2048; hsz, dtbsz = struct.unpack_from('<II', d, o + 20)
tsz, tnum, tesz = struct.unpack_from('<III', d, o + 36)
pg = lambda x: (x + page - 1) // page * page
vr = pg(hsz); dtb = vr + pg(vrsize); tab = dtb + pg(dtbsz)
open(f'{out}/dtb.bin', 'wb').write(d[dtb:dtb + dtbsz])
for i in range(tnum):
    sz, off, typ = struct.unpack_from('<III', d, tab + i * tesz)
    b = d[vr + off: vr + off + sz]; p = 4; res = bytearray()
    while p + 4 <= len(b):
        cs = struct.unpack_from('<I', b, p)[0]
        if cs == 0x184C2102: p += 4; continue
        if cs == 0: break
        res += lz4.block.decompress(b[p + 4:p + 4 + cs], uncompressed_size=8 << 20); p += 4 + cs
    open(f'{out}/frag{i}.cpio', 'wb').write(res); print(i, typ, len(res))
