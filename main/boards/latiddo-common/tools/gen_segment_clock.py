#!/usr/bin/env python3
"""Generate latiddo_font_segments_52.c: the 7-segment clock of the «Inicio» info screen.

An own design (no third-party font): each digit is drawn from its lit segments, hexagonal
bars with pointed ends and a small gap between them, upright, 29x52 px in a 33 px cell; ':'
is two square dots in a 14 px cell. Only 0-9 and ':'. Drawn with 4x4 supersampling into an
LVGL 9 font (4 bpp); pure Python, no dependencies.

    python gen_segment_clock.py [--png sheet.png]
"""
import pathlib
import struct
import sys
import zlib

from gen_info_fonts import write_font

W, H = 29, 52        # glyph box
ADV = 33             # digit cell
T = 7.0              # segment thickness
GAP = 1.1            # space between two segments
COLON_ADV = 14
SS = 4

SEGMENTS = {
    "0": "abcdef", "1": "bc", "2": "abged", "3": "abgcd", "4": "fgbc",
    "5": "afgcd", "6": "afgedc", "7": "abc", "8": "abcdefg", "9": "abcdfg",
}


def hbar(x0, x1, yc):
    h = T / 2
    return [(x0, yc), (x0 + h, yc - h), (x1 - h, yc - h), (x1, yc), (x1 - h, yc + h), (x0 + h, yc + h)]


def vbar(xc, y0, y1):
    h = T / 2
    return [(xc, y0), (xc + h, y0 + h), (xc + h, y1 - h), (xc, y1), (xc - h, y1 - h), (xc - h, y0 + h)]


def segment(name):
    h = T / 2
    left, right = h, W - h
    top, mid, bottom = h, H / 2, H - h
    return {
        "a": hbar(left + GAP, right - GAP, top),
        "g": hbar(left + GAP, right - GAP, mid),
        "d": hbar(left + GAP, right - GAP, bottom),
        "f": vbar(left, top + GAP, mid - GAP),
        "b": vbar(right, top + GAP, mid - GAP),
        "e": vbar(left, mid + GAP, bottom - GAP),
        "c": vbar(right, mid + GAP, bottom - GAP),
    }[name]


def inside(poly, x, y):
    c = False
    for i in range(len(poly)):
        (xa, ya), (xb, yb) = poly[i], poly[i - 1]
        if (ya > y) != (yb > y) and x < (xb - xa) * (y - ya) / (yb - ya) + xa:
            c = not c
    return c


def render(polys, w, h):
    """4-bit coverage, row by row"""
    out = []
    for py in range(h):
        for px in range(w):
            hits = 0
            for sy in range(SS):
                for sx in range(SS):
                    x, y = px + (sx + 0.5) / SS, py + (sy + 0.5) / SS
                    if any(inside(p, x, y) for p in polys):
                        hits += 1
            out.append(round(hits * 15 / (SS * SS)))
    return out


def glyphs():
    g = {}
    for d, segs in SEGMENTS.items():
        g[d] = (render([segment(s) for s in segs], W, H), W, H, (ADV - W) // 2, 0, ADV)
    # ':' two square dots, centred on the upper and the lower half
    dot = T
    cw = int(dot)
    polys = [[(0, y), (dot, y), (dot, y + dot), (0, y + dot)] for y in (H * 0.28 - dot / 2, H * 0.72 - dot / 2)]
    g[":"] = (render(polys, cw, H), cw, H, (COLON_ADV - cw) // 2, 0, COLON_ADV)
    return g


def png(path, g):
    """The glyphs side by side, white on black, 3x"""
    scale = 3
    order = "0123456789:"
    total = sum(g[c][5] for c in order)
    rows = []
    for y in range(H):
        line = bytearray()
        for c in order:
            px, w, h, ox, _, adv = g[c]
            for x in range(adv):
                gx = x - ox
                v = px[y * w + gx] * 17 if 0 <= gx < w else 0
                line += bytes((v, v, v)) * scale
        for _ in range(scale):
            rows.append(b"\x00" + bytes(line))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    pathlib.Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", total * scale, H * scale, 8, 2, 0, 0, 0))
                                   + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))
    print("sheet", path)


def main():
    g = glyphs()
    # Line: the digits and 4 px above and below; the baseline at the bottom of the digits
    write_font("latiddo_font_segments_52", "Latiddo 7-segment clock (own design), 52 px", g, H + 8, 4, equal_digits=False)
    if len(sys.argv) == 3 and sys.argv[1] == "--png":
        png(sys.argv[2], g)


if __name__ == "__main__":
    main()
