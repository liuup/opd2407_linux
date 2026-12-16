#!/usr/bin/env python3
"""win_alpha.py <window id> <w> <h>: XGetImage of a window region, print rows with non-transparent pixels."""
import ctypes, sys
X = ctypes.CDLL('libX11.so.6')
X.XOpenDisplay.restype = ctypes.c_void_p
X.XGetImage.restype = ctypes.c_void_p
X.XGetImage.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_uint, ctypes.c_ulong, ctypes.c_int]
class XImage(ctypes.Structure):
    _fields_ = [('width', ctypes.c_int), ('height', ctypes.c_int), ('xoffset', ctypes.c_int), ('format', ctypes.c_int),
                ('data', ctypes.POINTER(ctypes.c_ubyte)), ('byte_order', ctypes.c_int), ('bitmap_unit', ctypes.c_int),
                ('bitmap_bit_order', ctypes.c_int), ('bitmap_pad', ctypes.c_int), ('depth', ctypes.c_int),
                ('bytes_per_line', ctypes.c_int), ('bits_per_pixel', ctypes.c_int)]
d = X.XOpenDisplay(None)
w, h = int(sys.argv[2]), int(sys.argv[3])
img = ctypes.cast(X.XGetImage(d, int(sys.argv[1], 0), 0, 0, w, h, 0xffffffff, 2), ctypes.POINTER(XImage)).contents
rows = [y for y in range(0, h, 4) if any(img.data[y * img.bytes_per_line + x * 4 + 3] for x in range(0, w, 8))]
print(f"{len(rows)} of {h // 4} sampled rows have alpha; first/last: {rows[:1]} {rows[-1:]}")
