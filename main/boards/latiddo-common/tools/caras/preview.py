"""caras11-preview.png (11 faces, a representative moment of each) + caras11-preview.html (animated GIFs)."""
import pathlib, sys
from PIL import Image, ImageDraw, ImageFont
D = pathlib.Path(sys.argv[1])
FACES = [('neutral','Reposo',0), ('happy','Feliz',0), ('laughing','Risa',.25), ('loving','Cariño',.15),
         ('winking','Guiño',.65), ('sad','Triste',.45), ('surprised','Sorpresa',.15), ('thinking','Pensando',.7),
         ('angry','Enfado',0), ('embarrassed','Vergüenza',.6), ('sleepy','Dormido',.35)]
try: F = ImageFont.truetype('segoeuib.ttf', 18); f2 = ImageFont.truetype('segoeui.ttf', 14)
except OSError: F = f2 = ImageFont.load_default()
COLS, W, H = 4, 240, 240 + 54
sheet = Image.new('RGB', (COLS*W + (COLS+1)*16, 3*H + 4*16), (18,18,18)); dr = ImageDraw.Draw(sheet)
for i, (n, es, t) in enumerate(FACES):
    g = Image.open(D/f'{n}.gif'); seq = []
    for k in range(g.n_frames):
        g.seek(k); fr = g.convert('RGB'); seq += [fr]*max(1, round(g.info.get('duration',80)/80))
    x, y = 16 + (i%COLS)*(W+16), 16 + (i//COLS)*(H+16)
    sheet.paste(seq[int(t*len(seq))], (x, y))
    dr.text((x+W/2, y+252), es, font=F, fill=(255,255,255), anchor='mt')
    dr.text((x+W/2, y+276), f'{n}.gif · {(D/f"{n}.gif").stat().st_size/1000:.1f} KB', font=f2, fill=(160,170,180), anchor='mt')
sheet.save(D/'caras11-preview.png')
cards = '\n'.join(f'<figure><img src="{n}.gif" width="240" height="240" alt="{es}"><figcaption><b>{es}</b><span>{n}.gif · {(D/f"{n}.gif").stat().st_size/1000:.1f} KB</span></figcaption></figure>' for n, es, _ in FACES)
(D/'caras11-preview.html').write_text(f'''<!doctype html><html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Caras Latiddo</title>
<style>body{{margin:0;background:#121212;color:#fff;font:15px system-ui;padding:16px}}h1{{font-size:20px;margin:0 0 16px}}
.g{{display:grid;grid-template-columns:repeat(auto-fill,minmax(240px,1fr));gap:16px}}figure{{margin:0;text-align:center}}
img{{display:block;margin:0 auto;max-width:100%;height:auto;image-rendering:pixelated}}figcaption b{{display:block;margin-top:8px}}
figcaption span{{color:#a0aab4;font-size:13px}}</style></head><body><h1>Caras de Latiddo · 11 GIF (240×240)</h1>
<div class="g">
{cards}
</div></body></html>''', encoding='utf-8')
print('ok')
