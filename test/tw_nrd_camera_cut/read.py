"""read.py <the plays' folder>: tw_nrd_camera_cut's judge (run.ps1 has the plays n, c, cc, d of the helper and of its planted fault).
The Light Bounce (REBLUR): the light of the frames before that is still in the last one, L(x) = mean |x - d| of the luminance.
Bars, set before the first run:
  B0  L(n) is at least 0.5 % of d's light: without a cut the torches of before are there to be seen
  B1  L(c) and L(cc) are at most 1 % of L(n)
  B2  the occlusion (REBLUR) and the sun's visibility (SIGMA) of c are not n's: the cut restarts them
  B3  and they are cc's to the byte: nothing of what came before the cut is in them
  the planted fault (a cut the denoisers are not told of), the same bars the other way: L(c) at least half of L(n), and
  the occlusion and the visibility of c are n's to the byte.
Printed, not judged: the reflections, whose other histories a cut keeps, as RTX Remix does."""
import pathlib
import struct
import sys

import numpy as np

CROP, TEXTURE = 9, 3  # rt_recording.h CHUNK_TEXTURE_CROP, CHUNK_TEXTURE
LUMA = np.array([0.2126, 0.7152, 0.0722])


def outputs(folder):
    """The held frame's chunks: {(request, name): [bytes of each kind, the picture first]}."""
    found = {}
    for path in folder.glob("output_*.bin"):
        request = path.stem.split("_")[-1]
        data = path.read_bytes()
        at = 96
        while True:
            kind, name_bytes, size = struct.unpack_from("<IIQ", data, at)
            at += 16
            if kind == 0:
                break
            name = data[at:at + name_bytes].decode()
            at += name_bytes
            found.setdefault((request, name), {})[kind] = data[at:at + size]
            at += size
    return found


def light(play):
    """The Light Bounce's luminance."""
    chunks = play["bounce", "bounce"]
    kind = CROP if CROP in chunks else TEXTURE
    data = chunks[kind][4 if kind == CROP else 0:]
    fmt, width, _height, _slices, row_bytes, _first, rows, _mips = struct.unpack_from("<8I", data)
    dtype = {10: np.float16, 2: np.float32}[fmt]
    width = min(width, row_bytes // (4 * np.dtype(dtype).itemsize))  # a crop has its own columns alone
    texels = np.frombuffer(data, dtype, rows * row_bytes // np.dtype(dtype).itemsize, 32).reshape(rows, -1)[:, :width * 4]
    return texels.reshape(rows, width, 4)[..., :3].astype(np.float64) @ LUMA


def same(a, b, request, name):
    """The two plays' chunk to the byte (its hash)."""
    return a[request, name] == b[request, name]


root = pathlib.Path(sys.argv[1])
failed = 0


def judge(holds, text):
    global failed
    failed += not holds
    print(f"{'PASS' if holds else 'FAIL'} {text}")


for build in ("test", "control"):
    plays = {name: outputs(root / f"{build}_{name}") for name in (("n", "c", "cc", "d") if build == "test" else ("n", "c", "d"))}
    dark = light(plays["d"])
    left = {name: np.nanmean(np.abs(light(play) - dark)) for name, play in plays.items() if name != "d"}
    judge(all(np.array_equal(np.isfinite(light(play)), np.isfinite(dark)) for play in plays.values()), f"{build} B0: every play has its light at the same pixels")
    seen = left["n"] / np.nanmean(dark)
    judge(seen >= 0.005, f"{build} B0: without a cut {seen:.4%} of the light is the torches' of the frames before")
    if build == "test":
        for name in ("c", "cc"):
            judge(left[name] <= 0.01 * left["n"], f"test B1 {name}: {left[name] / left['n']:.4%} of it is left over the cut")
    else:
        judge(left["c"] >= 0.5 * left["n"], f"control B1 c: the planted fault leaves {left['c'] / left['n']:.4%} of it")
    for name, denoiser in (("ambient", "REBLUR's occlusion"), ("visibility", "SIGMA's sun")):
        restarted = not same(plays["c"], plays["n"], "trace", name)
        judge(restarted == (build == "test"), f"{build} B2 {denoiser}: with the cut {'another' if restarted else 'the same'} picture")
        if build == "test":
            judge(same(plays["c"], plays["cc"], "trace", name), f"test B3 {denoiser}: two histories before the cut, one picture after it")
    for name in ("reflection", "specular", "hit_distance"):
        if ("reflections", name) in plays["c"]:
            like = [other for other in plays if other != "c" and same(plays["c"], plays[other], "reflections", name)]
            print(f"     {build} {name}: c is {' and '.join(like) or 'no other play'}'s")
print(f"{'FAIL' if failed else 'PASS'}: {failed} bars missed")
sys.exit(1 if failed else 0)
