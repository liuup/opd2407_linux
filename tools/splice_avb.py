#!/usr/bin/env python3
"""Overlay a new boot image onto a stock full-partition image, keeping the stock AVB vbmeta blob + footer intact."""
import struct, sys
stock, new, out = sys.argv[1:4]
s = bytearray(open(stock, 'rb').read()); n = open(new, 'rb').read()
f = s[-64:]
assert f[:4] == b'AVBf', 'no AVB footer'
orig_size, vb_off, vb_size = struct.unpack_from('>QQQ', f, 12)
print('partition', len(s), 'orig_image_size', orig_size, 'vbmeta_off', vb_off, 'vbmeta_size', vb_size, 'new image', len(n))
assert s[vb_off:vb_off+4] == b'AVB0', 'stock vbmeta blob missing'
assert len(n) <= vb_off, 'new image would overwrite vbmeta blob'
s[:len(n)] = n
# zero the gap between new image end and old image end so nothing stale looks like data
s[len(n):orig_size] = b'\0' * (orig_size - len(n)) if orig_size > len(n) else b''
open(out, 'wb').write(s)
print('written', out)
