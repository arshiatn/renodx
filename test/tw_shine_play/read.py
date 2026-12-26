"""tw_shine_play's judge (run.ps1). Bars fixed before any data (12-26):
1. shared: the log says "ReSTIR PT at frame N: on: ... lobes=1" and "ReSTIR PT's water at frame N: rt_pt_water", D3D12's debug layer was on and
   found no error.
2. no_cube, no_bit: ReSTIR PT is on, and nowhere in the log stands lobes=1 or rt_pt_water: the shine needs the cube's size and count and
   both bits, and nothing else tells that one is missing.
3. The shine come in while playing: the last frame's bounced light and its shine are those of the play with a camera cut told in that frame,
   within 1e-3 (mean difference over mean): NVIDIA's reservoirs hold no path of the other kind. The shine is there: at least 100,000 pixels.
4. The shine gone while playing: the bounced light the same.
CONTROL the history kept over the change: 3 and 4 missed by ten times their bar or more.
python -I -B read.py <the plays' folder>   |   read.py --cube <file>: the planted sky (RENODX_TW_PLAY_ENVIRONMENT), six faces of 64 x 64: brighter above
than below, so that what a surface mirrors is not what lights it"""
import pathlib
import re
import struct
import sys

import numpy as np

LUMA = np.array([0.2126, 0.7152, 0.0722])

if sys.argv[1] == "--cube":
    faces = np.ones((6, 64, 64, 4), np.float16)
    for face, light in enumerate((0.5, 0.5, 2.0, 0.125, 0.5, 0.5)):
        faces[face, :, :, :3] = light
    pathlib.Path(sys.argv[2]).write_bytes(faces.tobytes())
    sys.exit(0)
root = pathlib.Path(sys.argv[1])
failed = False


def say(holds, text):
    global failed
    failed = failed or not holds
    print("PASS" if holds else "FAIL", text)


def log(name):
    return (root / name / "renodx-tw-play.log").read_text(encoding="utf-8", errors="replace")


def light(name, request, wanted):
    """The last dump's picture `wanted` of a request: luminance a pixel."""
    data = sorted((root / name).glob(f"output_*_{request}.bin"), key=lambda path: int(path.name.split("_")[1]))[-1].read_bytes()
    at = 96
    while True:
        kind, name_bytes, size = struct.unpack_from("<IIQ", data, at)
        at += 16
        if kind == 0:
            raise SystemExit(f"FAIL {name}: no {wanted} in the dump")
        chunk = data[at:at + name_bytes].decode()
        at += name_bytes
        if kind in (3, 9) and chunk == wanted:
            start = at + (4 if kind == 9 else 0)
            fmt, width, _height, _slices, row_bytes, _first, rows, _mips = struct.unpack_from("<8I", data, start)
            if fmt != 10:
                raise SystemExit(f"FAIL {name}: the format of {wanted} is {fmt}")
            texels = np.frombuffer(data, np.float16, rows * row_bytes // 2, start + 32).reshape(rows, -1)[:, :width * 4].reshape(rows, width, 4)
            return texels[..., :3].astype(np.float64) @ LUMA
        at += size


ON = re.compile(r"ReSTIR PT at frame \d+: on: ")
text = log("shared")
errors = [line for line in text.splitlines() if "D3D12: ERROR" in line or "D3D12: CORRUPTION" in line]
say(bool(re.search(r"ReSTIR PT at frame \d+: on: [^\n]* lobes=1", text)), "shared: the shine is in the paths (lobes=1)")
say(bool(re.search(r"ReSTIR PT's water at frame \d+: rt_pt_water", text)), "shared: the water's own kernel runs")
say("D3D12 debug layer on" in text and not errors, f"shared: the debug layer's errors {len(errors)}{': ' + errors[0][:300] if errors else ''}")
for name, missing in (("no_cube", "the cube's size and count"), ("no_bit", "RT_REFLECTION_LOBE_GUIDE")):
    text = log(name)
    say(bool(ON.search(text)) and "lobes=1" not in text and "rt_pt_water" not in text, f"{name}: without {missing} ReSTIR PT runs and brings no shine")


def apart(change, arm, pictures):
    worst = 0.0
    for request, wanted in pictures:
        cut, other = light(f"{change}_cut", request, wanted), light(f"{change}_{arm}", request, wanted)
        worst = max(worst, np.abs(other - cut).mean() / max(cut.mean(), 1e-9))
    return worst


BOUNCE, SHINE = ("1_bounce", "bounce"), ("2_reflections", "reflection")
shine = light("on_cut", *SHINE)
say(int((shine > 0.0).sum()) >= 100000, f"the shine come in: {int((shine > 0.0).sum())} pixels, their mean {shine.mean():.5f}, the bounced light's {light('on_cut', *BOUNCE).mean():.5f}")
for change, pictures, words in (("on", (BOUNCE, SHINE), "come in"), ("off", (BOUNCE,), "gone")):
    moved, kept = apart(change, "moved", pictures), apart(change, "kept", pictures)
    say(moved <= 1e-3, f"the shine {words} while playing: {moved:.6f} off a cut's")
    say(kept >= 1e-2, f"CONTROL the history kept: {kept:.6f}")
print("FAILED" if failed else "ALL PASS")
sys.exit(1 if failed else 0)
