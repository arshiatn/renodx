# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""NR11's arms (design D4 ao_noise, section 5.3): each arm of its table built as its own set of .cso files from the Attila AO
shaders of ARMS_COMMIT, the last commit whose sources carry them (AO_TEST_ARM; the shipped files keep the winners alone,
ruling_nr11.md: N* and, under Ray Reconstruction at Full, W), and the list arms.tsv that the harness (tools\\tw\\rt_harness
ao_mode.hpp) reads. The row "shipped" is this tree's own files.

  python -I -B arms.py --out <folder> --tree <folder> [--fxc <fxc.exe>] [--list] [--only O,N] [--controls]
      [--extra Nstar:new:AO_ARM_STEP_OFFSET=1,AO_ARM_CLAMP=1]

--tree: ARMS_COMMIT's src/games/twattila, src/shaders and test/tw_ao_denoise, which this makes there by git archive where its
commit.txt does not name that commit and this tree's AoPixelOf, which replaces ARMS_COMMIT's there (ruling_ao2.md Z13).

--list writes arms.tsv alone, with "-" for every hash that no build has made yet. Without it every arm is compiled with the
add-on build's Release flags (CMakeLists.txt build_shader_target). An arm's passes, history, clamp, upsample and cycle all
come from its defines (arm()). --extra <name>:<form>:<defines>[:<scales>]: one more arm (NR11's N*, the shipping form), form
new = NVIDIA's, shipped = the add-on's own files. --controls: the arms that test/tw_ao_denoise/tests.cpp has beside the table's."""
import argparse
import hashlib
import io
import re
import shutil
import subprocess
import sys
import zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARMS_COMMIT = "8c30efa8e"
FLAGS = ["-T", "ps_5_0", "/D", "__SHADER_TARGET_MAJOR=5", "/D", "__SHADER_TARGET_MINOR=0", "/DNDEBUG", "/Gec", "/nologo", "/O3",
         "/Qstrip_reflect", "-E", "main"]
# Under a tree's root (this one for "shipped", --tree for the arms).
RAW = Path("src/games/twattila/ao_bitmask.ps_5_0.hlsl")
DENOISE = Path("src/games/twattila/ao_denoise.ps_5_0.hlsl")
RESOLVE = Path("src/games/twattila/ao_resolve.ps_5_0.hlsl")
UPSAMPLE = Path("src/games/twattila/ao_upsample.ps_5_0.hlsl")
XEGTAO = Path("test/tw_ao_denoise/ao_xegtao.ps_5_0.hlsl")
SHIPPED = "shipped"
# AoPixelOf: this tree's (with its unit) in place of ARMS_COMMIT's (make_tree).
PIXEL_OF_FILE = Path("src/games/twattila/ao_denoise.hlsli")
PIXEL_OF = re.compile(r"static const uint AO_SCALE_UNITS[^\n]*\n\nint2 AoPixelOf\(.*?\n\}\n", re.DOTALL)
ARMS_PIXEL_OF = re.compile(r"int2 AoPixelOf\(.*?\n\}\n", re.DOTALL)

COLUMNS = ["arm", "scales", "passes", "raw_cso", "denoise_cso", "resolve_cso", "upsample_cso", "raw_sha256", "denoise_sha256",
           "resolve_sha256", "upsample_sha256", "defines", "ssao_frame", "ssao_temporal", "ssao_denoise", "history_format",
           "history_size", "history_share", "clamp", "ao_upsample", "game_blur", "cycle", "note"]

# The passes, in order: <shader>:<inputs>><target>@<size>. ao = the AO's size, full = the game's. `A` is the AO as the light
# reads it (before the game's blur, where game_blur is 1). old / new: the last frame's and this frame's history.
OLD_PASSES = "raw:>raw@ao;resolve:t40=raw,t42=old>new@ao;denoise:t40=new>denoised@ao;upsample:t40=denoised>A@full"
STRAIGHT = "raw:>A@full"

TILE = "1+f%24"  # the turn, 0-23, + 1 (bitmask_ssao.hlsli AmbientNoise)
STILL = "0"
WHITE = "-(1+f%1048576)"
HILBERT = "f%64"


NEW = ("AO_TEST_ARM=1",)
TODAY = ("AO_TEST_NOISE_OFFSET=1",)  # today's shaders; the define only adds the replicate's offset (b9) to the noise's pixel
# What the shaders read: another name would change nothing, silently.
SWITCHES = {"AO_ARM_STEP_OFFSET": ("1", "2", "3"), "AO_ARM_CLAMP": ("1", "2"), "AO_ARM_HISTORY_FULL": ("1",), "AO_ARM_TODAYS_PLACE": ("1",),
            "AO_ARM_CENTRED": ("1",), "AO_ARM_BOX": ("1",), "AO_ARM_LINEAR_STEPS": ("1",), "AO_ARM_HILBERT": ("1",),
            "AO_ARM_WHITE_DISTANCE": ("1",), "AO_ARM_OPEN_EDGES": ("1",)}
NUMBERS = ("AO_FILTER_DEPTH", "AO_HISTORY_DEPTH", "AO_HISTORY_SHARE", "AO_HISTORY_WEIGHT", "AO_CLAMP_SIGMAS", "AO_CLAMP_FLOOR")


def arm(name, note, defines, scales="4/3", still=False, rr=False, blur=0):
    """One row, all of it from the defines and from how the arm runs. still: no turns, no history (Temporal Smoothing off).
    rr: under Ray Reconstruction: the noise for it, no filter, no history. The shipped files run as N* (N-L's steps, N-C's
    clamp), W under rr."""
    switches = dict(define.split("=", 1) for define in defines)
    new = "AO_TEST_ARM" in switches or name == SHIPPED
    for key, value in switches.items():
        if key not in ("AO_TEST_ARM", "AO_TEST_NOISE_OFFSET") and not (new and (key in NUMBERS or value in SWITCHES.get(key, ()))):
            raise ValueError(f"arm {name}: no shader of this form reads {key}={value}")
    full_history = "AO_ARM_HISTORY_FULL" in switches
    todays_place = "AO_ARM_TODAYS_PLACE" in switches
    hilbert = "AO_ARM_HILBERT" in switches
    if full_history and todays_place:
        raise ValueError(f"arm {name}: AO_ARM_HISTORY_FULL keeps one AO a full-size pixel, AO_ARM_TODAYS_PLACE one a texel: not both")
    straight = rr and "AO_ARM_WHITE_DISTANCE" not in switches
    still = still or hilbert  # XeGTAO's noise turns only "when TAA is available"
    history = not rr and not still
    if full_history and not history:
        raise ValueError(f"arm {name}: AO_ARM_HISTORY_FULL has the upsample load the full-size history, which no pass of an arm without a history draws")

    if straight:
        passes = STRAIGHT
    elif not new:
        passes = OLD_PASSES
    elif rr:
        passes = "raw:>raw@ao;upsample:t40=raw>A@full"
    elif not history:
        passes = "raw:>raw@ao;denoise:t40=raw>denoised@ao;upsample:t40=denoised>A@full"
    else:
        window = ",t46=raw" if switches.get("AO_ARM_CLAMP") == "2" else ""
        passes = f"raw:>raw@ao;denoise:t40=raw>denoised@ao;resolve:t40=denoised,t42=old{window}>new@{'full' if full_history else 'ao'};"
        # The history's own pixel, or the history upsampled; else the filtered AO upsampled with the last history in one step.
        passes += "upsample:t40=new>A@full" if full_history or todays_place else f"upsample:t40=denoised,t42=old{window}>A@full"

    if rr:
        frame, cycle = (WHITE, 1048576) if new else (HILBERT, 64)
    elif still:
        frame, cycle = STILL, 1
    elif new:
        frame, cycle = TILE, 24 if switches.get("AO_ARM_STEP_OFFSET") in ("2", "3") else 6
    else:
        frame, cycle = HILBERT, 64
    used = {step.split(":")[0] for step in passes.split(";")}
    return {
        "arm": name, "scales": scales, "passes": passes, "defines": tuple(defines), "ssao_frame": frame, "ssao_temporal": int(history),
        "ssao_denoise": int(not rr), "history_format": ("R16G16F" if new else "R16G16B16A16F") if history else "-",
        "history_size": ("full" if full_history else "ao") if history else "none",
        "history_share": (switches.get("AO_HISTORY_SHARE", "0.9f").rstrip("f") if new else "n/(n+1) up to 0.95") if history else "-",
        "clamp": ({None: "none", "1": "filtered", "2": "unfiltered"}[switches.get("AO_ARM_CLAMP", "1" if name == SHIPPED else None)] if new else "today's")
                 if history else "none",
        "ao_upsample": int(not straight and (todays_place or not new)), "game_blur": blur, "cycle": cycle, "note": note,
        "sources": {"raw": RAW, "denoise": (XEGTAO if hilbert else DENOISE) if "denoise" in used else None,
                    "resolve": RESOLVE if "resolve" in used else None, "upsample": UPSAMPLE if "upsample" in used else None},
    }


EVERY_SCALE = "1,4/3,2"
ARMS = [
    arm("N", "RTXPT's step's end with XeGTAO's t x t spacing [OURS: no source has the pair]; tile, filter, history: RTXPT / GTAO with OURS-1, OURS-10",
        NEW, scales=EVERY_SCALE),
    arm("N-J", "N + SSRT3's step offset in space", NEW + ("AO_ARM_STEP_OFFSET=1",)),
    arm("N-S", "N + the GTAO slides' step offset in space and time", NEW + ("AO_ARM_STEP_OFFSET=2",)),
    arm("N-F", "OURS-11: the history at full size (resolve drawn at full size; upsample loads the pixel's own)", NEW + ("AO_ARM_HISTORY_FULL=1",), scales="4/3,2"),
    arm("N-U", "OURS-5: today's place (texel x scale), the resolve at the AO's size, then AoUpsample", NEW + ("AO_ARM_TODAYS_PLACE=1",), scales="4/3,2"),
    arm("N-C", "OURS-2: N + the clamp where no own motion, its window from the filtered AO", NEW + ("AO_ARM_CLAMP=1",)),
    arm("N-CU", "OURS-2: N + the clamp, its window from the unfiltered AO (t46 = raw)", NEW + ("AO_ARM_CLAMP=2",)),
    arm("N-M", "OURS-4: N with the mean of the four 4x4 windows around the pixel", NEW + ("AO_ARM_CENTRED=1",), scales="4/3,2"),
    arm("N-0", "Temporal Smoothing off: still tile, no history", NEW, still=True),
    arm("N-L", "official: NVIDIA RTXPT to the letter along the step (even steps, each sample at its end, k / n); the rest as N, with OURS-1, OURS-10",
        NEW + ("AO_ARM_LINEAR_STEPS=1",), scales=EVERY_SCALE),
    arm("X", "Intel XeGTAO without TAA: still Hilbert noise, its 3x3 denoise, 1 pass (N's place and upsample) [OURS: its edges at N's pixels: at 3/4 they "
        "half close on far flat ground, 0.60 of the filter open at 50-100 m and 0.46 at 100-150 m under a camera 3 m up]", NEW + ("AO_ARM_HILBERT=1",)),
    arm("O", "what ships today", TODAY, scales="4/3,2", blur=1),
    arm("O-b", "O without the game's blur", TODAY),
    arm("N+b", "N with the game's blur", NEW, blur=1),
    arm("W", "RR, official (RR guide 3.5): white noise, raw", NEW, scales="1", rr=True),
    arm("W-H", "RR, R-2310's noise: Hilbert x 64, raw", TODAY, scales="1", rr=True),
    arm("W+b", "W with the game's blur", NEW, scales="1", rr=True, blur=1),
    arm("W-U", "RR below Full as R-2310 left it (today's place, raw, AoUpsample), with white noise",
        NEW + ("AO_ARM_TODAYS_PLACE=1", "AO_ARM_WHITE_DISTANCE=1"), rr=True),
    arm("K1", "control: N with a 9x9 box without a distance test", NEW + ("AO_ARM_BOX=1",)),
    arm("K2", "control: N with 0.99 history", NEW + ("AO_HISTORY_SHARE=0.99f",)),
]

# tests.cpp's own, never NR11's.
CONTROLS = [
    arm(SHIPPED, "the add-on's own files (this tree): N* (ruling_nr11.md), W under Ray Reconstruction at Full", ()),
    arm("Nstar", "NR11's N* as the arms built it: N-L's steps and N-C's clamp at NRD's 1.1 sigma (ruling_ao2.md Z5; the shipped files' "
        "bytes and pictures)", NEW + ("AO_ARM_LINEAR_STEPS=1", "AO_ARM_CLAMP=1", "AO_CLAMP_SIGMAS=1.1f"), scales=EVERY_SCALE),
    arm("C-depth", "must fail: the filter without its distance test", NEW + ("AO_FILTER_DEPTH=1e9f",)),
    arm("C-sigma", "must fail: the clamp at one sigma of the filtered AO", NEW + ("AO_ARM_CLAMP=1", "AO_CLAMP_SIGMAS=1.f", "AO_CLAMP_FLOOR=0.f")),
    arm("C-weight", "must fail: N-U with any weight of the history", NEW + ("AO_ARM_TODAYS_PLACE=1", "AO_HISTORY_WEIGHT=0.f")),
    arm("C-open", "must fail: X's 3x3 closing at no edge", NEW + ("AO_ARM_HILBERT=1", "AO_ARM_OPEN_EDGES=1")),
    arm("T-white", "the tile's directions and sector numbers with white noise's step offsets", NEW + ("AO_ARM_STEP_OFFSET=3",)),
    arm("C-floor", "must fail: Nstar's clamp (NRD's 1.1 sigma) without its floor",
        NEW + ("AO_ARM_CLAMP=1", "AO_CLAMP_SIGMAS=1.1f", "AO_CLAMP_FLOOR=0.f"), scales=EVERY_SCALE),
]

HEADER = """\
# NR11's arms: one row an arm, tab-separated, the column names in the first line without '#'. Written by test\\tw_ao_denoise\\arms.py,
# the arms from the sources of commit ARMS_COMMIT, "shipped" from the tree that wrote this list.
# Files: <this folder>\\<arm>\\<x>_cso. '-': the arm has no such pass. A hash '-' beside a file name: not built yet.
# scales: the game's size over the AO's (ssao_scale) the arm runs at in NR11's cells (1 Full, 4/3 3/4, 2 Half).
# passes, in order: <shader>:<inputs>><target>@<size>. ao: width = ceil(full / scale); full: the game's size. old / new: the last frame's
#   and this frame's history. A: the AO as the light reads it (the game's blur after it where game_blur is 1). A target other than A holds
#   (AO, distance): R16G16F, the histories in history_format. First frame: the histories cleared to 0, ao_history 0; after it 1, for every arm
#   alike: one without a history (history_size none: N-0, X) binds no t42, which reads 0: this frame's AO alone.
# Every pass: a draw over the target with SV_Position, b0 = the game's camera_VS_PS, b1 = ssao_resolve_PS, t0 = the depth, s0 = point with
#   clamped addresses, b13 = shader_injection (shared.h) with ssao_frame, ssao_temporal, ssao_denoise and ssao_scale as the row says.
# Fixed for every arm: ssao_radius 12.5, ssao_thickness 0.1, ssao_auto_thickness 1, ssao_quality 2 (32 steps a side), ssao_directions 0 (one),
#   ssao_strength 1, ssao_exact_depth 0, ssao_edge_fix 0, ssao_sky 0.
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


def make_tree(tree):
    # The arms' AoPixelOf is this tree's (ruling_ao2.md Z13: whole numbers, no `precise`): the same pixels in every arm, and
    # the math the shipped files compile to, so that "shipped" stays N* / W bit for bit (tests.cpp R).
    shipped = (ROOT / PIXEL_OF_FILE).read_text(encoding="utf-8").replace("\r\n", "\n")
    pixel_of = PIXEL_OF.search(shipped).group(0)
    commit = f"{ARMS_COMMIT} AoPixelOf {hashlib.sha256(pixel_of.encode()).hexdigest()[:16]}"
    stamp = tree / "commit.txt"
    if stamp.is_file() and stamp.read_text(encoding="utf-8").strip() == commit:
        return True
    archive = subprocess.run(["git", "-C", str(ROOT), "archive", "--format=zip", ARMS_COMMIT, "src/games/twattila", "src/shaders", "test/tw_ao_denoise"],
                             capture_output=True)
    if archive.returncode != 0:
        print(f"no commit {ARMS_COMMIT} here: {archive.stderr.decode(errors='replace').strip()}")
        return False
    if tree.exists():
        shutil.rmtree(tree)
    zipfile.ZipFile(io.BytesIO(archive.stdout)).extractall(tree)
    old = (tree / PIXEL_OF_FILE).read_text(encoding="utf-8").replace("\r\n", "\n")
    new, count = ARMS_PIXEL_OF.subn(lambda match: pixel_of, old, count=1)
    if count != 1:
        print(f"{ARMS_COMMIT}'s {PIXEL_OF_FILE.as_posix()} has no AoPixelOf to replace")
        return False
    (tree / PIXEL_OF_FILE).write_text(new, encoding="utf-8", newline="\n")
    stamp.write_text(commit + "\n", encoding="utf-8")
    print(f"{tree}: the arms' sources of {commit}")
    return True


def build(out, fxc, arms, jobs, tree):
    compiled = {}
    wanted = []
    warnings = {}
    for row in arms:
        folder = out / row["arm"]
        folder.mkdir(parents=True, exist_ok=True)
        root = ROOT if row["arm"] == SHIPPED else tree
        for source in row["sources"].values():
            if source:
                wanted.append((root / source, row["defines"], folder / (source.name.split(".")[0] + ".cso")))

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
    parser.add_argument("--tree", type=Path, help=f"the sources of commit {ARMS_COMMIT} (git archive: src/games/twattila, src/shaders, test/tw_ao_denoise)")
    parser.add_argument("--fxc", type=Path, default=Path(r"D:\Dev\renodx\bin\fxc.exe"))
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--only", default="")
    parser.add_argument("--controls", action="store_true")
    parser.add_argument("--extra", action="append", default=[])
    parser.add_argument("--jobs", type=int, default=6)
    arguments = parser.parse_args()
    arms = ARMS + (CONTROLS if arguments.controls else [])
    for extra in arguments.extra:
        name, form, defines, *scales = extra.split(":")
        try:
            arms.append(arm(name, "added by --extra", {"new": NEW, "shipped": ()}[form] + tuple(filter(None, defines.split(","))),
                            scales=scales[0] if scales else EVERY_SCALE))
        except ValueError as refused:
            print(f"REFUSED {refused}")
            return 1
    arguments.out.mkdir(parents=True, exist_ok=True)
    only = set(filter(None, arguments.only.split(",")))
    if only - {row["arm"] for row in arms}:
        print(f"no arm {only - {row['arm'] for row in arms}}")
        return 1
    built = [row for row in arms if not only or row["arm"] in only]
    if not arguments.list and any(row["arm"] != SHIPPED for row in built) and (arguments.tree is None or not make_tree(arguments.tree)):
        print(f"the arms build from --tree: commit {ARMS_COMMIT}'s sources")
        return 1
    if not arguments.list and not build(arguments.out, arguments.fxc, built, arguments.jobs, arguments.tree):
        return 1
    write_list(arguments.out, arms)
    return 0


if __name__ == "__main__":
    sys.exit(main())
