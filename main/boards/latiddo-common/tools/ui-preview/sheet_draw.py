"""Sheet of self.screen.draw's previews (after build.py ... draw_screens.cc): every draw_NN.raw at
x2, four per row.  python sheet_draw.py OUT.png"""
import pathlib, struct, sys, zlib
HERE = pathlib.Path(__file__).parent
names = sorted(p.name for p in HERE.glob("draw_[0-9][0-9].raw"))
BG = (40, 42, 54)
GAP, COLS, S = 16, 4, 480
rows = (len(names) + COLS - 1) // COLS
W, H = GAP + COLS * (S + GAP), GAP + rows * (S + GAP)
canvas = [[BG] * W for _ in range(H)]
for i, n in enumerate(names):
    px = struct.unpack("<%dH" % (240 * 240), (HERE / n).read_bytes())
    x0, y0 = GAP + (i % COLS) * (S + GAP), GAP + (i // COLS) * (S + GAP)
    for y in range(240):
        row = []
        for x in range(240):
            v = px[y * 240 + x]
            r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
            c = ((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2))
            row += [c, c]
        canvas[y0 + 2 * y][x0:x0 + S] = row
        canvas[y0 + 2 * y + 1][x0:x0 + S] = row
raw = b"".join(b"\x00" + bytes(v for c in row for v in c) for row in canvas)
def chunk(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
out = pathlib.Path(sys.argv[1])
out.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))
print(out, W, H, len(names))
