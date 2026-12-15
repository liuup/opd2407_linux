#!/usr/bin/env python3
"""Decode / patch AOSP bootloader_control (misc @0x800). usage: abctl.py in.bin [out.bin a_prio a_tries a_succ b_prio b_tries b_succ]"""
import struct, sys, zlib
OFF = 0x800
d = bytearray(open(sys.argv[1], 'rb').read())
bc = d[OFF:OFF+32]
assert bc[4:8] == b'BCAB', 'magic mismatch'
def show(bc):
    crc_ok = zlib.crc32(bytes(bc[:28])) == struct.unpack_from('<I', bc, 28)[0]
    print('suffix', bytes(bc[:4]), 'ver', bc[8], 'nb_slot', bc[9] & 7, 'crc_ok', crc_ok)
    for i, n in enumerate('ab'):
        b = bc[12 + 2*i]
        print(f' slot {n}: priority={b & 15} tries={(b >> 4) & 7} successful={b >> 7} verity_corrupted={bc[13+2*i] & 1}')
show(bc)
if len(sys.argv) > 2:
    ap, at, asu, bp, bt, bs = map(int, sys.argv[3:9])
    bc[12] = ap | (at << 4) | (asu << 7); bc[14] = bp | (bt << 4) | (bs << 7)
    struct.pack_into('<I', bc, 28, zlib.crc32(bytes(bc[:28])))
    print('-> patched'); show(bc)
    open(sys.argv[2], 'wb').write(bytes(bc))
