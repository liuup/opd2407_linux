# minimal RFB client: VNC auth, one full framebuffer update (raw), write PPM
import socket, struct, sys, time
try:
    from cryptography.hazmat.decrepit.ciphers.algorithms import TripleDES
except ImportError:
    from cryptography.hazmat.primitives.ciphers.algorithms import TripleDES
from cryptography.hazmat.primitives.ciphers import Cipher, modes
host, pw, out = sys.argv[1], sys.argv[2].encode(), sys.argv[3]
def rx(s, n):
    b = b""
    while len(b) < n:
        c = s.recv(n - len(b))
        if not c: raise EOFError
        b += c
    return b
s = socket.create_connection((host, 5900), timeout=20)
rx(s, 12); s.sendall(b"RFB 003.008\n")
n = rx(s, 1)[0]; types = rx(s, n); s.sendall(b"\x02")
ch = rx(s, 16)
k = bytes(int(f"{b:08b}"[::-1], 2) for b in (pw + b"\0" * 8)[:8])
e = Cipher(TripleDES(k * 3), modes.ECB()).encryptor()
s.sendall(e.update(ch) + e.finalize())
print("auth", struct.unpack(">I", rx(s, 4))[0])
s.sendall(b"\x01")
w, h = struct.unpack(">HH", rx(s, 4)); pf = rx(s, 16); nl = struct.unpack(">I", rx(s, 4))[0]
print("fb", w, h, "name", rx(s, nl))
# 32bpp little-endian BGRX, raw encoding only
s.sendall(struct.pack(">BxxxBBBBHHHBBBxxx", 0, 32, 24, 0, 1, 255, 255, 255, 16, 8, 0))
s.sendall(struct.pack(">BxHi", 2, 1, 0))
s.sendall(struct.pack(">BBHHHH", 3, 0, 0, 0, w, h))
fb = bytearray(w * h * 4); t0 = time.time(); got = 0
while got < w * h:
    t = rx(s, 1)[0]
    if t != 0: raise SystemExit(f"msg {t}")
    rx(s, 1); nr = struct.unpack(">H", rx(s, 2))[0]
    for _ in range(nr):
        x, y, rw, rh, enc = struct.unpack(">HHHHi", rx(s, 12))
        d = rx(s, rw * rh * 4)
        for r in range(rh):
            o = ((y + r) * w + x) * 4
            fb[o:o + rw * 4] = d[r * rw * 4:(r + 1) * rw * 4]
        got += rw * rh
print("update %.2fs" % (time.time() - t0))
with open(out, "wb") as f:
    f.write(b"P6 %d %d 255\n" % (w, h))
    px = bytearray(w * h * 3); px[0::3] = fb[2::4]; px[1::3] = fb[1::4]; px[2::3] = fb[0::4]
    f.write(px)
