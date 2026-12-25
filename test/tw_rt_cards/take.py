"""take.py <folder of rec_scene.py> <out folder> <name=request file> ...: the flat soldiers of recorded frames for tests.cpp. The captures the sun alone
meets that are no far trees (dlaa_bridge.h RT_SUN_ONLY without RT_SCATTERED), six corners a card; a recording older than RT_STANDING_CARDS has
no bit for a man on the ground, so all are taken as standing. Recordings are only read."""
import contextlib
import io
import mmap
import pathlib
import sys

import numpy as np

folder, out, *takes = sys.argv[1:]
sys.argv = sys.argv[:1]
sys.path.append(folder)
with contextlib.redirect_stdout(io.StringIO()):
    import rec_scene
SUN_ONLY, SCATTERED = 128, 256
CAPTURE = np.dtype([("key", "<u8"), ("first", "<u4"), ("count", "<u4"), ("flags", "<u4"), ("instances", "<u4")])
for take in takes:
    name, path = take.split("=", 1)
    with open(path, "rb") as file, mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as data:
        found = {name_: (offset, size) for _, name_, offset, size in rec_scene.chunks(data)}
        block = found["block"][0]
        count = int(rec_scene.field(data, block, "rt_capture_count")[0])
        captures = np.frombuffer(data, CAPTURE, count, block + rec_scene.off["rt_captures"][0]).copy()
        offset, size = found["vertices"]
        vertices = np.frombuffer(data, "<f4", (size - 32) // 4, offset + 32).reshape(-1, 4).copy()
        toward_sun = np.frombuffer(data, "<f4", 3, found["sun"][0] + 32).astype(float)
        view = np.array(rec_scene.field(data, block, "rt_view_projection")).reshape(4, 4).astype(float)
    camera = np.linalg.solve(view[[0, 1, 3], :3], -view[[0, 1, 3], 3])
    cards = np.concatenate([vertices[c["first"] : c["first"] + c["count"] // 6 * 6, :3].reshape(-1, 6, 3).astype(float)
                            for c in captures[((captures["flags"] & SUN_ONLY) != 0) & ((captures["flags"] & SCATTERED) == 0)]])
    middle = (cards[:, 0] + cards[:, 2]) / 2
    half = np.stack([np.linalg.norm(cards[:, 2] - cards[:, 1], axis=1), np.linalg.norm(cards[:, 1] - cards[:, 0], axis=1)], 1) / 2
    good = np.isfinite(cards).all((1, 2)) & (half > 0).all(1)
    men = np.concatenate([middle, half], 1)[good]
    np.concatenate([[len(men)], camera, toward_sun, men.ravel()]).astype("<f8").tofile(pathlib.Path(out) / f"{name}.bin")
    print(name, len(men), "men,", int((~good).sum()), "left out")
