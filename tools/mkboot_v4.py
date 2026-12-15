#!/usr/bin/env python3
"""Build an Android boot image header v4 (kernel + ramdisk), copying os_version from a reference image."""
import struct, sys
ref, kernel, ramdisk, out = sys.argv[1:5]
cmdline = sys.argv[5].encode() if len(sys.argv) > 5 else b""
PAGE = 4096
osv = struct.unpack_from('<I', open(ref, 'rb').read(32), 16)[0]
k = open(kernel, 'rb').read(); r = open(ramdisk, 'rb').read()
hdr = struct.pack('<8sIIII4II1536sI', b'ANDROID!', len(k), len(r), osv, 1584,
                  0, 0, 0, 0, 4, cmdline.ljust(1536, b'\0'), 0)
pad = lambda b: b + b'\0' * (-len(b) % PAGE)
open(out, 'wb').write(pad(hdr) + pad(k) + pad(r))
print(out, "kernel", len(k), "ramdisk", len(r), "os_version", hex(osv))
