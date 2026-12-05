#!/usr/bin/env python3
"""Minimal RFB (VNC) client, stdlib only: grabs one frame of the QNX Screen output (vncserv in the VM) -> PNG.
usage: rfb_grab.py <vm-ip> 5900 out.png [seconds]   (no VNC viewer needed; used for docs/screen_*.png)
seconds > 0: keep requesting incremental updates for that long and save the last state (a new connection can first get an older
framebuffer from vncserv)."""
import socket, struct, sys, time, zlib
host, port, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
keep = float(sys.argv[4]) if len(sys.argv) > 4 else 0.0
s = socket.create_connection((host, port), 10)
def rd(n):
    b = b""
    while len(b) < n:
        c = s.recv(n - len(b))
        if not c: raise EOFError
        b += c
    return b
ver = rd(12); print("server", ver); s.sendall(b"RFB 003.008\n")
n = rd(1)[0]
if n == 0: raise SystemExit("refused: " + rd(struct.unpack(">I", rd(4))[0]).decode())
types = list(rd(n)); print("sec types", types)
s.sendall(bytes([1]))
if rd(4) != b"\0\0\0\0": raise SystemExit("auth failed")
s.sendall(b"\1")
w, h = struct.unpack(">HH", rd(4)); pf = rd(16); name = rd(struct.unpack(">I", rd(4))[0])
print("size", w, h, "name", name, "pixfmt", pf.hex())
# ask for 32bpp little-endian BGRX (r shift16 g8 b0)
s.sendall(struct.pack(">BxxxBBBBHHHBBBxxx", 0, 32, 24, 0, 1, 255, 255, 255, 16, 8, 0))
s.sendall(struct.pack(">BxHi", 2, 1, 0))  # raw encoding only
s.sendall(struct.pack(">BBHHHH", 3, 0, 0, 0, w, h))
fb = bytearray(w * h * 4)
got = False; t_end = time.time() + keep
while not got or time.time() < t_end:
    t = rd(1)[0]
    if t == 0:
        rd(1); nr = struct.unpack(">H", rd(2))[0]
        for _ in range(nr):
            x, y, rw, rh, enc = struct.unpack(">HHHHi", rd(12))
            data = rd(rw * rh * 4)
            for r in range(rh):
                fb[((y + r) * w + x) * 4:((y + r) * w + x + rw) * 4] = data[r * rw * 4:(r + 1) * rw * 4]
        got = True
        if time.time() < t_end: s.sendall(struct.pack(">BBHHHH", 3, 1, 0, 0, w, h))   # incremental update request
    elif t == 2: pass
    elif t == 3:
        rd(1); l = struct.unpack(">H", rd(2))[0] if False else None
raw = bytearray()
for y in range(h):
    row = fb[y * w * 4:(y + 1) * w * 4]
    raw += b"\0" + bytes(b for i in range(0, len(row), 4) for b in (row[i + 2], row[i + 1], row[i]))
def chunk(t, d): c = struct.pack(">I", len(d)) + t + d; return c + struct.pack(">I", zlib.crc32(t + d))
open(out, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(bytes(raw))) + chunk(b"IEND", b""))
print("wrote", out)
