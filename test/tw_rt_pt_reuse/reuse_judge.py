# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""The one judge of the path reuse arms (R-2560, R-2561, R-2562, R-2564, R-2565): bars A, B1 / B2, C, M and D.

python -I reuse_judge.py selftest         made-up planes with known answers, no card, under a minute
python -I reuse_judge.py judge <file>     one word a line: PASS, FAIL, UNJUDGED (no verdict) or INVALID (no measurement)

The file, a line each, key=value; paths from its own folder:
  view  name= [regions=<labels.npy>] [names=front,back,..] [classes=<labels.npy>] [clock=moves] [edge=rows|cols]
  truth view= file=<h x w x 8 floats: two halves of (sum of rgb, sum of squared luminance)> paths=<a half's>,<the other's>
        [without=<the same, without the board>]
  play  view= form= setting=s|u start= [set=1: other random numbers, for A / A] [word=<reuse word, else the form's name>]
        path=<n x h x w x 3+ .npy | name with {frame} | play folder> [frames=40,80,..] [only=<one of them>]
        [t4k=ms town=ms spread=ms]
        rr=<R11G11B10 pictures> [size=3840x2160]    for bar D instead of path=
  judge bar=A|B|C|D|M|COLOUR|FRESH view=<one, or for C several with commas> setting= arm= [base=near1]
Exit: 0 PASS, 1 FAIL, 2 UNJUDGED, 3 INVALID; the worst line decides, in the order INVALID, FAIL, UNJUDGED, PASS.
"""
import glob, hashlib, os, re, shlex, struct, sys
import numpy as np

PASS, FAIL, UNJUDGED, INVALID = "PASS", "FAIL", "UNJUDGED", "INVALID"
EXIT = {PASS: 0, FAIL: 1, UNJUDGED: 2, INVALID: 3}
WORST = (INVALID, FAIL, UNJUDGED, PASS)
WORDS = re.compile(r"(none|base|near[123468]|pair1ec?|pair[13]r?c?)(\+list[fw])?|list[fw]|check6[ns]?|cellsnew")
LUMA = np.array([.2126, .7152, .0722])
# Luminance and the two colour axes of YCoCg.
AXES = np.array([LUMA, [.5, 0, -.5], [-.25, .5, -.25]])
CLASSES = {1: "joined at the first hit", 2: "drawn again", 3: "joined at a light or the sky"}
ROWS, COLUMNS, DRAWS, BAND = 4, 6, 2000, 64
COUNT_ERRORS = 5.  # standard errors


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
    return [((int(play.get("start", 0)), f), p) for f, p in zip(frames, planes, strict=True) if f == int(play.get("only", f))]


class Truth:
    def __init__(self, sums, paths):
        """sums: h x w x 8, two halves of (sum of rgb, sum of squared luminance); paths: how many frames each half holds."""
        a, b, (n, m) = np.asarray(sums[..., :4], "f8"), np.asarray(sums[..., 4:8], "f8"), paths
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
    enough = (counts >= least) & (t > 1e-5) & (np.maximum(np.hypot(eb, et), np.hypot(ea, et)) <= .05 * t)
    base_right = np.abs(b - t) <= own
    judged = enough & base_right
    margin = np.maximum(2 * twice, COUNT_ERRORS * np.hypot(ea, et))
    off = np.abs(a - t)
    if moving:
        # As written: |arm - truth| <= |base - truth| + the larger A / A. One A / A draw a tile is near 0 by chance in some of
        # them, so the base misses that against itself; the margin is therefore never under the error of the two means.
        written = judged & (off > np.abs(b - t) + twice)
        margin = np.abs(b - t) + np.maximum(twice, COUNT_ERRORS * np.hypot(ea, eb))
    over, tiles = judged & (off > margin), ROWS * COLUMNS
    wrong = int((enough & ~base_right)[:tiles].sum())
    share = (a - t) / np.maximum(t, 1e-12)
    text = (f"{int(over.sum())} of {int(judged.sum())} judged over, all {(a * counts)[:tiles].sum() / (t * counts)[:tiles].sum() - 1:+.2%}, tiles "
            f"{share[judged].min(initial=0):+.2%} to {share[judged].max(initial=0):+.2%}, margin {np.median((margin / np.maximum(t, 1e-12))[judged]) if judged.any() else 0:.2%}, base misses {wrong}")
    factor = .03 if moving else .02
    text += f", a picture x {1 + factor:.2f} told apart in {int((judged & (factor * a > margin)).sum())}"
    if moving:
        text += f", over the bar without the error's floor {int(written.sum())}"
    if names:
        text += "; " + ", ".join(f"{n} {share[tiles + i]:+.2%}{'' if judged[tiles + i] else ' (unjudged)'}{' OVER' if over[tiles + i] else ''}" for i, n in enumerate(names))
    if over.any():
        return FAIL, text
    if judged[:tiles].sum() < 12 or (not moving and wrong > 2) or (moving and names and not judged[tiles:tiles + 2].any()):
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


# ---- bar B -------------------------------------------------------------------------------------------------------------------
def edge(truth, without, arm, along="rows", limit=.01, axes=(LUMA,)):
    """Bars B1 and B2 on a soft shadow edge: `truth` with the board, `without` without it; `along`: the edge's place changes with it."""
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
        elif (np.abs(ratio - 1) > limit).any():
            verdict = FAIL
    # 10, 50 and 90 % of the way from the truth's darkest line to fully lit: what covers the panel sends some light itself.
    dark = np.convolve(line, np.ones(9) / 9, "valid").min()
    profile = lambda y: ((y * without.lit).sum(cut) / np.maximum(without.y.sum(cut), 1e-12) - dark) / (1 - dark)
    starts = np.stack([profile(np.asarray(plane[..., :3], "f8") @ LUMA) for _, plane in arm])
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
    if verdict != FAIL and (abs(t90 - t10) < 60 or wide_error > .015 or moved_error > .125):
        verdict = UNJUDGED
    elif abs(wide) > .03 or abs(moved) > .25:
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
    """Bar C on one view. view: truth, near {form: (samples, play)}, again (near1's A / A samples), arm (samples, play), classes."""
    truth, near, (arm, fields) = view["truth"], view["near"], view["arm"]
    keys = [k for k, _ in arm]
    if any([k for k, _ in s] != keys for s, _ in near.values()):
        raise Invalid("the arm's samples and the base's are not of the same starts and frames")
    lines, worst = [], correlation(near["near1"][0], truth)
    products = {name: gram(s, truth)[0] for name, (s, _) in near.items()} | {"arm": gram(arm, truth)[0], "again": gram(view["again"], truth)[0]}
    own = truth.own[0]
    values = {name: error_and_bias(g, own) for name, g in products.items()}
    draws = np.random.default_rng(1).integers(0, len(arm), (DRAWS, len(arm)))
    # A / A: one difference can be near 0 by chance, so its size is that of 95 % of the draws.
    pairs = [(error_and_bias(products["again"], own, d), error_and_bias(products["near1"], own, d)) for d in draws]
    floor, bias_floor = (np.percentile(np.abs(d), 95) for d in ([a[0] / b[0] - 1 for a, b in pairs], [a[1] - b[1] for a, b in pairs]))
    out = {"floor": floor, "verdicts": []}
    lines.append(f"correlation of samples {worst:+.2f}; E " + ", ".join(f"{n} {v[0]:.4g} (bias {v[1]:.2g})" for n, v in values.items()) + f"; A / A {floor:.2%}")
    for name in times:
        if name not in fields:
            continue
        time, clock = float(fields[name]), {n: float(p[name]) for n, (_, p) in near.items()}
        first = clock["near1"]
        at = lambda source, part: curve([(clock[n], source[n][part]) for n in near], time)
        if time < first:
            ratio = values["arm"][0] / values["near1"][0]
            won = ratio - 1 <= floor and first - time > float(fields.get("spread", 0)) and values["arm"][1] <= values["near1"][1] + bias_floor
            out["verdicts"].append("win" if won else "loss")
            lines.append(f"{name}: {time:.3f}, faster than near1's {first:.3f}; E {ratio:.4f} of near1's: {out['verdicts'][-1]}")
            continue
        if at(values, 0) is None:
            out["verdicts"].append("outside")
            lines.append(f"{name}: {time:.3f} is past the curve's last point {max(clock.values()):.3f}: play near6 / near8, nothing is read outside the points")
            continue
        ratio = values["arm"][0] / at(values, 0)
        drawn = []
        for draw in draws:
            some = {n: error_and_bias(products[n], own, draw) for n in (*near, "arm")}
            drawn.append(some["arm"][0] / at(some, 0))
        low, high = np.percentile(drawn, (2.5, 97.5))
        biased = values["arm"][1] > at(values, 1) + bias_floor
        out["verdicts"].append("biased" if biased and ratio < 1 else "win" if high < 1 - 1e-9 else "loss" if ratio - 1 > floor else "even")
        lines.append(f"{name}: {time:.3f}; E / the curve's {ratio:.4f} ({low:.4f} to {high:.4f}), bias {values['arm'][1]:.3g} against {at(values, 1):.3g} + {bias_floor:.2g}: {out['verdicts'][-1]}")
        out["range"] = ratio, low, high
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


def win(views, moves=False):
    """WIN: below 1.00 with its whole range in at least two of the three views, in none above it by more than A / A."""
    lines, kinds, bad = [], [], False
    for name, view in views.items():
        out, text = equal_time(view)
        lines += [f"{name}: {line}" for line in text]
        bad = bad or out["correlated"] or "outside" in out["verdicts"] or not out["verdicts"]
        # A win must hold with both times.
        kinds.append("loss" if {"loss", "biased"} & set(out["verdicts"]) else "win" if set(out["verdicts"]) == {"win"} else "even")
    if moves:
        return UNJUDGED, lines + ["against the moves a pixel, not against time: a first look, no verdict"]
    if bad:
        return UNJUDGED, lines + ["samples too close together, or a time outside the curve"]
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
    values = [noise(p) for p in (arm, arm_again, base, base_again)]
    floor = np.maximum(np.abs(values[0] - values[1]), np.abs(values[2] - values[3]))
    a, b = (values[0] + values[1]) / 2, (values[2] + values[3]) / 2
    return (PASS if (a <= b + floor).all() else FAIL), "; ".join(f"{n} {x:.5f} against {y:.5f} + {f:.5f}" for n, x, y, f in zip(("change", "noise"), a, b, floor))


# ---- the file of plays ---------------------------------------------------------------------------------------------------------
def judge(path):
    folder, views, plays, verdicts = os.path.dirname(os.path.abspath(path)), {}, [], []
    load = lambda name: np.load(os.path.join(folder, name), mmap_mode="r")
    truth_of = lambda v, key="file": Truth(load(views[v]["truth"][key]), [int(n) for n in views[v]["truth"]["paths"].split(",")])

    def pick(view, setting, form, again=0):
        found = [p for p in plays if (p["view"], p["setting"], p["form"], int(p.get("set", 0))) == (view, setting, form, again)]
        if not found:
            raise Invalid(f"no play of {form} ({setting}, set {again}) on {view}")
        for play in found:
            if not WORDS.fullmatch(play.get("word", form)):
                raise Invalid(f"unknown reuse word {play.get('word', form)}")
        if "rr" in found[0]:
            w, h = (int(n) for n in found[0].get("size", "3840x2160").split("x"))
            return np.memmap(os.path.join(folder, found[0]["rr"]), "<u4", "r").reshape(-1, h, w), found[0]
        samples = sorted((s for p in found for s in samples_of(p, folder)), key=lambda s: s[0])
        return samples, found[0]

    def one(line):
        names, setting, arm, base = line["view"].split(","), line["setting"], line["arm"], line.get("base", "near1")
        if line["bar"] == "D":
            return denoised(*(pick(names[0], setting, f, again)[0] for f in (arm, base) for again in (0, 1)))
        if line["bar"] == "C":
            sets = {}
            for name in names:
                near = {f: pick(name, setting, f) for f in sorted({p["form"] for p in plays if p["view"] == name and re.fullmatch("near[1-8]", p["form"])})}
                sets[name] = {"truth": truth_of(name), "near": near, "again": pick(name, setting, "near1", 1)[0], "arm": pick(name, setting, arm),
                              "classes": load(views[name]["classes"]) if "classes" in views[name] else None}
                check_samples([s for s, _ in near.values()] + [sets[name]["again"], sets[name]["arm"][0]] if arm not in near else [s for s, _ in near.values()] + [sets[name]["again"]])
            return win(sets, views[names[0]].get("clock") == "moves")
        view, truth, tested = views[names[0]], truth_of(names[0]), pick(names[0], setting, arm)[0]
        if line["bar"] == "B":
            check_samples([tested])
            return edge(truth, truth_of(names[0], "without"), tested, view.get("edge", "rows"), float(line.get("limit", .01)), np.eye(3) if line.get("channels") else (LUMA,))
        if line["bar"] == "COLOUR":
            return colour(truth, tested, pick(names[0], setting, base)[0])
        first, again = pick(names[0], setting, base)[0], pick(names[0], setting, base, 1)[0]
        check_samples([first, again, tested] if arm != base else [first, again])
        if line["bar"] == "FRESH":
            return fresh(truth, np.asarray(load(view["regions"])), view["names"].split(","), first, again, tested)
        if line["bar"] == "M":
            return light_regions(truth, np.asarray(load(view["regions"])), view["names"].split(","), first, again, tested)
        return light(truth, tiles_of(truth.y.shape), first, again, tested)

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
                except Invalid as reason:
                    verdict, said = INVALID, str(reason)
                verdicts.append(verdict)
                print(f"{verdict} bar {line['bar']} {line['view']} ({line['setting']}) {line['arm']}: " + ("\n   ".join(["", *said]) if isinstance(said, list) else said))
    return next((w for w in WORST if w in verdicts), INVALID)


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
    print(f"{bad} FAIL")
    return PASS if bad == 0 else FAIL


if __name__ == "__main__":
    if sys.argv[1:] == ["selftest"]:
        sys.exit(EXIT[selftest()])
    if len(sys.argv) != 3 or sys.argv[1] != "judge":
        sys.exit(__doc__)
    sys.exit(EXIT[judge(sys.argv[2])])
