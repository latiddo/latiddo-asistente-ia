"""Frames of the robot's faces as LVGL RGB565 images, for the previews only (obj/preview_faces.c,
not in git): python gen_faces.py  (needs Pillow). claude_notices.cc draws the Claude notices on
the real faces: neutral.gif (Reposo) and the wink of winking.gif; modes_screens.cc the flight
mode on descanso.gif and bloque_hecho.gif; noserver_screens.cc «No encuentro mi servidor» on
sleepy.gif (frame 25 of 50)."""
import pathlib
from PIL import Image

HERE = pathlib.Path(__file__).parent
EMOJI = HERE.parents[1] / "emoji"
OUT = HERE / "obj" / "preview_faces.c"
FACES = [("latiddo_preview_neutral", "neutral.gif", 0), ("latiddo_preview_descanso", "descanso.gif", 0),
         ("latiddo_preview_bloque_hecho", "bloque_hecho.gif", 6),
         ("latiddo_preview_sleepy", "sleepy.gif", 25)]  # «No encuentro mi servidor»: still at 50 %
lines = ['#include "lvgl.h"', ""]
for name, gif, frame in FACES:
    im = Image.open(EMOJI / gif)
    im.seek(frame)
    rgb = im.convert("RGB").resize((240, 240))
    data = bytearray()
    for r, g, b in rgb.getdata():
        v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
        data += bytes((v & 0xFF, v >> 8))
    lines.append(f"static const uint8_t {name}_map[] = {{")
    for i in range(0, len(data), 24):
        lines.append("    " + ", ".join(str(x) for x in data[i:i + 24]) + ",")
    lines.append("};")
    lines.append(f"const lv_image_dsc_t {name} = {{")
    lines.append("    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .flags = 0, .w = 240, .h = 240, .stride = 480},")
    lines.append(f"    .data_size = {len(data)},")
    lines.append(f"    .data = {name}_map,")
    lines.append("};")
    lines.append("")
OUT.parent.mkdir(exist_ok=True)
OUT.write_text("\n".join(lines), encoding="utf-8")
print("wrote", OUT)
