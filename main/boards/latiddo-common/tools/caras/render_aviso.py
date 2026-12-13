"""aviso.gif: the reminder face. Same heart, colours, K=1.375 mapping, fixed palette and capture method as
render_caras11.py / render_reposo4.py (headless Edge, 80 ms frames, no dithering, 240x240, infinite loop).

Expression of the "Te busca" scene (idle_search) at its peak: heart x1.08, big cyan eyes rx7 ry10 at
(59,61) / (81,61) with a black glint r2.5, small dot mouth; a soft heartbeat, and a small amber bell
(#FFB000) top right, outside the heart: filled body, bottom rim, small clapper below and a knob on top. It
swings +-14 deg around the knob (0.96 s per swing) and two short amber sound lines show on the side it
swings to. (v1, with a blinking question mark: render_aviso_v1_interrogante.py)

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
LOOP = 1920                      # 24 frames: one soft beat, one full swing of the bell (there and back)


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
# Bell in its own frame: (0,0) is the top of the knob, the pivot of the swing. Placed at (141,-16) in heart
# coordinates (where the question mark of idle_search is), outside the heart.
BELL = (f'<g class="bell"><circle cx="0" cy="2" r="2" fill="{AM}"/>'
        f'<path d="M-7 19 Q-6 14 -5.5 10 Q-4.5 4 0 4 Q4.5 4 5.5 10 Q6 14 7 19 Z" fill="{AM}"/>'
        f'{amb("M-8.5 19.5 L8.5 19.5", 2.6)}<circle cx="0" cy="22.6" r="2" fill="{AM}"/></g>')
LINES = (f'<g class="sl">{amb("M-11 9 L-15 7", 2)}{amb("M-11.5 14 L-16 14.5", 2)}</g>'
         f'<g class="sr">{amb("M11 9 L15 7", 2)}{amb("M11.5 14 L16 14.5", 2)}</g>')
QMARK = f'<g transform="translate(141 -16)">{BELL}{LINES}</g>'
CSS = ('html,body{margin:0;background:#000}svg{display:block}'
       '.mv{transform-box:fill-box;transform-origin:50% 55%;transform:scale(1.08)}'
       '.hb{transform-box:fill-box;transform-origin:50% 55%;animation:soft 1920ms ease-in-out infinite}'
       '@keyframes soft{0%,55%,100%{transform:scale(1)}14%{transform:scale(1.04)}24%{transform:scale(.99)}'
       '36%{transform:scale(1.025)}}'
       # bell: -14 deg (body to the right) -> +14 deg (body to the left) -> -14, around the knob
       '.bell{transform-box:view-box;transform-origin:0 0;animation:swing 1920ms ease-in-out infinite}'
       '@keyframes swing{0%,100%{transform:rotate(-14deg)}50%{transform:rotate(14deg)}}'
       # sound lines on the side the bell swings to, around each end of the swing
       '.sr{animation:sr 1920ms step-end infinite}@keyframes sr{0%{opacity:1}12.5%{opacity:0}87.5%{opacity:1}}'
       '.sl{animation:sl 1920ms step-end infinite}@keyframes sl{0%{opacity:0}37.5%{opacity:1}62.5%{opacity:0}}')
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
