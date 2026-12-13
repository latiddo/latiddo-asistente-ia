#!/usr/bin/env python3
"""The bold "Claude" of «Claude te necesita» (latiddo_info_ui.cc, LatiddoClaudeUi::ShowNeeds):
../latiddo_font_claude_bold_60.c, an LVGL 9 font (4 bpp) with only the letters of "Claude".

Font: Noto Sans Bold (SIL Open Font License 1.1), the bold of the Noto Sans 30 px that writes
"te necesita" (font_noto_sans_basic_30_4 of 78/xiaozhi-fonts); Windows has it in
C:/Windows/Fonts/NotoSans-Bold.ttf. 60 px, twice "te necesita", as on the Pulse (cc_status.h:
"Claude" in TFT_eSPI Font 4 at size 2, "te necesita" at size 1); "Claude" is 206 px wide. Line
height and baseline: those of that font, doubled. Needs Pillow with FreeType (development only;
the generated .c file is in the repository):

    python gen_claude_font.py path/to/NotoSans-Bold.ttf
"""
import sys

from gen_info_fonts import glyph, write_font

SIZE = 60
LINE_HEIGHT, BASE_LINE = 86, 26   # font_noto_sans_basic_30_4 (.line_height 43, .base_line 13) x 2
TEXT = "Claude"


def main():
    from PIL import ImageFont

    if len(sys.argv) != 2:
        sys.exit(__doc__)
    font = ImageFont.truetype(sys.argv[1], SIZE)
    glyphs = {c: glyph(font, c) for c in set(TEXT)}
    write_font(f"latiddo_font_claude_bold_{SIZE}", f"Noto Sans Bold {SIZE} px (SIL Open Font License 1.1)",
               glyphs, LINE_HEIGHT, BASE_LINE, equal_digits=False)


if __name__ == "__main__":
    main()
