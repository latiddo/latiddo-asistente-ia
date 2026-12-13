"""Renders the web's «Reposo» face (heart + eyes, no background) to a 128x128 transparent PNG."""
import pathlib, struct, sys
from playwright.sync_api import sync_playwright
OUT = pathlib.Path(sys.argv[1])
HEART = 'M80 100 C26 66 18 38 38 20 C54 8 72 14 80 30 C88 14 106 8 122 20 C142 38 134 66 80 100 Z'
C, A = '#7df0ff', '#E69500'
# Same drawing as faceSVG() for k:'reposo' in borradores/robot/index.html, without the background rect.
# Heart spans about x 4..128, y 8..100 after translate(-14 0): a 132-unit square viewBox (heart plus stroke) centred on it.
svg = f'''<svg xmlns="http://www.w3.org/2000/svg" width="128" height="128" viewBox="0 -12 132 132">
  <g transform="translate(-14 0)">
    <path d="{HEART}" fill="#0c0e1a" stroke="{A}" stroke-width="6" stroke-linejoin="round"/>
    <rect x="58" y="34" width="12" height="22" rx="6" fill="{C}"/><rect x="90" y="34" width="12" height="22" rx="6" fill="{C}"/>
  </g></svg>'''
html = f'<!doctype html><html><head><style>html,body{{margin:0;background:transparent}}svg{{display:block}}</style></head><body>{svg}</body></html>'
with sync_playwright() as p:
    b = p.chromium.launch(channel="msedge")
    pg = b.new_page(viewport={"width": 128, "height": 128})
    pg.set_content(html)
    pg.locator("svg").screenshot(path=str(OUT), omit_background=True)
    b.close()
d = OUT.read_bytes(); w, h = struct.unpack(">II", d[16:24]); bit, ctype = d[24], d[25]
print(OUT.name, len(d), "bytes", f"{w}x{h}", "bitdepth", bit, "colortype", ctype, "(6 = RGBA)")
(OUT.parent / "neutral-preview.svg").write_text(svg, encoding="utf-8")
