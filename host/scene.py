"""Exact Python twin of src/scene.h (the 'scene' camera source). expected_scene(seq) -> bytes (256x192). Used by viewer.py to verify frames."""
W, H = 256, 192
FONT_CHARS = "0123456789:.FT "
FONT = [(0x0E,0x11,0x13,0x15,0x19,0x11,0x0E),(0x04,0x0C,0x04,0x04,0x04,0x04,0x0E),(0x0E,0x11,0x01,0x02,0x04,0x08,0x1F),
        (0x1F,0x02,0x04,0x02,0x01,0x11,0x0E),(0x02,0x06,0x0A,0x12,0x1F,0x02,0x02),(0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E),
        (0x06,0x08,0x10,0x1E,0x11,0x11,0x0E),(0x1F,0x01,0x02,0x04,0x08,0x08,0x08),(0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E),
        (0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C),(0,4,0,0,4,0,0),(0,0,0,0,0,0x0C,0x0C),
        (0x1F,0x10,0x10,0x1E,0x10,0x10,0x10),(0x1F,4,4,4,4,4,4),(0,0,0,0,0,0,0)]
def _xl(y): return 110 - (y - 100) * 50 // 91
def _xr(y): return 146 + (y - 100) * 50 // 91
def _base():
    img = bytearray(W * H)
    for y in range(H):
        for x in range(W):
            if y < 80: p = 150 + y // 2
            else:
                hw = (y - 80) * 100 // 112 + 2; dx = abs(x - 128)
                p = 60 + (y - 80) // 6 if dx <= hw else 100 - (y - 80) // 4
            if y >= 100:
                xl, xr = _xl(y), _xr(y); v = 230 if y < 130 else 200 if y < 160 else 255
                if x in (xl, xl + 1, xr, xr - 1): p = v
                if y in (122, 123, 152, 153, 188, 189) and xl <= x <= xr: p = 255
            img[y * W + x] = p
    return bytes(img)
_BASE = _base()
def expected_scene(seq):
    img = bytearray(_BASE)
    k = seq % 300; w = 16 + k * 100 // 300; h = w * 3 // 4; yb = 100 + k * 80 // 300
    x0 = 128 - w // 2; x1 = x0 + w; y0 = yb - h
    for y in range(max(y0, 0), min(yb, H)):
        for x in range(max(x0, 0), min(x1, W)):
            img[y * W + x] = 250 if (x == x0 or x == x1 - 1 or y == y0 or y == yb - 1) else 35
    ms = seq * 1000 // 30
    t = "F%06u T%02u:%02u.%u" % (seq % 1000000, (ms // 60000) % 100, (ms // 1000) % 60, (ms // 100) % 10)
    img[0:W * 9] = bytes(W * 9)
    for c, ch in enumerate(t):
        gi = FONT_CHARS.index(ch) if ch in FONT_CHARS else 14
        for r in range(7):
            for b in range(5):
                if FONT[gi][r] & (0x10 >> b): img[(1 + r) * W + 2 + c * 6 + b] = 255
    return bytes(img)
if __name__ == '__main__':      # write a few PGMs to look at: scene.py out_dir
    import sys, os
    d = sys.argv[1] if len(sys.argv) > 1 else '.'; os.makedirs(d, exist_ok=True)
    for s in (1, 90, 200, 299):
        open(os.path.join(d, f'scene_{s}.pgm'), 'wb').write(b'P5\n256 192\n255\n' + expected_scene(s))
