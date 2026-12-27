# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""The one judge of the path reuse arms (R-2560, R-2561, R-2562, R-2564, R-2565): bars A, B1 / B2, C, M, D and N.

python -I reuse_judge.py selftest         made-up planes with known answers, no card, under a minute
python -I reuse_judge.py judge <file>     one word a line: PASS, FAIL, UNJUDGED (no verdict) or INVALID (no measurement)

The file, a line each, key=value; paths from its own folder:
  view  name= [regions=<labels.npy>] [names=front,back,..] [classes=<labels.npy>] [clock=moves] [edge=rows|cols]
  truth view= file=<h x w x 8 floats: two halves of (sum of rgb, sum of squared luminance)> paths=<a half's>,<the other's>
        [without=<the same, without the board>]
  play  view= form= setting=s|u start= [set=1: other random numbers, for A / A] [word=<reuse word, else the form's name>]
        [of=<how many starts the form has>] path=<n x h x w x 3+ .npy | name with {frame} | play folder> [frames=40,80,..] [only=<one of them>]
        [t4k=ms town=ms spread=ms]
        rr=<R11G11B10 pictures> [size=3840x2160]    for bar D instead of path=
  judge bar=<any> .. [expect=FAIL: a control, PASS if it is caught] [report=1: the numbers alone, no verdict]
  judge bar=A|B|C|D|M|COLOUR|FRESH view=<one, or for C several with commas> setting= arm= [base=near1]
  judge bar=BODY|NOISE view=<one, or several: the worst counts> setting= arm= (a control: caught in one view at least) and for BODY
        against=<form> | [whole=<share>] [within=<errors>] [ahead=<errors>] [behind=<errors, or a name in limits.txt>] [body=<errors>] [third=<form>]
        for C: [rule=good] as good is enough; [axis=0|1|2] brightness or a colour axis; base= another form than near1: both read on the near curve
        bar=N setting= arm= curve=<forms with commas> [clock=t4k]   noise after Ray Reconstruction, start against start (the plays have rr=)
        for NOISE: [still=<the standing body's plays: views <still>_<frame>> sight=<frames each pixel's surface has been in sight, .npy>]
Exit: 0 PASS, 1 FAIL, 2 UNJUDGED, 3 INVALID; the worst line decides, in the order INVALID, FAIL, UNJUDGED, PASS.
"""
import glob, hashlib, os, re, shlex, struct, sys
import numpy as np

PASS, FAIL, UNJUDGED, INVALID = "PASS", "FAIL", "UNJUDGED", "INVALID"
EXIT = {PASS: 0, FAIL: 1, UNJUDGED: 2, INVALID: 3}
WORST = (INVALID, FAIL, UNJUDGED, PASS)
WORDS = re.compile(r"(none|base|match1|near[123468]|pair1ec?|pair[13]r?c?|pair3t[cv]?)(\+list[fw])?|list[fw]|check6[ns]?|cellsnew")
LUMA = np.array([.2126, .7152, .0722])
# Luminance and the two colour axes of YCoCg.
AXES = np.array([LUMA, [.5, 0, -.5], [-.25, .5, -.25]])
CLASSES = {1: "joined at the first hit", 2: "drawn again", 3: "joined at a light or the sky"}
ROWS, COLUMNS, DRAWS, BAND = 4, 6, 2000, 64
COUNT_ERRORS = 5.  # standard errors
AS_GOOD = 1.05  # "as good": the range holds 1.00 or lies below it, and its upper end is not above this (else too noisy to say so)
BLOCK = 64  # pixels, bar N's draws


class Invalid(Exception):
    pass


# ---- planes ----------------------------------------------------------------------------------------------------------------
def host_plane(path):
    """The Light Bounce of a play's output_<frame>_bounce.bin (half floats), as a memory map."""
    with open(path, "rb") as file:
        file.seek(96)
        while len(head := file.read(16)) == 16:
            kind, length, size = struct.unpack("<IIQ", head)
            name = file.read(length).decode()
            at = file.tell()
            if name == "bounce" and kind in (3, 9):
                body = file.read(40)
                form = struct.unpack("<8I", body[4:36] if kind == 9 else body[:32])
                columns = struct.unpack("<I", body[:4])[0] if kind == 9 else form[1]
                return np.memmap(path, "f2", "r", at + 32 + (4 if kind == 9 else 0), (form[6], columns, 4))
            file.seek(at + size)
    raise Invalid("no bounce in " + path)


def samples_of(play, folder):
    path, frames = os.path.join(folder, play["path"]), [int(f) for f in play.get("frames", "").split(",") if f]
    if "{frame}" in path:
        planes = [np.load(path.format(frame=f), mmap_mode="r") for f in frames]
    elif os.path.isdir(path):
        for log in glob.glob(path + "/*.log"):
            with open(log, encoding="utf-8", errors="replace") as text:
                if "unknown reuse word" in text.read():
                    raise Invalid(f"{path}: the helper did not know its reuse word")
        planes = [host_plane(f"{path}/output_{f}_bounce.bin") for f in frames]
    else:
        planes = list(np.load(path, mmap_mode="r"))
        frames = frames or list(range(len(planes)))
    samples = [((int(play.get("start", 0)), f), p) for f, p in zip(frames, planes, strict=True) if f == int(play.get("only", f))]
    for (_, frame), plane in samples:
        # The bars take a NaN as black.
        if broken := int((~np.isfinite(plane[..., :3])).any(-1).sum()):
            raise Invalid(f"{play['path']} frame {frame}: {broken} pixels are no numbers")
    return samples


class Truth:
    def __init__(self, sums, paths):
        """sums: h x w x 8, two halves of (sum of rgb, sum of squared luminance); paths: how many frames each half holds."""
        a, b, (n, m) = np.asarray(sums[..., :4], "f8"), np.asarray(sums[..., 4:8], "f8"), paths
        if not (np.isfinite(a).all() and np.isfinite(b).all()):
            raise Invalid("the exact picture has values that are no numbers")
        self.halves = a[..., :3] / n, b[..., :3] / m
        self.rgb = (a[..., :3] + b[..., :3]) / (n + m)
        self.y = self.rgb @ LUMA
        self.var = np.maximum((a[..., 3] + b[..., 3]) / (n + m) - self.y ** 2, 0) / (n + m - 1)
        self.lit = self.y > 0
        self.scale = self.y + .1 * self.y[self.lit].mean() if self.lit.any() else self.y + 1
        # Its own variance an axis, from the halves: E[(half - half)^2] / 4 where both are as long.
        self.own = np.array([[(((self.halves[0] - self.halves[1]) @ axis / self.scale) ** 2)[at].mean() / 4 for axis in AXES]
                             for at in (self.lit,)])[0] if self.lit.any() else np.zeros(3)

    def halves_agree(self, labels):
        a, b = (mean_of(h @ LUMA, labels) for h in self.halves)
        return bool((np.abs(a - b) <= COUNT_ERRORS * 2 * self.error(labels) + 1e-12).all())

    def error(self, labels):
        count = np.maximum(np.bincount(labels.ravel(), minlength=labels.max() + 1), 1)
        return np.sqrt(np.bincount(labels.ravel(), self.var.ravel(), minlength=labels.max() + 1)) / count


def mean_of(plane, labels):
    size = labels.max() + 1
    return np.bincount(labels.ravel(), plane.ravel(), minlength=size) / np.maximum(np.bincount(labels.ravel(), minlength=size), 1)


def tiles_of(shape):
    y, x = np.indices(shape[:2])
    return y * ROWS // shape[0] * COLUMNS + x * COLUMNS // shape[1]


def means(samples, labels, axis=LUMA):
    """Every sample's mean a label, then their mean and its standard error."""
    each = np.array([mean_of(np.nan_to_num(np.asarray(p[..., :3], "f8")) @ axis, labels) for _, p in samples])
    return each.mean(0), each.std(0, ddof=1) / len(each) ** .5


def check_samples(plays):
    """Two starts are two samples only if their planes differ."""
    seen = {}
    for samples in plays:
        if not samples:
            raise Invalid("an empty selection")
        for key, plane in samples:
            digest = hashlib.sha256(np.ascontiguousarray(plane)).digest()
            if digest in seen:
                raise Invalid(f"start {key[0]} frame {key[1]} = start {seen[digest][0]} frame {seen[digest][1]}, bit for bit: one sample, not two")
            seen[digest] = key


# ---- bars A and M ------------------------------------------------------------------------------------------------------------
def light(truth, labels, base, again, arm, moving=False, names=None):
    """Bar A, or bar M (moving): the arm's light a tile (and region) against the truth's."""
    if not truth.halves_agree(labels):
        return UNJUDGED, "the truth's halves differ"
    (b, eb), (b2, _), (a, ea), t, et = means(base, labels), means(again, labels), means(arm, labels), mean_of(truth.y, labels), truth.error(labels)
    least = 4096 if labels.size > 400_000 else 300
    counts = np.bincount(labels.ravel(), minlength=len(t))
    twice = np.abs(b2 - b)
    own = np.maximum(2 * twice, COUNT_ERRORS * np.hypot(eb, et))
    enough = (counts >= (np.where(np.arange(len(t)) < ROWS * COLUMNS, least, 100) if moving else least)) & (t > 1e-5) & (np.maximum(np.hypot(eb, et), np.hypot(ea, et)) <= .05 * t)
    base_right = np.abs(b - t) <= own
    judged = enough & base_right
    margin = np.maximum(2 * twice, COUNT_ERRORS * np.hypot(ea, et))
    off = np.abs(a - t)
    if moving:
        # NVIDIA's own form loses light here (its bounce points stay where the body was), so it is the measure and need not reach the
        # truth: the arm gives the light it gives. The same starts share their new paths: the error is that of their differences.
        if [k for k, _ in arm] != [k for k, _ in base]:
            raise Invalid("bar M: the arm's samples and the base's are not of the same starts and frames")
        light_of = lambda plane: mean_of(np.nan_to_num(np.asarray(plane[..., :3], "f8")) @ LUMA, labels)
        each = np.array([light_of(p) - light_of(q) for (_, p), (_, q) in zip(arm, base)])
        off, margin = np.abs(a - b), COUNT_ERRORS * each.std(0, ddof=1) / len(each) ** .5
        judged = enough & (margin <= np.where(np.arange(len(t)) < ROWS * COLUMNS, .03, .05) * t)
    over, tiles = judged & (off > margin), ROWS * COLUMNS
    whole = lambda mean: (mean * counts)[:tiles].sum() / (t * counts)[:tiles].sum() - 1
    nearer = moving and abs(whole(a)) < abs(whole(b))
    wrong = int((enough & ~base_right)[:tiles].sum())
    share = (a - t) / np.maximum(t, 1e-12)
    text = (f"{int(over.sum())} of {int(judged.sum())} judged over, all {(a * counts)[:tiles].sum() / (t * counts)[:tiles].sum() - 1:+.2%}, tiles "
            f"{share[judged].min(initial=0):+.2%} to {share[judged].max(initial=0):+.2%}, margin {np.median((margin / np.maximum(t, 1e-12))[judged]) if judged.any() else 0:.2%}, base misses {wrong}")
    factor = .03 if moving else .02
    text += f", a picture x {1 + factor:.2f} told apart in {int((judged & (factor * a > margin)).sum())}"
    if moving:
        text += f", the base itself {whole(b):+.2%}{', the arm is nearer to the truth: say why' if over.any() and nearer else ''}"
    # A tile's margin is 3 to 8 %: only the whole picture (without the tiles the base misses) tells 2 % apart.
    flat = (enough & ~base_right)[labels].astype(int)
    (total, spread), light_of_all = means(arm, flat), mean_of(truth.y, flat)[0]
    bar = COUNT_ERRORS * np.hypot(spread, truth.error(flat))[0]
    whole_off = not moving and abs(total[0] - light_of_all) > bar
    blind = not moving and bar >= factor * light_of_all
    if not moving:
        text += f", the picture as one {total[0] / light_of_all - 1:+.2%}, its margin {bar / light_of_all:.2%}{' OVER' if whole_off else ''}"
    if names:
        text += "; " + ", ".join(f"{n} {share[tiles + i]:+.2%}{'' if judged[tiles + i] else ' (unjudged)'}{' OVER' if over[tiles + i] else ''}" for i, n in enumerate(names))
    # Where the base itself is off, the setting, its wiring or the truth is asked first: no arm fails beside it.
    if not moving and wrong > 2:
        return UNJUDGED, text + f"; NO VERDICT: the base itself is off in {wrong} tiles"
    if whole_off or (over.any() and not nearer):
        return FAIL, text
    if blind or over.any() or judged[:tiles].sum() < 12 or (moving and names and not judged[tiles:tiles + 2].any()):
        return UNJUDGED, text
    return PASS, text


def with_regions(tiles, regions):
    """Labels of the picture twice: its tiles, then its regions (0 = none) behind them; planes are doubled the same way."""
    return np.stack([tiles, np.where(regions > 0, regions + tiles.max(), tiles.max() + regions.max() + 1)])


class Doubled:
    """A plane seen twice, so that one pixel counts in its tile and in its region."""

    def __init__(self, plane):
        self.plane = plane

    def __getitem__(self, at):
        return np.stack([np.asarray(self.plane[at])] * 2)


def light_regions(truth, regions, names, base, again, arm, moving=True):
    labels = with_regions(tiles_of(truth.y.shape), regions)
    both = Truth.__new__(Truth)
    both.halves, both.y, both.var = tuple(np.stack([h] * 2) for h in truth.halves), np.stack([truth.y] * 2), np.stack([truth.var] * 2)
    double = lambda samples: [(k, Doubled(p)) for k, p in samples]
    return light(both, labels, double(base), double(again), double(arm), moving, names)


class Channel:
    """One channel of a plane in the place of all three: its luminance is the channel's light."""

    def __init__(self, plane, number):
        self.plane, self.number = plane, number

    def __getitem__(self, at):
        return np.repeat(np.asarray(self.plane[at])[..., self.number:self.number + 1], 3, -1)


def light_channels(truth, labels, base, again, arm):
    """Bar A for an arm that shows the light of all the paths it weighed (R-2562), whose luminance alone C-1 proves: each channel too."""
    answers = {"brightness": light(truth, labels, base, again, arm)}
    for number, name in enumerate(("red", "green", "blue")):
        one = Truth.__new__(Truth)
        one.halves, one.y = tuple(np.repeat(h[..., number:number + 1], 3, -1) for h in truth.halves), truth.rgb[..., number]
        one.var = truth.var * (one.y / np.maximum(truth.y, 1e-12)) ** 2  # the sums hold the luminance's squares alone
        answers[name] = light(one, labels, *([(k, Channel(p, number)) for k, p in samples] for samples in (base, again, arm)))
    return next(w for w in WORST if w in [word for word, _ in answers.values()]), "; ".join(f"{name}: {word}, {text}" for name, (word, text) in answers.items())


# ---- bar B -------------------------------------------------------------------------------------------------------------------
def edge(truth, without, arm, along="rows", limit=.01, axes=(LUMA,), base=None):
    """Bars B1 and B2 on a soft shadow edge: `truth` with the board, `without` without it; `along`: the edge's place changes with it.
    `base`: NVIDIA's own form as it ships, which trades light for calm there: a band then lies no farther from the truth than its
    band does + 0.5 %, and the edge's width lies between the truth's and its, 3 % past either at most."""
    # A line of the picture along the edge has one share: a pixel's own would sort the truth's noise into the bands.
    cut = 1 if along == "rows" else 0
    line = (truth.y * without.lit).sum(cut) / np.maximum(without.y.sum(cut), 1e-12)
    share = np.broadcast_to(line[:, None] if cut else line, truth.y.shape)
    inside = (share >= .05) & (share <= .95) & without.lit
    bands = np.where(inside, np.clip(((share - .05) / .225).astype(int), 0, 3), 4)
    counts, texts, verdict = np.bincount(bands.ravel(), minlength=5)[:4], [], PASS
    if counts.min() < 2000:
        return UNJUDGED, f"pixels a band {counts.tolist()}, 2,000 needed"
    for axis in axes:
        (a, ea), t = means(arm, bands, axis), mean_of(truth.rgb @ axis, bands)
        errors = np.hypot(ea, truth.error(bands))[:4] / t[:4]
        ratio = a[:4] / t[:4]
        texts.append("B1 " + " ".join(f"{r:.4f}" for r in ratio) + f" (error at most {errors.max():.2%})")
        if errors.max() > .0033:
            verdict = UNJUDGED if verdict == PASS else verdict
        elif (np.abs(ratio - 1) > (limit if base is None else np.abs(means(base, bands, axis)[0][:4] / t[:4] - 1) + .005)).any():
            verdict = FAIL
    # 10, 50 and 90 % of the way from the truth's darkest line to fully lit: what covers the panel sends some light itself.
    dark = np.convolve(line, np.ones(9) / 9, "valid").min()
    profile = lambda y: ((y * without.lit).sum(cut) / np.maximum(without.y.sum(cut), 1e-12) - dark) / (1 - dark)
    profiles = lambda samples: np.stack([profile(np.asarray(plane[..., :3], "f8") @ LUMA) for _, plane in samples])
    starts = profiles(arm)
    marks = [crossings(profile(truth.y)), crossings(starts.mean(0))]
    if None in marks:
        return UNJUDGED if verdict == PASS else verdict, "; ".join(texts) + "; B2: no whole edge in the picture"
    (t10, t50, t90), (a10, a50, a90) = marks
    wide, moved = abs(a90 - a10) / abs(t90 - t10) - 1, a50 - t50
    # The error of both, one start left out at a time and the truth's halves; judged where it is at most half the bar.
    others = np.array([crossings(np.delete(starts, i, 0).mean(0)) or marks[1] for i in range(len(starts))])
    halves = [crossings(profile(h @ LUMA)) or marks[0] for h in truth.halves]
    of = lambda what: np.hypot(np.std([what(o) for o in others]) * (len(starts) - 1) ** .5, abs(what(halves[0]) - what(halves[1])) / 2)
    wide_error, moved_error = of(lambda m: abs(m[2] - m[0])) / abs(t90 - t10), of(lambda m: m[1])
    texts.append(f"B2 width {abs(t90 - t10):.1f} pixels, the arm's {wide:+.2%} (error {wide_error:.2%}), middle {moved:+.3f} pixel (error {moved_error:.3f})")
    calm = None if base is None else profiles(base)
    own = None if base is None else crossings(calm.mean(0))
    own_wide = 0. if own is None else abs(own[2] - own[0]) / abs(t90 - t10) - 1
    if own is not None:  # its own error counts too
        others = np.array([crossings(np.delete(calm, i, 0).mean(0)) or own for i in range(len(calm))])
        wide_error = np.hypot(wide_error, np.std(np.abs(others[:, 2] - others[:, 0])) * (len(calm) - 1) ** .5 / abs(t90 - t10))
    if base is not None:
        texts.append("the base has no whole edge in the picture" if own is None else f"the base's width {own_wide:+.2%} (error of both {wide_error:.2%})")
    if verdict != FAIL and (abs(t90 - t10) < 60 or wide_error > .015 or moved_error > .125 or (base is not None and own is None)):
        verdict = UNJUDGED
    elif not min(own_wide, 0.) - .03 <= wide <= max(own_wide, 0.) + .03 or (base is None and abs(moved) > .25):
        verdict = FAIL
    return verdict, "; ".join(texts)


def crossings(profile):
    """Where a shadow edge's profile passes 10, 50 and 90 % of its way between dark (0) and lit (1): a line through 9 places."""
    order = profile if profile[-1] > profile[0] else profile[::-1]
    found = []
    for level in (.1, .5, .9):
        above = np.nonzero((order[:-1] < level) & (order[1:] >= level))[0]
        if not len(above):
            return None
        middle = int(round(above.mean()))
        at = np.arange(max(middle - 4, 0), min(middle + 5, len(order)))
        slope, offset = np.polyfit(at, order[at], 1)
        found.append((level - offset) / slope if slope > 0 else float(middle))
    return found if order is profile else [len(profile) - 1 - f for f in found]


# ---- bar C -------------------------------------------------------------------------------------------------------------------
def gram(samples, truth, mask=None, axes=AXES[:1]):
    """Mean over the pixels of d_i d_j, d = (sample - truth) / (truth + 0.1 x its mean): n x n an axis, band by band."""
    mask = truth.lit if mask is None else truth.lit & mask
    total = np.zeros((len(axes), len(samples), len(samples)))
    for top in range(0, len(mask), BAND):
        at = np.s_[top:top + BAND]
        inside = mask[at]
        rows = np.array([(np.nan_to_num(np.asarray(p[at][..., :3], "f8"))[inside] - truth.rgb[at][inside]) / truth.scale[at][inside][:, None] for _, p in samples])
        for index, axis in enumerate(axes):
            d = rows @ axis
            total[index] += d @ d.T
    return total / max(mask.sum(), 1)


def error_and_bias(products, own, draw=None):
    """E and its bias part (the products of different samples), without the truth's own variance."""
    n = len(products)
    weight = np.ones(n) if draw is None else np.bincount(draw, minlength=n)
    diagonal = np.diag(products)
    pairs = np.outer(weight, weight) * (1 - np.eye(n))
    return (weight * diagonal).sum() / weight.sum() - own, (pairs * products).sum() / max(pairs.sum(), 1) - own


def correlation(samples, truth):
    """Of 16 x 16 block means of one start's neighbouring samples (0 where they are independent)."""
    h, w = (s // 16 for s in truth.y.shape)
    blocks = np.array([((np.asarray(p[:h * 16, :w * 16, :3], "f8") @ LUMA) / truth.scale[:h * 16, :w * 16]).reshape(h, 16, w, 16).mean((1, 3)) for _, p in samples])
    blocks -= blocks.mean(0)
    pairs = [(i, j) for i, (k, _) in enumerate(samples) for j, (l, _) in enumerate(samples) if k[0] == l[0] and l[1] > k[1] and not any(k[0] == m[0] and k[1] < m[1] < l[1] for m, _ in samples)]
    return float(np.mean([(blocks[i] * blocks[j]).mean() for i, j in pairs]) / (blocks ** 2).mean() + 1 / (len(samples) - 1)) if pairs else 0.


def curve(points, time):
    """The base's value at `time` between its (time, value) points, straight in log time and log value; None outside them."""
    points = sorted(points)
    for (t0, e0), (t1, e1) in zip(points, points[1:]):
        if t0 <= time <= t1:
            at = np.log(time / t0) / np.log(t1 / t0) if t1 > t0 else 0.
            return float(np.exp(np.log(e0) * (1 - at) + np.log(e1) * at)) if e0 > 0 and e1 > 0 else e0 * (1 - at) + e1 * at
    return None


def equal_time(view, times=("t4k", "town")):
    """Bar C on one view. view: truth, near {form: (samples, play)}, again (near1's A / A samples), arm (samples, play), classes,
    base (samples, play): the arm against it, each over the near curve at its own time; axis: of AXES."""
    truth, near, (arm, fields) = view["truth"], view["near"], view["arm"]
    keys = [k for k, _ in arm]
    base, axis = view.get("base"), view.get("axis", 0)
    if any([k for k, _ in s] != keys for s, _ in [*near.values()] + ([base] if base else [])):
        raise Invalid("the arm's samples and the base's are not of the same starts and frames")
    lines, worst = [], correlation(near["near1"][0], truth)
    played = {name: s for name, (s, _) in near.items()} | {"arm": arm, "again": view["again"]} | ({"base": base[0]} if base else {})
    products = {name: gram(s, truth, None, AXES[axis:axis + 1])[0] for name, s in played.items()}
    own = truth.own[axis]
    values = {name: error_and_bias(g, own) for name, g in products.items()}
    draws = np.random.default_rng(1).integers(0, len(arm), (DRAWS, len(arm)))
    # A / A: one difference can be near 0 by chance, so its size is that of 95 % of the draws.
    pairs = [(error_and_bias(products["again"], own, d), error_and_bias(products["near1"], own, d)) for d in draws]
    floor, bias_floor = (np.percentile(np.abs(d), 95) for d in ([a[0] / b[0] - 1 for a, b in pairs], [a[1] - b[1] for a, b in pairs]))
    out = {"floor": floor, "verdicts": [], "ranges": []}
    lines.append(f"correlation of samples {worst:+.2f}; E " + ", ".join(f"{n} {v[0]:.4g} (bias {v[1]:.2g})" for n, v in values.items()) + f"; A / A {floor:.2%}")
    for name in times:
        if name not in fields or base and name not in base[1]:
            continue
        time, clock = float(fields[name]), {n: float(p[name]) for n, (_, p) in near.items()}
        first = clock["near1"]
        at = lambda source, part, time=time: curve([(clock[n], source[n][part]) for n in near], time)
        if base:
            other = float(base[1][name])
            if at(values, 0) is None or at(values, 0, other) is None:
                out["verdicts"].append("outside")
                lines.append(f"{name}: {time:.3f} or the base's {other:.3f} is outside the curve ({first:.3f} to {max(clock.values()):.3f})")
                continue
            against = lambda some: some["arm"][0] / at(some, 0) / (some["base"][0] / at(some, 0, other))
            limit = values["base"][1]
        elif time < first:
            ratio = values["arm"][0] / values["near1"][0]
            won = ratio - 1 <= floor and first - time > float(fields.get("spread", 0)) and values["arm"][1] <= values["near1"][1] + bias_floor
            out["verdicts"].append("win" if won else "loss")
            lines.append(f"{name}: {time:.3f}, faster than near1's {first:.3f}; E {ratio:.4f} of near1's: {out['verdicts'][-1]}")
            continue
        elif at(values, 0) is None:
            out["verdicts"].append("outside")
            lines.append(f"{name}: {time:.3f} is past the curve's last point {max(clock.values()):.3f}: play near6 / near8, nothing is read outside the points")
            continue
        else:
            against, limit = lambda some: some["arm"][0] / at(some, 0), at(values, 1)
        ratio = against(values)
        drawn = [against({n: error_and_bias(products[n], own, draw) for n in products if n != "again"}) for draw in draws]
        low, high = np.percentile(drawn, (2.5, 97.5))
        biased = values["arm"][1] > limit + bias_floor
        out["verdicts"].append("biased" if biased and ratio < 1 else "win" if high < 1 - 1e-9 else "loss" if ratio - 1 > floor else "even")
        lines.append(f"{name}: {time:.3f}; E / {'the base, both over ' if base else ''}the curve's {ratio:.4f} ({low:.4f} to {high:.4f}), bias {values['arm'][1]:.3g} against {limit:.3g} + {bias_floor:.2g}: {out['verdicts'][-1]}")
        out["range"] = ratio, low, high
        out["ranges"].append((low, high))
    if view.get("classes") is not None:
        for number, what in CLASSES.items():
            inside = (view["classes"] == number) & truth.lit
            part = inside.sum() / max(truth.lit.sum(), 1)
            if part < .05:
                lines.append(f"{what}: {part:.1%} of the pixels: UNJUDGED")
            else:
                e = {n: error_and_bias(gram(s, truth, inside)[0], 0)[0] for n, s in (("arm", arm), ("near1", near["near1"][0]))}
                lines.append(f"{what}: {part:.1%}, E arm {e['arm']:.4g}, near1 {e['near1']:.4g}")
    out["correlated"] = worst > .2
    return out, lines


def win(views, moves=False, good=False):
    """WIN: below 1.00 with its whole range in at least two of the three views, in none above it by more than A / A.
    good: AS GOOD is enough: in every view the range holds 1.00 or lies below it, none above by more than A / A."""
    lines, kinds, ranges, bad = [], [], [], False
    for name, view in views.items():
        out, text = equal_time(view)
        lines += [f"{name}: {line}" for line in text]
        ranges += out["ranges"]
        bad = bad or out["correlated"] or "outside" in out["verdicts"] or len(out["verdicts"]) < 2
        # A win must hold with both times.
        kinds.append("loss" if {"loss", "biased"} & set(out["verdicts"]) else "win" if set(out["verdicts"]) == {"win"} else "even")
    if moves:
        return UNJUDGED, lines + ["against the moves a pixel, not against time: a first look, no verdict"]
    if bad:
        return UNJUDGED, lines + ["samples too close together, a time outside the curve, or one of the two times not given"]
    if good:
        worse, unsure = "loss" in kinds or any(low > 1 for low, _ in ranges), any(high > AS_GOOD for _, high in ranges)
        verdict, said = (FAIL, "not as good") if worse else (UNJUDGED, f"a range reaches above {AS_GOOD}: more samples") if unsure else (PASS, "AS GOOD")
        return verdict, lines + [f"views: {', '.join(kinds)}: {said}"]
    won = "loss" not in kinds and kinds.count("win") >= 2
    return (PASS if won else FAIL), lines + [f"views: {', '.join(kinds)}: {'WIN' if won else 'no win'}"]


def fresh(truth, regions, names, base, again, arm):
    """Freshly uncovered pixels (region 1): the light by bar A, and an E not above the base's by more than A / A."""
    verdict, text = light_regions(truth, regions, names, base, again, arm, False)
    products = [gram(s, truth, regions == 1)[0] for s in (arm, base, again)]
    own = float(np.mean((((truth.halves[0] - truth.halves[1]) @ LUMA / truth.scale)[(regions == 1) & truth.lit]) ** 2) / 4)
    of = lambda g, draw=None: error_and_bias(g, own, draw)[0]
    draws = np.random.default_rng(3).integers(0, len(arm), (DRAWS, len(arm)))
    ratio, floor = of(products[0]) / of(products[1]), np.percentile([abs(of(products[2], d) / of(products[1], d) - 1) for d in draws], 95)
    return (FAIL if ratio - 1 > floor else verdict), f"{text}; E on them {ratio:.4f} of the base's, A / A {floor:.2%}"


def colour(truth, arm, plain):
    """R-2562: the two colour axes' E against the same arm without `c`; its luminance unchanged."""
    a, b = gram(arm, truth, None, AXES), gram(plain, truth, None, AXES)
    of = lambda g, draw=None: sum(error_and_bias(g[i], truth.own[i], draw)[0] for i in (1, 2))
    draws = np.random.default_rng(2).integers(0, len(arm), (DRAWS, len(arm)))
    low, high = np.percentile([of(a, d) / of(b, d) for d in draws], (2.5, 97.5))
    y = error_and_bias(a[0], truth.own[0])[0] / error_and_bias(b[0], truth.own[0])[0] - 1
    return (PASS if high < 1 and abs(y) <= 1e-3 else FAIL), f"colour axes' E {of(a) / of(b):.4f} ({low:.4f} to {high:.4f}), brightness {y:+.2e}"


# ---- bar D (after Ray Reconstruction) ------------------------------------------------------------------------------------------
def r11(word):
    part = lambda v, bits: np.where(v >> bits > 0, np.ldexp(1 + (v & ((1 << bits) - 1)) / (1 << bits), (v >> bits).astype("i4") - 15), np.ldexp((v & ((1 << bits) - 1)) / (1 << bits), -14)).astype("f4")
    return part(word & 0x7ff, 6) * LUMA[0] + part((word >> 11) & 0x7ff, 6) * LUMA[1] + part(word >> 22, 5) * LUMA[2]


def box(plane):
    for axis in (0, 1):
        total = np.cumsum(np.insert(plane.astype("f8"), 0, 0, axis), axis)
        plane = (np.take(total, range(7, total.shape[axis]), axis) - np.take(total, range(total.shape[axis] - 7), axis)) / 7
    return plane


ERRORS = 5  # a body's light: standard errors


def body(truth, regions, names, arm, line, limits, others):
    """R-2735: a view's light, whole, by region (the body, the ground ahead of its walk and behind it, the rest) and by tile, against the
    exact picture; or against another form's plays of the same starts."""
    tiles = tiles_of(truth.y.shape)
    whole = np.zeros_like(tiles)
    double = lambda plane: np.stack([np.nan_to_num(np.asarray(plane, "f8"))] * 3)
    labels = np.stack([whole, regions, tiles + len(names) + 1])
    light_of = lambda plane: mean_of(double(np.asarray(plane[..., :3], "f8") @ LUMA), labels)
    count = np.bincount(labels.ravel())
    t = mean_of(double(truth.y), labels)
    et = np.sqrt(np.bincount(labels.ravel(), double(truth.var).ravel())) / np.maximum(count, 1)
    each = np.array([light_of(p) for _, p in arm])
    name_of = lambda i: "whole" if i == 0 else names[i - 1] if i <= len(names) else f"tile {i - len(names) - 1}"
    if "against" in line:
        beside = [light_of(p) for k, p in others(line["against"]) if k in {k for k, _ in arm}]
        if len(beside) != len(arm):
            raise Invalid("not the same starts")
        apart = each - np.array(beside)
        off, error = np.abs(apart.mean(0)), apart.std(0, ddof=1) / len(arm) ** .5
        over = (off > ERRORS * error) & (count > 0)
        worst = np.argmax(off / np.maximum(t, 1e-9))
        return (FAIL if over.any() else PASS), f"{int(over.sum())} of {int((count > 0).sum())} places over {ERRORS} errors from {line['against']}, the farthest {off[worst] / t[worst]:.3%} ({name_of(worst)}, its error {error[worst] / t[worst]:.3%})"
    a, error = each.mean(0), np.hypot(each.std(0, ddof=1) / len(arm) ** .5, et)
    share, spread = a / np.maximum(t, 1e-12) - 1, error / np.maximum(t, 1e-12)
    faults, unsure = [], []
    rules = 1 + len(names)
    lit = (count > 0) & (t > 1e-5)
    faults += [f"{name_of(i)} brighter" for i in range(rules) if lit[i] and share[i] > ERRORS * spread[i]]
    if "whole" in line and abs(share[0]) > float(line["whole"]):
        faults.append("whole")
    if "within" in line and abs(share[0]) > float(line["within"]) * spread[0]:
        faults.append("whole")
    for side in ("ahead", "behind", "body"):
        if side not in line:
            continue
        i, rule = 1 + names.index(side), line[side]
        if count[i] < 60 or spread[i] > .03:
            unsure.append(f"{side}: {count[i]} pixels, error {spread[i]:.1%}")
        if rule in limits:
            if share[i] < limits[rule] - ERRORS * spread[i]:
                faults.append(f"{side} under {limits[rule]:+.1%} - {ERRORS} errors")
        elif abs(share[i]) > float(rule) * spread[i]:
            faults.append(f"{side} over {rule} errors")
    if "third" in line:
        base = np.array([light_of(p) for _, p in others(line["third"])]).mean(0)[0] / t[0] - 1
        if abs(share[0]) > abs(base) / 3:
            faults.append(f"whole over a third of {base:+.2%}")
    text = ", ".join(f"{name_of(i)} {share[i]:+.2%} +- {spread[i]:.2%}" + (f" ({count[i]} px, light {t[i]:.4f})" if i else "") for i in range(rules) if count[i])
    apart = [f"{name_of(i)} {share[i]:+.1%} +- {spread[i]:.1%}" for i in range(rules, len(t)) if lit[i] and abs(share[i]) > ERRORS * spread[i]]
    text += f"; tiles over {ERRORS} errors (no verdict): " + (", ".join(apart) or "none")
    if "report" in line:
        return PASS, "REPORT " + text
    return (FAIL if faults else UNJUDGED if unsure else PASS), text + "".join(f"; {word.upper()}" for word in faults) + "".join(f"; unsure {word}" for word in unsure)


def body_noise(truth, regions, names, arm, base):
    """M-5: the spread over the starts in the ground within 1 m of the body, over the light squared, against the base's: at most 1.10 x."""
    ring = np.isin(regions, [1 + names.index("ahead"), 1 + names.index("behind")]) & truth.lit
    def spread(samples):
        planes = np.array([np.nan_to_num(np.asarray(p[..., :3], "f8")) @ LUMA for _, p in samples])[:, ring]
        return (planes.var(0, ddof=1) / truth.scale[ring] ** 2).mean()
    ratio = spread(arm) / spread(base)
    return (PASS if ratio <= 1.10 else FAIL), f"{ratio:.3f} x the base's noise in the ring ({int(ring.sum())} pixels, {len(arm)} and {len(base)} starts)"


def still_noise(truth, regions, names, arm, sight, still, walks=1.):
    """M-5 beside the same body standing there from the start (`still`: its plays by their number of frames; it loses no light), a pixel's
    after no more frames than its ground has been in sight: half the mean distance between two starts (Gini), which few bright samples
    can not carry, over the exact light: at most 1.10 x `walks`, what the walk itself adds with every step of the reuse exact. No verdict for a form that loses light there: it looks calm."""
    ring = np.isin(regions, [1 + names.index("ahead"), 1 + names.index("behind")]) & truth.lit
    planes = lambda samples: np.array([np.nan_to_num(np.asarray(p[..., :3], "f8")) @ LUMA for _, p in samples])[:, ring]
    def gini(a):
        n = len(a)
        return ((2 * np.arange(n) - n + 1)[:, None] * np.sort(a, 0)).sum(0) / (n * (n - 1))
    own, frames, base = planes(arm), sorted(still), 0.
    for i, frame in enumerate(frames):
        seen = (sight[ring] >= frame) & (sight[ring] < (frames[i + 1] if i + 1 < len(frames) else np.inf))
        base = base + np.where(seen, gini(planes(still[frame])), 0.)
    ratio = (gini(own) / truth.scale[ring]).mean() / (base / truth.scale[ring]).mean()
    light = own.mean(1) / truth.y[ring].mean() - 1
    error = np.hypot(light.std(ddof=1) / len(own) ** .5, truth.var[ring].sum() ** .5 / truth.y[ring].sum())
    text = f"{ratio:.3f} x the standing body's noise in the ring ({int(ring.sum())} pixels, {len(own)} starts), light there {light.mean():+.2%} +- {error:.2%}"
    return (UNJUDGED if abs(light.mean()) > ERRORS * error else PASS if ratio <= 1.10 * walks else FAIL), text


def noise(pictures):
    """The 7 x 7 blur's frame-to-frame change and its distance from the pictures' mean, over the mean light."""
    mean = box(sum(r11(np.asarray(p)).astype("f8") for p in pictures) / len(pictures))
    change = spread = 0.
    last = None
    for picture in pictures:
        now = box(r11(np.asarray(picture)))
        spread += np.abs(now - mean).mean() / mean.mean() / len(pictures)
        change += 0. if last is None else np.abs(now - last).mean() / mean.mean() / (len(pictures) - 1)
        last = now
    return np.array([change, spread])


def denoised(arm, arm_again, base, base_again):
    if len(arm) == len(base) and all(np.array_equal(a, b) for a, b in zip(arm, base)):
        raise Invalid("the arm is the base, bit for bit")
    values = [noise(p) for p in (arm, arm_again, base, base_again)]
    floor = np.maximum(np.abs(values[0] - values[1]), np.abs(values[2] - values[3]))
    a, b = (values[0] + values[1]) / 2, (values[2] + values[3]) / 2
    return (PASS if (a <= b + floor).all() else FAIL), "; ".join(f"{n} {x:.5f} against {y:.5f} + {f:.5f}" for n, x, y, f in zip(("change", "noise"), a, b, floor))


# ---- bar N (after Ray Reconstruction, start against start) ---------------------------------------------------------------------
def apart(starts):
    """Two starts at the same frames, a block's mean of (a - b)^2 / 2 over the light there: a pixel's, and after the 7 x 7 blur.
    What stands still in one start (reuse makes such patterns) is noise here; bar D, inside one start, calls it calm."""
    if len(starts) != 2 or len(starts[0]) != len(starts[1]):
        raise Invalid("bar N needs two starts with the same frames")
    total = 0.
    for pair in zip(*starts):
        if np.array_equal(*pair):
            raise Invalid("two starts show one picture, bit for bit")
        a, b = (r11(np.asarray(p)).astype("f8") for p in pair)
        light = box((a + b) / 2)
        scale, (rows, columns) = light + .1 * light.mean(), (n // BLOCK for n in light.shape)
        each = np.array([(a - b)[3:-3, 3:-3], box(a - b)]) / scale
        total = total + (each ** 2 / 2)[:, :rows * BLOCK, :columns * BLOCK].reshape(2, rows, BLOCK, columns, BLOCK).mean((2, 4)).reshape(2, -1)
    return total / len(starts[0])


def quiet(arm, points, time=0.):
    """The arm's noise over the points' ({form: (time, starts)}) at the arm's own time; past an end point: against that point."""
    mine, line = apart(arm), sorted(((t, apart(s)) for t, s in points.values()), key=lambda p: p[0])
    clock = min(max(time, line[0][0]), line[-1][0])
    draws = np.random.default_rng(4).integers(0, mine.shape[1], (DRAWS, mine.shape[1]))
    kinds, said = [], [] if clock == time or len(line) == 1 else [f"{time:.3f} is outside the curve, against its end at {clock:.3f}"]
    for kind, what in enumerate(("pixel", "7 x 7")):
        of = lambda noise, draw=np.s_[:]: float(noise[kind][draw].mean() ** .5)
        base = lambda draw=np.s_[:]: curve([(t, of(n, draw)) for t, n in line], clock) if len(line) > 1 else of(line[0][1], draw)
        low, high = np.percentile([of(mine, d) / base(d) for d in draws], (2.5, 97.5))
        kinds.append("quieter" if high < 1 else "noisier" if low > 1 else "as quiet" if high <= AS_GOOD else "unsure")
        said.append(f"{what} {of(mine):.5f}, over the curve's {of(mine) / base():.4f} ({low:.4f} to {high:.4f}): {kinds[-1]}")
    return (FAIL if "noisier" in kinds else UNJUDGED if "unsure" in kinds else PASS), "; ".join(said)


# ---- the file of plays ---------------------------------------------------------------------------------------------------------
def judge(path):
    folder, views, plays, verdicts = os.path.dirname(os.path.abspath(path)), {}, [], []
    load = lambda name: np.load(os.path.join(folder, name), mmap_mode="r")
    truth_of = lambda v, key="file": Truth(load(views[v]["truth"][key]), [int(n) for n in views[v]["truth"]["paths"].split(",")])

    def chosen(view, setting, form, again=0):
        found = [p for p in plays if (p["view"], p["setting"], p["form"], int(p.get("set", 0))) == (view, setting, form, again)]
        if not found:
            raise Invalid(f"no play of {form} ({setting}, set {again}) on {view}")
        if any(int(p.get("of", len(found))) != len(found) for p in found):
            raise Invalid(f"{form} ({setting}, set {again}) on {view}: {len(found)} of {found[0]['of']} starts")
        for play in found:
            if not WORDS.fullmatch(play.get("word", form)):
                raise Invalid(f"unknown reuse word {play.get('word', form)}")
        return found

    def pictures(play):
        w, h = (int(n) for n in play.get("size", "3840x2160").split("x"))
        return np.memmap(os.path.join(folder, play["rr"]), "<u4", "r").reshape(-1, h, w)

    def pick(view, setting, form, again=0):
        found = chosen(view, setting, form, again)
        if "rr" in found[0]:
            return pictures(found[0]), found[0]
        samples = sorted((s for p in found for s in samples_of(p, folder)), key=lambda s: s[0])
        return samples, found[0]

    def one(line):
        names, setting, arm, base = line["view"].split(","), line["setting"], line["arm"], line.get("base", "near1")
        if line["bar"] in ("BODY", "NOISE"):
            limits = {}
            if os.path.exists(os.path.join(folder, "limits.txt")):
                with open(os.path.join(folder, "limits.txt"), encoding="utf-8") as text:
                    limits = {w[0]: float(w[1]) for w in (raw.split("#")[0].split() for raw in text) if w}
            said, worst = [], []
            for name in names:
                view, tested = views[name], pick(name, setting, arm)[0]
                check_samples([tested])
                about = (truth_of(name), np.asarray(load(view["regions"])), view["names"].split(","), tested)
                if "still" in line:
                    frames = {int(v.rsplit("_", 1)[1]): pick(v, setting, base)[0] for v in {p["view"] for p in plays} if v.rsplit("_", 1)[0] == line["still"]}
                    verdict, words = still_noise(*about, np.asarray(load(line["sight"])), frames, float(line.get("walks", 1)))
                    worst.append(verdict)
                    said.append(f"{verdict} {name}: {words}")
                    continue
                verdict, words = body(*about, line, limits, lambda form: pick(name, setting, form)[0]) if line["bar"] == "BODY" else body_noise(*about, pick(name, setting, base)[0])
                worst.append(verdict)
                said.append(f"{verdict} {name}: {words}")
            return next(w for w in WORST if w in worst), said
        if line["bar"] == "D":
            return denoised(*(pick(names[0], setting, f, again)[0] for f in (arm, base) for again in (0, 1)))
        if line["bar"] == "N":
            clock, plays_of = line.get("clock", "t4k"), {f: chosen(names[0], setting, f) for f in (arm, *line["curve"].split(","))}
            time = {f: float(found[0].get(clock, 0) if len(plays_of) == 2 else found[0][clock]) for f, found in plays_of.items()}
            sets = {f: (time[f], [pictures(p) for p in found]) for f, found in plays_of.items()}
            return quiet(sets[arm][1], {f: s for f, s in sets.items() if f != arm}, time[arm])
        if line["bar"] == "C":
            sets = {}
            for name in names:
                near = {f: pick(name, setting, f) for f in sorted({p["form"] for p in plays if p["view"] == name and re.fullmatch("near[1-8]", p["form"])})}
                sets[name] = {"truth": truth_of(name), "near": near, "again": pick(name, setting, "near1", 1)[0], "arm": pick(name, setting, arm),
                              "classes": load(views[name]["classes"]) if "classes" in views[name] else None,
                              "base": pick(name, setting, base) if base != "near1" else None, "axis": int(line.get("axis", 0))}
                others = {f: sets[name][key][0] for f, key in ((arm, "arm"), (base, "base")) if f not in near}
                check_samples([s for s, _ in near.values()] + [sets[name]["again"], *others.values()])
            return win(sets, views[names[0]].get("clock") == "moves", line.get("rule") == "good")
        view, truth, tested = views[names[0]], truth_of(names[0]), pick(names[0], setting, arm)[0]
        if line["bar"] == "B":
            own = pick(names[0], setting, base)[0] if arm != base else None
            check_samples([tested] if own is None else [own, tested])
            return edge(truth, truth_of(names[0], "without"), tested, view.get("edge", "rows"), float(line.get("limit", .01)), np.eye(3) if line.get("channels") else (LUMA,), own if setting == "s" else None)
        if line["bar"] == "COLOUR":
            return colour(truth, tested, pick(names[0], setting, base)[0])
        first, again = pick(names[0], setting, base)[0], pick(names[0], setting, base, 1)[0]
        check_samples([first, again, tested] if arm != base else [first, again])
        if line["bar"] == "FRESH":
            return fresh(truth, np.asarray(load(view["regions"])), view["names"].split(","), first, again, tested)
        if line["bar"] == "M":
            return light_regions(truth, np.asarray(load(view["regions"])), view["names"].split(","), first, again, tested)
        if line["bar"] != "A":
            raise Invalid(f"unknown bar {line['bar']}")
        return (light_channels if re.match("pair[13][er]?c", arm) else light)(truth, tiles_of(truth.y.shape), first, again, tested)

    with open(path, encoding="utf-8") as text:
        for raw in text:
            words = shlex.split(raw, comments=True, posix=False)
            if not words:
                continue
            line = dict(w.split("=", 1) for w in words[1:])
            if words[0] == "view":
                views[line["name"]] = line
            elif words[0] == "truth":
                views[line["view"]]["truth"] = line
            elif words[0] == "play":
                plays.append(line)
            else:
                try:
                    verdict, said = one(line)
                    told = said if isinstance(said, list) else [said]
                    if line.get("expect") == FAIL:
                        verdict, said = (PASS if verdict == FAIL else FAIL), ["a control, " + ("caught" if verdict == FAIL else "NOT CAUGHT"), *told]
                    elif "report" in line and line["bar"] != "BODY":  # BODY's says so itself
                        verdict, said = PASS, [f"REPORT ({verdict})", *told]
                except (Invalid, OSError, KeyError, ValueError) as reason:
                    verdict, said = INVALID, str(reason)
                verdicts.append(verdict)
                print(f"{verdict} bar {line['bar']} {line['view']} ({line['setting']}) {line['arm']}: " + ("\n   ".join(["", *said]) if isinstance(said, list) else said))
    return next((w for w in WORST if w in verdicts), INVALID)


def more_cases(expect):
    """Cases a judge with one rule left out answers wrongly: each asks for one rule of a bar."""
    random, shape = np.random.default_rng(7), (144, 256)
    y, x = np.indices(shape)
    picture = (.2 + .15 * np.sin(x / 40) * np.cos(y / 30))[..., None] * np.array([1., .8, .6]) + .05
    frames = [(s, f) for s in (0, 1) for f in range(40, 321, 40)]

    def play(factor=1., spread=1., picture=picture):
        shape_of = 1 / (.6 * spread)
        return [(k, (picture * factor * random.gamma(shape_of, 1 / shape_of, shape)[..., None]).astype("f4")) for k in frames]

    def truth(picture=picture, paths=2048):
        halves = []
        for _ in (0, 1):
            halves += [picture * (1 + random.normal(0, (.6 / paths) ** .5, shape))[..., None] * paths, ((picture @ LUMA) ** 2 * 1.6 * paths)[..., None]]
        return Truth(np.concatenate(halves, -1), (paths, paths))

    scaled = lambda samples, factor: [(k, p * factor) for k, p in samples]
    tiles, t, first, again = tiles_of(shape), truth(), play(), play()
    black = lambda which: picture * np.where(np.isin(tiles, which), 0., 1.)[..., None]
    one_black, many_black = black([8]), black(range(14))
    glow = [(k, p + np.where(tiles == 8, 1e-7, 0.)[..., None]) for k, p in play(picture=one_black)]
    expect(light(truth(one_black), tiles, play(picture=one_black), play(picture=one_black), glow)[0] == PASS, "A: a black tile where the arm has 1e-7 is not judged")
    expect(light(truth(many_black), tiles, *(play(picture=many_black) for _ in range(3)))[0] == UNJUDGED, "A: 14 black tiles of 24: UNJUDGED")
    expect(light(t, tiles, first, again, play(.96))[0] == FAIL, "A: a picture x 0.96 is told apart")
    calm = play(1., .2)
    seen = light(t, tiles, first, again, scaled(calm, 1.006))
    expect(seen[0] == FAIL and seen[1].startswith("0 of 24 judged over"), "A: the picture as one is told apart where no tile is: " + seen[1])
    seen = light(t, tiles, first, again, scaled(calm, np.where(tiles == 8, 1.03, 1.)[..., None]))
    expect(seen[0] == FAIL and seen[1].endswith("%"), "A: one tile 3 % too bright is told apart where the picture as one is not: " + seen[1])
    expect(light(t, tiles, first, again, scaled(calm, np.where(tiles == 8, .97, 1.)[..., None]))[0] == FAIL, "A: one tile 3 % too dark is told apart")
    expect(light(t, tiles, first, again, play(1., 60.))[0] == UNJUDGED, "A: an arm so noisy that 2 % of the whole picture is not told apart: UNJUDGED")
    seen = light_channels(t, tiles, first, again, scaled(calm, np.array([1.1, 1 - .1 * LUMA[0] / (LUMA[1] * .8), 1.])))
    expect(light(t, tiles, first, again, calm)[0] == light_channels(t, tiles, first, again, calm)[0] == PASS and seen[0] == FAIL, "A a channel: red x 1.1 at the same brightness is told apart")

    regions = np.where((x > 100) & (x < 140) & (y > 30) & (y < 80), 1, np.where((x >= 140) & (x < 180) & (y > 30) & (y < 80), 2, 3))
    names, no_body = ["front", "back", "rest"], picture * (regions == 3)[..., None]
    hidden = play(picture=no_body)
    expect(light_regions(truth(no_body), regions, names, hidden, play(picture=no_body), [(k, p * random.gamma(400, 1 / 400, shape)[..., None]) for k, p in hidden])[0] == UNJUDGED, "M: front and back both black: UNJUDGED")
    dark = play(.94)
    near_it = lambda factor=1.: [(k, p * factor * random.gamma(400, 1 / 400, shape)[..., None]) for k, p in dark]
    moving = lambda arm: light_regions(t, regions, names, dark, scaled(again, .94), arm)
    seen = moving(near_it())
    expect(seen[0] == PASS and "the base itself -6" in seen[1], "M: the light of NVIDIA's own form, 6 % under the truth, passes: " + seen[1])
    expect(moving(near_it(.98))[0] == FAIL, "M: 2 % darker than NVIDIA's own form is told apart")
    seen = moving(near_it(1.03))
    expect(seen[0] == UNJUDGED and "say why" in seen[1], "M: over the bar but nearer to the truth: UNJUDGED")
    expect(moving(near_it(np.where(regions == 1, .93, 1.)[..., None]))[0] == FAIL, "M: a body's front alone 7 % darker is told apart")
    try:
        moving([((s, f + 1), p) for (s, f), p in dark])
        refused = False
    except Invalid:
        refused = True
    expect(refused, "M: other frames than the base's: INVALID")
    expect(fresh(t, np.where(regions == 1, 1, 2), ["fresh", "rest"], first, again, scaled(play(1., .5), np.where(regions == 1, .92, 1.)[..., None]))[0] == FAIL, "FRESH: 8 % too dark there is told apart")

    ramp, lit = np.clip((y - 30.) / 90, 0, 1), np.full((*shape, 3), .3)
    board, open_ = truth(lit * (.02 + .98 * ramp)[..., None]), truth(lit)
    shade = lambda ramp, spread=.05: play(1., spread, lit * (.02 + .98 * ramp)[..., None])
    expect(edge(board, open_, shade(ramp, 3.), limit=1e-4)[0] == UNJUDGED, "B: too noisy to judge: UNJUDGED")
    expect(edge(board, open_, shade(ramp, .6))[0] == UNJUDGED, "B2: its place not sure enough: UNJUDGED")
    expect(edge(board, open_, shade(np.where(ramp < .999, ramp * .97, 1.)), limit=.01)[0] == FAIL, "B1: 3 % too dark in the soft edge is told apart")
    wide = lambda by: np.clip((y - 75.) / (90 * by) + .5, 0, 1)
    expect(edge(board, open_, shade(wide(1.11)), limit=.5)[0] == FAIL, "B2: an edge 11 % too wide is told apart where B1 is set wide")
    expect(edge(board, open_, shade(np.clip((y - 30.4) / 90, 0, 1)), limit=.5)[0] == FAIL, "B2: an edge 0.4 pixel aside is told apart where B1 is set wide")
    own = shade(ramp * .96)
    expect(edge(board, open_, shade(ramp * .96), base=own)[0] == PASS and edge(board, open_, shade(ramp * .96))[0] == FAIL, "B as shipped: as dark as NVIDIA's own there passes, against the truth alone it does not")
    expect(edge(board, open_, shade(ramp * .94), base=own)[0] == FAIL, "B as shipped: 2 % darker than NVIDIA's own is told apart")
    seen = edge(board, open_, shade(wide(1.04)), base=shade(wide(.96)))
    expect(seen[0] == FAIL, "B2 as shipped: an edge 8 % wider than NVIDIA's own, each band as far off as its, is told apart: " + seen[1])
    expect(edge(board, open_, shade(ramp), base=shade(wide(.96)))[0] == PASS, "B2 as shipped: the right edge passes where NVIDIA's own is 4 % narrow")
    seen = edge(board, open_, shade(wide(.93)), base=shade(wide(1.08)))
    expect(seen[0] == FAIL, "B2 as shipped: an edge 7 % narrow is told apart where NVIDIA's own is 8 % wide: " + seen[1])
    uneven = [(k, p) for by in (.8, 1.2) for k, p in shade(wide(by))[::2]]
    expect(edge(board, open_, shade(ramp), base=uneven)[0] == UNJUDGED, "B2 as shipped: NVIDIA's own width not sure enough: UNJUDGED")
    gone = edge(board, open_, shade(ramp), base=shade(np.minimum(ramp, .8)))
    expect(gone[0] == UNJUDGED and "no whole edge" in gone[1], "B2 as shipped: NVIDIA's own has no whole edge in the picture: UNJUDGED")

    near = {f"near{n}": (play(1., 1 / n ** .5), {"t4k": 1. + n, "town": .1 + .1 * n}) for n in (1, 2, 3, 4)}
    view = lambda samples, t4k, town, **more: {"truth": t, "near": near, "again": again, "arm": (samples, {"t4k": t4k, "town": town}), **more}
    better = play(1., .5)
    expect(win({str(i): view(better, 1.5, .5) for i in range(3)})[0] != PASS, "C: a win at one clock alone is no win")
    expect(win({str(i): view(better, 3., .3) | {"arm": (better, {"t4k": 3.})} for i in range(3)})[0] == UNJUDGED, "C: one clock not given: UNJUDGED")
    rough = truth(paths=64)
    left = error_and_bias(gram(first, rough)[0], rough.own[0])[1] / rough.own[0]
    expect(abs(left) < .3, f"C: right samples have no bias against a rough truth ({left:+.3f} of its variance)")
    expect(set(equal_time(view(play(1., .999 / 2 ** .5), 3., .3))[0]["verdicts"]) == {"even"}, "C: E x 0.999 is even")
    try:
        equal_time(view([((s, f + 1), p) for (s, f), p in better], 3., .3))
        refused = False
    except Invalid:
        refused = True
    expect(refused, "C: other frames than the base's: INVALID")
    twins = [(k, .5 * p + .5 * first[max(i - 1, 0)][1]) for i, (k, p) in enumerate(first)]
    expect(win({"a": view(better, 3., .3) | {"near": near | {"near1": (twins, near["near1"][1])}}})[0] == UNJUDGED, "C: neighbouring samples hang together: UNJUDGED")

    # As good, another base, a colour axis (views of their own numbers: the same numbers three times would hide a chance).
    half = 1 / 2 ** .5
    good = lambda *arms, **more: win({str(i): view(play(1., s) if isinstance(s, float) else s, 3., .3, **more) for i, s in enumerate(arms)}, False, True)[0]
    even = [play(1., .995 * half) for _ in range(3)]
    expect(good(*even) == PASS and win({str(i): view(s, 3., .3) for i, s in enumerate(even)})[0] == FAIL, "C as good: a tie in three views is AS GOOD and no WIN")
    expect(good(.5, .5, .9) == FAIL and good(.5, .5, half * 1.05) == FAIL, "C as good: one view above it is told apart")
    uneven = [(k, p) for i in range(8) for k, p in play(1., (.3 if i % 2 else 1.33) * half)[2 * i:2 * i + 2]]
    expect(good(.5, .5, uneven) == UNJUDGED, "C as good: a range that reaches above 1.05 is UNJUDGED, not as good")
    base_at = lambda spread, time: (play(1., spread), {"t4k": time, "town": time / 10})
    expect(win({str(i): view(play(1., .5), 3., .3, base=base_at(.5, 4.5)) for i in range(3)})[0] == PASS, "C with a base: the same E in less time wins")
    expect(good(.5, .5, .5, base=base_at(.5, 3.)) == PASS and good(.55, .55, .55, base=base_at(.5, 3.)) == FAIL, "C with a base: itself is as good, a tenth more error is not")
    expect(good(.5, .5, .5, base=base_at(.5, 1.5)) == UNJUDGED, "C with a base: its time outside the curve is UNJUDGED")
    grey_part = lambda p: ((p - picture) @ LUMA)[..., None]
    calmer = [(k, picture + grey_part(p) + .5 * (p - picture - grey_part(p))) for k, p in near["near2"][0]]
    seen = [equal_time(view(calmer, 3., .3, axis=axis))[0]["range"][0] for axis in (0, 1, 2)]
    expect(abs(seen[0] - 1) < 1e-6 and seen[1] < .9 and seen[2] < .9, "C a colour axis: half the colour error at the same brightness: " + ", ".join(f"{s:.3f}" for s in seen))
    expect(all(WORDS.fullmatch(w) for w in ("match1", "pair3t", "pair3tc", "pair3tv")) and not any(WORDS.fullmatch(w) for w in ("pair3tx", "match2", "pair1t")), "the words of the papers' forms")

    pack = lambda level: np.uint32(np.clip((np.log2(level) + 15) * 64, 1, 1983)) << 11
    big = (390, 646)
    shown = lambda standing, moving, frames=6: np.array([pack(.2 * np.exp(own + random.normal(0, moving, big))) for own in [random.normal(0, standing, big)] for _ in range(frames)])
    starts = lambda standing, moving: [shown(standing, moving) for _ in (0, 1)]
    plain, frozen = starts(0., .05), starts(.1, .01)
    expect(quiet(starts(0., .05), {"near1": (1., plain)})[0] == PASS and quiet(starts(0., .06), {"near1": (1., plain)})[0] == FAIL, "N: the base with other samples, and a fifth more noise")
    expect(quiet(frozen, {"near1": (1., plain)})[0] == FAIL and denoised(*frozen, *plain)[0] == PASS, "N: a pattern that stands still in each start is noise (bar D calls it calm)")
    points = {"D1": (1., starts(0., .08)), "D3": (3., starts(0., .04))}
    seen = quiet(starts(0., .08 / 2 ** .5), points, 3 ** .5)
    expect(seen[0] == PASS, "N: read at the arm's own time between two points: " + seen[1])
    seen = quiet(starts(0., .045), points, 9.)
    expect(seen[0] == FAIL and "against its end" in seen[1], "N: slower than the last point: against that point, and said")
    try:
        quiet([plain[0], plain[0]], {"near1": (1., plain)})
        refused = False
    except Invalid:
        refused = True
    expect(refused, "N: one start twice: INVALID")
    still = lambda: np.array([pack(.2 * np.exp(random.normal(0, .1, (90, 160)))) for _ in range(24)])
    drift = lambda: np.array([pack(.2 * np.exp(random.normal(0, .02, (90, 160))) * (1 + .15 * np.sin(np.pi * i / 23) * np.sin(np.arange(160) / 15)[None, :])) for i in range(24)])
    expect(denoised(drift(), drift(), still(), still())[0] == FAIL, "D: less change a frame, more slow wander: told apart")
    same = still()
    try:
        denoised(same, still(), same, still())
        refused = False
    except Invalid:
        refused = True
    expect(refused, "D: the arm is the base, bit for bit: INVALID")
    grey = [random.normal(0, .3, (*shape, 3)) @ (np.eye(3) - np.outer(LUMA, np.ones(3))) for _ in first]
    level = lambda part, factor=1.: [(k, picture + (p - picture) * factor + part * n * .1) for (k, p), n in zip(first, grey)]
    expect(colour(t, level(.7), level(1.))[0] == PASS and colour(t, level(.5, 1.05), level(1.))[0] == FAIL, "COLOUR: less colour noise with 10 % more brightness noise is told apart")
    expect([EXIT[w] for w in (PASS, FAIL, UNJUDGED, INVALID)] == [0, 1, 2, 3] and WORST.index(FAIL) < WORST.index(UNJUDGED), "exit codes: only PASS is 0; FAIL before UNJUDGED")


# ---- the self-test -------------------------------------------------------------------------------------------------------------
def selftest():
    import tempfile
    random, shape, bad = np.random.default_rng(7), (288, 512), 0
    y, x = np.indices(shape)
    picture = (.2 + .15 * np.sin(x / 40) * np.cos(y / 30))[..., None] * np.array([1., .8, .6]) + .05
    frames = [(s, f) for s in (0, 1) for f in range(40, 321, 40)]

    def expect(passed, what):
        nonlocal bad
        bad += not passed
        print("PASS" if passed else "FAIL", what)

    def play(factor=1., spread=1., picture=picture, keys=frames):
        # Light as a path tracer gives it: most samples dark, some bright (gamma), one factor for the three channels.
        shape_of = 1 / (.6 * spread)
        return [(k, (picture * factor * random.gamma(shape_of, 1 / shape_of, shape)[..., None]).astype("f4")) for k in keys]

    def truth(picture=picture, paths=2048, blotch=None):
        halves = []
        for number in (0, 1):
            mean = picture * (1 + random.normal(0, (.6 / paths) ** .5, shape))[..., None]
            if blotch is not None and number:
                mean = mean * blotch[..., None]
            halves += [mean * paths, ((picture @ LUMA) ** 2 * 1.6 * paths)[..., None]]
        return Truth(np.concatenate(halves, -1), (paths, paths))

    t, tiles = truth(), tiles_of(shape)
    near = {f"near{n}": (play(1., 1 / n ** .5), {"t4k": 1. + n, "town": .1 + .1 * n}) for n in (1, 2, 3, 4)}
    first, again = near["near1"][0], play()
    view = lambda samples, time, **more: {"truth": t, "near": near, "again": again, "arm": (samples, {"t4k": time, "town": time / 10}), **more}
    out, lines = equal_time(view(near["near2"][0], 3.))
    print("   " + "\n   ".join(lines))
    expect(abs(out["range"][0] - 1) < 1e-9, "C: a point of the curve reads 1.00 on it")
    out, _ = equal_time(view(play(1., 1 / 2 ** .5), 3.))
    expect(out["range"][1] <= 1 <= out["range"][2] and "win" not in out["verdicts"], f"C: the base with other samples reads 1.00 inside its range ({out['range'][0]:.4f}, {out['range'][1]:.4f} to {out['range'][2]:.4f})")
    out, _ = equal_time(view(play(1., .97 / 2 ** .5), 3.))
    expect(out["range"][2] < 1 and set(out["verdicts"]) == {"win"}, f"C: E x 0.97 is told apart ({out['range'][0]:.4f}, up to {out['range'][2]:.4f})")
    initial, _ = equal_time(view(play(1., 6.), 3.))
    expect(initial["range"][1] > 3 and "loss" in initial["verdicts"], f"C: paths without reuse read far above the base ({initial['range'][0]:.2f})")
    dark, _ = equal_time(view(play(.9, .3), 3.))
    expect(dark["range"][2] < 1 and "win" not in dark["verdicts"] and "biased" in dark["verdicts"], f"C: a darker, less noisy picture has the lower E ({dark['range'][0]:.3f}) and does not win")
    slow, _ = equal_time(view(play(1., .1), 5.1))
    expect(slow["verdicts"] == ["outside"] * 2 and win({"a": view(play(1., .1), 5.1)})[0] == UNJUDGED, "C: an arm slower than the last base point is refused")
    fast, _ = equal_time(view(play(1., .99), 1.5) | {})
    expect(set(fast["verdicts"]) == {"win"}, "C: an arm faster than near1 with near1's error wins")
    three = lambda *arms: win({str(i): view(play(1., s), 3.) for i, s in enumerate(arms)})[0]
    expect(three(.5, .5, .705) == PASS and three(.5, .5, .9) == FAIL and three(.5, .705, .705) == FAIL, "C: a win needs two views below 1.00 and none above it")
    twins = [(k, .5 * p + .5 * first[max(i - 1, 0)][1]) for i, (k, p) in enumerate(first)]
    expect(abs(correlation(first, t)) < .1 and correlation(twins, t) > .2, f"C: samples too close together are seen ({correlation(first, t):+.2f}, {correlation(twins, t):+.2f})")
    classes = np.where(x < 256, 1, np.where(x < 500, 3, 2))
    _, lines = equal_time(view(first, 2., classes=classes))
    expect(any("drawn again: 2" in line and "UNJUDGED" in line for line in lines), "C: a class under 5 % of the pixels is UNJUDGED")

    a = light(t, tiles, first, again, play())
    print("   " + a[1])
    expect(a[0] == PASS, "A: the base with other samples")
    expect(light(t, tiles, first, again, play(1.02))[0] == FAIL, "A: a picture x 1.02 is told apart")
    wrong = np.where(tiles == 8, 1.05, 1.)[..., None]
    spoiled = [(k, p * wrong) for k, p in first]
    one = light(t, tiles, spoiled, [(k, p * wrong) for k, p in again], [(k, p * wrong) for k, p in play()])
    expect(one[0] == PASS and "of 23 judged" in one[1] and "base misses 1" in one[1], "A: a tile the base misses is UNJUDGED, not PASS or FAIL")
    wrong = np.where(tiles < 3, 1.05, 1.)[..., None]
    expect(light(t, tiles, [(k, p * wrong) for k, p in first], [(k, p * wrong) for k, p in again], play())[0] == UNJUDGED, "A: three such tiles: the view is UNJUDGED")
    seen = light(t, tiles, [(k, p * wrong) for k, p in first], [(k, p * wrong) for k, p in again], play(.95))
    expect(seen[0] == UNJUDGED and "NO VERDICT" in seen[1], "A: beside a base that is off in three tiles no arm fails: " + seen[1])
    expect(light(truth(blotch=np.where(tiles == 5, 1.05, 1.)), tiles, first, again, play())[0] == UNJUDGED, "A: a truth whose halves differ is UNJUDGED")

    regions = np.where((x > 200) & (x < 260) & (y > 60) & (y < 140), 1, np.where((x >= 260) & (x < 300) & (y > 60) & (y < 140), 2, 4))
    names = ["front", "back", "ground", "rest"]
    regions[200:240, 200:300] = 3
    m = light_regions(t, regions, names, first, again, play())
    print("   " + m[1])
    expect(m[0] == PASS, "M: the base with other samples")
    expect(light_regions(t, regions, names, first, again, play(1.03))[0] == FAIL, "M: a picture x 1.03 is told apart")
    front = np.where(regions == 1, 1.06, 1.)[..., None]
    only = light_regions(t, regions, names, first, again, [(k, p * front) for k, p in play()])
    expect(only[0] == FAIL and "OVER" in only[1], "M: a body's front alone too bright is told apart")

    two = np.where((x > 100) & (x < 220) & (y > 60) & (y < 200), 1, 2)
    expect(fresh(t, two, ["fresh", "rest"], first, again, play())[0] == PASS and fresh(t, two, ["fresh", "rest"], first, again, play(1., 1.1))[0] == FAIL, "FRESH: the base with other samples, and a tenth more error there")

    ramp = np.clip((y - 100.) / 90, 0, 1)
    lit = np.full((*shape, 3), .3)
    board, open_ = truth(lit * (.02 + .98 * ramp)[..., None]), truth(lit)
    shade = lambda ramp: play(1., .05, lit * (.02 + .98 * ramp)[..., None])
    right = edge(board, open_, shade(ramp))
    print("   " + right[1])
    expect(right[0] == PASS, "B: the right soft edge")
    expect(edge(board, open_, shade(np.clip(ramp * 1.03 + .01 * (ramp > 0), 0, 1)))[0] == FAIL, "B1: light in the soft edge that a shadow ray would take is told apart")
    expect(edge(board, open_, shade(np.clip((y - 100.4) / 90, 0, 1)))[0] == FAIL, "B2: an edge 0.4 pixel aside is told apart")
    expect(edge(truth(lit * (.02 + .98 * np.clip((y - 100.) / 3, 0, 1))[..., None]), open_, shade(ramp))[0] == UNJUDGED, "B: an edge without enough pixels is UNJUDGED")

    grey = [(k, p, random.normal(0, .3, (*shape, 3)) @ (np.eye(3) - np.outer(LUMA, np.ones(3)))) for k, p in first[:8]]
    noisy, calm = ([(k, p + part * n * .1) for k, p, n in grey] for part in (1., .7))
    level = lambda samples: [(k, p - (((p - q) @ LUMA)[..., None])) for (k, p), (_, q) in zip(samples, first)]
    c = colour(t, level(calm), level(noisy))
    expect(c[0] == PASS and colour(t, level(noisy), level(calm))[0] == FAIL, "COLOUR: less colour noise at the same brightness wins, more does not: " + c[1])

    pack = lambda level: np.uint32(np.clip((np.log2(level) + 15) * 64, 1, 1983))
    pictures = lambda spread: np.array([pack(.2 * np.exp(random.normal(0, spread, (90, 160)))) << 11 for _ in range(12)])
    expect(denoised(pictures(.1), pictures(.1), pictures(.1), pictures(.1))[0] == PASS and denoised(pictures(.12), pictures(.12), pictures(.1), pictures(.1))[0] == FAIL, "D: 20 % more noise is told apart, the base with other samples is not")

    more_cases(expect)

    # The file, its words and what is no measurement.
    with tempfile.TemporaryDirectory(dir=os.environ.get("REUSE_JUDGE_SCRATCH", os.getcwd())) as folder:
        def write(lines):
            with open(folder + "/plays.txt", "w", encoding="utf-8") as file:
                file.write("\n".join(["view name=v", "truth view=v file=t.npy paths=2048,2048", *lines]))
            return judge(folder + "/plays.txt")

        sums = np.concatenate([np.concatenate([h * 2048, ((picture @ LUMA) ** 2 * 1.6 * 2048)[..., None]], -1) for h in t.halves], -1)
        np.save(folder + "/t.npy", sums.astype("f4"))
        for name, samples in (("n0", first[:8]), ("n1", first[8:]), ("a0", again[:8]), ("a1", again[8:]), ("p0", play()[:8]), ("p1", play()[8:])):
            np.save(f"{folder}/{name}.npy", np.array([p for _, p in samples]))
        plays = [f"play view=v setting=u form={form} set={again} start={s} path={file}{s}.npy frames=40,80,120,160,200,240,280,320" for form, again, file in (("near1", 0, "n"), ("near1", 1, "a"), ("pair1", 0, "p")) for s in (0, 1)]
        ask = "judge bar=A view=v setting=u arm=pair1"
        expect(write([*plays, ask]) == PASS, "the file: bar A over six plays")
        expect(write([*plays[:4], plays[4], plays[4].replace("start=0", "start=1"), ask]) == INVALID, "the file: two starts with equal planes are INVALID")
        expect(write([*plays, "play view=v setting=u form=pear1 path=p0.npy", "judge bar=A view=v setting=u arm=pear1"]) == INVALID, "the file: an unknown reuse word is INVALID")
        expect(write([*plays, "judge bar=A view=v setting=u arm=pair3"]) == INVALID and write(plays) == INVALID, "the file: an empty selection, or nothing asked, is INVALID")
        expect(write([*plays, ask.replace("bar=A", "bar=E")]) == INVALID, "the file: an unknown bar is INVALID")
        for name, samples in (("d0", play(.9)[:8]), ("d1", play(.9)[8:])):
            np.save(f"{folder}/{name}.npy", np.array([p for _, p in samples]))
        dark = [*plays[:4], *(p.replace("path=p", "path=d") for p in plays[4:]), ask]
        expect([write([*dark[:6], ask + more]) for more in ("", " expect=FAIL", " report=1")] == [FAIL, PASS, PASS], "the file: an arm x 0.9 fails, as a control it is caught, as a report it has no verdict")
        expect(write([*plays, ask + " expect=FAIL"]) == FAIL, "the file: a control as right as the base is NOT CAUGHT")
        expect([write([*plays[:4], ask + more]) for more in (" expect=FAIL", " report=1")] == [INVALID] * 2, "the file: a control or a report without its plays is INVALID")
        pictures(.1).repeat(5, 1).repeat(4, 2).tofile(folder + "/r0.raw")
        pictures(.1).repeat(5, 1).repeat(4, 2).tofile(folder + "/r1.raw")
        shown = [f"play view=v setting=s form={form} word=base start={s} rr=r{s ^ turn}.raw size=640x450" for form, turn in (("D1", 0), ("D2", 1)) for s in (0, 1)]
        after = "judge bar=N view=v setting=s arm=D2 curve=D1"
        expect(write([*shown, after]) == PASS and write([*shown[:3], after]) == INVALID, "the file: bar N over two starts each, and with one start missing")
        expect(write([*shown, after + ",D3"]) == INVALID, "the file: bar N with a point of the curve missing is INVALID")
        for number, value in enumerate((np.nan, np.inf)):
            broken = np.load(folder + "/p0.npy")
            broken[3, 7, 9, 1] = value
            np.save(f"{folder}/x{number}.npy", broken)
            expect([write([*plays[:4], plays[4].replace("p0", f"x{number}"), plays[5], ask + more]) for more in ("", " expect=FAIL", " report=1")] == [INVALID] * 3, f"the file: one pixel of {value} in a picture is INVALID, as a control and as a report too")
        expect(write([*plays[:4], plays[4].replace("p0", "gone"), plays[5], ask]) == INVALID, "the file: a picture that is not there is INVALID")
        expect(write([*plays[:4], plays[4].replace(",320", ""), plays[5], ask]) == INVALID, "the file: another number of frames than the pictures' is INVALID")
        expect(write([*(p + " of=2" for p in plays), ask]) == PASS and write([*plays[:4], plays[4] + " of=2", ask]) == INVALID, "the file: one of two starts missing is INVALID")
        sums[5, 5, 0] = np.nan
        np.save(folder + "/t.npy", sums.astype("f4"))
        expect(write([*plays, ask]) == INVALID, "the file: an exact picture with a NaN is INVALID")
    print(f"{bad} FAIL")
    return PASS if bad == 0 else FAIL


if __name__ == "__main__":
    if sys.argv[1:] == ["selftest"]:
        sys.exit(EXIT[selftest()])
    if len(sys.argv) != 3 or sys.argv[1] != "judge":
        sys.exit(__doc__)
    sys.exit(EXIT[judge(sys.argv[2])])
