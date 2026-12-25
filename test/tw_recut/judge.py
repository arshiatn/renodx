"""The judge of a recording played in two forms of its cluster sets (recut.cpp, rays.py).
  python -I judge.py poses <recording folder> <poses>                          the pose file against the recording, read apart from recut
  python -I judge.py plant <recording folder> <poses> <new folder>             a copy with one cluster of one soldier (one_cluster) 5 m up
  python -I judge.py hits <old> <old again> <new> [<planted>]                  each <run folder>\\probe.hits, <run folder>\\renodx-tw-play.log
Bars (fixed before the first run, 12-23). A ray is off when hit / miss differs or the distance by more than 1e-4 m; another triangle
within 1e-4 m is a tie. The two sides of a card stored twice (the next triangle, facing the other way, the distance equal bit for bit) are
one surface: counted apart. Must: 0 off, at most 100 ties, at least 5,000 hits on clusters and 20,000 of the rays at the soldiers on
clusters, the old arm twice 0 off, the same asked and missing, and in every arm the clusters asked - missing - standing still = those from
templates + built (a refused cluster BLAS's are both missing and built). The planted copy: every ray that met the moved cluster in the old arm is
off, at least 20 of them; ties do not count as caught."""
import collections, mmap, os, pathlib, re, shutil, struct, sys
import numpy

LISTED_RECORDS = 16384 + 3 * 1024  # rt_d3d12.hpp: the static records, then three slots' captures; the clusters' own pools lie past them
FAR, MOST_TIES, FEWEST_CLUSTER_HITS, FEWEST_MEN, FEWEST_PLANTED = 1e-4, 100, 5000, 20000, 20
RT_UNIT = 2048
Hit = collections.namedtuple("Hit", "kind id t geometry primitive front")


def hits(path):
    rows = {}
    for line in open(path, encoding="ascii"):
        word = line.split()
        rows[word[3]] = Hit(word[4], int(word[6]), struct.unpack("<f", struct.pack("<I", int(word[20], 16)))[0], int(word[14]), int(word[16]), int(word[18]))
    return rows


def chunks(file):
    """(kind, name, place, bytes) of each chunk (rt_recording.h: a 96-byte header, then each chunk's 16)."""
    at = 96
    while True:
        kind, name_bytes, size = struct.unpack_from("<IIQ", file, at)
        if kind == 0:
            return
        at += 16
        yield kind, file[at:at + name_bytes].decode("ascii"), at + name_bytes, size
        at += name_bytes + size


def mapped(path):
    with open(path, "rb") as file:
        return mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ)


def requests(poses):
    """recut's list: request -> (view-projection, draws, poses)."""
    found = {}
    for line in open(str(poses) + ".txt", encoding="ascii"):
        kind, *word = line.split()
        if kind == "request":
            now = found[word[0]] = ([float(v) for v in word[1:]], [], [])
        else:
            now[1 if kind == "draw" else 2].append((int(word[0], 16), *map(int, word[1:])))
    return found


def texels(file):
    return next((at + 32, struct.unpack_from("<8I", file, at)) for _, name, at, _ in chunks(file) if name == "vertices")


def judge_poses(folder, poses):
    data, at, wrong, entries, corners = pathlib.Path(poses).read_bytes(), 0, 0, 0, 0
    for name, (_, _, posed) in requests(poses).items():
        file = mapped(pathlib.Path(folder) / name)
        start, header = texels(file)
        assert header[1] * 16 == header[4] and header[5] == 0, header
        for key, vertices, first in posed:
            told = struct.unpack_from("<QII", data, at)
            block = numpy.frombuffer(file, "<u4", vertices * 4, start + first * 16).reshape(-1, 4)[:, :3]
            pose = numpy.frombuffer(data, "<u4", vertices * 3, at + 16).reshape(-1, 3)
            wrong += int(told != (key, vertices, 0)) + int((block != pose).any(axis=1).sum())
            at += 16 + vertices * 12
            entries, corners = entries + 1, corners + vertices
    ok = wrong == 0 and entries > 0 and at == len(data)
    print("PASS" if ok else "FAIL", f"poses: {entries} sets, {corners} corners, {wrong} wrong, {len(data) - at} bytes over")
    return ok


class Soldiers:
    """The soldiers' blocks of the last trace request: draws (set, first texel, men), each set's corners by triangle and cluster."""

    def __init__(self, folder, poses):
        self.name, (_, draws, _) = list(requests(poses).items())[-1]
        self.state = mapped(pathlib.Path(folder) / "state.bin")
        self.sets = {}
        for _, name, at, _ in chunks(self.state):
            if name == "set":
                key, _, offset, _, vertices, clusters, triangles = struct.unpack_from("<QQ5I", self.state, at)
                self.sets[key] = (offset, vertices, clusters, triangles)
            elif name == "set_pool":
                self.pool = at + 16  # a BufferHeader before the pool's bytes
        self.file = mapped(pathlib.Path(folder) / self.name)
        self.start, _ = texels(self.file)
        self.draws = [(key, first, men) for key, first, men, flags in draws if flags & RT_UNIT and key in self.sets]

    def triangles(self, key):
        """Each triangle's corners in the block and its cluster."""
        offset, _, clusters, triangles = self.sets[key]
        data = self.pool + offset * 16
        descs = numpy.frombuffer(self.state, "<u4", clusters * 4, data).reshape(-1, 4).tolist()
        local = numpy.frombuffer(self.state, "u1", triangles * 3, data + clusters * 16).reshape(-1, 3).astype(int)
        return numpy.concatenate([local[t:t + n] + v for v, _, t, n in descs]), numpy.repeat(range(clusters), [n for _, _, _, n in descs])

    def man(self, key, first, index):
        vertices = self.sets[key][1]
        return numpy.frombuffer(self.file, "<f4", vertices * 4, self.start + (first + index * vertices) * 16).reshape(-1, 4)[:, :3].astype(float)

    def one_cluster(self):
        """The planted cluster: the most triangles of the last man (far from the pose of the set's first) of the draw of the most clusters."""
        key, first, men = max(self.draws, key=lambda draw: self.sets[draw[0]][2])
        whole, cluster = self.triangles(key)
        return key, first, men - 1, whole[cluster == numpy.bincount(cluster).argmax()]


def plant(folder, poses, out):
    """Moves one_cluster in a copy of the last trace request; the rest are hard links (copies on another drive)."""
    folder, out, soldiers = pathlib.Path(folder), pathlib.Path(out), Soldiers(folder, poses)
    key, first, man, whole = soldiers.one_cluster()
    out.mkdir(parents=True)
    for path in folder.iterdir():
        if path.is_file() and not path.name.startswith(("output_", "digest_")):
            if path.name != soldiers.name and path.drive == out.resolve().drive:
                os.link(path, out / path.name)
            else:
                shutil.copyfile(path, out / path.name)
    corners = numpy.unique(whole)
    with open(out / soldiers.name, "r+b") as copy:
        for corner in corners.tolist():
            copy.seek(soldiers.start + (first + man * soldiers.sets[key][1] + corner) * 16 + 4)
            height, = struct.unpack("<f", copy.read(4))
            copy.seek(-4, os.SEEK_CUR)
            copy.write(struct.pack("<f", height + 5))
    print(f"planted: {len(corners)} corners, {len(whole)} triangles, of man {man} of set {key:016X} in {soldiers.name} 5 m up")
    return True


def compare(a, b):
    a, b = hits(a), hits(b)
    assert a.keys() == b.keys(), "not the same rays"
    ties = sides = clusters = men = 0
    off, at_one = set(), collections.defaultdict(set)
    for label, x in a.items():
        y = b[label]
        cluster = x.kind == "hit" and x.id + x.geometry >= LISTED_RECORDS
        clusters += cluster
        men += cluster and label.startswith("man_")
        if cluster and label.startswith("one_"):
            at_one[(x.id, x.geometry)].add(label)
        if x.kind != y.kind or (x.kind == "hit" and abs(x.t - y.t) > FAR):
            off.add(label)
        elif x.kind == "hit" and (x.id, x.geometry, x.primitive) != (y.id, y.geometry, y.primitive):
            side = (x.t, x.id, x.geometry) == (y.t, y.id, y.geometry) and abs(x.primitive - y.primitive) == 1 and x.front != y.front
            sides += side
            ties += not side
    # The rays that met the cluster plant moves: the one most of their rays met.
    return len(a), off, ties, sides, clusters, men, max(at_one.values(), key=len, default=set())


def asked(folder):
    text = (pathlib.Path(folder) / "renodx-tw-play.log").read_text(encoding="utf-8", errors="replace")
    return re.findall(r"Need at .*?: (asked .*? clusters\. Missing .*? clusters)", text)[:1]


def balance(folder):
    """The clusters of the log's first need line: asked - missing - standing still, and from templates + built - refused: equal."""
    text = (pathlib.Path(folder) / "renodx-tw-play.log").read_text(encoding="utf-8", errors="replace")
    line = re.search(r"Need at .*?: asked (.*?)\. Missing (.*?)\. Standing still (.*?);.*? Clusters (\d+) from templates, (\d+) built", text)
    if not line:
        return 0, -1
    clusters = lambda part: sum(map(int, re.findall(r"(\d+) clusters", part)))
    missing, _, reasons = line[2].partition(" (")
    refused = re.search(r"a Mega Geometry call refused: ([^;)]*)", reasons)
    return clusters(line[1]) - clusters(missing) - clusters(line[3]), int(line[4]) + int(line[5]) - (clusters(refused[1]) if refused else 0)


def judge_hits(old, again, new, planted=None):
    fine = True
    for name, run in (("old twice", again), ("new", new), ("planted", planted)):
        if run is None:
            continue
        rays, off, ties, sides, clusters, men, moved = compare(pathlib.Path(old) / "probe.hits", pathlib.Path(run) / "probe.hits")
        same = asked(old) == asked(run) and asked(old) != []
        if run is planted:
            ok = len(moved) >= FEWEST_PLANTED and moved <= off
        else:
            ok = not off and ties <= MOST_TIES and clusters >= FEWEST_CLUSTER_HITS and men >= FEWEST_MEN and same
        shown, made = balance(run)
        ok = ok and shown == made
        fine &= ok
        print("PASS" if ok else "FAIL", f"{name}: {rays} rays, {clusters} hits on clusters, {men} of the rays at the soldiers, {len(off)} off, {ties} ties, {sides} on the other side of a card stored twice, asked and missing {'the same' if same else 'NOT the same'}, clusters shown {shown}, from templates + built {made}"
              + (f"; {len(moved & off)} of the {len(moved)} rays that met the moved cluster off (all must be)" if run is planted else ""))
    return fine


if __name__ == "__main__":
    fine = {"poses": judge_poses, "plant": plant, "hits": judge_hits}[sys.argv[1]](*sys.argv[2:])
    print("VERDICT", "PASS" if fine else "FAIL")
    sys.exit(0 if fine else 1)
