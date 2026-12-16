"""Builds the desktop LVGL preview of latiddo_ui.cc with zig and renders the screens to PNG.

  python build.py LVGL_DIR FONTS_DIR [MAIN.cc]

LVGL_DIR: LVGL 9.5 sources (the folder with src/). FONTS_DIR: font_noto_sans_basic_{16,20,30}_4.c
(from the 78/xiaozhi-fonts component). MAIN: preview.cc (default), wifi_screens.cc, draw_screens.cc, info_screens.cc, claude_notices.cc, modes_screens.cc, noserver_screens.cc. zig from pip: python -m pip install ziglang."""
import concurrent.futures as cf
import pathlib
import struct
import subprocess
import sys
import zlib

import os
HERE = pathlib.Path(__file__).parent
LV = pathlib.Path(sys.argv[1])
FONTS = pathlib.Path(sys.argv[2])
BOARD = HERE.parents[1]  # latiddo-common
OBJ = HERE / "obj"  # build output (not in git)
import os
UIDIR = pathlib.Path(os.environ.get("UIDIR", str(BOARD)))
MAIN = sys.argv[3] if len(sys.argv) > 3 else "preview.cc"
OBJ.mkdir(exist_ok=True)
ZIG = [sys.executable, "-m", "ziglang"]
INC = ["-I", str(HERE), "-I", str(LV), "-I", str(UIDIR), "-I", str(BOARD), "-DLV_CONF_INCLUDE_SIMPLE", "-DLV_LVGL_H_INCLUDE_SIMPLE"]

c_files = [p for p in (LV / "src").rglob("*.c")]
c_files += list(FONTS.glob("font_noto_sans_basic_*_4.c")) + [BOARD / "latiddo_heart.c", BOARD / "latiddo_qr.c"]
# The info screens: their fonts and weather icons (generated .c files in latiddo-common)
c_files += sorted(BOARD.glob("latiddo_font_*.c")) + [BOARD / "latiddo_weather_icons.c"]
# claude_notices.cc: the frames of the faces (gen_faces.py writes obj/preview_faces.c)
c_files += sorted(OBJ.glob("preview_*.c"))
c_files += [BOARD / "latiddo_claude_images.c"]   # the warning sign and the still wink
c_files += [BOARD / "latiddo_flight_icons.c"]    # the planes of the flight mode
cc_files = [UIDIR / "latiddo_ui.cc", UIDIR / "latiddo_info_ui.cc", UIDIR / "latiddo_modes_ui.cc",
            BOARD / "latiddo_flight_rules.cc", UIDIR / "latiddo_menu_ui.cc", BOARD / "latiddo_menu.cc", HERE / MAIN]
cc_files += [UIDIR / "latiddo_game_ui.cc"]  # «Reflejos» (0.6.8)
cc_files += [BOARD / "latiddo_server_rules.cc"]  # «No encuentro mi servidor» (0.6.30)
cc_files += [BOARD / "latiddo_draw_rules.cc", UIDIR / "latiddo_draw_ui.cc"]  # self.screen.draw (0.6.31)
c_files += [BOARD / "latiddo_heart_happy.c"]  # its heart on a new record
c_files += [BOARD / "latiddo_heart_scared.c"]  # its heart on a false start (0.6.13)


def compile_one(src):
    import zlib as _z
    out = OBJ / ("%08x_%s.o" % (_z.crc32(str(src).encode()), src.stem))
    if out.exists() and out.stat().st_mtime > src.stat().st_mtime and src.suffix == ".c" and src.parent != FONTS and src.name != "latiddo_heart.c":
        return out
    tool = "cc" if src.suffix == ".c" else "c++"
    std = ["-std=gnu11"] if src.suffix == ".c" else ["-std=gnu++20"]
    r = subprocess.run(ZIG + [tool, "-c", "-O1", "-w"] + std + INC + [str(src), "-o", str(out)],
                       capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"FAILED {src}\n{r.stderr[-4000:]}")
    return out


with cf.ThreadPoolExecutor(12) as ex:
    objs = list(ex.map(compile_one, c_files + cc_files))
exe = HERE / (MAIN.replace(".cc", "") + ".exe")
rsp = HERE / "link.rsp"
rsp.write_text(chr(10).join('"%s"' % str(o).replace(chr(92), "/") for o in objs), encoding="utf-8")
r = subprocess.run(ZIG + ["c++", "-o", str(exe), "@" + str(rsp)], capture_output=True, text=True)
if r.returncode:
    raise SystemExit("LINK FAILED\n" + r.stderr[-4000:])
# the previews print «» and accents: UTF-8 both ways, whatever the console
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
r = subprocess.run([str(exe)], cwd=HERE, capture_output=True, encoding="utf-8", errors="replace")
print(r.stdout, r.stderr[-2000:])
if r.returncode:
    raise SystemExit(f"preview exited {r.returncode}")


def to_png(raw, png, scale=2):
    data = (HERE / raw).read_bytes()
    px = struct.unpack("<%dH" % (240 * 240), data)
    rows = []
    for y in range(240):
        line = bytearray()
        for x in range(240):
            v = px[y * 240 + x]
            r_, g_, b_ = (v >> 11) & 31, (v >> 5) & 63, v & 31
            rgb = bytes(((r_ << 3) | (r_ >> 2), (g_ << 2) | (g_ >> 4), (b_ << 3) | (b_ >> 2)))
            line += rgb * scale
        for _ in range(scale):
            rows.append(b"\x00" + bytes(line))
    w = h = 240 * scale
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    (HERE / png).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                             + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))
    print("png", png)


# preview.cc: its fixed list; any other program: every "wrote NAME.raw" it printed
names = ["boot", "boot_beat", "boot_long", "wifi", "activation", "cleared"] if MAIN == "preview.cc" else [
    line.split()[1][:-4] for line in r.stdout.splitlines() if line.startswith("wrote ") and line.endswith(".raw")]
for n in names:
    to_png(n + ".raw", n + ".png")
