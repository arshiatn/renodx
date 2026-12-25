"""tw_reflect_material_play's judge (run.ps1): the reflections' last held frame of each play. Bars fixed before any data (12-25);
2b and what 3 asks were written after the first plays (07:36), before those under the sky of 21 / 16; no number of 1, 2, 4 moved:
1. Every route marks the same pixels 2 (99 %, at least 100,000).
2. What the material changes in the mean light over them, (route with / route without) / (raw with / raw without), is 1 within 2 % for
   NRD, the built-in filter and AMD's stand-in, at both F0 values: the denoiser's own gain on this scene (printed) is in both plays of
   a route. The raw light at F0 0.5 is over 3 times that at 0.04. The sky is 21 / 16, not 1: NRD keeps its light in half floats, which D3D
   cuts off toward zero (D3D11.3 functional spec 3.2.2), about 21 steps over its 20 frames of history, 1 to 2 % of a light by where it lies
   between two powers of two. A light of exactly a power of two alone loses nothing, so under a sky of 1 the play without the material kept all of its
   light and the one with it did not (0.9795 at F0 0.04). Under any sky that is no power of two all three lose their share: expected at 21 / 16,
   from the first plays pixel by pixel, 0.993 (0.986 to 0.999) at F0 0.04 and 1.009 (1.001 to 1.016) at 0.5.
2b. NRD as a passthrough (our front, our finish and NRD's host code without its filter), pixel by pixel: in each of its three plays 95 % of
   the pixels or more are the raw light's within 1 %, and the means within 0.5 % (bar 2's ratio). A mean alone does not see a finish whose
   normal is 2 degrees off any way (0.8 %), the pixels do (two of three off by over 1 %).
3. AMD's picture is the one shown: the stand-in gives its input back. Asked where the two can be told apart, the pixels (20,000 or more)
   whose raw light is over 10 % from NRD's, which a mirror under this even sky is not: half of them or more are the raw light's within 2 %.
4. The row moved while playing (NRD, F0 1): five frames after the material came on, the light is a play's whose denoiser began there,
   within 1e-3 (mean difference over mean; tw_reflect_form_toggle).
5. No error of D3D12's debug layer, which was on, in the plays at F0 0.04.
6. AMD's stand-in, which checks every call against AMD's header and guide (mock_end.txt), was called and found no fault in its three plays.
CONTROL: a finish without the F0 (behind the passthrough) misses 2b by the mean (2 %) and by the pixels;
without the restart of the history bar 4 is missed by 10 % or more.
python -I -B read.py <the plays' folder>   |   read.py --cube <file>: a sky of 21 / 16 in every direction (RENODX_TW_PLAY_ENVIRONMENT)"""
import pathlib
import struct
import sys

import numpy as np

LUMA = np.array([0.2126, 0.7152, 0.0722])

if sys.argv[1] == "--cube":
    # Exact in half floats and in R11G11B10F's five bits.
    pathlib.Path(sys.argv[2]).write_bytes(np.tile(np.array([1.3125, 1.3125, 1.3125, 1.0], np.float16), 64 * 64 * 6).tobytes())
    sys.exit(0)
root = pathlib.Path(sys.argv[1])
failed = False


def say(holds, text):
    global failed
    failed = failed or not holds
    print("PASS" if holds else "FAIL", text)


def light(name):
    """The last reflections dump's light: luminance and mark a pixel."""
    data = sorted((root / name).glob("output_*_2_reflections.bin"), key=lambda path: int(path.name.split("_")[1]))[-1].read_bytes()
    at = 96
    while True:
        kind, name_bytes, size = struct.unpack_from("<IIQ", data, at)
        at += 16
        if kind == 0:
            raise SystemExit(f"FAIL {name}: no reflection in the dump")
        chunk = data[at:at + name_bytes].decode()
        at += name_bytes
        if kind in (3, 9) and chunk == "reflection":
            start = at + (4 if kind == 9 else 0)
            fmt, width, _height, _slices, row_bytes, _first, rows, _mips = struct.unpack_from("<8I", data, start)
            if fmt != 10:
                raise SystemExit(f"FAIL {name}: the reflection's format is {fmt}")
            texels = np.frombuffer(data, np.float16, rows * row_bytes // 2, start + 32).reshape(rows, -1)[:, :width * 4].reshape(rows, width, 4)
            return texels[..., :3].astype(np.float64) @ LUMA, texels[..., 3].astype(np.float64)
        at += size


ROUTES = ("raw", "nrd", "pass", "filter", "amd")
F0 = ("59", "186")
on = {(route, f0): light(f"{route}_{f0}") for route in ROUTES for f0 in F0}
off = {route: light(f"{route}_off") for route in ROUTES}
marked = {key: value[1] == 2.0 for key, value in on.items()}
pixels = np.logical_and.reduce(list(marked.values())) & np.logical_and.reduce([value[1] > 0.5 for value in off.values()])
most = max(int(mask.sum()) for mask in marked.values())
say(pixels.sum() >= 100000 and pixels.sum() >= 0.99 * most, f"the mark 2: {int(pixels.sum())} pixels in every play, at most {most} in one")
if not pixels.any():
    sys.exit(1)
mean = {key: value[0][pixels].mean() for key, value in {**on, **{(route, "off"): value for route, value in off.items()}}.items()}
say(mean["raw", "186"] > 3.0 * mean["raw", "59"], f"the raw light: {mean['raw', '59']:.5f} at F0 0.04, {mean['raw', '186']:.5f} at 0.5, {mean['raw', 'off']:.5f} without the material")


def changed(value, route, f0):
    return (value / mean[route, "off"]) / (mean["raw", f0] / mean["raw", "off"])


def like_raw(picture, f0, share):
    raw = (off["raw"] if f0 == "off" else on["raw", f0])[0][pixels]
    return (np.abs(picture[pixels] - raw) <= share * raw).mean()


for route in ROUTES[1:]:
    for f0 in F0:
        ratio = changed(mean[route, f0], route, f0)
        text = (f"{route}, F0's byte {f0}: the material changes the light by {ratio:.4f} of what it changes raw "
                f"(the light itself {mean[route, f0] / mean['raw', f0]:.4f} of raw, without the material {mean[route, 'off'] / mean['raw', 'off']:.4f})")
        say(abs(ratio - 1.0) <= (0.005 if route == "pass" else 0.02), text)
for f0 in (*F0, "off"):
    same = like_raw((off["pass"] if f0 == "off" else on["pass", f0])[0], f0, 0.01)
    say(same >= 0.95, f"pass, F0's byte {f0}: {same:.4f} of the pixels are the raw light's within 1 %")
raw, nrd, amd = (on[route, "59"][0][pixels] for route in ("raw", "nrd", "amd"))
apart = np.abs(nrd - raw) > 0.1 * raw
shown = (np.abs(amd - raw) <= 0.02 * raw)[apart].mean() if apart.any() else 0.0
say(apart.sum() >= 20000 and shown >= 0.5, f"AMD's stand-in shown: {shown:.3f} of the {int(apart.sum())} pixels where NRD's light is not the raw one ({apart.mean():.3f} of all)")
no_f0 = light("control_finish")[0]
ratio, same = changed(no_f0[pixels].mean(), "pass", "59"), like_raw(no_f0, "59", 0.01)
say(abs(ratio - 1.0) > 0.02 and same < 0.95, f"CONTROL the finish without the F0: {ratio:.4f}, {same:.4f} of the pixels the raw light's")

fresh, moved, kept = (light(name)[0] for name in ("toggle_fresh", "toggle_moved", "control_reset"))
shines = light("toggle_fresh")[1] == 2.0
apart, control = (np.abs(picture - fresh)[shines].mean() / fresh[shines].mean() for picture in (moved, kept))
say(apart <= 1e-3, f"the row moved while playing: {apart:.5f} off a fresh start over {int(shines.sum())} pixels")
say(control >= 0.1, f"CONTROL the history kept: {control:.5f}")

for route in ROUTES:
    log = (root / f"{route}_59" / "renodx-tw-play.log").read_text(encoding="utf-8", errors="replace")
    errors = [line for line in log.splitlines() if "D3D12: ERROR" in line or "D3D12: CORRUPTION" in line]
    say("D3D12 debug layer on" in log and not errors, f"{route}: the debug layer's errors {len(errors)}{': ' + errors[0][:300] if errors else ''}")
for f0 in (*F0, "off"):
    told = (root / f"amd_{f0}" / "mock_end.txt").read_text(encoding="utf-8", errors="replace").strip()
    say("fault x" not in told and " dispatches " in told and " dispatches 0 " not in told, f"amd_{f0}: the stand-in: {told[:300]}")
print("FAILED" if failed else "ALL PASS")
sys.exit(1 if failed else 0)
