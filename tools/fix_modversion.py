#!/usr/bin/env python3
"""Rewrite one symbol's CRC in a kernel module's __versions table (arm64: 8-byte crc + 56-byte name).

Used for get_boot_mode: opd_oplus_stub exports `unsigned int get_boot_mode(void)` (CRC 0x9e194f51, what the
OPLUS TP modules expect) while MTK's mtk_boot_common declares `int get_boot_mode(void)` (0xd827893f, recorded in
mediatek-drm.ko). Same ABI, different genksyms CRC.
usage: fix_modversion.py MODULE.ko SYMBOL OLD_CRC NEW_CRC
"""
import struct, sys
path, sym, old, new = sys.argv[1], sys.argv[2].encode(), int(sys.argv[3], 0), int(sys.argv[4], 0)
data = bytearray(open(path, 'rb').read())
needle = struct.pack('<Q', old) + sym + b'\0'
hits = [i for i in range(len(data)) if data.startswith(needle, i)]
if len(hits) != 1:
    sys.exit(f'{path}: expected one {sym.decode()} entry with crc {old:#x}, found {len(hits)}')
data[hits[0]:hits[0] + 8] = struct.pack('<Q', new)
open(path, 'wb').write(data)
print(f'{path}: {sym.decode()} crc {old:#x} -> {new:#x} at offset {hits[0]:#x}')
