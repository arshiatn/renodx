"""take.py <folder of rec_scene.py> <out folder> <name=request file=frame folder of the draw recording> ...: the flat soldiers of recorded frames for
tests.cpp. The captures the sun alone meets that are no far trees (dlaa_bridge.h RT_SUN_ONLY without RT_SCATTERED), six corners a card; a recording
older than RT_STANDING_CARDS has no bit for a man on the ground, so all are taken as standing. Where a man looks, which of his eight pictures is drawn and
how wide the sun sees him stand in the game's own vertices of the same frame's draws. Recordings are only read. Also a module: cards(), looks(),
as_captured()."""
import contextlib
import io
import json
import mmap
import pathlib
import sys

import numpy as np

SUN_ONLY, SCATTERED = 128, 256
SPRITE_SHADERS = ("0x1B9E7692", "0xE42AE09F")
CAPTURE = np.dtype([("key", "<u8"), ("first", "<u4"), ("count", "<u4"), ("flags", "<u4"), ("instances", "<u4")])


def picture_of(facing, x, z):
    """The number of the picture that shows a man from the side (x, z) points to [the game's POSITION0.w], as rt_capture_imposter_picture.hlsli."""
    turns = (np.arctan2(x, z) - facing) / (2 * np.pi) + 0.0625
    return np.minimum(8 * (turns - np.floor(turns)), 7.9999995)


def side_of(picture):
    picture = picture.astype(int)
    return np.where(picture % 2 == 1, 0.0, np.where(picture % 4 == 2, 1.0, -1.0))


def width_of(picture, deeper):
    return np.where(picture.astype(int) % 2 == 1, 2**0.5, 1 + side_of(picture) * deeper)


def looks(frame):
    """Of each soldier the game draws in `frame` (a draw recording): place, the picture drawn, facing, half width drawn, half width for the sun."""
    manifest = json.loads((frame / "manifest.json").read_text())
    copies, seen, rows = manifest["copies"], {}, []

    def data(index):
        if index not in seen:
            seen[index] = b"".join((frame / "blobs" / part["blob"]).read_bytes() for part in copies[index]["subresources"])
        return seen[index]

    for event in manifest["events"]:
        if event.get("values", {}).get("vs") not in SPRITE_SHADERS:
            continue
        host = event["host"]
        draw = host["draw"]
        index_buffer, vertex_buffer = host["ia"]["ib"], host["ia"]["vb"][0]
        indices = np.frombuffer(data(index_buffer[0]), np.uint16)[index_buffer[2] // 2 + draw["first_index"] :][: draw["index_count"]].astype(int) + draw["vertex_offset"]
        raw = data(vertex_buffer[1])[vertex_buffer[3] :]
        vertices = np.frombuffer(raw[: len(raw) // 56 * 56], np.uint8).reshape(-1, 56)[indices.reshape(-1, 6)[:, 0]]
        halves = vertices[:, 16:56].copy().view(np.float16).astype(float)
        rows.append(np.concatenate([vertices[:, :16].copy().view(np.float32).astype(float), halves[:, [2]], np.abs(halves[:, [6, 8]])], 1))
    return np.concatenate(rows)


def cards(rec_scene, data, found):
    """The captures' numbers, the scene's vertices (a copy), each card's six vertices' places, the camera, the way to the sun."""
    block = found["block"][0]
    captures = np.frombuffer(data, CAPTURE, int(rec_scene.field(data, block, "rt_capture_count")[0]), block + rec_scene.off["rt_captures"][0]).copy()
    offset, size = found["vertices"]
    vertices = np.frombuffer(data, "<f4", (size - 32) // 4, offset + 32).reshape(-1, 4).copy()
    chosen = np.nonzero(((captures["flags"] & SUN_ONLY) != 0) & ((captures["flags"] & SCATTERED) == 0))[0]
    places = np.concatenate([np.arange(captures["first"][c], captures["first"][c] + captures["count"][c] // 6 * 6).reshape(-1, 6) for c in chosen])
    view = np.array(rec_scene.field(data, block, "rt_view_projection")).reshape(4, 4).astype(float)
    toward_sun = np.frombuffer(data, "<f4", 3, found["sun"][0] + 32).astype(float)
    return captures, chosen, vertices, places, np.linalg.solve(view[[0, 1, 3], :3], -view[[0, 1, 3], 3]), toward_sun


def as_captured(corners, men, toward_sun):
    """What today's capture gives for a card of an older one (n x 6 x 4, the camera's picture and width): the corners with four UVs, the same with
    the two words in B and D, each man's facing, deeper and mean half width, and how far the nearest drawn man stood."""
    middle = ((corners[:, 0, :3] + corners[:, 2, :3]) / 2).astype(float)
    nearest, off = np.empty(len(middle), int), np.empty(len(middle))
    for start in range(0, len(middle), 512):
        apart = np.hypot(middle[start : start + 512, None, 0] - men[None, :, 0], middle[start : start + 512, None, 2] - men[None, :, 2])
        nearest[start : start + 512] = apart.argmin(1)
        off[start : start + 512] = apart.min(1)
    drawn, facing, wide_drawn, wide_sun = men[nearest, 3:].T
    drawn = np.floor(drawn)
    turn = picture_of(facing, toward_sun[0], toward_sun[2])
    sunlit = np.floor(turn)
    # rt_capture_imposter.vs_4_0.hlsl's `deeper`.
    a, b = (w * np.where(p.astype(int) % 2 == 1, 0.5**0.5, 1.0) for w, p in ((wide_drawn, drawn), (wide_sun, sunlit)))
    with np.errstate(all="ignore"):
        deeper = np.where(side_of(drawn) != side_of(sunlit), (a - b) / (side_of(drawn) * b - side_of(sunlit) * a), 0.0)
    deeper = np.where(np.abs(deeper) < 0.3, deeper, 0.0).astype("<f2").astype(float)
    halves = np.frombuffer(corners[..., 3].astype("<f4").tobytes(), "<f2").reshape(-1, 6, 2).astype(float)
    cell = np.stack([halves[:, 2, 0] - halves[:, 0, 0], halves[:, 0, 1] - halves[:, 2, 1]], 1) / [0.98, 0.99]
    cell = 2.0 ** np.round(np.log2(np.maximum(cell, 1e-6)))  # the atlas' pictures are powers of 2
    low = halves[:, 0].copy()
    low[:, 0] += (drawn - sunlit) * cell[:, 0]
    row = np.where(low[:, 0] < -0.48 * cell[:, 0], 1, np.where(low[:, 0] > 1 - 0.48 * cell[:, 0], -1, 0))
    low += np.stack([row, -row * cell[:, 1]], 1)
    high = low + np.stack([0.98 * cell[:, 0], -0.99 * cell[:, 1]], 1)
    side = np.array([-toward_sun[2], 0.0, toward_sun[0]]) / np.hypot(toward_sun[0], toward_sun[2])
    made = corners.copy()
    for corner, right in enumerate((-1, -1, 1, -1, 1, 1)):
        made[:, corner, :3] = middle + right * wide_sun[:, None] * side
        made[:, corner, 1] = corners[:, corner, 1]
    pack = lambda u, v: np.stack([u, v], 1).astype("<f2").copy().view("<u4").ravel()
    a_uv, c_uv = pack(low[:, 0], low[:, 1]), pack(high[:, 0], high[:, 1])
    words = made.view("<u4")
    for corner, word in enumerate((a_uv, pack(low[:, 0], high[:, 1]), c_uv, a_uv, c_uv, pack(high[:, 0], low[:, 1]))):
        words[:, corner, 3] = word
    four = made.copy()
    words[:, 1, 3] = pack(cell[:, 0], cell[:, 1])
    words[:, 5, 3] = pack(deeper, 0 * deeper) | ((0x2000 | (turn * 1024).astype("<u4")) << 16)
    return four, made, facing, deeper, wide_sun / width_of(sunlit, deeper), off


if __name__ == "__main__":
    folder, out, *takes = sys.argv[1:]
    sys.argv = sys.argv[:1]
    sys.path.append(folder)
    with contextlib.redirect_stdout(io.StringIO()):
        import rec_scene
    for take in takes:
        name, path, frame = take.split("=", 2)
        with open(path, "rb") as file, mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as data:
            found = {name_: (offset, size) for _, name_, offset, size in rec_scene.chunks(data)}
            _, _, vertices, places, camera, toward_sun = cards(rec_scene, data, found)
            toward_sun = toward_sun.copy()
        corners = vertices[places]
        half = np.stack([np.linalg.norm(corners[:, 2, :3] - corners[:, 1, :3], axis=1), np.linalg.norm(corners[:, 1, :3] - corners[:, 0, :3], axis=1)], 1) / 2
        good = np.isfinite(corners[..., :3]).all((1, 2)) & (half > 0).all(1)
        corners = corners[good]
        _, _, facing, deeper, wide, off = as_captured(corners, looks(pathlib.Path(frame)), toward_sun)
        middle = (corners[:, 0, :3].astype(float) + corners[:, 2, :3]) / 2
        men = np.concatenate([middle, np.stack([wide, half[good, 1], facing, deeper], 1)], 1)
        np.concatenate([[len(men)], camera, toward_sun, men.ravel()]).astype("<f8").tofile(pathlib.Path(out) / f"{name}.bin")
        print(name, len(men), "men,", int((~good).sum()), f"left out; the drawn man stands {np.median(off):.3g} m off, {off.max():.3g} m at most")
