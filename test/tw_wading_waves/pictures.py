# The three pictures, one plain curve for all, a cut with them side by side, the waves' heights from above: pictures.py <river folder> <test's out> <pictures folder>
import sys
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw
river, out, to = map(Path, sys.argv[1:4])
to.mkdir(parents=True, exist_ok=True)
W, H = 3840, 2160
water = np.fromfile(river / 'water.bin', np.uint8).reshape(H, W) != 0
bed = np.fromfile(river / 'lit_bed.bin', np.float32).reshape(H // 2, W // 2, 4)[..., :3].repeat(2, 0).repeat(2, 1)
load = lambda n: np.fromfile(out / f'picture_{n}.bin', np.float16).reshape(H, W, 4)[..., :3].astype(np.float32)
names = ('game', '2048', '1024')
game = load('game')
scale = .25 / np.median(game[water] @ np.array([.2126, .7152, .0722], np.float32))
shown = []
for n in names:
    c = np.where(water[..., None], load(n), bed) * scale
    c = np.clip(c / (1 + c) * 1.25, 0, 1)
    c = np.where(c <= .0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - .055)
    shown.append(Image.fromarray((c * 255 + .5).astype(np.uint8)))
    shown[-1].save(to / f'waves_{n}.png')
    print(n, 'changed water pixels (over 2 codes):', round(float((np.abs(np.asarray(shown[-1], np.int16) - np.asarray(shown[0], np.int16)).max(-1) > 2)[water].mean()), 3))
ys, xs = np.nonzero(water)
cx, cy = int(np.median(xs)), int(np.median(ys))
x0, y0 = min(max(cx - 640, 0), W - 1280), min(max(cy - 640, 0), H - 1280)
cut = Image.new('RGB', (3 * 1280 + 20, 1320), 'white')
for i, (image, name) in enumerate(zip(shown, ('the game', 'waves 2048 x .15 m', 'waves 1024 x .30 m'))):
    cut.paste(image.crop((x0, y0, x0 + 1280, y0 + 1280)), (i * 1290, 40)); ImageDraw.Draw(cut).text((i * 1290 + 10, 8), name, fill='black', font_size=24)
cut.save(to / 'waves_cut.png')
ex, ez, ax, az = np.fromfile(out / 'picture_eye.bin', np.float64)
for n, cells, cell in (('2048', 2048, .15), ('1024', 1024, .30)):
    h = np.fromfile(out / f'shown_{n}.bin', np.float16).reshape(cells, cells, 4)[..., 3].astype(np.float32)
    side = np.arange(-20, 20, .05); forward = np.arange(30, 0, -.05)
    X = ex + ax * forward[:, None] + az * side; Z = ez + az * forward[:, None] - ax * side
    seen = h[np.floor(Z / cell).astype(int) % cells, np.floor(X / cell).astype(int) % cells]
    print(n, 'heights', float(seen.min()), float(seen.max()))
    Image.fromarray((np.clip(seen / .03 * .5 + .5, 0, 1) * 255).astype(np.uint8)).save(to / f'heights_{n}.png')
