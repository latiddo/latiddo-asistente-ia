"""Captures the web's «Reposo» face (borradores/robot faceSVG, k:'reposo') with a headless browser and
writes a looping 240x240 GIF on black. Loop = 4.4 s (two 2.2 s beats); the blink is stretched from 4.5 s
to 4.4 s so the loop closes cleanly. 55 frames x 80 ms (12.5 fps)."""
import io, pathlib, sys
from playwright.sync_api import sync_playwright
from PIL import Image
OUT = pathlib.Path(sys.argv[1]); COLORS = int(sys.argv[2]) if len(sys.argv) > 2 else 64
N, LOOP_MS = 55, 4400
HEART = 'M80 100 C26 66 18 38 38 20 C54 8 72 14 80 30 C88 14 106 8 122 20 C142 38 134 66 80 100 Z'
C, A = '#7df0ff', '#E69500'
eyes = f'<g class="ey"><rect x="58" y="34" width="12" height="22" rx="6" fill="{C}"/><rect x="90" y="34" width="12" height="22" rx="6" fill="{C}"/></g>'
svg = f'''<svg class="face f-reposo" viewBox="0 0 240 240" width="240" height="240">
  <g transform="translate(31 47) scale(1.35)"><g class="hb">
    <path d="{HEART}" transform="translate(-14 0)" fill="#0c0e1a" stroke="{A}" stroke-width="6" stroke-linejoin="round"/>
    <g transform="translate(-14 0)">{eyes}</g>
  </g></g></svg>'''
css = '''html,body{margin:0;background:#000}svg{display:block}
.face .hb{transform-box:fill-box;transform-origin:50% 55%}
.face .ey{transform-box:fill-box;transform-origin:center}
@keyframes beat{0%,50%,100%{transform:scale(1)}12%{transform:scale(1.08)}22%{transform:scale(.98)}34%{transform:scale(1.05)}}
@keyframes lids{0%,90%,100%{transform:scaleY(1)}93%{transform:scaleY(.1)}96%{transform:scaleY(1)}}
.f-reposo .hb{animation:beat 2.2s ease-in-out infinite}
.f-reposo .ey{animation:lids 4.4s infinite}'''
frames = []
with sync_playwright() as p:
    b = p.chromium.launch(channel="msedge")
    pg = b.new_page(viewport={"width": 240, "height": 240})
    pg.set_content(f"<!doctype html><html><head><style>{css}</style></head><body>{svg}</body></html>")
    pg.evaluate("document.getAnimations().forEach(a => a.pause())")
    for i in range(N):
        t = i * LOOP_MS / N
        pg.evaluate(f"document.getAnimations().forEach(a => a.currentTime = {t})")
        frames.append(Image.open(io.BytesIO(pg.screenshot())).convert("RGB"))
    b.close()
# one shared palette for every frame (no dithering: flat colours compress better)
strip = Image.new("RGB", (240, 240 * N))
for i, f in enumerate(frames): strip.paste(f, (0, 240 * i))
pal = strip.quantize(colors=COLORS, method=getattr(Image.Quantize, sys.argv[3] if len(sys.argv) > 3 else "MEDIANCUT"), dither=Image.Dither.NONE)
q = [f.quantize(palette=pal, dither=Image.Dither.NONE) for f in frames]
q[0].save(OUT, save_all=True, append_images=q[1:], duration=LOOP_MS // N, loop=0, optimize=True, disposal=1)
g = Image.open(OUT)
print(OUT.name, OUT.stat().st_size, "bytes | colors", COLORS, "| frames in file", getattr(g, "n_frames", 1), "| captured", N, "| size", g.size, "| loop", g.info.get("loop"))
