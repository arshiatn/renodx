"""The judge of the rays at soldiers who have lost parts (sever.py's scene; R-2939), plays of the helper with its first-hit probe asking
AlphaPasses.
  python -I -B judge.py cut <truth> <whole.hits> <cut.hits>     the severed copy against the recording as it was
  python -I -B judge.py whole <truth> <whole.hits> <hits>       the severed copy, its draws without RT_SEVERED: nobody may be cut
  python -I -B judge.py same <hits> <hits>                      two plays, bit for bit
  python -I -B judge.py bakes <notes> <whole|cut>               the micromaps asked and baked (the lab helper's notes)
  python -I -B judge.py arrays <notes> <notes>                  two plays' bakes: the same sets with the same arrays
  python -I -B judge.py outputs <run> <run>                     two plays' outputs (hashes), scene digests and clusters built from triangles
Fixed before the first run (12-24). A ray is not judged when a triangle it meets on its way lies within 1e-4 (barycentrics, value) of an
edge or of the cut, nor when something cut and something standing lie within 1e-4 m of each other at the recording's hit. cut: where the recording's hit is no cut place the copy's is the same (distance within 1e-4 m and triangle); where it
is, the copy's is no cut place, not nearer, and no farther than the nearest standing solid triangle the processor found, which it is unless
another thing stands before it (an alpha-tested part, a horse, the ground). Must: 0 off, 20,000 rays or more whose first hit is cut away,
at least half of them on the processor's triangle or, as it says, on nothing.
Exit code 0: held, 1: not."""
import pathlib, re, sys
import numpy

NEAR, FAR, FEWEST_CUT = 1e-4, 1e-4, 20000
CAPTURE_CLUSTER = 85  # dlaa_bridge.h RT_CAPTURE_CLUSTER_TRIANGLES: a capture's triangles by its clusters, or without them as they are


def hits(path):
    """By the rays' numbers: hit, distance, its bits, the triangle in its cluster, front."""
    rows = {}
    for line in open(path, encoding="ascii"):
        word = line.split()
        rows[int(word[3][2:])] = (word[4] == "hit", int(word[20], 16), int(word[16]), int(word[18]))
    table = numpy.array([rows[number] for number in range(len(rows))], "<u8")
    bits = table[:, 1].astype("<u4")
    return table[:, 0] == 1, bits.view("<f4").astype(float), bits, table[:, 2], table[:, 3]


class Truth:
    def __init__(self, path):
        data = numpy.load(path)
        self.distance, self.value, self.inside, self.kind, self.triangle = (data[name] for name in ("distance", "value", "inside", "kind", "triangle"))
        self.there = numpy.isfinite(self.distance)
        self.solid = self.there & (self.kind & 1 == 0)
        self.lost = self.there & (((self.kind & 2) != 0) | (self.solid & (self.value < 0)))
        self.stands = self.solid & (self.value >= 0)
        self.whole = self.there & ~self.lost  # those and the alpha-tested ones, solid or not where they are met
        self.close = self.there & ((self.inside < NEAR) | (self.solid & (abs(self.value) < NEAR)))

    def at(self, which, distance):
        """Whether a ray's hit lies on one of its triangles of `which`."""
        with numpy.errstate(invalid="ignore"):
            return (which & (abs(self.distance - distance[:, None]) <= FAR)).any(axis=1)

    def unclear(self, distance):
        """A close one on the way to `distance`."""
        return (self.close & (self.distance <= distance[:, None] + FAR)).any(axis=1)

    def on(self, distance, triangle):
        """A hit on a soldier has the number of a triangle there."""
        with numpy.errstate(invalid="ignore"):
            near = self.there & (abs(self.distance - distance[:, None]) <= FAR)
        number = triangle[:, None]
        right = (self.triangle == number) | (((self.kind & 4) != 0) & (self.triangle % CAPTURE_CLUSTER == number))
        return ~near.any(axis=1) | (near & right).any(axis=1)


def report(holds, name, text):
    print("PASS" if holds else "FAIL", f"{name}: {text}")
    return holds


def cut(truth, whole, severed):
    truth = Truth(truth)
    was, was_at, was_bits, was_triangle, _ = hits(whole)
    now, now_at, now_bits, now_triangle, _ = hits(severed)
    nearest = numpy.where(truth.stands, truth.distance, numpy.inf).min(axis=1)
    lost = was & truth.at(truth.lost, was_at)
    # The way that matters: to the first hit where it stands, else to the farther of the two's ends (none: the ray's).
    end = numpy.where(lost, numpy.where(now, numpy.maximum(now_at, numpy.minimum(nearest, 1e9)), 1e9), numpy.where(was, was_at, 1e9))
    judged = ~truth.unclear(end) & ~(lost & truth.at(truth.whole, was_at))
    same = (was == now) & (~was | ((abs(was_at - now_at) <= FAR) & (was_triangle == now_triangle)))
    kept_off = judged & ~lost & ~same
    into_the_cut = judged & lost & now & truth.at(truth.lost, now_at) & ~truth.at(truth.whole, now_at)
    nearer = judged & lost & now & (now_at < was_at - FAR)
    past = judged & lost & numpy.isfinite(nearest) & (~now | (now_at > nearest + FAR))
    wrong = judged & now & ~truth.on(now_at, now_triangle)
    off = kept_off | into_the_cut | nearer | past | wrong
    on_truth = judged & lost & numpy.where(now, abs(now_at - nearest) <= FAR, numpy.isinf(nearest))
    lost_judged = int((judged & lost).sum())
    holds = not off.any() and lost_judged >= FEWEST_CUT and on_truth.sum() * 2 >= lost_judged
    return report(holds, "cut", f"{len(was)} rays, {int(judged.sum())} judged, {int(off.sum())} off (0): {int(kept_off.sum())} on what stands, {int(into_the_cut.sum())} on what is cut, "
                  f"{int(nearer.sum())} nearer, {int(past.sum())} past what stands, {int(wrong.sum())} on another triangle; {lost_judged} met a cut place first (>= {FEWEST_CUT}), "
                  f"{int(on_truth.sum())} of them now on the processor's triangle or on nothing (>= half)")


def whole(truth, before, after):
    """An alpha-tested part whose corners have the mark for a UV reads no true UV: its rays are not judged."""
    truth = Truth(truth)
    was, was_at, was_bits, was_triangle, _ = hits(before)
    now, now_at, now_bits, now_triangle, _ = hits(after)
    judged = ~(truth.there & ((truth.kind & 2) != 0)).any(axis=1)
    off = judged & ((was != now) | (was & ((was_bits != now_bits) | (was_triangle != now_triangle))))
    return report(not off.any() and judged.sum() * 2 >= len(was), "whole", f"{len(was)} rays, {int(judged.sum())} judged, {int(off.sum())} not bit for bit as before (0)")


def same(one, other):
    one, other = hits(one), hits(other)
    off = (one[0] != other[0]) | (one[0] & ((one[2] != other[2]) | (one[3] != other[3]) | (one[4] != other[4])))
    return report(not off.any() and one[0].sum() >= FEWEST_CUT, "same", f"{len(off)} rays, {int(one[0].sum())} hits, {int(off.sum())} not bit for bit (0)")


def bakes(notes, form):
    """whole: no set's first man is cut, every bake is taken. cut: some sets' are; none of those is taken while he is, and it is asked again 32
    requests later at the earliest."""
    asked, results = {}, []
    for line in open(notes, encoding="ascii"):
        word = line.split()
        if word[0] == "asked":
            asked.setdefault(word[1], []).append((int(word[2]), int(word[4])))
        elif word[0] in ("gpu", "cpu") and word[-1] == "1":
            results.append((word[0], word[1], int(word[2]), int(word[4])))
    severing = {key for key, times in asked.items() if any(severs for _, severs in times)}
    refused = [(key, at) for _, key, at, was_cut in results if was_cut]
    early = [key for key, at in refused if any(at <= later < at + 32 for later, _ in asked[key])]
    again = sum(any(later >= at + 32 for later, _ in asked[key]) for key, at in refused)
    baked = sum(1 for _, key, _, was_cut in results if not was_cut and key in severing)
    counts = f"{len(asked)} sets asked, {len(severing)} of soldiers who may be cut, {baked} of those baked, {len(refused)} refused for a cut first man, {len(early)} asked again too early (0), {again} asked again later"
    if form == "whole":
        return report(baked > 0 and not refused, "bakes", counts)
    return report(len({key for key, _ in refused}) > 0 and not early and again > 0, "bakes", counts)


def arrays(one, other):
    """A processor's bake by its array's bytes, a card's by its histogram and the triangles it kept."""
    def baked(notes):
        words = (line.split() for line in open(notes, encoding="ascii"))
        return {(word[0], word[1]): word[5:] for word in words if word[0] in ("gpu", "cpu")}
    one, other = baked(one), baked(other)
    off = sum(one.get(key) != other.get(key) for key in one.keys() | other.keys())
    return report(off == 0 and len(one) > 0, "arrays", f"{len(one)} and {len(other)} bakes, {off} not the same (0)")


def outputs(one, other):
    """An output file's header (96 bytes) names the helper that wrote it: the rest counts."""
    def read(run):
        run = pathlib.Path(run)
        found = {path.name: path.read_bytes()[96:] for path in run.glob("output_*.bin")} | {path.name: path.read_bytes() for path in run.glob("digest_*.txt")}
        log = (run / "renodx-tw-play.log").read_text(encoding="utf-8", errors="replace")
        return found, re.findall(r"Clusters (\d+) from templates, (\d+) built", log)[:1]
    (one, one_clusters), (other, other_clusters) = read(one), read(other)
    off = sorted(name for name in one.keys() | other.keys() if one.get(name) != other.get(name))
    return report(not off and len(one) > 0 and one_clusters == other_clusters and one_clusters != [], "outputs",
                  f"{len(one)} files, {len(off)} not the same (0) {' '.join(off[:4])}; clusters from templates and built {one_clusters} and {other_clusters}")


if __name__ == "__main__":
    sys.exit(0 if {"cut": cut, "whole": whole, "same": same, "bakes": bakes, "arrays": arrays, "outputs": outputs}[sys.argv[1]](*sys.argv[2:]) else 1)
