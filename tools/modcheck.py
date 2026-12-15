#!/usr/bin/env python3
"""Check vendor .ko modversion CRCs against a vmlinux.symvers. usage: modcheck.py symvers moddir [mod ...|--all]"""
import struct, sys, os
symvers, moddir = sys.argv[1:3]; mods = sys.argv[3:]
ksyms = {}
for l in open(symvers):
    f = l.rstrip('\n').split('\t'); ksyms[f[1]] = int(f[0], 16)
def versions(path):
    d = open(path, 'rb').read()
    shoff, = struct.unpack_from('<Q', d, 0x28); shentsize, shnum, shstrndx = struct.unpack_from('<HHH', d, 0x3a)
    sh = [struct.unpack_from('<IIQQQQIIQQ', d, shoff + i * shentsize) for i in range(shnum)]
    stro = sh[shstrndx][4]
    for s in sh:
        name = d[stro + s[0]: d.index(b'\0', stro + s[0])].decode()
        if name == '__versions':
            off, size = s[4], s[5]
            for i in range(0, size, 64):
                crc, = struct.unpack_from('<Q', d, off + i)
                yield d[off + i + 8: off + i + 64].split(b'\0')[0].decode(), crc & 0xffffffff
dep = {}
for l in open(os.path.join(moddir, 'modules.dep')):
    k, v = l.split(':'); dep[os.path.basename(k)] = [os.path.basename(x) for x in v.split()]
if mods == ['--all']: mods = list(dep)
bad_total = 0
for m in mods:
    bad = [(n, c, ksyms[n]) for n, c in versions(os.path.join(moddir, m)) if n in ksyms and ksyms[n] != c]
    bad_total += len(bad)
    if bad: print(m, 'MISMATCH', len(bad), bad[:3])
print('checked', len(mods), 'modules, mismatched symbols:', bad_total)
