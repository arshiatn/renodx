"""The rays of the hit check on a recording (the helper's first-hit probe, RENODX_TW_PROBE=<prefix>: label, origin, direction, TMax, mask a line).
  python -I rays.py camera <recut's out file> <out.rays>
  python -I rays.py bounce <camera.rays> <the old arm's hits> <out.rays>
  python -I rays.py soldiers <recording folder> <recut's out file> <bounce's rays> <out.rays>
camera: 240 x 135 rays through the last trace request's own picture (the null space of rt_view_projection's x, y and w rows, no jitter),
TMax 1,000 m, mask 0xFF. bounce: the camera's rays again and from each of their hits two rays in random directions (seed 2811), starting
1 cm back along the camera's ray, TMax 100 m, masks 0xFF and 0xC5. soldiers: those, then a ray at every triangle of judge.py's one_cluster
(one_) and at a triangle (seed 2811) of every man, or of as many as the probe takes (man_): the camera's meet about one man in a hundred.
From 0.25 m before the triangle's middle against its normal, TMax 0.5 m, mask 0xC5. The same file for every arm."""
import math, pathlib, random, sys
import numpy
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
sys.dont_write_bytecode = True
import judge

W, H = 240, 135
PROBE_RAYS = 131072  # rt_d3d12.hpp


def write(out, rows):
    with open(out, "w", encoding="ascii", newline="\n") as file:
        for label, origin, direction, reach, mask in rows:
            file.write(f"{label} " + " ".join(f"{float(v):.9g}" for v in (*origin, *direction, reach)) + f" {mask}\n")
    print(len(rows), "rays")


def camera(poses, out):
    rows = numpy.array(list(judge.requests(poses).values())[-1][0]).reshape(4, 4)
    x, y, w = rows[0], rows[1], rows[3]
    eye = numpy.linalg.solve(numpy.array([x[:3], y[:3], w[:3]]), -numpy.array([x[3], y[3], w[3]]))
    result = []
    for row in range(H):
        for column in range(W):
            nx, ny = 2 * (column + 0.5) / W - 1, 1 - 2 * (row + 0.5) / H
            direction = numpy.cross(x[:3] - nx * w[:3], y[:3] - ny * w[:3])
            direction /= numpy.linalg.norm(direction)
            if direction @ w[:3] < 0:
                direction = -direction
            result.append((f"cam_{column}_{row}", eye, direction, 1000, 0xFF))
    print("camera at", eye.round(3))
    write(out, result)


def bounce(rays, hits, out):
    random.seed(2811)
    result, met = [], judge.hits(hits)
    for line in open(rays, encoding="ascii"):
        word = line.split()
        origin, direction = [float(v) for v in word[1:4]], [float(v) for v in word[4:7]]
        result.append((word[0], origin, direction, float(word[7]), int(word[8])))
    for label, origin, direction, _, _ in list(result):
        hit = met[label]
        if hit.kind != "hit":
            continue
        start = [o + d * max(hit.t - 0.01, 0) for o, d in zip(origin, direction)]
        for mask in (0xFF, 0xC5):
            z, turn = random.uniform(-1, 1), random.uniform(0, 2 * math.pi)
            r = math.sqrt(1 - z * z)
            result.append((f"far_{label}_{mask:X}", start, (r * math.cos(turn), z, r * math.sin(turn)), 100, mask))
    write(out, result)


def soldiers(folder, poses, rays, out):
    random.seed(2811)
    scene, result = judge.Soldiers(folder, poses), []
    for line in open(rays, encoding="ascii"):
        word = line.split()
        result.append((word[0], word[1:4], word[4:7], float(word[7]), int(word[8])))

    def aim(label, corners):
        normal = numpy.cross(corners[1] - corners[0], corners[2] - corners[0])
        length = numpy.linalg.norm(normal)
        if length > 0:
            result.append((label, corners.mean(axis=0) + 0.25 * normal / length, -normal / length, 0.5, 0xC5))

    key, first, man, whole = scene.one_cluster()
    corners = scene.man(key, first, man)
    for index, triangle in enumerate(whole):
        aim(f"one_{index}", corners[triangle])
    men = [(key, first, man) for key, first, count in scene.draws for man in range(count)]
    room = PROBE_RAYS - len(result)
    triangles = {key: scene.triangles(key)[0] for key, _, _ in scene.draws}
    for index in range(min(room, len(men))):
        key, first, man = men[index * len(men) // min(room, len(men))]
        aim(f"man_{index}", scene.man(key, first, man)[random.choice(triangles[key])])
    write(out, result)


if __name__ == "__main__":
    {"camera": camera, "bounce": bounce, "soldiers": soldiers}[sys.argv[1]](*sys.argv[2:])
