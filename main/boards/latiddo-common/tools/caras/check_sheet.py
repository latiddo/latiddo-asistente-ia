"""Debug sheet: 8 evenly spaced frames per GIF (as decoded), plus nearest palette colour to key colours."""
import pathlib, sys
from PIL import Image, ImageDraw
D = pathlib.Path(sys.argv[1]); OUT = pathlib.Path(sys.argv[2])
names = ['neutral', 'happy', 'laughing', 'loving', 'winking', 'sad', 'surprised', 'thinking', 'angry', 'embarrassed', 'sleepy']
KEY = {'cyan': (0x7d, 0xf0, 0xff), 'amber': (0xE6, 0x95, 0x00), 'dots/Z': (0xFF, 0xB0, 0x00), 'pink': (0xFF, 0x7A, 0x7A)}
COLS, T = 8, 120
sheet = Image.new('RGB', (COLS * T + 110, len(names) * T), (40, 40, 40))
dr = ImageDraw.Draw(sheet)
for r, n in enumerate(names):
    g = Image.open(D / f'{n}.gif')
    frames = []
    for i in range(g.n_frames):
        g.seek(i); frames.append(g.convert('RGB'))
    dr.text((4, r * T + 50), n, fill=(255, 255, 255))
    for c in range(COLS):
        f = frames[c * len(frames) // COLS]
        sheet.paste(f.resize((T, T)), (110 + c * T, r * T))
    used = set()
    for f in frames: used |= {col for _, col in f.getcolors(4096)}
    near = {k: min(sum((a - b) ** 2 for a, b in zip(v, u)) for u in used) ** .5 for k, v in KEY.items()}
    print(f'{n:12} colours used {len(used):2} | ' + ' '.join(f'{k}:{d:.0f}' for k, d in near.items()))
sheet.save(OUT)
