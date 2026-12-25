# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""Wrong arms that tests.cpp must see: each a line of the shaders changed in a copy of the arms' tree (arms.py --tree; the
shipped files' in a copy of this tree), its arms built again beside the right ones and the test that should see it run. A
mutant that passes its test is a FAIL here: the test proves nothing then. --step build compiles every mutant's arms (no
graphics card), --step run runs the tests on it (the caller holds the card's ticket).

  python -I -B mutants.py --step build|run --out <scratch folder> --arms <the arms tests.cpp runs on> --tree <the arms' tree> --exe <its exe>
                          [--fxc <fxc.exe>]"""
import argparse
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SSAO = "src/games/twattila/bitmask_ssao.hlsli"
DENOISE = "src/games/twattila/ao_denoise.hlsli"
XEGTAO = "test/tw_ao_denoise/ao_xegtao.ps_5_0.hlsl"
CENTRED = "((abs(x) == 2) ? 1.f : 2.f) * ((abs(y) == 2) ? 1.f : 2.f)"

# The driver's events of a reset of the card in the last so many milliseconds (tw_fault_run.ps1 asks for the same ones).
CARD_RESETS = ("*[System[((Provider[@Name='nvlddmkm'] and (EventID=13 or EventID=14 or EventID=153)) or (Provider[@Name='Display'] and EventID=4101))"
               " and TimeCreated[timediff(@SystemTime) <= %d]]]")

# what is wrong, the file, the right line and the wrong one, the arms to build again (shipped: in this tree's copy, else in
# the arms' tree's), the test that must see it, in what words
MUTANTS = [
    ("the shipped history at 0.8", DENOISE, "#define AO_HISTORY_SHARE 0.9f", "#define AO_HISTORY_SHARE 0.8f", "shipped", "motion", "shipped = N*'s history"),
    ("the shipped motion's word as a bool", SSAO, "depth, object_motion) == MOTION_KNOWN;", "depth, object_motion) != MOTION_NONE;", "shipped", "motion",
     "motion not known (shipped"),
    ("N-J with (x - y) for SSRT3's (y - x)", SSAO, "0.25f * ((pixel.y - pixel.x) & 3u)", "0.25f * ((pixel.x - pixel.y) & 3u)", "N-J", "steps", "arm N-J"),
    ("N-S with its frames' offsets in another order", SSAO, "FRAME_OFFSETS[(turn / TILE_TURNS) & 3u]", "FRAME_OFFSETS[((turn / TILE_TURNS) * 3u) & 3u]", "N-S", "steps", "arm N-S"),
    ("N-L at t ^ 1.5", SSAO, "  return along;\n", "  return along * sqrt(along);\n", "N-L", "steps", "arm N-L"),
    ("N-M with the plain 4 x 4", DENOISE, CENTRED, "((x == -2 || y == -2) ? 0.f : 1.f)", "N-M", "window", "arm N-M"),
    ("X with a 3 x 3 that closes at no edge", XEGTAO, "#if AO_ARM_OPEN_EDGES\n", "#if 1\n", "X", "intel", "arm X"),
    ("N-U's history at any weight", DENOISE, "#define AO_HISTORY_WEIGHT 0.01f", "#define AO_HISTORY_WEIGHT 0.f", "N-U", "still", "arm N-U"),
    ("the filter without its own value to fall back on", DENOISE, "(sum.y > 0.f) ? (sum.x / sum.y) : center.x", "sum.x / sum.y", "N,N-M", "view", "arm N"),
    ("N-CU's window from the filtered AO", SSAO, "#define AO_WINDOW_LOAD(texel) t_ao_unfiltered.Load(int3(texel, 0))",
     "#define AO_WINDOW_LOAD(texel) t_ao_input.Load(int3(texel, 0))", "N-CU", "signal", "arm N-CU"),
    ("the motion without `precise`", SSAO, "  precise float2 motion = 0.f;", "  float2 motion = 0.f;", "N", "motion", "the motion's code, N\\ao_"),
    ("the history read where the pixel is, not where it was", SSAO, "history.previous_point = full_point + motion;", "history.previous_point = full_point;", "N,N-F", "moving", "arm N"),
]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--step", choices=("build", "run"), required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--arms", type=Path, required=True)
    parser.add_argument("--tree", type=Path, required=True)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--fxc", type=Path, default=Path(r"D:\Dev\renodx\bin\fxc.exe"))
    arguments = parser.parse_args()
    tree, arms_tree = arguments.out / "tree", arguments.out / "arms_tree"
    building = arguments.step == "build"
    if building:
        if arguments.out.exists():
            shutil.rmtree(arguments.out)
        shutil.copytree(arguments.tree, arms_tree)
        for folder in ("src/shaders", "src/games/twattila", "test/tw_ao_denoise"):
            for path in (ROOT / folder).rglob("*"):
                if path.suffix in (".hlsl", ".hlsli", ".h", ".py"):
                    copy = tree / path.relative_to(ROOT)
                    copy.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(path, copy)

    missed = 0
    for index, (what, file, right, wrong, names, test, words) in enumerate(MUTANTS):
        arms = arguments.out / f"arms_{index}"
        path = (tree if names == "shipped" else arms_tree) / file
        original = path.read_bytes()
        text = original.decode("utf-8").replace("\r\n", "\n")
        if text.count(right) != 1:
            print(f"FAIL mutant {what}: its line is in {file} {text.count(right)} times")
            missed += 1
            continue
        # The probes of the test compile from the wrong tree too.
        path.write_bytes(text.replace(right, wrong).encode("utf-8"))
        try:
            if building:
                shutil.copytree(arguments.arms, arms)
                build = subprocess.run([sys.executable, "-I", "-B", str(tree / "test" / "tw_ao_denoise" / "arms.py"), "--controls", "--only", names, "--out",
                                        str(arms), "--tree", str(arms_tree), "--fxc", str(arguments.fxc)], capture_output=True, text=True)
                if build.returncode != 0:
                    missed += 1
                    print(f"FAIL mutant {what} does not build: {build.stdout[-300:]}")
                continue
            # Another exit code than 0 and 1 is no verdict (a crash, no memory): once more. A reset of the card while it ran: none either, not again (test\tw_fault_run.ps1).
            began = time.monotonic()
            for wait in (10, 0):
                run = subprocess.run([str(arguments.exe), str(tree), str(arms), str(arms_tree), test], capture_output=True, text=True, timeout=120)
                judged = run.returncode in (0, 1)
                if not judged:
                    print(f"mutant {what}: no verdict, its program ended with exit code 0x{run.returncode & 0xFFFFFFFF:08X}")
                    time.sleep(wait)
                resets = subprocess.run(["wevtutil", "qe", "System", "/c:1", "/rd:true", "/q:" + CARD_RESETS % ((time.monotonic() - began + 1) * 1000)], capture_output=True, text=True)
                if resets.stdout.strip():
                    print(f"mutant {what}: the graphics card was reset: no verdict, not run again")
                    judged = False
                    break
                if judged:
                    break
        finally:
            path.write_bytes(original)
        named = [line for line in run.stdout.splitlines() if line.startswith("FAIL ") and words in line]
        seen = judged and run.returncode == 1 and bool(named)
        missed += not seen
        print(f"{'PASS' if seen else 'FAIL'} CONTROL mutant {what}: {'NOT JUDGED' if not judged else named[0] if named else 'no test sees it'}")
    print(f"{'PASS' if missed == 0 else 'FAIL'} mutants: {len(MUTANTS) - missed} of {len(MUTANTS)} {'built' if building else 'seen'}")
    return 1 if missed else 0


if __name__ == "__main__":
    sys.exit(main())
