#!/usr/bin/env python3
"""Generate latiddo_heart.c: the Latiddo heart as an LVGL RGB565 image.

Same shape as the logo (SVG path below, viewBox 22 -1 116 116): thick amber outline,
fill and background #0c0e1a, two rounded vertical cyan eyes. Rendered with 4x4
supersampling; pure Python, no dependencies.

    python main/boards/latiddo-proto/tools/gen_heart.py [--png preview.png]
    python main/boards/latiddo-common/tools/gen_heart.py --happy [--png preview.png]

--happy (0.6.8): latiddo_heart_happy.c, the same heart with the eyes of «Contento» (two arcs, as
the robot's happy face, a little rounder than the portal's drawing: two arcs 7.5 wide, round
ends), for «¡Nuevo récord!» in «Reflejos».
--scared (0.6.13): latiddo_heart_scared.c, the eyes of a fright (two wide round eyes and a small
round open mouth), for «Salida en falso» in «Reflejos».

    python main/boards/latiddo-common/tools/gen_heart.py --scared [--png preview.png]
"""
import argparse
import math
import pathlib
import struct
import zlib

SIZE = 132                          # output image, px (square)
VIEW_X, VIEW_Y, VIEW_W = 20, -3, 120  # a little wider than the logo viewBox, for the stroke
STROKE = 8.0                        # outline width in viewBox units
SS = 4                              # supersampling per axis

BG = (0x0C, 0x0E, 0x1A)
AMBER = (0xE6, 0x95, 0x00)
CYAN = (0x7D, 0xF0, 0xFF)

# M80 100 C26 66 18 38 38 20 C54 8 72 14 80 30 C88 14 106 8 122 20 C142 38 134 66 80 100 Z
CURVES = [
    ((80, 100), (26, 66), (18, 38), (38, 20)),
    ((38, 20), (54, 8), (72, 14), (80, 30)),
    ((80, 30), (88, 14), (106, 8), (122, 20)),
    ((122, 20), (142, 38), (134, 66), (80, 100)),
]
EYES = [(55, 31, 16, 28, 8), (89, 31, 16, 28, 8)]  # x, y, w, h, rx
HAPPY = [((52, 49), (63, 31), (74, 49)), ((86, 49), (97, 31), (108, 49))]  # quadratic arcs
HAPPY_WIDTH = 7.5
HAPPY_MODE = False
SCARED = [(63, 42, 11.0), (97, 42, 11.0)]  # wide round eyes: x, y, r
SCARED_MOUTH = (80, 70, 6.0, 2.6)         # a small «o»: x, y, outer r, ring width
SCARED_MODE = False


def bezier(p0, p1, p2, p3, n=64):
    pts = []
    for i in range(n + 1):
        t = i / n
        u = 1 - t
        pts.append((u**3 * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t**3 * p3[0],
                    u**3 * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t**3 * p3[1]))
    return pts


POLY = []
for c in CURVES:
    POLY.extend(bezier(*c)[:-1])
EDGES = [(POLY[i], POLY[(i + 1) % len(POLY)]) for i in range(len(POLY))]


def inside(x, y):
    c = False
    for (x1, y1), (x2, y2) in EDGES:
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            c = not c
    return c


def seg_dist2(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy)
    t = 0 if t < 0 else 1 if t > 1 else t
    qx, qy = ax + t * dx - px, ay + t * dy - py
    return qx * qx + qy * qy


def edge_dist(x, y):
    return math.sqrt(min(seg_dist2(x, y, a[0], a[1], b[0], b[1]) for a, b in EDGES))


def in_round_rect(x, y, rx0, ry0, w, h, r):
    if not (rx0 <= x <= rx0 + w and ry0 <= y <= ry0 + h):
        return False
    cx = min(max(x, rx0 + r), rx0 + w - r)
    cy = min(max(y, ry0 + r), ry0 + h - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r


def quad(p0, p1, p2, n=32):
    return [((1 - t) ** 2 * p0[0] + 2 * (1 - t) * t * p1[0] + t * t * p2[0],
             (1 - t) ** 2 * p0[1] + 2 * (1 - t) * t * p1[1] + t * t * p2[1]) for t in (i / n for i in range(n + 1))]


HAPPY_SEGS = []
for q in HAPPY:
    pts = quad(*q)
    HAPPY_SEGS.extend(zip(pts, pts[1:]))


def sample(x, y):
    """Colour of the heart at viewBox point (x, y)."""
    if SCARED_MODE:
        for ex, ey, r in SCARED:
            if (x - ex) ** 2 + (y - ey) ** 2 <= r * r:
                return CYAN
        mx, my, r, w = SCARED_MOUTH
        if r - w <= math.hypot(x - mx, y - my) <= r:
            return CYAN
    elif HAPPY_MODE:
        if 26 <= y <= 56 and min(seg_dist2(x, y, a[0], a[1], b[0], b[1]) for a, b in HAPPY_SEGS) <= (HAPPY_WIDTH / 2) ** 2:
            return CYAN
    else:
        for e in EYES:
            if in_round_rect(x, y, *e):
                return CYAN
    # bounding box shortcut: far from the outline and outside -> background
    if edge_dist(x, y) <= STROKE / 2:
        return AMBER
    return BG  # fill and background are the same colour


def render():
    s = VIEW_W / SIZE
    px = []
    for j in range(SIZE):
        row = []
        for i in range(SIZE):
            acc = [0, 0, 0]
            for sj in range(SS):
                for si in range(SS):
                    x = VIEW_X + (i + (si + 0.5) / SS) * s
                    y = VIEW_Y + (j + (sj + 0.5) / SS) * s
                    c = sample(x, y)
                    acc[0] += c[0]; acc[1] += c[1]; acc[2] += c[2]
            n = SS * SS
            row.append((round(acc[0] / n), round(acc[1] / n), round(acc[2] / n)))
        px.append(row)
    return px


def rgb565(c):
    return ((c[0] >> 3) << 11) | ((c[1] >> 2) << 5) | (c[2] >> 3)


def write_c(px, path, name="latiddo_heart"):
    data = b"".join(struct.pack("<H", rgb565(c)) for row in px for c in row)
    lines = []
    for k in range(0, len(data), 24):
        lines.append("    " + ", ".join("0x%02x" % b for b in data[k:k + 24]) + ",")
    path.write_text(
        "// Generated by tools/gen_heart.py - do not edit.\n"
        "// Latiddo heart%s, %dx%d RGB565 (little endian), background #0c0e1a.\n"
        "#include <lvgl.h>\n\n"
        "static const uint8_t %s_map[] = {\n%s\n};\n\n"
        "const lv_image_dsc_t %s = {\n"
        "    .header = {\n"
        "        .magic = LV_IMAGE_HEADER_MAGIC,\n"
        "        .cf = LV_COLOR_FORMAT_RGB565,\n"
        "        .flags = 0,\n"
        "        .w = %d,\n"
        "        .h = %d,\n"
        "        .stride = %d,\n"
        "        .reserved_2 = 0,\n"
        "    },\n"
        "    .data_size = sizeof(%s_map),\n"
        "    .data = %s_map,\n"
        "    .reserved = NULL,\n"
        "    .reserved_2 = NULL,\n"
        "};\n" % (" with the eyes of «Contento»" if name.endswith("happy")
                  else " with the eyes of a fright" if name.endswith("scared") else "", SIZE, SIZE, name,
                  "\n".join(lines), name, SIZE, SIZE, SIZE * 2, name, name),
        encoding="utf-8", newline="\n")


def write_png(px, path):
    raw = b"".join(b"\x00" + bytes(v for c in row for v in c) for row in px)
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", SIZE, SIZE, 8, 2, 0, 0, 0)) \
        + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    pathlib.Path(path).write_bytes(png)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--png", help="also write a PNG preview")
    ap.add_argument("--happy", action="store_true", help="the eyes of «Contento»: latiddo_heart_happy.c")
    ap.add_argument("--scared", action="store_true", help="the eyes of a fright: latiddo_heart_scared.c")
    ap.add_argument("--app-icon", action="store_true",
                    help="0.6.13: portal/icon-192.png, the portal's icon as an app (gen_portal.py embeds it)")
    a = ap.parse_args()
    HAPPY_MODE = a.happy
    SCARED_MODE = a.scared
    if a.app_icon:
        SIZE = 192
        out = pathlib.Path(__file__).resolve().parent.parent / "portal" / "icon-192.png"
        write_png(render(), out)
        print("wrote", out)
        raise SystemExit(0)
    px = render()
    name = "latiddo_heart_scared" if a.scared else "latiddo_heart_happy" if a.happy else "latiddo_heart"
    out = pathlib.Path(__file__).resolve().parent.parent / (name + ".c")
    write_c(px, out, name)
    print("wrote", out)
    if a.png:
        write_png(px, a.png)
        print("wrote", a.png)
