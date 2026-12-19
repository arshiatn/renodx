# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""NR11's arms (design D4 ao_noise, section 5.3): each arm of its table built as its own set of .cso files from this tree's
Attila AO shaders, and the list arms.tsv that the harness (tools\\tw\\rt_harness ao_mode.hpp) reads. Test builds only: no
add-on build ever sets AO_TEST_ARM.

  python -I -B arms.py --out <folder> [--fxc <fxc.exe>] [--list] [--only O,N] [--extra Nstar:new:AO_ARM_STEP_OFFSET=1,...]

--list writes arms.tsv alone, with "-" for every hash that no build has made yet. Without it every arm is compiled with the
add-on build's Release flags (CMakeLists.txt build_shader_target). --extra <name>:<form>:<defines>: one more arm, its other
columns as N's (NR11's N* and the shipping form with the clamp: set those by hand where they differ); form new = NVIDIA's,
shipped = the add-on's own files, no define."""
import argparse
import hashlib
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GAME = ROOT / "src" / "games" / "twattila"
FLAGS = ["-T", "ps_5_0", "/D", "__SHADER_TARGET_MAJOR=5", "/D", "__SHADER_TARGET_MINOR=0", "/DNDEBUG", "/Gec", "/nologo", "/O3",
         "/Qstrip_reflect", "-E", "main"]
RAW = GAME / "ao_bitmask.ps_5_0.hlsl"
DENOISE = GAME / "ao_denoise.ps_5_0.hlsl"
RESOLVE = GAME / "ao_resolve.ps_5_0.hlsl"
UPSAMPLE = GAME / "ao_upsample.ps_5_0.hlsl"
XEGTAO = Path(__file__).resolve().parent / "ao_xegtao.ps_5_0.hlsl"

COLUMNS = ["arm", "scales", "passes", "raw_cso", "denoise_cso", "resolve_cso", "upsample_cso", "raw_sha256", "denoise_sha256",
           "resolve_sha256", "upsample_sha256", "defines", "ssao_frame", "ssao_temporal", "ssao_denoise", "history_format",
           "history_size", "history_share", "clamp", "ao_upsample", "game_blur", "cycle", "note"]

# The passes, in order: <shader>:<inputs>><target>@<size>. ao = the AO's size, full = the game's. `A` is the AO as the light
# reads it (before the game's blur, where game_blur is 1). old / new: the last frame's and this frame's history.
NEW_PASSES = "raw:>raw@ao;denoise:t40=raw>denoised@ao;resolve:t40=denoised,t42=old>new@ao;upsample:t40=denoised,t42=old>A@full"
OLD_PASSES = "raw:>raw@ao;resolve:t40=raw,t42=old>new@ao;denoise:t40=new>denoised@ao;upsample:t40=denoised>A@full"
STILL_PASSES = "raw:>raw@ao;denoise:t40=raw>denoised@ao;upsample:t40=denoised>A@full"
STRAIGHT_PASSES = "raw:>A@full"

TILE = "1+f%24"  # the turn, 0-23, + 1 (bitmask_ssao.hlsli AmbientNoise)
STILL = "0"
WHITE = "-(1+f%1048576)"
HILBERT = "f%64"


def arm(name, note, scales="4/3", passes=NEW_PASSES, defines=(), frame=TILE, temporal=1, denoise=1, history=("R16G16F", "ao", "0.9"),
        clamp="none", ao_upsample=0, blur=0, cycle=6, denoise_source=DENOISE):
    used = {step.split(":")[0] for step in passes.split(";")}
    return {
        "arm": name, "scales": scales, "passes": passes, "defines": tuple(defines), "ssao_frame": frame, "ssao_temporal": temporal,
        "ssao_denoise": denoise, "history_format": history[0], "history_size": history[1], "history_share": history[2], "clamp": clamp,
        "ao_upsample": ao_upsample, "game_blur": blur, "cycle": cycle, "note": note,
        "sources": {"raw": RAW, "denoise": denoise_source if "denoise" in used else None,
                    "resolve": RESOLVE if "resolve" in used else None, "upsample": UPSAMPLE if "upsample" in used else None},
    }


NEW = ("AO_TEST_ARM=1",)
TODAY = ("AO_TEST_NOISE_OFFSET=1",)  # today's shaders; the define only adds the replicate's offset (b9) to the noise's pixel
NONE = ("-", "none", "-")
TODAY_HISTORY = ("R16G16B16A16F", "ao", "n/(n+1) up to 0.95")

ARMS = [
    arm("N", "official: NVIDIA RTXPT / GTAO, with OURS-1 and OURS-10", scales="1,4/3,2", defines=NEW),
    arm("N-J", "N + SSRT3's step offset in space", defines=NEW + ("AO_ARM_STEP_OFFSET=1",)),
    arm("N-S", "N + the GTAO slides' step offset in space and time", defines=NEW + ("AO_ARM_STEP_OFFSET=2",), cycle=24),
    arm("N-F", "OURS-11: the history at full size (resolve drawn at full size; upsample loads the pixel's own)", scales="4/3,2",
        defines=NEW + ("AO_ARM_HISTORY_FULL=1",), history=("R16G16F", "full", "0.9"),
        passes="raw:>raw@ao;denoise:t40=raw>denoised@ao;resolve:t40=denoised,t42=old>new@full;upsample:t40=new>A@full"),
    arm("N-U", "OURS-5: today's place (texel x scale), the resolve at the AO's size, then AoUpsample", scales="4/3,2",
        defines=NEW + ("AO_ARM_TODAYS_PLACE=1",), ao_upsample=1,
        passes="raw:>raw@ao;denoise:t40=raw>denoised@ao;resolve:t40=denoised,t42=old>new@ao;upsample:t40=new>A@full"),
    arm("N-C", "OURS-2: N + the clamp where no own motion, its window from the filtered AO", defines=NEW + ("AO_ARM_CLAMP=1",),
        clamp="filtered"),
    arm("N-CU", "OURS-2: N + the clamp, its window from the unfiltered AO (t46 = raw)", defines=NEW + ("AO_ARM_CLAMP=2",), clamp="unfiltered",
        passes="raw:>raw@ao;denoise:t40=raw>denoised@ao;resolve:t40=denoised,t42=old,t46=raw>new@ao;"
               "upsample:t40=denoised,t42=old,t46=raw>A@full"),
    arm("N-M", "OURS-4: N with the mean of the four 4x4 windows around the pixel", scales="4/3,2", defines=NEW + ("AO_ARM_CENTRED=1",)),
    arm("N-0", "Temporal Smoothing off: still tile, no history", defines=NEW, passes=STILL_PASSES, frame=STILL, temporal=0, history=NONE,
        cycle=1),
    arm("N-L", "info: N with the steps at t instead of t x t", defines=NEW + ("AO_ARM_LINEAR_STEPS=1",)),
    arm("X", "Intel XeGTAO without TAA: still Hilbert noise, its 3x3 denoise, 1 pass (N's place and upsample)",
        defines=NEW + ("AO_ARM_HILBERT=1",), passes=STILL_PASSES, frame=STILL, temporal=0, history=NONE, cycle=1, denoise_source=XEGTAO),
    arm("O", "what ships today", scales="4/3,2", defines=TODAY, passes=OLD_PASSES, frame=HILBERT, history=TODAY_HISTORY, clamp="today's",
        ao_upsample=1, blur=1, cycle=64),
    arm("O-b", "O without the game's blur", defines=TODAY, passes=OLD_PASSES, frame=HILBERT, history=TODAY_HISTORY, clamp="today's",
        ao_upsample=1, cycle=64),
    arm("N+b", "N with the game's blur", defines=NEW, blur=1),
    arm("W", "RR, official (RR guide 3.5): white noise, raw", scales="1", defines=NEW, passes=STRAIGHT_PASSES, frame=WHITE, history=NONE,
        cycle=1048576),
    arm("W-H", "RR, R-2310's noise: Hilbert x 64, raw", scales="1", defines=TODAY, passes=STRAIGHT_PASSES, frame=HILBERT, temporal=0,
        denoise=0, history=NONE, cycle=64),
    arm("W+b", "W with the game's blur", scales="1", defines=NEW, passes=STRAIGHT_PASSES, frame=WHITE, history=NONE, blur=1, cycle=1048576),
    arm("W-U", "RR below Full as R-2310 left it (today's place, raw, AoUpsample), with white noise",
        defines=NEW + ("AO_ARM_TODAYS_PLACE=1", "AO_ARM_WHITE_DISTANCE=1"), passes="raw:>raw@ao;upsample:t40=raw>A@full", frame=WHITE,
        temporal=0, denoise=0, history=NONE, ao_upsample=1, cycle=1048576),
    arm("K1", "control: N with a 9x9 box without a distance test", defines=NEW + ("AO_ARM_BOX=1",)),
    arm("K2", "control: N with 0.99 history", defines=NEW + ("AO_HISTORY_SHARE=0.99f",), history=("R16G16F", "ao", "0.99")),
]

HEADER = """\
# NR11's arms: one row an arm, tab-separated, the column names in the first line without '#'. Written by test\\tw_ao_denoise\\arms.py.
# Files: <this folder>\\<arm>\\<x>_cso. '-': the arm has no such pass. A hash '-' beside a file name: not built yet.
# scales: the game's size over the AO's (ssao_scale) the arm runs at in NR11's cells (1 Full, 4/3 3/4, 2 Half).
# passes, in order: <shader>:<inputs>><target>@<size>. ao: width = ceil(full / scale); full: the game's size. old / new: the last frame's
#   and this frame's history. A: the AO as the light reads it (the game's blur after it where game_blur is 1). A target other than A holds
#   (AO, distance): R16G16F, the histories in history_format. First frame: the histories cleared to 0, ao_history 0.
# Every pass: a draw over the target with SV_Position, b0 = the game's camera_VS_PS, b1 = ssao_resolve_PS, t0 / s0 = the depth (point),
#   b13 = shader_injection (shared.h) with ssao_frame, ssao_temporal, ssao_denoise and ssao_scale as the row says, ssao_edge_fix 0.
# ssao_frame: f = the frame counter + the replicate's frame offset. cycle: after how many frames the noise repeats.
# raw also: t41 = depth_levels (as the add-on binds it), b9 = uint2, the replicate's noise pixel offset (bitmask_ssao.hlsli
#   ao_test_replicate; unbound: 0). The vertex position is never moved for it.
# Every arm with AO_TEST_ARM=1: b11 = bitmask_ssao.hlsli ao_history_motion in EVERY pass (the view's size is read by all of them):
#   c0-c3 this frame's and c4-c7 the last frame's view-projection without the jitter (registers as camera_VS_PS c9-c12),
#   c8.xyz the last camera's position, c8.w uint ao_history (0 no history, 1 these cameras, 2 b0's c9-c12 and b10 as kept),
#   c9.xy uint2 the view in full-size pixels, c9.zw uint2 the view in AO texels, c10.x uint: 1 object motion runs (known).
#   resolve and upsample: t43 object motion drawn again (R32G32_UINT), t44 / t45 the in-draw motion and its depth (unbound: nothing moved).
# O, O-b (today's shaders): resolve reads b10 = the last frame's b0 (camera_VS_PS) and t42; no b11, no t43-t45.
# scales 1 with passes raw:>A@full: the shader returns the AO alone (one channel).
"""


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else "-"


def build(out, fxc, arms, jobs):
    compiled = {}
    wanted = []
    warnings = {}
    for row in arms:
        folder = out / row["arm"]
        folder.mkdir(parents=True, exist_ok=True)
        for source in row["sources"].values():
            if source:
                wanted.append((source, row["defines"], folder / (source.name.split(".")[0] + ".cso")))

    def compile_one(key):
        source, defines = key
        target = next(target for s, d, target in wanted if (s, d) == key)
        command = [str(fxc), str(source), *FLAGS, *[part for define in defines for part in ("/D", define)], "-Fo", str(target)]
        result = subprocess.run(command, capture_output=True, text=True)
        return key, target, result

    keys = list(dict.fromkeys((source, defines) for source, defines, _ in wanted))
    with ThreadPoolExecutor(jobs) as pool:
        for key, target, result in pool.map(compile_one, keys):
            if result.returncode != 0 or not target.is_file():
                print(f"FAIL {key[0].name} {key[1]}: {(result.stderr or result.stdout).strip()}")
                return False
            for line in {line for line in (result.stdout + result.stderr).splitlines() if "warning" in line}:
                warnings.setdefault(line, []).append(" ".join((key[0].name.split(".")[0], *key[1])))
            compiled[key] = target.read_bytes()
    for source, defines, target in wanted:
        target.write_bytes(compiled[(source, defines)])
    for line, shaders in warnings.items():
        print(f"  {len(shaders)} of {len(keys)} shaders ({', '.join(shaders[:3])}): {line}")
    print(f"built {len(keys)} different shaders into {len(arms)} arms")
    return True


def write_list(out, arms):
    lines = ["\t".join(COLUMNS)]
    for row in arms:
        cells = dict(row)
        for kind, source in row["sources"].items():
            name = source.name.split(".")[0] + ".cso" if source else "-"
            cells[f"{kind}_cso"] = name
            cells[f"{kind}_sha256"] = sha(out / row["arm"] / name) if source else "-"
        cells["defines"] = " ".join(row["defines"])
        lines.append("\t".join(str(cells[column]) for column in COLUMNS))
    (out / "arms.tsv").write_text(HEADER + "\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"{out / 'arms.tsv'}: {len(arms)} arms")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--fxc", type=Path, default=Path(r"D:\Dev\renodx\bin\fxc.exe"))
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--only", default="")
    parser.add_argument("--extra", action="append", default=[])
    parser.add_argument("--jobs", type=int, default=6)
    arguments = parser.parse_args()
    arms = list(ARMS)
    for extra in arguments.extra:
        name, form, defines = extra.split(":", 2)
        arms.append(arm(name, "added by --extra: passes, history and clamp are N's, check them",
                        defines={"new": NEW, "shipped": ()}[form] + tuple(filter(None, defines.split(",")))))
    arguments.out.mkdir(parents=True, exist_ok=True)
    only = set(filter(None, arguments.only.split(",")))
    if only - {row["arm"] for row in arms}:
        print(f"no arm {only - {row['arm'] for row in arms}}")
        return 1
    if not arguments.list and not build(arguments.out, arguments.fxc, [row for row in arms if not only or row["arm"] in only],
                                        arguments.jobs):
        return 1
    write_list(arguments.out, arms)
    return 0


if __name__ == "__main__":
    sys.exit(main())
