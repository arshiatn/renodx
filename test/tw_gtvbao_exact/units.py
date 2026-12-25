# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""The Total War games' GT-VBAO passes, each alone, from the commit before the campaign map's scale and from this tree, with the
add-on build's Release flags but the reflection kept (tests.cpp --units reads the constants' places from it): no add-on is built.

  python -I -B units.py --base <commit> --out <folder> [--fxc <fxc.exe>]

Into <out>/before and <out>/after, <game>/<shader>.cso as tests.cpp's UNITS_JOBS name them. Run it inside tools/tw's build lock."""
import argparse
import io
import subprocess
import sys
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SHADERS = (
    "twattila/ao_bitmask.ps_5_0.hlsl", "twattila/ao_bitmask_sky.ps_5_0.hlsl",
    "twthronesofbritannia/ao_bitmask.ps_5_0.hlsl", "twrome2/ao_bitmask01.ps_5_0.hlsl",
    "twtroy/ao_bitmask.ps_5_0.hlsl", "twtroy/ao_bitmask_blur.cs_5_0.hlsl", "twpharaohdynasties/ao_bitmask.ps_5_0.hlsl",
    "twpharaohdynasties/ao_bitmask_blur.cs_5_0.hlsl", "twwarhammer/ao_bitmask_blur.cs_5_0.hlsl",
    "twwarhammer2/ao_bitmask_collect.cs_5_0.hlsl", "twwarhammer3/ao_bitmask_collect01.cs_5_0.hlsl",
    "twwarhammer3/ao_bitmask_collect02.cs_5_0.hlsl", "twshogun2completeedition/ao_bitmask_collect.cs_5_0.hlsl")
# --share: tests.cpp's SHARE_JOBS and SHARE_SAME_CODE.
SHARE_SHADERS = (
    "twtroy/ao_bitmask_blur.cs_5_0.hlsl", "twtroy/ao_upsample_blur.cs_5_0.hlsl", "twtroy/depth_levels.cs_5_0.hlsl",
    "twpharaohdynasties/ao_bitmask_blur.cs_5_0.hlsl", "twpharaohdynasties/ao_upsample_blur.cs_5_0.hlsl",
    "twwarhammer/ao_bitmask_blur.cs_5_0.hlsl", "twwarhammer/ao_upsample_blur.cs_5_0.hlsl",
    "twwarhammer2/ao_bitmask_collect.cs_5_0.hlsl", "twwarhammer2/ao_upsample_collect.cs_5_0.hlsl",
    "twwarhammer3/ao_bitmask_collect01.cs_5_0.hlsl", "twwarhammer3/ao_bitmask_collect02.cs_5_0.hlsl")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--base", required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--fxc", type=Path, default=Path(r"D:\Dev\renodx\bin\fxc.exe"))
    parser.add_argument("--share", action="store_true", help="the passes of tests.cpp --share")
    arguments = parser.parse_args()
    shaders = SHARE_SHADERS if arguments.share else SHADERS
    sources = arguments.out / "before_src"
    archive = subprocess.run(["git", "-C", str(ROOT), "archive", arguments.base, "--", "src/shaders", *sorted({f"src/games/{name.split('/')[0]}" for name in SHADERS})],
                             capture_output=True, check=True).stdout
    with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
        tar.extractall(sources, members=[member for member in tar if member.name.endswith((".hlsl", ".hlsli", ".h"))], filter="data")
    failed = 0
    for side, root in (("before", sources), ("after", ROOT)):
        for name in shaders:
            game, file = name.split("/")
            shader, target, _ = file.split(".")
            out = arguments.out / side / game / f"{shader}.cso"
            out.parent.mkdir(parents=True, exist_ok=True)
            result = subprocess.run([str(arguments.fxc), str(root / "src/games" / name), "-T", target, "/D", "__SHADER_TARGET_MAJOR=5", "/D", "__SHADER_TARGET_MINOR=0",
                                     "/DNDEBUG", "/Gec", "/nologo", "/O3", "-E", "main", "-Fo", str(out)], capture_output=True, text=True, timeout=300)
            if result.returncode != 0:
                failed += 1
                print(f"FAIL {side} {name}: {(result.stdout + result.stderr)[-400:]}")
    print(f"{2 * len(shaders) - failed} of {2 * len(shaders)} compiled")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
