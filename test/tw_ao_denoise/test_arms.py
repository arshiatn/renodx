# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""arms.py's rows against the design's table (d_ao_noise.md 5.3) and what an arm of several parts has to run: an --extra arm
built from two winners must never get another arm's passes. No build.

  python -I -B test_arms.py --out <scratch folder> [--arms <an older arms.py>]"""
import argparse
import subprocess
import sys
from pathlib import Path

RAW = "raw:>raw@ao;denoise:t40=raw>denoised@ao;"
NEW = RAW + "resolve:t40=denoised,t42=old>new@ao;upsample:t40=denoised,t42=old>A@full"
OLD = "raw:>raw@ao;resolve:t40=raw,t42=old>new@ao;denoise:t40=new>denoised@ao;upsample:t40=denoised>A@full"
STILL = RAW + "upsample:t40=denoised>A@full"
TILE, WHITE, HILBERT = "1+f%24", "-(1+f%1048576)", "f%64"

# passes, scales, ssao_frame, history_size, history_share, clamp, ao_upsample, game_blur, cycle, denoise_cso
COLUMNS = ("passes", "scales", "ssao_frame", "history_size", "history_share", "clamp", "ao_upsample", "game_blur", "cycle", "denoise_cso")
OURS = "ao_denoise.cso"
TABLE = {
    "N": (NEW, "1,4/3,2", TILE, "ao", "0.9", "none", 0, 0, 6, OURS),
    "N-J": (NEW, "4/3", TILE, "ao", "0.9", "none", 0, 0, 6, OURS),
    "N-S": (NEW, "4/3", TILE, "ao", "0.9", "none", 0, 0, 24, OURS),
    "N-F": (RAW + "resolve:t40=denoised,t42=old>new@full;upsample:t40=new>A@full", "4/3,2", TILE, "full", "0.9", "none", 0, 0, 6, OURS),
    "N-U": (RAW + "resolve:t40=denoised,t42=old>new@ao;upsample:t40=new>A@full", "4/3,2", TILE, "ao", "0.9", "none", 1, 0, 6, OURS),
    "N-C": (NEW, "4/3", TILE, "ao", "0.9", "filtered", 0, 0, 6, OURS),
    "N-CU": (RAW + "resolve:t40=denoised,t42=old,t46=raw>new@ao;upsample:t40=denoised,t42=old,t46=raw>A@full", "4/3", TILE, "ao", "0.9", "unfiltered", 0, 0,
             6, OURS),
    "N-M": (NEW, "4/3,2", TILE, "ao", "0.9", "none", 0, 0, 6, OURS),
    "N-0": (STILL, "4/3", "0", "none", "-", "none", 0, 0, 1, OURS),
    "N-L": (NEW, "1,4/3,2", TILE, "ao", "0.9", "none", 0, 0, 6, OURS),
    "X": (STILL, "4/3", "0", "none", "-", "none", 0, 0, 1, "ao_xegtao.cso"),
    "O": (OLD, "4/3,2", HILBERT, "ao", "n/(n+1) up to 0.95", "today's", 1, 1, 64, OURS),
    "O-b": (OLD, "4/3", HILBERT, "ao", "n/(n+1) up to 0.95", "today's", 1, 0, 64, OURS),
    "N+b": (NEW, "4/3", TILE, "ao", "0.9", "none", 0, 1, 6, OURS),
    "W": ("raw:>A@full", "1", WHITE, "none", "-", "none", 0, 0, 1048576, "-"),
    "W-H": ("raw:>A@full", "1", HILBERT, "none", "-", "none", 0, 0, 64, "-"),
    "W+b": ("raw:>A@full", "1", WHITE, "none", "-", "none", 0, 1, 1048576, "-"),
    "W-U": ("raw:>raw@ao;upsample:t40=raw>A@full", "4/3", WHITE, "none", "-", "none", 1, 0, 1048576, "-"),
    "K1": (NEW, "4/3", TILE, "ao", "0.9", "none", 0, 0, 6, OURS),
    "K2": (NEW, "4/3", TILE, "ao", "0.99", "none", 0, 0, 6, OURS),
}
# What NR11 could put together: the winners' switches in one arm.
EXTRA = {
    "AO_ARM_HISTORY_FULL=1": (RAW + "resolve:t40=denoised,t42=old>new@full;upsample:t40=new>A@full", "full", "none", 0, 6),
    "AO_ARM_HISTORY_FULL=1,AO_ARM_CLAMP=2": (RAW + "resolve:t40=denoised,t42=old,t46=raw>new@full;upsample:t40=new>A@full", "full", "unfiltered", 0, 6),
    "AO_ARM_TODAYS_PLACE=1,AO_ARM_CLAMP=1": (RAW + "resolve:t40=denoised,t42=old>new@ao;upsample:t40=new>A@full", "ao", "filtered", 1, 6),
    "AO_ARM_STEP_OFFSET=2,AO_ARM_CLAMP=2,AO_ARM_CENTRED=1": (
        RAW + "resolve:t40=denoised,t42=old,t46=raw>new@ao;upsample:t40=denoised,t42=old,t46=raw>A@full", "ao", "unfiltered", 0, 24),
    "AO_ARM_LINEAR_STEPS=1,AO_ARM_CLAMP=1": (NEW, "ao", "filtered", 0, 6),
}
REFUSED = ("AO_ARM_HISTORY_FULL=1,AO_ARM_TODAYS_PLACE=1", "AO_ARM_HISTORY_FULL=1,AO_ARM_HILBERT=1", "AO_ARM_CLAMPED=1", "AO_ARM_STEP_OFFSET=4")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--arms", type=Path, default=Path(__file__).resolve().parent / "arms.py")
    arguments = parser.parse_args()

    def listed(extra=None):
        command = [sys.executable, "-I", "-B", str(arguments.arms), "--list", "--out", str(arguments.out)]
        result = subprocess.run(command + (["--extra", f"star:new:{extra}"] if extra else []), capture_output=True, text=True)
        if result.returncode != 0:
            return None
        lines = [line.split("\t") for line in (arguments.out / "arms.tsv").read_text(encoding="utf-8").splitlines() if not line.startswith("#")]
        return {line[0]: dict(zip(lines[0], line)) for line in lines[1:]}

    failed = 0
    rows = listed() or {}
    wrong = [f"{name} {column}: {rows.get(name, {}).get(column)} for {want}" for name, wanted in TABLE.items() for column, want in zip(COLUMNS, wanted)
             if rows.get(name, {}).get(column) != str(want)]
    failed += bool(wrong) or set(rows) != set(TABLE)
    print(f"{'PASS' if not wrong and set(rows) == set(TABLE) else 'FAIL'} arms.tsv against the design's table: {len(rows)} arms, {len(wrong)} cells wrong")
    for extra, wanted in EXTRA.items():
        row = (listed(extra) or {}).get("star", {})
        got = tuple(row.get(column) for column in ("passes", "history_size", "clamp", "ao_upsample", "cycle"))
        right = got == tuple(str(cell) for cell in wanted)
        failed += not right
        print(f"{'PASS' if right else 'FAIL'} --extra {extra}: {', '.join(str(cell) for cell in got)}")
        wrong += [] if right else [f"--extra {extra}"]
    for extra in REFUSED:
        refused = listed(extra) is None
        failed += not refused
        print(f"{'PASS' if refused else 'FAIL'} --extra {extra} is {'refused' if refused else 'taken'}")
    for line in wrong:
        print(f"  wrong: {line}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
