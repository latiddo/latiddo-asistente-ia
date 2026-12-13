"""Copy LVGL 9.5's qrcodegen (Nayuki, MIT) into latiddo-common with latiddo_qr_* names.

  python make_qr.py LVGL_DIR"""
import sys
import pathlib
SRC = pathlib.Path(sys.argv[1]) / "src" / "libs" / "qrcode"
DST = pathlib.Path(__file__).resolve().parents[1]  # latiddo-common
NOTE = ("/*\n * Latiddo: copy of the QR Code generator bundled with LVGL 9.5 (src/libs/qrcode),\n"
        " * renamed qrcodegen_* -> latiddo_qr_* so it does not clash with the other copies in the\n"
        " * firmware (LVGL's, only with LV_USE_QRCODE, and esp_emote_gfx's, always linked).\n */\n")

h = (SRC / "qrcodegen.h").read_text(encoding="utf-8")
assert h.count('#include "../../../lvgl.h"\n#ifdef LV_USE_QRCODE\n') == 1
h = h.replace('#include "../../../lvgl.h"\n#ifdef LV_USE_QRCODE\n', '#include <lvgl.h>\n')
assert h.rstrip().endswith("#endif")
h = h.rstrip()[: -len("#endif")].rstrip() + "\n"          # drop the LV_USE_QRCODE #endif
h = h.replace("qrcodegen_", "latiddo_qr_")

c = (SRC / "qrcodegen.c").read_text(encoding="utf-8")
for old, new in [('#include "qrcodegen.h"\n#include "../../misc/lv_assert.h"\n', '#include "latiddo_qr.h"\n'),
                 ("#if LV_USE_QRCODE\n", "")]:
    assert c.count(old) == 1, old
    c = c.replace(old, new)
assert c.rstrip().endswith("#endif")
c = c.rstrip()[: -len("#endif")].rstrip() + "\n"
c = c.replace("qrcodegen_", "latiddo_qr_")

(DST / "latiddo_qr.h").write_text(NOTE + h, encoding="utf-8", newline="\n")
(DST / "latiddo_qr.c").write_text(NOTE + c, encoding="utf-8", newline="\n")
print("ok", c.count("latiddo_qr_"), "qrcodegen left:", c.count("qrcodegen"), h.count("qrcodegen"))
