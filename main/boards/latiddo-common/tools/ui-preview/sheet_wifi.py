"""Sheet of the Wi-Fi setup screens (after build.py ... wifi_screens.cc): the screens at real
size (top row) and x2 (bottom row).  python sheet_wifi.py OUT.png"""
import pathlib, struct, sys, zlib
HERE = pathlib.Path(__file__).parent
names = ["wifi_p1.raw", "wifi_p2.raw", "wifi_leaving.raw", "wifi_ok.raw"]
BG = (40, 42, 54)
GAP = 16
imgs = []
for n in names:
    px = struct.unpack("<%dH" % (240 * 240), (HERE / n).read_bytes())
    img = []
    for y in range(240):
        row = []
        for x in range(240):
            v = px[y * 240 + x]
            r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
            row.append(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)))
        img.append(row)
    imgs.append(img)
W = GAP + len(names) * (480 + GAP)
H = GAP + 240 + GAP + 480 + GAP
canvas = [[BG] * W for _ in range(H)]
for i, img in enumerate(imgs):
    x0 = GAP + i * (480 + GAP) + 120  # real size, centred over its x2 copy
    for y in range(240):
        canvas[GAP + y][x0:x0 + 240] = img[y]
    x0 = GAP + i * (480 + GAP)
    y0 = GAP + 240 + GAP
    for y in range(480):
        src = img[y // 2]
        canvas[y0 + y][x0:x0 + 480] = [c for c in src for _ in (0, 1)]
raw = b"".join(b"\x00" + bytes(v for c in row for v in c) for row in canvas)
def chunk(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
out = pathlib.Path(sys.argv[1])
out.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))
print(out, W, H)
