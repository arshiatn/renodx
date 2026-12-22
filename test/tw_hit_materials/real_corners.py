"""Corner normals, tangents and bitangents of the game's own meshes for tests.cpp's V1m: of each vertex kind TRIANGLES triangles, picked
evenly over every triangle of every rigid_model_v2 of the game's packs (read only), leaving out those without an area, which no ray hits.
Usage: python -I real_corners.py <folder holding tw_pack.py> <the game's data folder> <output file>
Output: 'CORN', the kinds' count; a kind: triangles, then each corner's three vectors, 8 bytes each (three codes and zeros, or four halves)."""
import pathlib
import struct
import sys

import numpy as np

sys.path.insert(0, sys.argv[1])
import tw_pack

TRIANGLES = 4096
# Rigid objects, soldiers of two and of four bones (the vertex kind in the group's head, the vertex's bytes), trunks and leaves
# (their materials): where the three vectors stand in a vertex.
KINDS = {(0, 32): (16, 20, 24), (3, 28): (12, 20, 24), (4, 32): (16, 24, 28), 74: (16, 24, 32), 75: (16, 24, 32)}
found = {kind: [] for kind in KINDS}
for path in sorted(pathlib.Path(sys.argv[2]).glob('*.pack')):
    with open(path, 'rb') as file:
        for name, offset, size, packed in sorted((e for e in tw_pack.files(str(path)) if e[0].lower().endswith('.rigid_model_v2') and not e[3]), key=lambda e: e[1]):
            file.seek(offset)
            head = file.read(4096)
            if head[:4] != b'RMV2':
                continue
            version, levels = struct.unpack_from('<2I', head, 4)
            for level in range(min(levels, 16)):
                groups, _, _, at = struct.unpack_from('<4I', head, 140 + level * (20 if version <= 6 else 28))
                for _ in range(min(groups, 512)):
                    file.seek(offset + at)
                    group = file.read(82)
                    if len(group) < 82:
                        break
                    material, section, vertex_at, vertices, index_at, indices = struct.unpack_from('<6I', group)
                    if section == 0:
                        break
                    material &= 0xFFFF
                    stride = (index_at - vertex_at) / max(vertices, 1)
                    kind = material if material in KINDS and stride == 60 else (struct.unpack_from('<H', group, 80)[0], stride)
                    if kind in found and indices >= 3:
                        found[kind].append((path, offset + at, vertex_at, vertices, index_at, indices // 3))
                    at += section
rng = np.random.default_rng(1)
with open(sys.argv[3], 'wb') as out:
    out.write(struct.pack('<4sI', b'CORN', len(KINDS)))
    for kind, places in KINDS.items():
        halves = kind in (74, 75)
        ends = np.cumsum([group[5] for group in found[kind]])
        picks = {}
        # Twice as many as needed for a start: most triangles of the trees' files have no area.
        for pick in rng.integers(0, ends[-1], TRIANGLES * 12):
            group = int(np.searchsorted(ends, pick, 'right'))
            picks.setdefault(group, []).append(int(pick - (ends[group - 1] if group else 0)))
        corners = []
        for group in rng.permutation(sorted(picks)):
            if sum(len(part) for part in corners) >= TRIANGLES * 2:
                break
            path, at, vertex_at, vertices, index_at, triangles = found[kind][group]
            with open(path, 'rb') as file:
                file.seek(at + vertex_at)
                data = np.frombuffer(file.read(index_at - vertex_at), np.uint8).reshape(vertices, -1)
                index = np.frombuffer(file.read(triangles * 6), '<u2').reshape(-1, 3)[picks[group]]
            position = data[:, :6].copy().view('<f2').astype(np.float64)
            if halves:
                position += data[:, 8:14].copy().view('<f2')  # each vertex uses one of its two places
            across = position[index]
            index = index[np.linalg.norm(np.cross(across[:, 1] - across[:, 0], across[:, 2] - across[:, 0]), axis=1) > 0]
            vectors = np.zeros((vertices, 3, 8), np.uint8)
            for which, place in enumerate(places):
                bytes_kept = 8 if halves else 3
                vectors[:, which, :bytes_kept] = data[:, place:place + bytes_kept]
            corners.append(vectors[index])
        whole = np.concatenate(corners)
        whole = whole[rng.permutation(len(whole))[:TRIANGLES]]
        out.write(struct.pack('<I', len(whole)) + whole.tobytes())
        print(kind, len(found[kind]), 'meshes,', int(ends[-1]), 'triangles,', len(whole), 'taken')
