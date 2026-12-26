"""tw_reflect_form_toggle's reader (run.ps1): the reflections request's REBLUR outputs at the held frame of the plays T and
U of the helper (test) and of its CONTROL_REFLECT_FORM_NO_RESET build (control): mean |T - U| over mean T and mean U over
mean T of the light's luminance (reflection), the pixels whose occlusion (specular) is not 1, and the denoisers the plays'
logs name. PASS: the test's light within 1e-3; the control's U / T at least 10 % away from 1 (its history kept across the
toggle): the light's restart (rt_d3d12.hpp `form_reset`). In every play the reflections' REBLUR made, the occlusion 1 at
every pixel and no REBLUR made for it: with the cube no pixel sends an occlusion ray (rt_d3d12.hpp `occlusion_asked`). A
helper from before that rule makes one (263 MB at 4K) and must fail.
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
    a, b = t["reflection"], u["reflection"]
    ok = np.isfinite(a) & np.isfinite(b)
    apart = np.abs(a - b)[ok].mean() / a[ok].mean()
    ratio = b[ok].mean() / a[ok].mean()
    holds = apart <= 1e-3 if arm == "test" else abs(ratio - 1.0) >= 0.1
    failed = failed or not holds
    print(f"{'PASS' if holds else 'FAIL'} {arm}{' CONTROL CONTROL_REFLECT_FORM_NO_RESET' if arm == 'control' else ''} ({name_t}): "
          f"reflection mean |T - U| / mean T {apart:.5f}, U / T {ratio:.5f}")
    not_open = int((t["specular"] != 1).sum() + (u["specular"] != 1).sum())
    logs = [(root / f"{arm}_{play}.txt").read_text(errors="replace") + (root / f"{arm}_{play}.err.txt").read_text(errors="replace") for play in "TU"]
    light_made = sum("NRD REBLUR (reflections):" in log for log in logs)
    occlusion_made = sum("NRD REBLUR (specular occlusion)" in log for log in logs)
    holds = not_open == 0 and light_made == 2 and occlusion_made == 0
    failed = failed or not holds
    print(f"{'PASS' if holds else 'FAIL'} {arm}: the occlusion is not 1 at {not_open} pixels of T and U; of 2 plays {light_made} made the "
          f"reflections' REBLUR, {occlusion_made} one for the occlusion")
sys.exit(1 if failed else 0)
