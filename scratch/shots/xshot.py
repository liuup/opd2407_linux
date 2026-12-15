#!/usr/bin/env python3
"""grab the X root window (DISPLAY) via libX11 XGetImage and write a PNG to stdout. usage: xshot.py [x y w h]"""
import ctypes, struct, sys, zlib
X = ctypes.CDLL('libX11.so.6')
X.XOpenDisplay.restype = ctypes.c_void_p
X.XDefaultRootWindow.restype = ctypes.c_ulong
X.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
X.XGetImage.restype = ctypes.c_void_p
X.XGetImage.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_uint, ctypes.c_ulong, ctypes.c_int]
class XImage(ctypes.Structure):
    _fields_ = [('width', ctypes.c_int), ('height', ctypes.c_int), ('xoffset', ctypes.c_int), ('format', ctypes.c_int),
                ('data', ctypes.POINTER(ctypes.c_ubyte)), ('byte_order', ctypes.c_int), ('bitmap_unit', ctypes.c_int),
                ('bitmap_bit_order', ctypes.c_int), ('bitmap_pad', ctypes.c_int), ('depth', ctypes.c_int),
                ('bytes_per_line', ctypes.c_int), ('bits_per_pixel', ctypes.c_int)]
d = X.XOpenDisplay(None)
root = X.XDefaultRootWindow(d)
class Attr(ctypes.Structure):
    _fields_ = [('x', ctypes.c_int), ('y', ctypes.c_int), ('width', ctypes.c_int), ('height', ctypes.c_int)] + [('pad', ctypes.c_byte * 256)]
a = Attr(); X.XGetWindowAttributes(ctypes.c_void_p(d), ctypes.c_ulong(root), ctypes.byref(a))
x, y, w, h = (int(v) for v in sys.argv[1:5]) if len(sys.argv) > 4 else (0, 0, a.width, a.height)
img = ctypes.cast(X.XGetImage(d, root, x, y, w, h, 0xffffffff, 2), ctypes.POINTER(XImage)).contents
bpl = img.bytes_per_line
buf = ctypes.string_at(img.data, bpl * h)
rows = b''.join(b'\0' + bytes(v for px in range(w) for v in (buf[r*bpl+px*4+2], buf[r*bpl+px*4+1], buf[r*bpl+px*4])) for r in range(h))
def chunk(t, b): return struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
sys.stdout.buffer.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(rows, 6)) + chunk(b'IEND', b''))
