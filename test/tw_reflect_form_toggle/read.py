"""tw_reflect_form_toggle's reader (run.ps1): the reflections request's REBLUR outputs at the held frame of the plays T and
U of the helper (test) and of its CONTROL_REFLECT_FORM_NO_RESET build (control): mean |T - U| over mean T and mean U over
mean T of the light's luminance (reflection) and of the occlusion (specular), and the occlusion's share of pixels below
0.99. PASS: the test's T and U within 1e-3 in both, its occlusion below 0.99 at 0.5 % of the pixels or more (not the
uniform 1 of a take whose every pixel is traced: night1s0's roughness guide tops out at 0.32, sea1_low's reaches 1); the
control's light U / T at least 10 % away from 1 (its history kept across the toggle). What it proves is the light's
restart (rt_d3d12.hpp `form_reset`). The occlusion's REBLUR runs only with the cube (rt_d3d12.hpp `occlusion_asked`), so
it skipped the frames without it, and the helper's NRD wrapper restarts any REBLUR that skipped a frame (nrd_d3d12.hpp
`continued` needs frame == last + 1, else RESTART, :224 and :262-263; NRD itself has no such rule, it leaves the mode to
the caller [NV: NRD Include/NRDSettings.h:188-194, Source/InstanceImpl.cpp:254-259]): in the test and the
control alike, so the control's occlusion is printed, not judged (sea1_low: |T - U| 0.044 % in both, 12-20; that rest is
probably REBLUR's own frameIndex, nrd_d3d12.hpp:261, not proven). A check that the occlusion's history itself is
restarted by `form_reset` (|T - U| -> 0 with a history kept across a gap) waits for W5: d7h result.md's later rows.
python -I -B read.py <the plays' folder>"""
import pathlib
import struct
import sys

import numpy as np

LUMA = np.array([0.2126, 0.7152, 0.0722])


def pictures(folder):
    """The last reflections dump's reflection (luminance) and specular (the occlusion) of a play's folder."""
    path = sorted(folder.glob("output_*_2_reflections.bin"))[-1]
    data = path.read_bytes()
    at, out = 96, {}
    while True:
        kind, name_bytes, size = struct.unpack_from("<IIQ", data, at)
        at += 16
        if kind == 0:
            return path.name, out
        name = data[at:at + name_bytes].decode()
        at += name_bytes
        if kind in (3, 9) and name in ("reflection", "specular"):
            start = at + (4 if kind == 9 else 0)
            fmt, width, _height, _slices, row_bytes, _first, rows, _mips = struct.unpack_from("<8I", data, start)
            dtype, channels = {10: (np.float16, 4), 54: (np.float16, 1), 61: (np.uint8, 1)}[fmt]
            texels = np.frombuffer(data, dtype, rows * row_bytes // np.dtype(dtype).itemsize, start + 32).reshape(rows, -1)
            texels = texels[:, :width * channels].reshape(rows, width, channels).astype(np.float64)
            out[name] = (texels[..., :3] @ LUMA) if channels == 4 else (texels[..., 0] / (255 if fmt == 61 else 1))
        at += size


root = pathlib.Path(sys.argv[1])
failed = False
for arm in ("test", "control"):
    name_t, t = pictures(root / f"{arm}_T")
    name_u, u = pictures(root / f"{arm}_U")
    if name_t != name_u:
        print(f"FAIL {arm}: the held frames differ ({name_t}, {name_u})")
        failed = True
        continue
    apart, ratio = {}, {}
    for name in ("reflection", "specular"):
        a, b = t[name], u[name]
        ok = np.isfinite(a) & np.isfinite(b)
        apart[name] = np.abs(a - b)[ok].mean() / a[ok].mean()
        ratio[name] = b[ok].mean() / a[ok].mean()
    below = (t["specular"] < 0.99).mean()
    if arm == "test":
        holds = apart["reflection"] <= 1e-3 and apart["specular"] <= 1e-3 and below >= 0.005
    else:
        holds = abs(ratio["reflection"] - 1.0) >= 0.1
    failed = failed or not holds
    print(f"{'PASS' if holds else 'FAIL'} {arm}{' CONTROL CONTROL_REFLECT_FORM_NO_RESET' if arm == 'control' else ''} ({name_t}): "
          f"reflection mean |T - U| / mean T {apart['reflection']:.5f}, U / T {ratio['reflection']:.5f}; specular mean |T - U| / mean T "
          f"{apart['specular']:.5f}, U / T {ratio['specular']:.5f}; specular below 0.99 at {below:.4f} of the pixels")
sys.exit(1 if failed else 0)
