"""A recording's soldiers for sever.py and judge.py: the compact draws of its last trace request, their sets' clusters and corners (read only)."""
import mmap, pathlib, struct, sys
import numpy

RT_FOLIAGE, RT_GRASS, RT_UNIT = 4, 64, 2048
DRAW = numpy.dtype([("set", "<u8"), ("first", "<u4"), ("men", "<u4"), ("flags", "<u4"), ("slice", "<u4")])  # dlaa_bridge.h RtCompactDraw


def mapped(path):
    with open(path, "rb") as file:
        return mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ)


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


class Scene:
    """draws: DRAW rows; sets: key -> (vertices, clusters' descs, triangles as corners of the block, the cluster of each, its number there)."""

    def __init__(self, folder):
        folder = pathlib.Path(folder)
        self.state, heads = mapped(folder / "state.bin"), {}
        for kind, name, at, _ in chunks(self.state):
            if name == "set":
                key, _, offset, _, vertices, clusters, triangles = struct.unpack_from("<QQ5I", self.state, at)
                heads[key] = (offset, vertices, clusters, triangles)
            elif name == "set_pool":
                pool = at + 16  # a BufferHeader before the pool's bytes
        self.path = sorted(folder.glob("request_*_trace.bin"), key=lambda path: int(path.name.split("_")[1]))[-1]
        self.file = mapped(self.path)
        for kind, name, at, size in chunks(self.file):
            if kind == 1:
                self.block_at = at
                block = numpy.frombuffer(self.file, "u1", size, at)
            elif name == "vertices":
                self.vertices_at = at
                self.header = struct.unpack_from("<8I", self.file, at)
                self.texels = at + 32
        # The draws' list in the block: the longest run of entries whose sets the state has, wherever this version keeps it.
        known = numpy.isin(numpy.frombuffer(block[:len(block) // 8 * 8], "<u8"), numpy.fromiter(heads, "<u8"))
        best = (0, 0)
        for start in numpy.flatnonzero(known).tolist():
            if start >= 3 and known[start - 3]:
                continue
            count = 1
            while start + count * 3 < len(known) and known[start + count * 3]:
                count += 1
            best = max(best, (count, start))
        self.draws_at = best[1] * 8  # in the block
        self.draws = numpy.frombuffer(block, DRAW, best[0], self.draws_at)
        self.sets = {}
        for key in set(self.draws["set"].tolist()):
            offset, vertices, clusters, triangles = heads[key]
            data = pool + offset * 16
            descs = numpy.frombuffer(self.state, "<u4", clusters * 4, data).reshape(-1, 4).astype(int)
            local = numpy.frombuffer(self.state, "u1", triangles * 3, data + clusters * 16).reshape(-1, 3).astype(int)
            corners = numpy.concatenate([local[first:first + count] + base for base, _, first, count in descs])
            cluster = numpy.repeat(numpy.arange(clusters), descs[:, 3])
            self.sets[key] = (vertices, descs, corners, cluster, numpy.concatenate([numpy.arange(count) for count in descs[:, 3]]))

    def soldiers(self):
        return [draw for draw in self.draws.tolist() if draw[3] & RT_UNIT]

    def soldier_clusters(self, behind):
        """Whether each cluster number of a compact draw is a soldiers', as the helper numbers them: the draws in order, those with a flag of
        `behind` after the others (rt_d3d12.hpp Record; seen on SEV4's plays: the grass)."""
        draws = sorted(self.draws.tolist(), key=lambda draw: bool(draw[3] & behind))
        return numpy.concatenate([numpy.full(draw[2] * len(self.sets[draw[0]][1]), bool(draw[3] & RT_UNIT)) for draw in draws])

    def man(self, draw, index):
        """The place in the request's bytes of a man's first corner, and his corners (x, y, z, fourth number)."""
        vertices = self.sets[draw[0]][0]
        at = self.texels + (draw[1] - self.header[5] * self.header[1] + index * vertices) * 16
        return at, numpy.frombuffer(self.file, "<f4", vertices * 4, at).reshape(-1, 4)


if __name__ == "__main__":
    for folder in sys.argv[1:]:
        scene = Scene(folder)
        soldiers = scene.soldiers()
        masked = [draw for draw in soldiers if draw[3] & RT_FOLIAGE]
        print(scene.path, "texture", scene.header, len(scene.draws), "draws;", len(soldiers), "of soldiers,", sum(draw[2] for draw in soldiers), "bodies,",
              sum(draw[2] * len(scene.sets[draw[0]][2]) for draw in soldiers), "triangles,", sum(draw[2] * len(scene.sets[draw[0]][1]) for draw in soldiers), "clusters;",
              len(masked), "alpha-tested draws,", sum(draw[2] for draw in masked), "bodies; flags", sorted({draw[3] for draw in soldiers}))
        if soldiers:
            at, corners = scene.man(soldiers[0], 0)
            print(corners[:3], "heights", corners[:, 1].min(), corners[:, 1].max())
