"""The judge of a recording played in two forms of its cluster sets (recut.cpp, rays.py).
  python -I judge.py poses <recording folder> <poses>                          the pose file against the recording, read apart from recut
  python -I judge.py plant <recording folder> <poses> <camera hits> <camera.rays> <new folder>
                                                                               a copy with one soldier corner moved by 0.5 m
  python -I judge.py hits <old> <old again> <new> [<planted>]                  each <run folder>\\probe.hits, <run folder>\\renodx-tw-play.log
Bars (fixed before the first run, 12-23). A ray is off when hit / miss, id, geometry or primitive differ or the distance by more than
1e-4 m; another triangle within 1e-4 m is a tie. Must: 0 off, at most 100 ties, at least 5,000 hits on clusters, the old arm twice 0 off,
the same asked and missing. The planted copy must fail it."""
import collections, mmap, os, pathlib, re, shutil, struct, sys
import numpy

CLUSTER_RECORDS = 16384 + 3 * 1024  # rt_d3d12.hpp: the static records, then three slots' captures
FAR, MOST_TIES, FEWEST_CLUSTER_HITS = 1e-4, 100, 5000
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


def plant(folder, poses, met, rays, out):
    """Moves a corner of the soldier triangle most camera rays meet, in a copy of the last trace request; the rest are hard links
    (copies on another drive)."""
    folder, out = pathlib.Path(folder), pathlib.Path(out)
    name, (_, draws, _) = list(requests(poses).items())[-1]
    points = collections.defaultdict(list)
    met = hits(met)
    for line in open(rays, encoding="ascii"):
        word = line.split()
        hit = met[word[0]]
        if hit.kind == "hit" and hit.id + hit.geometry >= CLUSTER_RECORDS:
            points[(hit.id, hit.geometry, hit.primitive)].append(numpy.array(word[1:4], float) + hit.t * numpy.array(word[4:7], float))
    state = mapped(folder / "state.bin")
    places = {n: at for _, n, at, _ in chunks(state) if n != "set"}
    sets = {}
    for _, n, at, _ in chunks(state):
        if n == "set":
            key, _, offset, _, vertices, clusters, triangles, _, _, _ = struct.unpack_from("<QQ8I", state, at)
            sets[key] = (offset, vertices, clusters, triangles)
    file = mapped(folder / name)
    start, _ = texels(file)
    blocks = []
    for key, first, instances, flags in draws:
        if flags & RT_UNIT and key in sets:
            vertices = sets[key][1]
            corners = numpy.frombuffer(file, "<f4", instances * vertices * 4, start + first * 16).reshape(instances, vertices, 4)[:, :, :3]
            for instance in range(instances):
                blocks.append((key, first + instance * vertices, corners[instance], corners[instance].min(axis=0), corners[instance].max(axis=0)))
    low, high = numpy.array([b[3] for b in blocks]), numpy.array([b[4] for b in blocks])
    chosen = None
    for where in sorted(points.values(), key=len, reverse=True):
        for index in numpy.flatnonzero(((low <= where[0] + 1e-3) & (high >= where[0] - 1e-3)).all(axis=1)):
            key, first, corners, _, _ = blocks[index]
            offset, _, clusters, triangles = sets[key]
            data = places["set_pool"] + 16 + offset * 16  # a BufferHeader before the pool's bytes
            descs = numpy.frombuffer(state, "<u4", clusters * 4, data).reshape(-1, 4)
            local = numpy.frombuffer(state, "u1", triangles * 3, data + clusters * 16).reshape(-1, 3).astype(int)
            whole = numpy.concatenate([local[t:t + n] + v for v, _, t, n in descs.tolist()])
            a, b, c = (corners[whole[:, i]].astype(float) for i in range(3))
            normal = numpy.cross(b - a, c - a)
            area = numpy.linalg.norm(normal, axis=1)
            good = area > 0
            inside = good.copy()
            for point in where:
                with numpy.errstate(all="ignore"):
                    inside &= numpy.abs(((point - a) * normal).sum(axis=1) / area) < 1e-3
                    for p, q in ((a, b), (b, c), (c, a)):
                        inside &= (numpy.cross(q - p, point - p) * normal).sum(axis=1) / area > -1e-3 * numpy.linalg.norm(q - p, axis=1)
            if inside.any():
                chosen = (first + int(whole[numpy.flatnonzero(inside)[0], 0]), len(where), key)
                break
        if chosen:
            break
    assert chosen, "no soldier triangle found under the camera's rays"
    out.mkdir(parents=True)
    for path in folder.iterdir():
        if path.is_file() and not path.name.startswith(("output_", "digest_")):
            if path.name != name and path.drive == out.resolve().drive:
                os.link(path, out / path.name)
            else:
                shutil.copyfile(path, out / path.name)
    with open(out / name, "r+b") as copy:
        copy.seek(start + chosen[0] * 16)
        x, y, z = struct.unpack("<3f", copy.read(12))
        copy.seek(start + chosen[0] * 16)
        copy.write(struct.pack("<3f", x, y + 0.5, z))
    print(f"planted: texel {chosen[0]} of set {chosen[2]:016X} in {name}, met by {chosen[1]} camera rays: ({x:.3f}, {y:.3f}, {z:.3f}) 0.5 m up")
    return True


def compare(a, b):
    a, b = hits(a), hits(b)
    assert a.keys() == b.keys(), "not the same rays"
    off = ties = sides = clusters = 0
    for label, x in a.items():
        y = b[label]
        clusters += x.kind == "hit" and x.id + x.geometry >= CLUSTER_RECORDS
        if x.kind != y.kind or (x.kind == "hit" and abs(x.t - y.t) > FAR):
            off += 1
        elif x.kind == "hit" and (x.id, x.geometry, x.primitive) != (y.id, y.geometry, y.primitive):
            ties += 1
            sides += (x.t, x.id, x.geometry) == (y.t, y.id, y.geometry) and abs(x.primitive - y.primitive) == 1 and x.front != y.front
    return len(a), off, ties, sides, clusters


def asked(folder):
    text = (pathlib.Path(folder) / "renodx-tw-play.log").read_text(encoding="utf-8", errors="replace")
    return re.findall(r"Need at .*?: (asked .*? clusters\. Missing .*? clusters)", text)[:1]


def judge_hits(old, again, new, planted=None):
    fine = True
    for name, run, must in (("old twice", again, True), ("new", new, True), ("planted", planted, False)):
        if run is None:
            continue
        rays, off, ties, sides, clusters = compare(pathlib.Path(old) / "probe.hits", pathlib.Path(run) / "probe.hits")
        same = asked(old) == asked(run) and asked(old) != []
        ok = off == 0 and ties <= MOST_TIES and clusters >= FEWEST_CLUSTER_HITS and same
        fine &= ok == must
        print("PASS" if ok == must else "FAIL", f"{name}: {rays} rays, {clusters} hits on clusters, {off} off, {ties} ties ({sides} of them the other side of a card: the next triangle, the same distance bit for bit), asked and missing {'the same' if same else 'NOT the same'}"
              + ("" if must else " (must be caught)"))
    return fine


if __name__ == "__main__":
    fine = {"poses": judge_poses, "plant": plant, "hits": judge_hits}[sys.argv[1]](*sys.argv[2:])
    print("VERDICT", "PASS" if fine else "FAIL")
    sys.exit(0 if fine else 1)
