"""aviso.gif: the reminder face. Same heart, colours, K=1.375 mapping, fixed palette and capture method as
render_caras11.py / render_reposo4.py (headless Edge, 80 ms frames, no dithering, 240x240, infinite loop).

Expression of the "Te busca" scene (idle_search) at its peak: heart x1.08, big cyan eyes rx7 ry10 at
(59,61) / (81,61) with a black glint r2.5, small dot mouth; a soft heartbeat, and the amber question mark
(#FFB000) top right blinking about once a second.

  python render_aviso.py OUT_DIR
"""
import io, pathlib, sys
from playwright.sync_api import sync_playwright
from PIL import Image

HERE = pathlib.Path(__file__).resolve().parent
OUT = pathlib.Path(sys.argv[1])
_src = (HERE / 'render_caras11.py').read_text(encoding='utf-8')
_src = _src[:_src.index('OUT.mkdir(')]
_argv = sys.argv; sys.argv = ['x', str(OUT)]
G = {'__name__': 'caras11'}; exec(_src, G); sys.argv = _argv
ml, mr, mc, circ, svg_for = G['ml'], G['mr'], G['mc'], G['circ'], G['svg_for']
C, AM, K = G['C'], G['AM'], G['K']
hexrgb, fixed_palette = G['hexrgb'], G['fixed_palette']
FRAME = 80
LOOP = 1920                      # 24 frames: one soft beat, two blinks of the question mark


def ellipse(x, y, rx, ry, m, col=C):
    cx, cy = m(x, y)
    return f'<ellipse cx="{cx:.2f}" cy="{cy:.2f}" rx="{rx * K:.2f}" ry="{ry * K:.2f}" fill="{col}"/>'


def amb(d, w=3.2):
    return (f'<path d="{d}" fill="none" stroke="{AM}" stroke-width="{w}" stroke-linecap="round" '
            f'stroke-linejoin="round"/>')


# as render_reposo4.scene_search, eyes looking straight ahead
FACE = (ellipse(59, 61, 7, 10, ml) + ellipse(81, 61, 7, 10, mr)
        + ellipse(56.5, 57.5, 2.5, 2.5, ml, col='#000') + ellipse(78.5, 57.5, 2.5, 2.5, mr, col='#000')
        + circ(70, 79, 1.6, mc))
QMARK = (f'<g class="qm">{amb("M134 -6 Q134 -14 141 -14 Q148 -14 148 -7 Q148 -2 141 1 L141 5")}'
         f'<circle cx="141" cy="11" r="2.2" fill="{AM}"/></g>')
CSS = ('html,body{margin:0;background:#000}svg{display:block}'
       '.mv{transform-box:fill-box;transform-origin:50% 55%;transform:scale(1.08)}'
       '.hb{transform-box:fill-box;transform-origin:50% 55%;animation:soft 1920ms ease-in-out infinite}'
       '@keyframes soft{0%,55%,100%{transform:scale(1)}14%{transform:scale(1.04)}24%{transform:scale(.99)}'
       '36%{transform:scale(1.025)}}'
       # question mark: 640 ms on, 320 ms off, twice per loop
       '.qm{animation:qm 960ms step-end infinite}@keyframes qm{0%{opacity:1}62.5%{opacity:0}}')
PAL = fixed_palette(G['AMB_ON_BLACK'] + [(hexrgb(C), (0, 0, 0), 3)])

OUT.mkdir(parents=True, exist_ok=True)
with sync_playwright() as pw:
    b = pw.chromium.launch(channel="msedge")
    pg = b.new_page(viewport={"width": 240, "height": 240})
    pg.set_content(f"<!doctype html><html><head><style>{CSS}</style></head><body>{svg_for(FACE, QMARK)}</body></html>")
    pg.evaluate("document.getAnimations().forEach(a => a.pause())")
    frames = []
    for i in range(LOOP // FRAME):
        pg.evaluate(f"document.getAnimations().forEach(a => a.currentTime = {i * FRAME})")
        frames.append(Image.open(io.BytesIO(pg.screenshot())).convert('RGB'))
    b.close()

(OUT / 'frames').mkdir(exist_ok=True)
for i, f in enumerate(frames):
    f.save(OUT / 'frames' / f'aviso_{i:03d}.png')
q = [f.quantize(palette=PAL, dither=Image.Dither.NONE) for f in frames]
p = OUT / 'aviso.gif'
q[0].save(p, save_all=True, append_images=q[1:], duration=FRAME, loop=0, optimize=True, disposal=1)
g = Image.open(p)
used = len(set(c for f in q for _, c in f.getcolors(256)))
print(f'aviso.gif {p.stat().st_size} B | {len(frames)} frames captured, {g.n_frames} in file | {LOOP} ms loop'
      f' | {used} colours | loop={g.info.get("loop")} | {g.size}')
