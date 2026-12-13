"""4 idle scenes (one pass, no loop) for latiddo-proto, same heart, eyes, colours, K=1.375 mapping and
capture method as render_caras11.py (headless Edge, 80 ms frames, fixed exact palette, no dithering).

Each scene is one CSS timeline of D ms. Frames are captured at 0, 80, ..., D; the last frame is the state
at D. Scenes start exactly on the Reposo face (neutral.gif frame 0) and end on it, except idle_sleep, which
ends on sleepy.gif frame 0 (so the firmware can go on with sleepy.gif in a loop).

The GIFs are written WITHOUT the NETSCAPE loop block: browsers and the firmware's gifdec play them once
and stay on the last frame.

  python render_reposo4.py OUT_DIR [scene ...]
"""
import io, os, pathlib, sys
from playwright.sync_api import sync_playwright
from PIL import Image

HERE = pathlib.Path(__file__).resolve().parent
OUT = pathlib.Path(sys.argv[1]); ONLY = sys.argv[2:]
# helpers and constants from the faces generator (everything before it starts rendering)
_src = (HERE / 'render_caras11.py').read_text(encoding='utf-8')
_src = _src[:_src.index('OUT.mkdir(')]
_argv = sys.argv; sys.argv = ['x', str(OUT)]
G = {'__name__': 'caras11'}; exec(_src, G); sys.argv = _argv
ml, mr, mc, line, fill, rect, circ, zee = (G[k] for k in ('ml', 'mr', 'mc', 'line', 'fill', 'rect', 'circ', 'zee'))
C, A, AM, K, HEART, BEAT = G['C'], G['A'], G['AM'], G['K'], G['HEART'], G['BEAT']
hexrgb, fixed_palette = G['hexrgb'], G['fixed_palette']
FRAME = 80

NEYES = (f'<rect x="58" y="34" width="12" height="22" rx="6" fill="{C}"/>'
         f'<rect x="90" y="34" width="12" height="22" rx="6" fill="{C}"/>')          # Reposo, as neutral.gif
HAPPY_EYES = line('M54 64 Q60 55 66 64', ml, 4) + line('M74 64 Q80 55 86 64', mr, 4)
SMILE = line('M62 76 Q70 84 78 76', mc, 3)
LAUGH = fill('M60 72 L80 72 Q80 88 70 88 Q60 88 60 72 Z', mc)
def o_mouth(r=3.5, w=2.2): return circ(70, 80, r, mc, stroke=w)
def ellipse(x, y, rx, ry, m, col=C, cls=''):
    cx, cy = m(x, y)
    return f'<ellipse class="{cls}" cx="{cx:.2f}" cy="{cy:.2f}" rx="{rx * K:.2f}" ry="{ry * K:.2f}" fill="{col}"/>'
def amb(d, w=3.2, cls=''):     # amber stroke in heart (web) coordinates, outside the K mapping
    return f'<path class="{cls}" d="{d}" fill="none" stroke="{AM}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round"/>'
def note(x, y, cls):
    """eighth note in amber: head, stem and flag (heart coordinates)"""
    return (f'<g class="{cls}"><ellipse cx="{x}" cy="{y}" rx="3.6" ry="2.7" transform="rotate(-20 {x} {y})" fill="{AM}"/>'
            f'<path d="M{x + 3.2} {y - 1} L{x + 3.2} {y - 15} Q{x + 10} {y - 12} {x + 9} {y - 6}" fill="none" stroke="{AM}" '
            f'stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/></g>')


# ---------------------------------------------------------------- timeline CSS helpers
def pct(t, D): return f'{100 * t / D:.4f}%'
def vis(cls, D, wins):
    """visible (opacity 1) in [a, b) windows; b=None: until the end"""
    pts = {0: 0}
    for a, b in wins:
        pts[a] = 1
        if b is not None: pts[b] = 0
    kf = ''.join(f'{pct(t, D)}{{opacity:{o}}}' for t, o in sorted(pts.items()))
    last = pts[max(pts)]
    return (f'.{cls}{{animation:{cls} {D}ms step-end 1 both}}'
            f'@keyframes {cls}{{{kf}100%{{opacity:{last}}}}}')
def tf(cls, D, pts, origin='50% 55%', ease='ease-in-out'):
    """transform keyframes [(t, 'transform'), ...]; the value before the first / after the last point holds"""
    pts = sorted(pts)
    if pts[0][0] != 0: pts = [(0, pts[0][1])] + pts
    if pts[-1][0] != D: pts = pts + [(D, pts[-1][1])]
    kf = ''.join(f'{pct(t, D)}{{transform:{v};animation-timing-function:{ease}}}' for t, v in pts)
    return (f'.{cls}{{transform-box:fill-box;transform-origin:{origin};animation:{cls} {D}ms linear 1 both}}'
            f'@keyframes {cls}{{{kf}}}')
def bob(D, runs, amp=3, step=160):
    """small up-down steps while running"""
    pts = [(0, 'translate(0px,0px)')]
    for a, b in runs:
        t, up = a, True
        while t < b:
            pts.append((t, f'translate(0px,{-amp if up else 0}px)')); t += step; up = not up
        pts.append((b, 'translate(0px,0px)'))
    return pts


def svg(face, moving_extras='', static_extras=''):
    """same structure as render_caras11.svg_for, plus a .bob layer and extras that move with the heart"""
    return f'''<svg viewBox="0 0 240 240" width="240" height="240">
  <g transform="translate(31 47) scale(1.35)"><g class="mv"><g class="bob"><g class="hb">
    <path d="{HEART}" transform="translate(-14 0)" fill="#0c0e1a" stroke="{A}" stroke-width="6" stroke-linejoin="round"/>
    <g transform="translate(-14 0)">{face}</g>
  </g></g><g transform="translate(-14 0)">{moving_extras}</g></g>
  <g transform="translate(-14 0)">{static_extras}</g></g></svg>'''


BASE_CSS = ('html,body{margin:0;background:#000}svg{display:block}'
            '.hb{transform-box:fill-box;transform-origin:50% 55%}' + BEAT)

# ---------------------------------------------------------------- 1. se duerme -> sleepy.gif frame 0
def scene_sleep():
    D = 88 * FRAME                                  # 7.04 s
    SLEEPY_EYES = line('M54 63 L66 63', ml, 4) + line('M74 63 L86 63', mr, 4)
    face = (f'<g class="s_ne">{NEYES}</g>'
            f'<g class="s_half">{rect(56, 58, 8, 11, ml)}{rect(76, 58, 8, 11, mr)}</g>'
            f'<g class="s_droop">{rect(56, 62, 8, 7, ml, rx=3.5)}{rect(76, 62, 8, 7, mr, rx=3.5)}</g>'
            f'<g class="s_yeyes">{line("M54 62 L66 62", ml, 4)}{line("M74 62 L86 62", mr, 4)}</g>'
            f'<g class="s_ymouth"><g class="s_yawn">{ellipse(70, 82, 6, 8, mc)}</g></g>'
            f'<g class="s_sleep">{SLEEPY_EYES}{circ(70, 80, 3, mc, stroke=2.2)}</g>')
    extras = zee(128, 4, 1.4, 'z1') + zee(128, 4, 1.4, 'z2')
    css = (vis('s_ne', D, [(0, 1200)]) + vis('s_half', D, [(1200, 1680)])
           + vis('s_droop', D, [(1680, 2880), (4560, 5280)]) + vis('s_yeyes', D, [(2880, 4560)])
           + vis('s_ymouth', D, [(2880, 4560)]) + vis('s_sleep', D, [(5280, None)])
           + tf('s_yawn', D, [(2880, 'scale(1,.25)'), (3360, 'scale(1,1)'), (4080, 'scale(1,1)'), (4560, 'scale(1,.3)')], origin='50% 50%')
           # one beat as in neutral.gif, then the heart stays still (scale 1, as sleepy.gif frame 0)
           + '.hb{animation:beat 2200ms ease-in-out 0ms 1}'
           # the Z: same keyframes as sleepy.gif; at t=D they are where sleepy.gif has them at t=0
           + '.z1,.z2{transform-box:fill-box;transform-origin:center}'
           + f'.z1{{animation:zz 4s linear {D}ms infinite both}}.z2{{animation:zz 4s linear {D - 2000}ms infinite both}}'
           + '@keyframes zz{0%{transform:translate(0,6px) scale(.7);opacity:0}15%{opacity:1}'
             '75%{transform:translate(12px,-22px) scale(1.15);opacity:1}100%{transform:translate(15px,-28px) scale(1.2);opacity:0}}')
    return D, svg(face, '', extras), css


# ---------------------------------------------------------------- 2. corretea
def scene_run():
    D = 60 * FRAME                                  # 4.8 s
    face = (f'<g class="r_ne"><g class="r_look">{NEYES}</g></g>'
            f'<g class="r_happy">{HAPPY_EYES}</g>'
            f'<g class="r_smile">{SMILE}</g><g class="r_laugh">{LAUGH}</g><g class="r_o">{o_mouth()}</g>')
    moving = (f'<g class="r_spl">{amb("M2 44 L14 44", 4)}{amb("M-2 60 L10 60", 4)}</g>'
              f'<g class="r_spr">{amb("M146 44 L158 44", 4)}{amb("M150 60 L162 60", 4)}</g>')
    impact = (f'<g class="r_hit">{amb("M150 38 L158 31")}{amb("M152 54 L160 54")}{amb("M150 70 L158 77")}</g>')
    G0, S, X1, X2 = 'translate(0px,0px) scale(1)', '.6', 16, 31     # X2: the brake lines stay 4+ px inside 240
    mv = [(400, G0), (900, f'translate(0px,12px) scale({S})'), (1700, f'translate({X1}px,12px) scale({S})'),
          (1900, f'translate({X1}px,-8px) scale({S})'), (2100, f'translate({X1}px,12px) scale({S})'),
          (2200, f'translate({X1}px,12px) scale({S})'), (2800, f'translate({X2}px,12px) scale({S})'),
          (2900, f'translate({X2 + 1}px,12px) scale(.54,.64)'), (3100, f'translate({X2}px,12px) scale({S})'),
          (3600, f'translate({X2}px,12px) scale({S})'), (4300, f'translate(0px,12px) scale({S})'), (4800, G0)]
    look = [(400, 'translate(0px,0px)'), (900, 'translate(3px,0px)'), (3100, 'translate(3px,0px)'),
            (3250, 'translate(-3px,0px)'), (4300, 'translate(-3px,0px)'), (4800, 'translate(0px,0px)')]
    css = (tf('mv', D, mv) + tf('bob', D, bob(D, [(900, 1700), (2200, 2800), (3600, 4300)]), ease='step-end')
           + tf('r_look', D, look, origin='50% 50%')
           + vis('r_ne', D, [(0, 1700), (2200, None)]) + vis('r_happy', D, [(1700, 2200)])
           + vis('r_smile', D, [(700, 1700), (2200, 2900), (3600, 4300)]) + vis('r_laugh', D, [(1700, 2200)])
           + vis('r_o', D, [(2900, 3600)]) + vis('r_hit', D, [(2880, 3280)])
           + vis('r_spl', D, [(1000, 1700), (2300, 2800)]) + vis('r_spr', D, [(3700, 4300)]))
    return D, svg(face, moving, impact), css


# ---------------------------------------------------------------- 3. tararea
def scene_hum():
    D = 55 * FRAME                                  # 4.4 s
    face = (f'<g class="h_ne">{NEYES}</g><g class="h_happy">{HAPPY_EYES}{o_mouth(3.5, 2.2)}</g>')
    notes = note(136, 24, 'n1') + note(18, 20, 'n2') + note(146, 6, 'n3')
    # +-7 deg, period 1.6 s (peaks at 1.0, 2.6 s; troughs at 1.8, 3.4 s), in 160 ms steps: half the frames
    # repeat the previous one and the GIF stays small
    import math
    sway = [(t, f'rotate({7 * math.sin(2 * math.pi * (t - 600) / 1600):.2f}deg)') for t in range(600, 3800, 160)]
    sway = [(0, 'rotate(0deg)')] + sway + [(3800, 'rotate(0deg)')]
    nk = ('@keyframes note{0%{opacity:0;transform:translate(0,4px)}15%{opacity:1}75%{opacity:1}'
          '100%{opacity:0;transform:translate(5px,-22px)}}')
    css = (tf('mv', D, sway, ease='step-end') + vis('h_ne', D, [(0, 400), (3840, None)]) + vis('h_happy', D, [(400, 3840)])
           + ''.join(f'.n{i}{{animation:note 1400ms ease-out {d}ms 1 both}}' for i, d in ((1, 800), (2, 1600), (3, 2400)))
           + nk)
    return D, svg(face, '', notes), css


# ---------------------------------------------------------------- 4. te busca
def scene_search():
    D = 55 * FRAME                                  # 4.4 s
    big = (ellipse(59, 61, 7, 10, ml) + ellipse(81, 61, 7, 10, mr)
           + ellipse(56.5, 57.5, 2.5, 2.5, ml, col='#000') + ellipse(78.5, 57.5, 2.5, 2.5, mr, col='#000'))
    face = (f'<g class="q_ne">{NEYES}</g><g class="q_big"><g class="q_look">{big}</g>{circ(70, 79, 1.6, mc)}</g>'
            f'<g class="q_happy">{HAPPY_EYES}{SMILE}</g>')
    qm = (f'<g class="q_q"><g class="q_pop">{amb("M134 -6 Q134 -14 141 -14 Q148 -14 148 -7 Q148 -2 141 1 L141 5")}'
          f'<circle cx="141" cy="11" r="2.2" fill="{AM}"/></g></g>')
    mv = [(400, 'scale(1)'), (700, 'scale(1.08)'), (2700, 'scale(1.08)'), (3400, 'scale(1)')]
    look = [(550, 'translate(0px,0px)'), (900, 'translate(-4px,0px)'), (1300, 'translate(-4px,0px)'),
            (1700, 'translate(4px,0px)'), (2100, 'translate(4px,0px)'), (2400, 'translate(0px,0px)')]
    pop = [(1100, 'scale(.3)'), (1250, 'scale(1.2)'), (1400, 'scale(1)')]
    css = (tf('mv', D, mv) + tf('q_look', D, look, origin='50% 50%') + tf('q_pop', D, pop, origin='50% 100%')
           + vis('q_ne', D, [(0, 550), (3600, None)]) + vis('q_big', D, [(550, 2700)])
           + vis('q_happy', D, [(2700, 3600)]) + vis('q_q', D, [(1100, 2700)]))
    return D, svg(face, '', qm), css


# Reposo exactly as neutral.gif (render_gif.py), but with the fixed palette of the faces (heart fill #0c0e1a)
def scene_neutral():
    D = 55 * FRAME
    face = f'<g class="ey">{NEYES}</g>'
    css = ('.hb{animation:beat 2.2s ease-in-out infinite}.ey{transform-box:fill-box;transform-origin:center;animation:lids 4.4s infinite}'
           '@keyframes lids{0%,90%,100%{transform:scaleY(1)}93%{transform:scaleY(.1)}96%{transform:scaleY(1)}}')
    return D, svg(face), css


SCENES = {'neutral_paleta_fija': scene_neutral, 'idle_sleep': scene_sleep, 'idle_run': scene_run,
          'idle_hum': scene_hum, 'idle_search': scene_search}
# First and last frame of every scene are the exact reference frames, so the joins are pixel-exact
# (the moving layers of the scenes anti-alias the outline a little differently at rest)
SLEEPY_GIF = HERE.parents[1] / 'emoji' / 'sleepy.gif'  # latiddo-common/emoji
REF = {}
LOOPS = {'neutral_paleta_fija'}                   # only this one loops (it is a proposal for neutral.gif)
PAL = fixed_palette(G['AMB_ON_BLACK'] + [(hexrgb(C), (0, 0, 0), 3)])


def render(pg, name):
    D, body, css = SCENES[name]()
    loop = name in LOOPS
    n = D // FRAME + (0 if loop else 1)            # one pass: frames 0..D inclusive
    pg.set_content(f"<!doctype html><html><head><style>{BASE_CSS}{css}</style></head><body>{body}</body></html>")
    pg.evaluate("document.getAnimations().forEach(a => a.pause())")
    frames = []
    for i in range(n):
        pg.evaluate(f"document.getAnimations().forEach(a => a.currentTime = {i * FRAME})")
        frames.append(Image.open(io.BytesIO(pg.screenshot())).convert('RGB'))
    (OUT / 'frames').mkdir(parents=True, exist_ok=True)
    if loop:
        REF['neutral'] = frames[0]
    else:
        if 'neutral' not in REF:
            REF['neutral'] = Image.open(OUT / 'neutral_paleta_fija.gif').convert('RGB')
        frames[0] = REF['neutral']
        frames[-1] = Image.open(SLEEPY_GIF).convert('RGB') if name == 'idle_sleep' else REF['neutral']
    for i, f in enumerate(frames): f.save(OUT / 'frames' / f'{name}_{i:03d}.png')
    q = [f.quantize(palette=PAL, dither=Image.Dither.NONE) for f in frames]
    p = OUT / f'{name}.gif'
    kw = dict(save_all=True, append_images=q[1:], duration=FRAME, optimize=True, disposal=1)
    if loop: kw['loop'] = 0
    q[0].save(p, **kw)
    g = Image.open(p)
    print(f'{name}.gif {p.stat().st_size} B | {n} frames captured, {g.n_frames} in file | {n * FRAME if loop else D} ms'
          f' | NETSCAPE loop block: {b"NETSCAPE" in p.read_bytes()}')
    return frames


OUT.mkdir(parents=True, exist_ok=True)
with sync_playwright() as pw:
    b = pw.chromium.launch(channel="msedge")
    pg = b.new_page(viewport={"width": 240, "height": 240})
    for name in SCENES:
        if ONLY and name not in ONLY: continue
        render(pg, name)
    b.close()
