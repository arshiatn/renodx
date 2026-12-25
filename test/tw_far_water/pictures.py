# Far rivers as the reflections see them, out of the test's drawings: pictures.py <river folder with sky.bin> <test's out> <pictures folder>
# far_<view>.png, four panels: the game's one wave a pixel under its two blurs | the waves' rays with no blur, flattened as NVIDIA's Godot fork flattens them (the arm) | the row
# now: sky and amount by the waves' spread (water_lobe.hlsli WaterAmount), the game's blur near by (rt_reflection_blur.hlsli RtRiverLight) | every wave in the pixel, the truth.
# pair_<view>.png: the first over the third, the row off and on. The recorded day's sky, a made dark bank; no ground, sun or men: the reflection alone over a
# dark water, before DLSS: the row off is one frame, the others the mean of many rays.
# Bars, written before any count: closed dark rims (rims below) nearer than 100 m (30 m up) and 30 m (6 m up): the row on at most 3 more than the row off in each view; with no
# blur on water (the cure off) at least 20 more over both views, else the count is blind. The arm takes the row's place if it holds the same 3 AND is far away at most .005
# further from the truth than the row AND near by at most .01 further from the row off than the row.
# The amount is the reflection pass's own (ssr01_0x47D75349), not the river shader's, which the game takes without its reflections.
import json, sys
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw
river, out, to = map(Path, sys.argv[1:4])
to.mkdir(parents=True, exist_ok=True)
packed = np.fromfile(river / 'sky.bin', np.uint32)
LEVELS = sum((256 >> level) ** 2 for level in range(9))
def small(bits, mantissa):
    e, m = bits >> mantissa, bits & ((1 << mantissa) - 1)
    return np.where(e == 0, m / 2. ** (mantissa + 14), (1 + m / 2. ** mantissa) * 2. ** (e.astype(np.int32) - 15.)).astype(np.float32)
face = np.stack([packed[LEVELS * index:LEVELS * index + 65536].reshape(256, 256) for index in range(6)])
sky = np.stack([small(face & 0x7FF, 6), small((face >> 11) & 0x7FF, 6), small(face >> 22, 5)], -1)
sky = np.minimum(sky, 20 * np.median(sky))
def cube(x, y, z):  # `y` already folded up
    a, b, c = np.abs(x), np.abs(y), np.abs(z)
    axis = np.where((a >= b) & (a >= c), 0, np.where(b >= c, 1, 2))
    big = np.maximum(np.choose(axis, (a, b, c)), 1e-9)
    side = axis * 2 + (np.choose(axis, (x, y, z)) < 0)
    u = np.choose(side, (-z, z, x, x, x, -x)) / big; v = np.choose(side, (-y, -y, z, -z, -y, -y)) / big
    return sky[side, np.clip(((v + 1) * 128).astype(np.int32), 0, 255), np.clip(((u + 1) * 128).astype(np.int32), 0, 255)]
def light(x, y, z):
    way = np.arctan2(z, x)
    bank = np.radians(4 + 1.2 * np.sin(way * 23) + .7 * np.sin(way * 61 + 1) + .4 * np.sin(way * 173 + 2))  # a tree line
    return np.where((y < np.sin(bank))[..., None], np.float32((.035, .05, .025)) * float(np.median(sky)) * 2, cube(x, y, z))
RISE = .85 * float(np.sqrt(np.cos(1.53938043 * .88)))  # the river's reflectance .15 and gloss .12
def share(vx, vy, vz, rx, ry, rz):  # ssr01's amount of a mirrored ray, folded up
    return .15 + RISE * np.maximum(-(vx * rx + vy * np.abs(ry) + vz * rz), 0) ** 10
def mirrored(vx, vy, vz, tx, tz):
    seen = vy + vx * tx + vz * tz; two = 2 * seen / (1 + tx * tx + tz * tz)
    return seen, two * tx - vx, two - vy, two * tz - vz
rng = np.random.default_rng(3)
index = np.arange(64) + .5
turn, reach = 2.399963 * index, np.sqrt(-2 * np.log(1 - index / 64))
draws = np.stack([reach * np.cos(turn), reach * np.sin(turn)], 1)
def rims(dark, on):  # patches of lit water of 4 pixels or more that dark water closes in on every side (4 neighbours); `on`: the water looked at
    beside = lambda q, low: np.stack([np.pad(q, 1, constant_values=low)[1 + dy:1 + dy + q.shape[0], 1 + dx:1 + dx + q.shape[1]] for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1))])
    lit = on & ~dark
    label = np.where(lit, np.arange(1, lit.size + 1).reshape(lit.shape), 0)
    label[lit & ~beside(on, False).all(0)] = lit.size + 1  # it reaches the edge: open
    while True:  # every patch takes its largest number
        grown = np.where(lit, np.maximum(label, beside(label, 0).max(0)), 0)
        if (grown == label).all(): break
        label = grown
    return int((np.unique(label[lit & (label <= lit.size)], return_counts=True)[1] >= 4).sum())
normal_map = np.fromfile(out / 'picture_map.bin', np.float32).reshape(512, 512, 2)
blind, arm_wins = [0, 0], True
for name, view in json.loads((out / 'pictures.json').read_text()).items():
    w, h = view['size']
    words = np.fromfile(out / f'picture_{name}_words.bin', np.uint32).reshape(h, w, 2)
    own = np.fromfile(out / f'picture_{name}_normals.bin', np.float16).reshape(h, w, 4).astype(np.float32)
    m = np.array(view['inverse']).reshape(4, 4); eye = np.array(view['eye'])
    def place(px, py):
        nx, ny = px / 3840 * 2 - 1, 1 - py / 2160 * 2
        r = [m[a, 0] * nx + m[a, 1] * ny + m[a, 3] + m[a, 2] for a in range(3)]
        by = (view['surface'] - eye[1]) / np.minimum(r[1], -1e-6)
        return by * r[0], by * r[1], by * r[2]
    X, Y = np.meshgrid(np.arange(w) + view['at'][0], np.arange(h) + view['at'][1])
    px, py, pz = place(X + .5, Y + .5); far = np.sqrt(px * px + py * py + pz * pz)
    vx, vy, vz = (np.float32(-p / far) for p in (px, py, pz))
    nx, nz = ((words[..., 0] & 0xFFFF) - 32768.) / 32767, ((words[..., 0] >> 16) - 32768.) / 32767
    ny = np.sqrt(np.maximum(1 - nx * nx - nz * nz, 1e-6)); mx, mz = np.float32(nx / ny), np.float32(nz / ny)
    a = np.float32((words[..., 1] & 0x7FF) / 4094.); b = np.float32((((words[..., 1] >> 11) & 0x7FF) - 1024.) / 2046); c = np.float32((words[..., 1] >> 22) / 2046.)
    def gathered(tilts, weight_of=lambda seen: np.maximum(seen, .001), fixed=None):
        total, seen_sum = np.zeros((h, w, 3), np.float32), np.zeros((h, w), np.float32)
        for tx, tz in tilts:
            seen, rx, ry, rz = mirrored(vx, vy, vz, tx, tz); k = weight_of(seen)
            total += light(rx, np.abs(ry), rz) * (k * (share(vx, vy, vz, rx, ry, rz) if fixed is None else 1))[..., None]; seen_sum += k
        total /= np.maximum(seen_sum, 1e-9)[..., None]
        return total if fixed is None else total * fixed[..., None]
    up = np.sqrt(np.maximum(1 - own[..., 0] ** 2 - own[..., 2] ** 2, 1e-6)); ox, oz = own[..., 0] / up, own[..., 2] / up  # PatchWaveMap writes (x, 0, z, 1)
    lobe = [(mx + a * p, mz + b * p + c * q) for p, q in draws.astype(np.float32)]
    top, bottom = np.zeros((h, w), np.float32), np.zeros((h, w), np.float32)
    for p in (-1.8, -.9, 0., .9, 1.8):  # WaterAmount's slopes
        for q in (-1.8, -.9, 0., .9, 1.8):
            seen, rx, ry, rz = mirrored(vx, vy, vz, mx + a * p, mz + b * p + c * q); k = np.float32(np.exp(-.5 * (p * p + q * q))) * np.maximum(seen, .001)
            top += k * share(vx, vy, vz, rx, ry, rz); bottom += k
    waves_share = top / bottom
    _, gx, gy, gz = mirrored(vx, vy, vz, ox, oz); game_share = share(vx, vy, vz, gx, gy, gz)
    assert not own[words[..., 0] != 0][:, 1].any()  # the wave's map has no y: rebuilt above
    half = np.stack([vx + gx, vy + np.abs(gy), vz + gz], -1); half /= np.abs(half).max(-1, keepdims=True)
    code = np.float32(np.round((half * .5 + .5) * 255) / 255)  # the G-buffer's normal as the river's shader writes it, 8 bits
    def game_blur(image, axis):  # the game's reflections_blur_x (down) and _y (across): the row off keeps them, the whole reflections have none
        def at(a, down, right):
            y, x = np.mgrid[0:h, 0:w].astype(np.float32); y, x = y + down, x + right; j, i = np.floor(y).astype(np.int32), np.floor(x).astype(np.int32); fy, fx = (y - j)[..., None], (x - i)[..., None]
            texel = lambda dy, dx: a[np.clip(j + dy, 0, h - 1), np.clip(i + dx, 0, w - 1)]
            return (texel(0, 0) * (1 - fx) + texel(0, 1) * fx) * (1 - fy) + (texel(1, 0) * (1 - fx) + texel(1, 1) * fx) * fy
        unit = lambda n: (n * 2 - 1) / np.linalg.norm(n * 2 - 1, axis=-1, keepdims=True)
        step = 1.9 * (1 - (1 - np.clip(.88 * (2 + 5) / far, 0, 1)) ** 2) + .1  # ssr01's o1.x: roughness x the engine's two radii / depth
        total, weights = 0., 0.
        for tap, weight in zip(range(-4, 5), (.05, .09, .12, .15, .16, .15, .12, .09, .05)):
            side = .5 * np.sign(tap); down, right = (side + tap * step, side) if axis == 0 else (side, side + tap * step)
            alike = np.clip(((unit(at(code, down, right)) * unit(code)).sum(-1) - .98) / .02, 0, 1); k = weight * (alike * alike * (3 - 2 * alike) if tap else np.ones((h, w), np.float32))
            total = total + at(image, down, right) * k[..., None]; weights = weights + k
        return np.float32(total / weights[..., None])
    def facets():
        for part in range(64):
            fx, fz = [(p + e) for p, e in zip(place(X + (part % 4 + rng.random()) / 4, Y + (part + rng.random()) / 64)[::2], eye[::2])]
            sx, sy, sz = 0., 1., 0.
            for k, u, v in ((1, 1.5 * (fx * .01 + .4), 1.5 * (fz * .01 - .00375 * 270.5 + .4)), (1, 2 * (fx * .01 + .4), 2 * (fz * .01 + .0075 * 270.5 + .4)), (.3, 4 * (fx * .01 + .00375 * 270.5), 4 * fz * .01)):
                x, y = u * 512 - .5, v * 512 - .5; i, j = np.floor(x).astype(np.int64), np.floor(y).astype(np.int64); right, down = np.float32(x - i)[..., None], np.float32(y - j)[..., None]
                texel = lambda dy, dx: normal_map[(j + dy) % 512, (i + dx) % 512]  # read smoothly, as the game does: by the texel the truth's dark lines fell to pieces
                t = (texel(0, 0) * (1 - right) + texel(0, 1) * right) * (1 - down) + (texel(1, 0) * (1 - right) + texel(1, 1) * right) * down
                sx, sy, sz = sx + k * t[..., 0], sy + k * np.sqrt(np.maximum(1 - t[..., 0] ** 2 - t[..., 1] ** 2, 0)), sz + k * t[..., 1]
            yield np.float32(sx / sy), np.float32(sz / sy)
    alike = np.clip((1 - (a * a + b * b + c * c) - .98) / .02, 0, 1); keep = (alike * alike * (3 - 2 * alike))[..., None]  # rt_reflection_blur.hlsli RtRiverLight
    whole = gathered(lobe, fixed=np.ones((h, w), np.float32))
    # NVIDIA's Godot fork, brdf_inc.glsl:1005 clampShadingNormal: below a view of .4 over the level water (:196) the normal goes to the water's; :1036, the mirror, is the fold.
    t = np.clip(vy / .4, 0, 1)
    flat = []
    for tx, tz in lobe:
        up = 1 / np.sqrt(1 + tx * tx + tz * tz); k = t * up / (1 - t + t * up); flat.append((tx * k, tz * k))
    ARM = 'the arm: NVIDIA\'s flatter waves, no blur'
    panels = {'the row off: one wave a pixel, the game\'s blur': game_blur(game_blur(light(gx, np.abs(gy), gz), 0), 1) * game_share[..., None],
              ARM: gathered(flat),
              'the row on: all waves far away, the game\'s blur near by': (whole + (game_blur(game_blur(whole, 0), 1) - whole) * keep) * waves_share[..., None],
              'the truth: every wave in the pixel': gathered(facets())}
    water = words[..., 0] != 0
    level = .35 / np.median(panels['the truth: every wave in the pixel'][water] @ np.float32((.2126, .7152, .0722)))
    sheet = Image.new('RGB', (2 * w + 10, 2 * (h + 40)), 'white')
    grey = {title: colour @ np.float32((.2126, .7152, .0722)) * level for title, colour in panels.items()}
    away, near = water & (far > (300 if name == '30m' else 100)), water & (far < (100 if name == '30m' else 30))
    pair = Image.new('RGB', (w, 2 * (h + 40)), 'white')
    for at, (title, colour) in enumerate(panels.items()):
        shown = np.where(water[..., None], colour * level + np.float32((.02, .03, .025)), .5)
        shown = np.clip(shown / (1 + shown) * 1.4, 0, 1); shown = np.where(shown <= .0031308, shown * 12.92, 1.055 * shown ** (1 / 2.4) - .055)
        where = ((at % 2) * (w + 10), (at // 2) * (h + 40))
        for on, (left, top) in [(sheet, where)] + ([(pair, (0, (at // 2) * (h + 40)))] if at in (0, 2) else []):
            on.paste(Image.fromarray((shown * 255 + .5).astype(np.uint8)), (left, top + 40)); ImageDraw.Draw(on).text((left + 10, top + 6), title, fill='black', font_size=24)
        off = np.abs(grey[title] - grey['the truth: every wave in the pixel'])
        print(name, title, f'light {grey[title][water].mean():.3f}, off the truth {off[water].mean():.3f}; far away {grey[title][away].mean():.3f}, {off[away].mean():.3f}; near {grey[title][near].mean():.3f}, {off[near].mean():.3f};', 'mean', np.round(colour[water].mean(0) * level, 3), 'pixel to pixel', round(float(np.abs(np.diff(colour.mean(-1), axis=1))[water[:, 1:]].mean() * level), 4))
    one, true = (grey[title][near].mean() for title in ('the row off: one wave a pixel, the game\'s blur', 'the truth: every wave in the pixel'))
    assert abs(one - true) < .01, (name, one, true)  # near by a pixel holds one wave: the row off is the truth there
    OFF, ON, TRUTH = 'the row off: one wave a pixel, the game\'s blur', 'the row on: all waves far away, the game\'s blur near by', 'the truth: every wave in the pixel'
    grey['no blur on water'] = (whole * waves_share[..., None]) @ np.float32((.2126, .7152, .0722)) * level
    count = {title: rims(grey[title] < .12, near) for title in (OFF, ON, 'no blur on water', TRUTH, ARM)}
    blind[0] += count[OFF]; blind[1] += count['no blur on water']
    apart = lambda title, against, part: float(np.abs(grey[title] - grey[against])[part].mean())
    print(name, 'closed dark rims near by:', count, f'| near by, no blur against the truth {apart("no blur on water", TRUTH, near):.3f} | the arm against the row on: far off the truth {apart(ARM, TRUTH, away):.3f}, {apart(ON, TRUTH, away):.3f}; near off the row off {apart(ARM, OFF, near):.3f}, {apart(ON, OFF, near):.3f}')
    arm_wins &= count[ARM] <= count[OFF] + 3 and apart(ARM, TRUTH, away) <= apart(ON, TRUTH, away) + .005 and apart(ARM, OFF, near) <= apart(ON, OFF, near) + .01
    assert apart('no blur on water', TRUTH, near) < .03, name  # near by a pixel holds one wave: the truth shows the same rims (read by the texel it hid them: .054)
    assert count[ON] <= count[OFF] + 3, (name, count)
    sheet.save(to / f'far_{name}.png'); pair.save(to / f'pair_{name}.png')
assert blind[1] >= blind[0] + 20, blind  # the count sees them where they stand
print('THE ARM', 'TAKES THE ROW\'S PLACE' if arm_wins else 'LOSES', '| rims, row off and no blur on water, both views:', blind)
