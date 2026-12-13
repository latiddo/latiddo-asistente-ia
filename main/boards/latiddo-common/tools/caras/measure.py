import pathlib, sys, math
from PIL import Image
D = pathlib.Path(sys.argv[1])
def cls(p):
    r, g, b = p
    if r > 60 and g < 45 and b < 70: return 'red'
    if g > 60 and r < 45 and b < 70: return 'green'
    if r > 60 and b > 60 and g < 45: return 'magenta'
    if r > 60 and g > 60 and b < 45: return 'yellow'
    if b > 60 and r < 45 and g < 45: return 'blue'
def sets(f):
    out = {}
    px = f.load()
    for y in range(240):
        for x in range(240):
            c = cls(px[x, y])
            if c: out.setdefault(c, []).append((x, y))
    return out
def mind(a, b):
    return min(math.hypot(x1 - x2, y1 - y2) for x1, y1 in a for x2, y2 in b) if a and b else None
for name, pairs in [('sad', [('red', 'green')]), ('embarrassed', [('magenta', 'yellow'), ('magenta', 'blue')])]:
    fs = sorted(D.glob(f'{name}_*.png')); worst = {}
    tear_low, mouth_top = 0, 999
    for f in fs:
        s = sets(Image.open(f).convert('RGB'))
        for a, b in pairs:
            d = mind(s.get(a), s.get(b))
            if d is not None: worst[(a, b)] = min(worst.get((a, b), 999), d)
        if name == 'sad':
            if s.get('red'): tear_low = max(tear_low, max(y for _, y in s['red']))
            mouth_top = min(mouth_top, min(y for _, y in s['green']))
    print(name, len(fs), 'frames | min pixel distance (px centres, 1.0 = touching):',
          {f'{a}-{b}': round(v, 1) for (a, b), v in worst.items()},
          f'| lowest tear pixel y={tear_low}, highest mouth pixel y={mouth_top}' if name == 'sad' else '')
# per frame: tear bottom vs mouth top in the same frame (sad)
fr = []
for f in sorted(D.glob('sad_*.png')):
    s = sets(Image.open(f).convert('RGB'))
    if s.get('red'): fr.append(min(y for _, y in s['green']) - max(y for _, y in s['red']))
print('sad per-frame gap (mouth top - tear bottom, px), visible-tear frames:', len(fr), 'min', min(fr), 'max', max(fr))
