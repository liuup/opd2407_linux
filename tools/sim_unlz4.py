#!/usr/bin/env python3
"""Emulate kernel lib/decompress_unlz4.c (non-fill mode) on concatenated ramdisk blobs."""
import struct, sys, lz4.block
MAGIC = 0x184C2102; CH = 8 << 20
def run(buf, label):
    p = 0; size = len(buf)
    assert struct.unpack_from('<I', buf, 0)[0] == MAGIC; p += 4
    n = 0
    while True:
        if len(buf) - p < 4: print(label, 'EOF at', p); return
        cs = struct.unpack_from('<I', buf, p)[0]
        if cs == MAGIC: print(label, 'magic at', p); p += 4; continue
        if cs == 0: print(label, 'zero chunksize -> end at', p); return
        p += 4
        try:
            out = lz4.block.decompress(buf[p:p+cs], uncompressed_size=CH)
        except Exception as e:
            print(label, f'DECODING FAILED chunk#{n} at {p-4} size {cs}: {e}'); return
        n += 1; p += cs
        if p == len(buf): print(label, 'clean end, chunks', n); return
        if p > len(buf): print(label, 'overrun'); return
d = open('backup_slot_b/vendor_boot_b.bak.img', 'rb').read()
vr = d[4096*1:4096*1 + 58041454]  # header size 2128+... -> pg(hsz)
f0, f1 = vr[:43834559], vr[43834559:]
ours = open('out_boot/ramdisk.cpio.lz4', 'rb').read()
run(f0, 'vendor0'); run(f1, 'vendor1'); run(ours, 'ours')
run(vr + ours, 'concat')
