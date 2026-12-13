"""Sheet sampled by time: each GIF frame repeated by its duration (in 80 ms units), 10 evenly spaced samples."""
import pathlib, sys
from PIL import Image, ImageDraw
D = pathlib.Path(sys.argv[1]); OUT = pathlib.Path(sys.argv[2])
names = ['neutral','happy','laughing','loving','winking','sad','surprised','thinking','angry','embarrassed','sleepy']
COLS, T = 10, 120
sheet = Image.new('RGB', (COLS*T+110, len(names)*T), (40,40,40)); dr = ImageDraw.Draw(sheet)
for r, n in enumerate(names):
    g = Image.open(D/f'{n}.gif'); seq = []
    for i in range(g.n_frames):
        g.seek(i); f = g.convert('RGB'); seq += [f] * max(1, round(g.info.get('duration', 80)/80))
    dr.text((4, r*T+50), f'{n} {len(seq)*80}ms', fill=(255,255,255))
    for c in range(COLS):
        sheet.paste(seq[c*len(seq)//COLS].resize((T,T)), (110+c*T, r*T))
sheet.save(OUT)
