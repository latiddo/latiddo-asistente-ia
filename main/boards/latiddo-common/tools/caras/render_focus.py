"""Focus mode faces: focus.gif, descanso.gif, bloque_hecho.gif. Same heart, colours, K=1.375 mapping, fixed
palette and capture method as render_caras11.py / render_aviso.py (headless Edge, 240x240, no dithering).

Layout for the Focus screen: the heart is smaller and higher, 72 % of the normal size (scale 1.35 * 0.72),
centred on x=120 with its centre (bbox of the outline) at y~104. The band y >= 180 stays background colour:
the firmware draws the countdown and a progress bar there. The 24 px status bar is drawn by the firmware.

Frames are sampled every STEP ms and identical consecutive frames are merged into one longer frame (the
firmware's LvglGif honours each frame's own delay), so the files have few frames.

  focus.gif         concentrated: each eye a thin cyan ring (r 13 px at the normal face size) with a filled
                    cyan pupil (r ~6.5 px) resting down and to the LEFT, as if looking at something on the
                    desk; it stays there almost all the time. A slow blink (half, closed, half, open) about
                    every 6 s, and once per loop a quick look back to the centre-bottom that slides slowly
                    back to the side. Small straight mouth. Loop. (v1 flat upper lid looked angry; v2 read
                    left to right and moved too much.)
  descanso.gif      closed relaxed eyes (soft cyan arcs, thicker than v1), gentle smile; very slow breathing (heart 1 -> 1.025).
                    Loop.
  bloque_hecho.gif  happy face (marked arcs and a smile) and two heartbeats. One pass: written WITHOUT the
                    NETSCAPE loop block, like the idle scenes; it stops on its last frame (heart at rest).

  python render_focus.py OUT_DIR [names...]     (names: only those GIFs, e.g. focus)
"""
import io, math, pathlib, sys
from playwright.sync_api import sync_playwright
from PIL import Image, ImageChops

HERE = pathlib.Path(__file__).resolve().parent
OUT = pathlib.Path(sys.argv[1])
ONLY = sys.argv[2:]
_src = (HERE / 'render_caras11.py').read_text(encoding='utf-8')
_src = _src[:_src.index('OUT.mkdir(')]
_argv = sys.argv; sys.argv = ['x', str(OUT)]
G = {'__name__': 'caras11'}; exec(_src, G); sys.argv = _argv
ml, mr, mc, line = G['ml'], G['mr'], G['mc'], G['line']
C, A, HEART = G['C'], G['A'], G['HEART']
fixed_palette = G['fixed_palette']

SMALL = 0.72                      # heart size against the normal faces
SCALE = 1.35 * SMALL
CENTRE = (120, 104)               # screen position of the centre of the heart outline's bbox
BAND_TOP = 180                    # firmware countdown + progress bar from here down
# Heart outline bbox in heart coordinates (after translate(-14 0)), measured in the browser below; the
# transform is computed from it so the centre lands exactly on CENTRE.


def svg(face, tx, ty):
    return f'''<svg viewBox="0 0 240 240" width="240" height="240">
  <g transform="translate({tx:.2f} {ty:.2f}) scale({SCALE:.4f})"><g class="hb">
    <path class="border" d="{HEART}" transform="translate(-14 0)" fill="#0c0e1a" stroke="{A}" stroke-width="6" stroke-linejoin="round"/>
    <g transform="translate(-14 0)">{face}</g>
  </g></g></svg>'''


# Focus eyes in heart coordinates (the normal faces draw the heart at scale 1.35, so 13 px -> 9.6)
EYE_R, PUPIL_R, RING_W = 13 / 1.35, 4.8, 2.0     # outer edge of the ring at r 13 px (normal size)
GAP = 0.35                         # the pupil never touches the ring
RHO = EYE_R - RING_W - PUPIL_R - GAP   # how far the pupil centre can go from the eye centre


def pupil_offset(dx):
    """The pupil rests in the lower part of the eye and slides along the lower arc as it moves sideways."""
    dx = max(-RHO, min(RHO, dx))
    return dx, (RHO * RHO - dx * dx) ** 0.5
MOUTH = f'<path d="M75 69 L85 69" stroke="{C}" stroke-width="4" stroke-linecap="round" fill="none"/>'


def focus_face(dx, sy):
    """dx: pupil shift (heart units, + = right); sy: eye height (1 open, <1 closing, 0 = a line)."""
    out = []
    for cx in (64, 96):
        cy = 45
        if sy == 0:
            out.append(f'<path d="M{cx - EYE_R:.2f} {cy + 1} H{cx + EYE_R:.2f}" stroke="{C}" stroke-width="3" '
                       f'stroke-linecap="round" fill="none"/>')
            continue
        out.append(f'<g transform="translate({cx} {cy}) scale(1 {sy}) translate({-cx} {-cy})">'
                   f'<circle cx="{cx}" cy="{cy}" r="{EYE_R - RING_W / 2:.2f}" fill="none" stroke="{C}" stroke-width="{RING_W}"/>'
                   f'<circle cx="{cx + pupil_offset(dx)[0]:.2f}" cy="{cy + pupil_offset(dx)[1]:.2f}" r="{PUPIL_R:.2f}" fill="{C}"/></g>')
    return ''.join(out) + MOUTH


# (pupil dx in heart units, at most RHO, eye height, ms). SIDE: down-left, where the pupils rest.
SIDE = -1.9
_BLINK = [(SIDE, .45, 100), (SIDE, 0, 160), (SIDE, .45, 100)]          # slow blink, then open again
FOCUS_SEQ = ([(SIDE, 1, 5400)] + _BLINK
             + [(SIDE, 1, 3200), (0, 1, 700), (-0.7, 1, 250), (-1.3, 1, 250), (SIDE, 1, 1400)]  # glance back
             + _BLINK)                                                   # ~12.9 s loop, blinks ~6 s apart


FACES = {
    # name: (face svg, css, step ms, length ms, loop)
    'focus': ('SEQ', '', 0, sum(ms for *_, ms in FOCUS_SEQ), True),
    'descanso': (
        line('M55 62 Q60 58.5 65 62', ml, 4.2) + line('M75 62 Q80 58.5 85 62', mr, 4.2)
        + line('M64 76 Q70 80 76 76', mc, 3.0),
        # breathing: 1 -> 1.025 -> 1 in 4.8 s (sampled every 400 ms: 12 frames)
        '.hb{transform-box:fill-box;transform-origin:50% 55%;animation:breathe 4800ms linear infinite}'
        '@keyframes breathe{' + ''.join(
            f'{p}%{{transform:scale({1 + 0.0125 * (1 - math.cos(2 * math.pi * p / 100)):.5f})}}'
            for p in range(0, 101, 5)) + '}',
        400, 4800, True),
    'bloque_hecho': (
        line('M53 65 Q60 53 67 65', ml, 4.4) + line('M73 65 Q80 53 87 65', mr, 4.4)
        + line('M61 75 Q70 86 79 75', mc, 3.4),
        # two beats (as the other faces' beat, twice), then rest
        '.hb{transform-box:fill-box;transform-origin:50% 55%;animation:beat2 1600ms ease-in-out 1 forwards}'
        '@keyframes beat2{0%,25%,50%,100%{transform:scale(1)}6%{transform:scale(1.08)}11%{transform:scale(.98)}'
        '17%{transform:scale(1.05)}31%{transform:scale(1.08)}36%{transform:scale(.98)}42%{transform:scale(1.05)}}',
        80, 1600, False),
}

BASE = 'html,body{margin:0;background:#000}svg{display:block}'
PAL = fixed_palette([])


def lowest_lit_row(img):
    px = img.load()
    for y in range(239, -1, -1):
        if any(px[x, y] != (0, 0, 0) for x in range(240)):
            return y
    return -1


def highest_lit_row(img):
    px = img.load()
    for y in range(240):
        if any(px[x, y] != (0, 0, 0) for x in range(240)):
            return y
    return -1


OUT.mkdir(parents=True, exist_ok=True)
with sync_playwright() as pw:
    b = pw.chromium.launch(channel="msedge")
    pg = b.new_page(viewport={"width": 240, "height": 240})
    # bbox of the outline (geometry only) in heart coordinates
    pg.set_content(f'<svg viewBox="0 0 240 240"><path id="h" d="{HEART}" transform="translate(-14 0)"/></svg>')
    bb = pg.evaluate("(() => { const b = document.getElementById('h').getBBox(); return [b.x - 14, b.y, b.width, b.height]; })()")
    cx, cy = bb[0] + bb[2] / 2, bb[1] + bb[3] / 2
    tx, ty = CENTRE[0] - cx * SCALE, CENTRE[1] - cy * SCALE
    print(f'heart bbox (heart coords) x {bb[0]:.1f}..{bb[0] + bb[2]:.1f} y {bb[1]:.1f}..{bb[1] + bb[3]:.1f}; '
          f'scale {SCALE:.4f}; translate({tx:.2f} {ty:.2f}); outline on screen y {ty + bb[1] * SCALE:.1f}..{ty + (bb[1] + bb[3]) * SCALE:.1f}')
    for name, (face, css, step, length, loop) in FACES.items():
        if ONLY and name not in ONLY:
            continue
        raw, steps = [], []
        if face == 'SEQ':
            for dx, sy, ms in FOCUS_SEQ:
                pg.set_content(f"<!doctype html><html><head><style>{BASE}</style></head><body>{svg(focus_face(dx, sy), tx, ty)}</body></html>")
                raw.append(Image.open(io.BytesIO(pg.screenshot())).convert('RGB')); steps.append(ms)
        else:
            pg.set_content(f"<!doctype html><html><head><style>{BASE}{css}</style></head><body>{svg(face, tx, ty)}</body></html>")
            pg.evaluate("document.getAnimations().forEach(a => a.pause())")
            times = list(range(0, length, step)) + ([] if loop else [length])
            for t in times:
                pg.evaluate(f"document.getAnimations().forEach(a => a.currentTime = {t})")
                raw.append(Image.open(io.BytesIO(pg.screenshot())).convert('RGB'))
                steps.append(step)
            if not loop:
                steps[-1] = 1000                     # last frame of a one-pass GIF: it stays there anyway
        q = [f.quantize(palette=PAL, dither=Image.Dither.NONE) for f in raw]
        # merge identical consecutive frames
        frames, durs = [], []
        for i, f in enumerate(q):
            d = steps[i]
            if frames and ImageChops.difference(frames[-1].convert('RGB'), f.convert('RGB')).getbbox() is None:
                durs[-1] += d
            else:
                frames.append(f); durs.append(d)
        (OUT / 'frames').mkdir(exist_ok=True)
        for old in (OUT / 'frames').glob(f'{name}_*.png'):
            old.unlink()
        for i, f in enumerate(frames):
            f.convert('RGB').save(OUT / 'frames' / f'{name}_{i:02d}.png')
        p = OUT / f'{name}.gif'
        kw = dict(save_all=True, append_images=frames[1:], duration=durs, optimize=True, disposal=1)
        if loop:
            kw['loop'] = 0
        frames[0].save(p, **kw)
        g = Image.open(p)
        lows = [lowest_lit_row(f.convert('RGB')) for f in frames]
        highs = [highest_lit_row(f.convert('RGB')) for f in frames]
        used = len(set(c for f in frames for _, c in f.getcolors(256)))
        print(f'{name}.gif {p.stat().st_size} B | {len(frames)} frames in file ({g.n_frames}) | durations {durs} ms'
              f' | {sum(durs) if loop else length} ms | loop block {b"NETSCAPE" in p.read_bytes()} | {used} colours'
              f' | lit rows {min(highs)}..{max(lows)} (gap to {BAND_TOP}: {BAND_TOP - 1 - max(lows)} px)')
    b.close()
