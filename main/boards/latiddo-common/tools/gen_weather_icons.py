#!/usr/bin/env python3
"""Generate latiddo_weather_icons.c: the weather icons of the «Inicio» info screen.

44x44 LVGL images, RGB565A8 (colour, then alpha: they sit on any background), drawn from
simple shapes (discs, capsules, a polygon) with 4x4 supersampling. Original drawings; pure
Python, no dependencies.

    python gen_weather_icons.py [--png sheet.png]
"""
import math
import pathlib
import struct
import sys
import zlib

SIZE = 44
SS = 4
OUT = pathlib.Path(__file__).resolve().parents[1] / "latiddo_weather_icons.c"

SUN = (0xFF, 0xC2, 0x33)
MOON = (0xF2, 0xE6, 0xB8)
CLOUD = (0xD5, 0xDA, 0xE3)
CLOUD_DARK = (0x9A, 0xA3, 0xB2)
STORM = (0x82, 0x8B, 0x9B)
FOG = (0xAE, 0xB6, 0xC2)
RAIN = (0x5A, 0xB4, 0xFF)
SNOW = (0xFF, 0xFF, 0xFF)
ERASE = None  # a layer that clears what is below (the gap between the sun and the cloud)


def disc(cx, cy, r):
    return lambda x, y: (x - cx) ** 2 + (y - cy) ** 2 <= r * r


def capsule(x0, y0, x1, y1, r):
    def inside(x, y):
        dx, dy = x1 - x0, y1 - y0
        t = max(0.0, min(1.0, ((x - x0) * dx + (y - y0) * dy) / (dx * dx + dy * dy or 1)))
        px, py = x0 + t * dx, y0 + t * dy
        return (x - px) ** 2 + (y - py) ** 2 <= r * r
    return inside


def polygon(pts):
    def inside(x, y):
        c = False
        for i in range(len(pts)):
            (xa, ya), (xb, yb) = pts[i], pts[i - 1]
            if (ya > y) != (yb > y) and x < (xb - xa) * (y - ya) / (yb - ya) + xa:
                c = not c
        return c
    return inside


def union(*shapes):
    return lambda x, y: any(s(x, y) for s in shapes)


def minus(a, b):
    return lambda x, y: a(x, y) and not b(x, y)


def cloud_shape(dx=0.0, dy=0.0, s=1.0):
    """make(d): the cloud, d px bigger all round (d > 0: the gap around it over the sun)"""
    def make(d=0.0):
        return union(
            disc(dx + 15 * s, dy + 28 * s, 7 * s + d),
            disc(dx + 24 * s, dy + 22 * s, 9.5 * s + d),
            disc(dx + 32 * s, dy + 27.5 * s, 7.5 * s + d),
            capsule(dx + 15 * s, dy + 30 * s, dx + 32 * s, dy + 30 * s, 5 * s + d),
        )
    return make


def sun_layers(cx, cy, r, ray_in, ray_out, width):
    rays = [capsule(cx + ray_in * math.cos(a), cy + ray_in * math.sin(a),
                    cx + ray_out * math.cos(a), cy + ray_out * math.sin(a), width)
            for a in (k * math.pi / 4 for k in range(8))]
    return [(union(disc(cx, cy, r), *rays), SUN)]


def moon_layers(cx, cy, r):
    return [(minus(disc(cx, cy, r), disc(cx + r * 0.55, cy - r * 0.45, r * 0.85)), MOON)]


def with_cloud_over(behind, cloud):
    return behind + [(cloud(1.8), ERASE), (cloud(0), CLOUD)]


UP = cloud_shape(0, -6)  # cloud for rain, snow and storm (room for what falls below)

ICONS = {
    "sun": sun_layers(22, 22, 9, 13.5, 19, 1.4),
    "moon": moon_layers(22, 22, 14),
    "partly_day": with_cloud_over(sun_layers(15, 15, 6.5, 9.5, 13.5, 1.2), cloud_shape(4, 5, 0.95)),
    "partly_night": with_cloud_over(moon_layers(15, 14, 10), cloud_shape(4, 5, 0.95)),
    "cloud": [(cloud_shape(0, 0)(0), CLOUD)],
    "fog": [(capsule(9, 14, 35, 14, 2.3), FOG), (capsule(6, 22, 38, 22, 2.3), FOG),
            (capsule(11, 30, 33, 30, 2.3), FOG)],
    "rain": [(UP(0), CLOUD_DARK)] + [(capsule(x, 33, x - 3, 40, 1.5), RAIN) for x in (16, 24, 32)],
    "snow": [(UP(0), CLOUD_DARK)] + [(disc(x, y, 2.3), SNOW) for x, y in ((15, 36), (23, 40), (31, 36))],
    "thunder": [(UP(0), STORM),
                (polygon([(26, 26), (17, 36), (22.5, 36), (19, 44), (29.5, 32), (24, 32), (28, 26)]), SUN)],
}


def render(layers):
    """[(r, g, b, a)] row by row, premultiplied average of the samples, then straight"""
    out = []
    n = SS * SS
    for py in range(SIZE):
        for px in range(SIZE):
            r = g = b = a = 0.0
            for sy in range(SS):
                for sx in range(SS):
                    x = px + (sx + 0.5) / SS
                    y = py + (sy + 0.5) / SS
                    col = None
                    for shape, colour in layers:
                        if shape(x, y):
                            col = colour  # ERASE (None) clears
                    if col is not None:
                        r += col[0]
                        g += col[1]
                        b += col[2]
                        a += 1
            if a:
                out.append((r / a, g / a, b / a, a / n))
            else:
                out.append((0, 0, 0, 0.0))
    return out


def c_image(name, px):
    colour = bytearray()
    alpha = bytearray()
    for r, g, b, a in px:
        v = ((int(r) >> 3) << 11) | ((int(g) >> 2) << 5) | (int(b) >> 3)
        colour += struct.pack("<H", v)
        alpha.append(round(a * 255))
    data = bytes(colour + alpha)
    rows = [", ".join("0x%02x" % x for x in data[i:i + 24]) for i in range(0, len(data), 24)]
    body = ",\n    ".join(rows)
    return f"""static const uint8_t {name}_map[] = {{
    {body}
}};

const lv_image_dsc_t {name} = {{
    .header = {{
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_RGB565A8,
        .flags = 0,
        .w = {SIZE},
        .h = {SIZE},
        .stride = {SIZE * 2},
        .reserved_2 = 0,
    }},
    .data_size = sizeof({name}_map),
    .data = {name}_map,
    .reserved = NULL,
    .reserved_2 = NULL,
}};
"""


def png(path, images):
    """A sheet of the icons over the screen background (black), 3x"""
    scale = 3
    w = SIZE * len(images) * scale
    h = SIZE * scale
    rows = []
    for y in range(SIZE):
        line = bytearray()
        for px in images:
            for x in range(SIZE):
                r, g, b, a = px[y * SIZE + x]
                line += bytes((round(r * a), round(g * a), round(b * a))) * scale
        for _ in range(scale):
            rows.append(b"\x00" + bytes(line))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    pathlib.Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                                   + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


def main():
    rendered = {name: render(layers) for name, layers in ICONS.items()}
    parts = ["// Generated by tools/gen_weather_icons.py - do not edit.\n"
             "// Weather icons of the info screens, 44x44 RGB565A8.\n"
             "#ifdef LV_LVGL_H_INCLUDE_SIMPLE\n#include \"lvgl.h\"\n#else\n#include <lvgl.h>\n#endif\n"]
    for name, px in rendered.items():
        parts.append(c_image("latiddo_wx_" + name, px))
    OUT.write_text("\n".join(parts), encoding="utf-8", newline="\n")
    print(f"{OUT.name}: {len(rendered)} icons, {len(rendered) * SIZE * SIZE * 3} bytes")
    if len(sys.argv) == 3 and sys.argv[1] == "--png":
        png(sys.argv[2], list(rendered.values()))
        print("sheet", sys.argv[2])


if __name__ == "__main__":
    main()
