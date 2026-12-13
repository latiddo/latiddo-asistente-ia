"""10 new Latiddo faces as looping GIFs, same method and geometry as neutral.gif (caras/render_gif.py):
240x240 black, heart #0c0e1a with #E69500 stroke 6, cyan #7df0ff features, captured with headless Edge,
one shared palette per GIF, no dithering, 80 ms frames.

The brief's coordinates are on a 140x140 face (eyes 8x16 at x56/x76, y54). They are mapped onto the
neutral.gif heart (web coords, eyes 12x22 at x58/x90, y34):
  - anything tied to an eye (eyes, brows, tear, cheeks) keeps its offset from that eye's centre,
    scaled by K, around the real eye centre (64,45) / (96,45);
  - everything else (mouths) is scaled by K around the face centre (ref 70,62 -> web 80,45).
K = 22/16 = 1.375, so a ref 8x16 eye becomes 11x22 (neutral: 12x22)."""
import io, os, pathlib, re, sys
from playwright.sync_api import sync_playwright
from PIL import Image

OUT = pathlib.Path(sys.argv[1])
ONLY = sys.argv[2:]  # optional subset of names
K = 1.375
C, A, AM, PINK = '#7df0ff', '#E69500', '#FFB000', '#FF7A7A'
HEART = 'M80 100 C26 66 18 38 38 20 C54 8 72 14 80 30 C88 14 106 8 122 20 C142 38 134 66 80 100 Z'
EYE_L, EYE_R, REF_L, REF_R = (64, 45), (96, 45), (60, 62), (80, 62)


def ml(x, y): return EYE_L[0] + (x - REF_L[0]) * K, EYE_L[1] + (y - REF_L[1]) * K
def mr(x, y): return EYE_R[0] + (x - REF_R[0]) * K, EYE_R[1] + (y - REF_R[1]) * K
def mc(x, y): return 80 + (x - 70) * K, 45 + (y - 62) * K


def P(d, m):
    """Map every absolute x,y pair of a path (M/L/Q/C/Z only) with m."""
    out, nums = [], []
    for tok in re.findall(r'[MLQCZ]|-?\d+(?:\.\d+)?', d):
        if tok.isalpha():
            out.append(tok)
        else:
            nums.append(float(tok))
            if len(nums) == 2:
                x, y = m(*nums); nums = []
                out.append(f'{x:.2f} {y:.2f}')
    return ' '.join(out)


def S(w): return f'{w * K:.2f}'          # stroke width from the 140 grid
def line(d, m, w, col=C, cls=''):
    return f'<path class="{cls}" d="{P(d, m)}" fill="none" stroke="{col}" stroke-width="{S(w)}" stroke-linecap="round" stroke-linejoin="round"/>'
def fill(d, m, col=C, cls=''): return f'<path class="{cls}" d="{P(d, m)}" fill="{col}"/>'
def rect(x, y, w, h, m, rx=4, cls=''):
    x0, y0 = m(x, y)
    return f'<rect class="{cls}" x="{x0:.2f}" y="{y0:.2f}" width="{w * K:.2f}" height="{h * K:.2f}" rx="{rx * K:.2f}" fill="{C}"/>'
def circ(cx, cy, r, m, stroke=None, col=C, cls=''):
    x, y = m(cx, cy)
    if stroke:
        return f'<circle class="{cls}" cx="{x:.2f}" cy="{y:.2f}" r="{r * K:.2f}" fill="none" stroke="{col}" stroke-width="{S(stroke)}"/>'
    return f'<circle class="{cls}" cx="{x:.2f}" cy="{y:.2f}" r="{r * K:.2f}" fill="{col}"/>'


# Neutral eyes exactly as neutral.gif (used where the brief says "ojo normal")
NEYE_L = f'<rect x="58" y="34" width="12" height="22" rx="6" fill="{C}"/>'
NEYE_R_RECT = f'<rect x="90" y="34" width="12" height="22" rx="6" fill="{C}"/>'
# small heart for the loving eyes: the face heart (bbox about x 24..136, y 13..100) scaled to ~22 wide
def mini_heart(cx, cy, cls):
    s = 22 / 112
    return (f'<g class="{cls}"><path d="{HEART}" fill="{C}" '
            f'transform="translate({cx} {cy}) scale({s:.4f}) translate(-80 -57)"/></g>')
# amber "Z" (sleepy) drawn as a path, 9 wide
def zee(x, y, s, cls):
    return (f'<path class="{cls}" d="M{x} {y} h{9*s:.1f} l{-9*s:.1f} {10*s:.1f} h{9*s:.1f}" fill="none" stroke="{AM}" '
            f'stroke-width="{2.6*s:.2f}" stroke-linecap="round" stroke-linejoin="round"/>')


BEAT = '@keyframes beat{0%,50%,100%{transform:scale(1)}12%{transform:scale(1.08)}22%{transform:scale(.98)}34%{transform:scale(1.05)}}'

FACES = {
  # name: (loop_ms, face svg inside the heart, extras outside the heart, css, colours)
  'happy': (3200,
    line('M54 64 Q60 55 66 64', ml, 4) + line('M74 64 Q80 55 86 64', mr, 4) + line('M62 76 Q70 84 78 76', mc, 3),
    '', '.hb{animation:beat 1.6s ease-in-out infinite}', ''),
  'laughing': (2400,
    line('M53 62 L60 56 L67 62', ml, 4) + line('M73 62 L80 56 L87 62', mr, 4) + fill('M60 72 L80 72 Q80 88 70 88 Q60 88 60 72 Z', mc),
    '', '.hb{animation:beat 1.2s ease-in-out infinite}'
        '.mv{animation:hop .6s ease-in-out infinite}@keyframes hop{0%,60%,100%{transform:translateY(0)}30%{transform:translateY(-5px)}}', ''),
  'loving': (2400,
    mini_heart(64, 45, 'eh') + mini_heart(96, 45, 'eh') + line('M64 78 Q70 83 76 78', mc, 3),
    '', '.hb{animation:beat 2.4s ease-in-out infinite}'
        '.eh{transform-box:fill-box;transform-origin:center;animation:eb 1.2s ease-in-out infinite}'
        '@keyframes eb{0%,60%,100%{transform:scale(1)}20%{transform:scale(1.25)}40%{transform:scale(.95)}}', ''),
  'winking': (4000,
    NEYE_L + f'<g class="ro">{NEYE_R_RECT}</g>' + line('M74 63 Q80 57 86 63', mr, 4, cls='rc') + line('M62 77 Q72 84 80 75', mc, 3),
    '', '.hb{animation:beat 2s ease-in-out infinite}'
        '.ro{animation:ro 4s step-end infinite}.rc{opacity:0;animation:rc 4s step-end infinite}'
        '@keyframes ro{0%{opacity:1}55%{opacity:0}80%{opacity:1}}@keyframes rc{0%{opacity:0}55%{opacity:1}80%{opacity:0}}', ''),
  'sad': (3200,
    line('M52 56 L66 52', ml, 3) + line('M88 56 L74 52', mr, 3) + rect(56, 60, 8, 12, ml) + rect(76, 60, 8, 12, mr)
    + fill('M60 74.5 Q57.6 78.5 58.3 80.3 Q60 82 61.7 80.3 Q62.4 78.5 60 74.5 Z', ml, cls='tear')
    + line('M62 84 Q70 77 78 84', mc, 3, cls='mouth'),
    # the tear leaves the eye and slides down, fading out while its lowest point is still above the
    # top of the mouth (its sketch position, bottom at 82, is already below the mouth top at 79)
    '', '.hb{animation:beat 3.2s ease-in-out infinite}'
        '.tear{animation:tear 3.2s linear infinite}'
        '@keyframes tear{0%{transform:translateY(-11px);opacity:0}10%{transform:translateY(-10.3px);opacity:1}'
        '58%{transform:translateY(-6.5px);opacity:1}76%{transform:translateY(-5px);opacity:0}100%{transform:translateY(-5px);opacity:0}}', ''),
  'surprised': (2400,
    circ(60, 60, 7, ml) + circ(80, 60, 7, mr) + circ(70, 81, 5, mc, stroke=3),
    '', '.hb{animation:pop 2.4s ease-out infinite}'
        '@keyframes pop{0%,8%{transform:scale(1)}14%{transform:scale(1.16)}26%{transform:scale(1.1)}50%,100%{transform:scale(1)}}', ''),
  'thinking': (2400,
    rect(59, 50, 8, 14, ml) + rect(79, 50, 8, 14, mr) + line('M64 80 L76 78', mc, 3),
    f'<circle class="d1" cx="132" cy="6" r="4" fill="{AM}"/><circle class="d2" cx="145" cy="-7" r="5.5" fill="{AM}"/>',
    '.hb{animation:beat 2.4s ease-in-out infinite}'
    '.d1{animation:d1 2.4s step-end infinite}.d2{animation:d2 2.4s step-end infinite}'
    '@keyframes d1{0%{opacity:0}17%{opacity:1}84%{opacity:0}}@keyframes d2{0%{opacity:0}50%{opacity:1}84%{opacity:0}}', 'amb'),
  'angry': (1600,
    line('M52 52 L66 58', ml, 3) + line('M88 52 L74 58', mr, 3) + rect(56, 61, 8, 10, ml) + rect(76, 61, 8, 10, mr)
    + line('M63 82 Q70 78 77 82', mc, 3),
    '', '.hb{animation:beat 1.6s ease-in-out infinite}'
        '.mv{animation:shake .32s linear infinite}'
        '@keyframes shake{0%,100%{transform:translate(0,0)}25%{transform:translate(1.3px,-.4px)}50%{transform:translate(-1.3px,.4px)}75%{transform:translate(.7px,.4px)}}', ''),
  'embarrassed': (4000,
    f'<g class="ck"><ellipse cx="{ml(53,73)[0]:.2f}" cy="{ml(53,73)[1]:.2f}" rx="{5*K:.2f}" ry="{3*K:.2f}" fill="{PINK}"/>'
    f'<ellipse cx="{mr(87,73)[0]:.2f}" cy="{mr(87,73)[1]:.2f}" rx="{5*K:.2f}" ry="{3*K:.2f}" fill="{PINK}"/></g>'
    + line('M54 62 Q60 68 66 62', ml, 4, cls='eye') + line('M74 62 Q80 68 86 62', mr, 4, cls='eye')
    + line('M63 80 Q66 77 69 80 Q72 83 75 80', mc, 3),
    '', '.hb{animation:beat 2s ease-in-out infinite}'
        # 6 opacity levels (step-end) so every level gets its own palette colour
        '.ck{animation:ck 4s step-end infinite}'
        '@keyframes ck{0%{opacity:.12}10%{opacity:.3}20%{opacity:.48}30%{opacity:.66}40%{opacity:.84}50%{opacity:1}'
        '80%{opacity:.66}90%{opacity:.3}}', 'pink'),
  'sleepy': (4000,
    line('M54 63 L66 63', ml, 4) + line('M74 63 L86 63', mr, 4) + circ(70, 80, 3, mc, stroke=2.2),
    zee(128, 4, 1.4, 'z1') + zee(128, 4, 1.4, 'z2'),
    '.hb{animation:beat 4s ease-in-out infinite}'
    '.z1,.z2{transform-box:fill-box;transform-origin:center;animation:zz 4s linear infinite}.z2{animation-delay:-2s}'
    '@keyframes zz{0%{transform:translate(0,6px) scale(.7);opacity:0}15%{opacity:1}'
    '75%{transform:translate(12px,-22px) scale(1.15);opacity:1}100%{transform:translate(15px,-28px) scale(1.2);opacity:0}}', 'amb'),
}

BASE_CSS = ('html,body{margin:0;background:#000}svg{display:block}'
            '.hb{transform-box:fill-box;transform-origin:50% 55%}' + BEAT)


def svg_for(face, extras):
    return f'''<svg viewBox="0 0 240 240" width="240" height="240">
  <g transform="translate(31 47) scale(1.35)"><g class="mv"><g class="hb">
    <path class="border" d="{HEART}" transform="translate(-14 0)" fill="#0c0e1a" stroke="{A}" stroke-width="6" stroke-linejoin="round"/>
    <g transform="translate(-14 0)">{face}</g>
  </g></g><g transform="translate(-14 0)">{extras}</g></g></svg>'''


def hexrgb(h): return tuple(int(h[i:i + 2], 16) for i in (1, 3, 5))


def fixed_palette(extra):
    """Exact colours + their edge blends, so no key colour drifts (MEDIANCUT merged #FFB000 into the
    border and turned the pink orange). extra: (colour, background, steps) pairs beyond the base set."""
    BLACK, FILL = (0, 0, 0), hexrgb('#0c0e1a')
    pairs = [(hexrgb(A), BLACK, 3), (hexrgb(A), FILL, 3), (hexrgb(C), FILL, 3)] + list(extra)
    cols = [BLACK, FILL]
    for c, bg, steps in pairs:
        cols.append(c)
        for k in range(1, steps + 1):
            t = k / (steps + 1)
            cols.append(tuple(round(bg[j] + (c[j] - bg[j]) * t) for j in range(3)))
    cols = list(dict.fromkeys(cols))
    img = Image.new('P', (1, 1))
    img.putpalette([v for c in cols for v in c] + [0] * (768 - 3 * len(cols)))
    return img


AMB_ON_BLACK = [(hexrgb(AM), (0, 0, 0), 3)]
PINK_ON_FILL = [(hexrgb(PINK), hexrgb('#0c0e1a'), 5)]


def render(pg,name, loop_ms, face, extras, css, colors):
    n = loop_ms // 80
    css += os.environ.get('CARAS_CHECK_CSS', '')
    pg.set_content(f"<!doctype html><html><head><style>{BASE_CSS}{css}</style></head><body>{svg_for(face, extras)}</body></html>")
    pg.evaluate("document.getAnimations().forEach(a => a.pause())")
    frames = []
    for i in range(n):
        pg.evaluate(f"document.getAnimations().forEach(a => a.currentTime = {i * 80})")
        frames.append(Image.open(io.BytesIO(pg.screenshot())).convert("RGB"))
    if os.environ.get('CARAS_CHECK_CSS'):
        for i, f in enumerate(frames): f.save(OUT / f'{name}_{i:02d}.png')
        return frames
    strip = Image.new("RGB", (240, 240 * n))
    for i, f in enumerate(frames): strip.paste(f, (0, 240 * i))
    pal = fixed_palette({'amb': AMB_ON_BLACK, 'pink': PINK_ON_FILL}.get(colors, []))
    q = [f.quantize(palette=pal, dither=Image.Dither.NONE) for f in frames]
    p = OUT / f'{name}.gif'
    q[0].save(p, save_all=True, append_images=q[1:], duration=80, loop=0, optimize=True, disposal=1)
    g = Image.open(p)
    used = len(set(c for f in q for _, c in f.getcolors(256)))
    print(f'{name}.gif {p.stat().st_size} B | frames {n} captured, {g.n_frames} in file | {loop_ms} ms loop | {used} colours used | loop={g.info.get("loop")}')
    return frames


OUT.mkdir(parents=True, exist_ok=True)
with sync_playwright() as pw:
    b = pw.chromium.launch(channel="msedge")
    pg = b.new_page(viewport={"width": 240, "height": 240})
    for name, (loop_ms, face, extras, css, colors) in FACES.items():
        if ONLY and name not in ONLY: continue
        render(pg, name, loop_ms, face, extras, css, colors)
    b.close()
