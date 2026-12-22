"""Attila's trees for tests.cpp: 20 trunk meshes and 20 leaf meshes, spread evenly over every level of detail of every tree of
the game's packs (rigid_model_v2, 60-byte vertices of halves), read only.
Usage: python -I meshes.py <folder holding tw_pack.py> <the game's data folder> <output file>
Output: 'PLNT', count; a mesh: material (74 trunk, 75 leaves), vertices, indices, the vertices, the 16-bit indices."""
import pathlib
import re
import struct
import sys

import numpy as np

sys.path.insert(0, sys.argv[1])
import tw_pack

data_folder = pathlib.Path(sys.argv[2])
STRIDE = 60
found = {74: [], 75: []}
for pack in ('terrain.pack', 'tdd_pack6_weather_v1.1.0.pack'):
    path = str(data_folder / pack)
    if not pathlib.Path(path).exists():
        continue
    with open(path, 'rb') as file:
        for name, offset, size, packed in sorted(e for e in tw_pack.files(path) if re.search(r'vegetation.*\.rigid_model_v2$', e[0], re.I)):
            file.seek(offset)
            data = file.read(size)
            version, levels = struct.unpack_from('<II', data, 4)
            for level in range(levels):
                meshes, _, _, at, _ = struct.unpack_from('<4If', data, 140 + level * (20 if version <= 6 else 28))
                for _ in range(meshes):
                    material, section, vertex_at, vertices, index_at, indices = struct.unpack_from('<6I', data, at)
                    material &= 0xFFFF
                    if material in found and vertices and (index_at - vertex_at) // vertices == STRIDE:
                        corners = np.frombuffer(data, '<u2', indices, at + index_at)
                        if indices % 3 == 0 and indices and corners.max() < vertices:
                            found[material].append((name, level, data[at + vertex_at:at + vertex_at + vertices * STRIDE], vertices, corners.tobytes(), indices))
                    at += section
with open(sys.argv[3], 'wb') as out:
    picked = [(material, found[material][int(place)]) for material in (74, 75) for place in np.linspace(0, len(found[material]) - 1, 20)]
    out.write(struct.pack('<4sI', b'PLNT', len(picked)))
    for material, (name, level, vertex_data, vertices, index_data, indices) in picked:
        out.write(struct.pack('<III', material, vertices, indices) + vertex_data + index_data)
        print(material, pathlib.PureWindowsPath(name).name, 'level', level, vertices, 'vertices', indices, 'indices')
print({material: len(meshes) for material, meshes in found.items()}, 'meshes found')
