# The rays' camera-distance settings on a campaign map (R-2655): the add-on sends every range in the map's own units (metres x
# RangeScale), and the helper keeps a short Units Ray Tracing Range a range. Cut out of rt_core.hpp, rt_d3d12.hpp and
# rt_compact.cs_6_5.hlsl and compiled, so the code's own expressions run: a battle (1), Attila's map (0.04), Warhammer III's (0.1).
# Usage: python -I ranges.py <build folder> [--clang <clang-cl.exe>] [--root <repo root whose src is read, default this one>]
# Compiles: run it inside tools/tw's build lock. No graphics card. Exit 0 PASS.
import argparse
import pathlib
import re
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
RANGES = ("sway_range", "grass_shadow_range", "grass_range", "units_range")


def cut(text, pattern, what):
  found = re.findall(pattern, text, re.S)
  if len(found) != 1:
    sys.exit(f"FAIL {what}: {len(found)} places in the source, one expected")
  return found[0]


def main():
  parser = argparse.ArgumentParser()
  parser.add_argument("folder", type=pathlib.Path)
  parser.add_argument("--clang", default=r"C:\Program Files\LLVM\bin\clang-cl.exe")
  parser.add_argument("--root", type=pathlib.Path, default=HERE.parents[1])
  options = parser.parse_args()
  source = options.root / "src/games/twattila"
  core = (source / "rt_core.hpp").read_text(encoding="utf-8")
  helper = (source / "dlaa_helper/rt_d3d12.hpp").read_text(encoding="utf-8")
  compact = (source / "dlaa_helper/rt_compact.cs_6_5.hlsl").read_text(encoding="utf-8")
  lines = [f'  {{"{name}", {cut(core, rf"      [.]{name} = (runtime[.]settings[.][^,]+),", name)}}},' for name in RANGES]
  lines.append(f'  {{"light_range", {cut(core, r"if [(]const float range = (runtime[.]settings[.]light_range[^;]*);", "light_range")}}},')
  units = cut(helper, r"const uint32_t units_range =\s*(.+?);\n", "the helper's units range")
  read = cut(compact, r"left_out = !InViewRange[(]origin, sway_view\[2\], (.+?)[)];\n", "the shader's units range")
  options.folder.mkdir(parents=True, exist_ok=True)
  (options.folder / "sent.inc").write_text("\n".join(lines) + "\n", encoding="utf-8")
  (options.folder / "packed.inc").write_text(units + "\n", encoding="utf-8")
  (options.folder / "read.inc").write_text(read + "\n", encoding="utf-8")
  program = options.folder / "campaign_ranges.exe"
  subprocess.run([options.clang, "--target=x86_64-pc-windows-msvc", "/nologo", "/std:c++20", "/EHsc", "/Od", "/MT", "/DNOMINMAX", "/W3",
                  f"/I{options.folder}", str(HERE / "tests.cpp"), f"/Fo{options.folder}\\", f"/Fe{program}"], check=True)
  sys.exit(subprocess.run([str(program)], timeout=60).returncode)


if __name__ == "__main__":
  main()
