"""A recording whose soldiers have lost parts (R-2939): the scene of the hit check (judge.py), without a graphics card.
  python -I -B sever.py <recording folder> <new folder on the same drive> <rays file> <truth file>
In a copy of the last trace request (the rest are hard links) every third body of each soldiers' draw is cut by a plane through it, as the
add-on writes it: the fourth number of a solid part's corner is the game's value (1 to 0 over 6 cm) less its limit of 0.5, an alpha-tested
part's cut corner has the mark for its UV (dlaa_helper/rt_corner_places.h RT_SEVERED_UV). By turns three quarters of the body go, a
quarter, all of it. The draws' first body is cut in every third draw: no micromaps may be baked from it.
The rays (the lab helper's probe, RENODX_TW_PROBE=<prefix>): 199,500 at the triangles of 1,500 bodies, three in five of them cut, each from
0.3 m before a random point of the triangle, turned from its normal by up to 60 degrees, 0.9 m long, mask 0xC5 (no grass, no smoke).
The truth: every triangle of a soldier each ray meets, by distance, with the cut's value where it is met, worked out here."""
import os, pathlib, shutil, sys
import numpy
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import scene

MARK = 0x7C017C01
LIMIT, BAND = 0.5, 0.06
EACH, BODIES, REACH, BACK, KEPT = 133, 1500, 0.9, 0.3, 24
RAYS = EACH * BODIES  # 199,500: the truth has a row for each ray that is shot and no more (judge.py compares them one by one)
NEAR = 1e-4  # barycentrics and values nearer to an edge or to the cut than this are not judged


def cut_values(corners, turn, random):
    """The fourth numbers of a body cut by the plane (`turn`: how much of it stands)."""
    places = corners[:, :3].astype(float)
    axis = random.normal(size=3)
    axis /= numpy.linalg.norm(axis)
    along = places @ axis
    low, high = along.min(), along.max()
    at = low - 1.0 if turn == 2 else low + (high - low) * (0.25 if turn == 0 else 0.75)
    return (numpy.clip(0.5 - (along - at) / BAND, 0.0, 1.0) - LIMIT).astype("<f4")


def sever(folder, out):
    folder, out = pathlib.Path(folder), pathlib.Path(out)
    world = scene.Scene(folder)
    out.mkdir(parents=True)
    for path in folder.iterdir():
        if path.is_file() and not path.name.startswith(("output_", "digest_")):
            shutil.copyfile(path, out / path.name) if path.name == world.path.name else os.link(path, out / path.name)
    random = numpy.random.default_rng(2939)
    bodies, clusters_cut, clusters_gone = [], 0, 0
    with open(out / world.path.name, "r+b") as copy:
        for number, draw in enumerate(world.soldiers()):
            masked = bool(draw[3] & scene.RT_FOLIAGE)
            _, descs, corners, cluster, _ = world.sets[draw[0]]
            for index in range(draw[2]):
                at, body = world.man(draw, index)
                fourth, is_cut = None, (index + number) % 3 == 0
                if is_cut:
                    value = cut_values(body, ((index + number) // 3) % 3, random)
                    fourth = body[:, 3].copy()
                    if masked:
                        fourth.view("<u4")[value < 0] = MARK
                    else:
                        fourth = value
                    changed = body.copy()
                    changed[:, 3] = fourth
                    copy.seek(at)
                    copy.write(changed.tobytes())
                    lost = (value < 0)[corners]
                    some = numpy.bincount(cluster, lost.any(axis=1), len(descs)) > 0
                    stands = numpy.bincount(cluster, ~lost.any(axis=1) if masked else ~lost.all(axis=1), len(descs)) > 0
                    clusters_cut += int(some.sum())
                    clusters_gone += int((some & ~stands).sum())
                bodies.append((draw, index, masked, fourth, None))
    print(f"{len(bodies)} bodies, {sum(body[3] is not None for body in bodies)} of them cut: {clusters_cut} clusters ask, {clusters_gone} of them gone")
    return world, bodies


def meet(origins, directions, a, b, c):
    """Distances and barycentrics of every ray with every triangle's plane (rays x triangles)."""
    u, v = b - a, c - a
    p = numpy.cross(directions[:, None], v[None])
    with numpy.errstate(divide="ignore", invalid="ignore"):
        inverse = 1.0 / numpy.einsum("tk,rtk->rt", u, p)
        s = origins[:, None] - a[None]
        x = numpy.einsum("rtk,rtk->rt", s, p) * inverse
        q = numpy.cross(s, u[None])
        y = numpy.einsum("rk,rtk->rt", directions, q) * inverse
        t = numpy.einsum("tk,rtk->rt", v, q) * inverse
    return t, x, y


def shoot(world, bodies, rays_file, truth_file, aims=None, stand=None, played=None):
    """`bodies`: draw, number in it, alpha-tested, fourth numbers (None: whole), its triangles' numbers in its capture (None: in their cluster).
    `aims`: the bodies the rays go to, `stand`: those in the scene (None: all). `played`: the scene the helper gets, for its clusters' numbers
    (None: `world`)."""
    random = numpy.random.default_rng(9392)
    count = len(bodies)
    middle, radius = numpy.empty((count, 3)), numpy.empty(count)
    for number, (draw, index, _, _, _) in enumerate(bodies):
        places = world.man(draw, index)[1][:, :3].astype(float)
        middle[number] = (places.min(axis=0) + places.max(axis=0)) / 2
        radius[number] = numpy.linalg.norm(places - middle[number], axis=1).max()
    usable = numpy.isfinite(radius) & (radius < 5)
    aimed = usable if aims is None else usable & aims
    standing = usable if stand is None else usable & stand
    is_cut = numpy.array([body[3] is not None for body in bodies])
    # A scene with fewer such bodies gets some of them twice, with other rays.
    chosen = numpy.concatenate([random.choice(some, wanted, len(some) < wanted)
                                for some, wanted in ((numpy.flatnonzero(aimed & is_cut), BODIES * 3 // 5), (numpy.flatnonzero(aimed & ~is_cut), BODIES * 2 // 5))])
    each = EACH
    distance = numpy.full((RAYS, KEPT), numpy.inf, "<f8")
    value = numpy.zeros((RAYS, KEPT), "<f4")
    inside = numpy.zeros((RAYS, KEPT), "<f4")
    kind = numpy.zeros((RAYS, KEPT), "<u1")  # 1: alpha-tested, 2: a mark at a corner, 4: `triangle` is its number in a capture
    triangle = numpy.zeros((RAYS, KEPT), "<u4")
    with open(rays_file, "w", encoding="ascii", newline="\n") as lines:
        for turn, target in enumerate(chosen.tolist()):
            draw, index, _, _, _ = bodies[target]
            places = world.man(draw, index)[1][:, :3].astype(float)
            corners = places[world.sets[draw[0]][2]]
            normal = numpy.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
            length = numpy.linalg.norm(normal, axis=1)
            wanted = random.choice(numpy.flatnonzero(length > 1e-9), each)
            share = numpy.sort(random.random((each, 2)), axis=1)
            weights = numpy.stack([share[:, 0], share[:, 1] - share[:, 0], 1 - share[:, 1]], axis=1)
            at = numpy.einsum("rc,rck->rk", weights, corners[wanted])
            away = normal[wanted] / length[wanted, None]
            side = random.normal(size=(each, 3))
            side -= away * numpy.einsum("rk,rk->r", side, away)[:, None]
            side /= numpy.linalg.norm(side, axis=1)[:, None]
            angle = random.random(each) * numpy.pi / 3
            direction = (-(away * numpy.cos(angle)[:, None] + side * numpy.sin(angle)[:, None])).astype("<f4").astype(float)
            origin = (at - direction * BACK).astype("<f4").astype(float)
            first = turn * each
            for ray in range(each):
                lines.write(f"r_{first + ray} " + " ".join(f"{number:.9g}" for number in (*origin[ray], *direction[ray], REACH)) + " 197\n")
            near = numpy.flatnonzero(standing & (numpy.linalg.norm(middle - middle[target], axis=1) < radius + radius[target] + BACK + REACH))
            parts = [[], [], [], []]
            for other in near.tolist():
                draw, index, masked, fourth, numbers = bodies[other]
                body = world.man(draw, index)[1]
                _, _, triangles, _, local = world.sets[draw[0]]
                values = numpy.ones(len(body), "<f4") if fourth is None or masked else fourth
                marked = numpy.zeros(len(body), bool) if fourth is None or not masked else fourth.view("<u4") == MARK
                parts[0].append(body[:, :3].astype(float)[triangles])
                parts[1].append(values.astype(float)[triangles])
                parts[2].append((1 if masked else 0) + 2 * marked[triangles].any(axis=1) + (0 if numbers is None else 4))
                parts[3].append(local if numbers is None else numbers)
            shapes, values, kinds, locals_ = (numpy.concatenate(part) for part in parts)
            t, x, y = meet(origin, direction, shapes[:, 0], shapes[:, 1], shapes[:, 2])
            least = numpy.minimum(numpy.minimum(x, y), 1 - x - y)
            hit = (least > -NEAR) & (t > 0) & (t <= REACH)
            for ray in range(each):
                met = numpy.flatnonzero(hit[ray])
                met = met[numpy.argsort(t[ray, met])][:KEPT]
                rows, places_ = first + ray, slice(0, len(met))
                distance[rows, places_] = t[ray, met]
                value[rows, places_] = values[met, 0] * (1 - x[ray, met] - y[ray, met]) + values[met, 1] * x[ray, met] + values[met, 2] * y[ray, met]
                inside[rows, places_] = least[ray, met]
                kind[rows, places_] = kinds[met]
                triangle[rows, places_] = locals_[met]
    played = played or world
    numpy.savez(truth_file, distance=distance, value=value, inside=inside, kind=kind, triangle=triangle, captured=aims is not None, alone=stand is not None,
                grass_behind=played.soldier_clusters(scene.RT_GRASS), masked_behind=played.soldier_clusters(scene.RT_FOLIAGE), listed=played.soldier_clusters(0))
    print(f"{RAYS} rays, {int(numpy.isfinite(distance).sum())} triangles met, the most by one ray {int(numpy.isfinite(distance).sum(axis=1).max())} of {KEPT}")


if __name__ == "__main__":
    shoot(*sever(sys.argv[1], sys.argv[2]), sys.argv[3], sys.argv[4])
