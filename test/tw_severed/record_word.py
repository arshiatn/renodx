# A record's last word: the mask's cut-off with RECORD_SEVERED as its top bit (rt_d3d12.hpp cutoff_of, rt_scene.hlsli MayBeCut and AlphaPasses). The helper's
# own lines, cut out and compiled over record_word.cpp's cut-offs; and by the text: who writes and who reads that word. No graphics card.
# PLANTED, all must fail: the game's cut-off as it is, below 0 too; the hit's cut-off with the mark still in it; a mask that is not on the card yet tested all
# the same.
# Usage: python -I record_word.py <build folder> [--clang <clang-cl.exe>] [--root <repo root whose src is read, default this one>]
# Compiles: run it inside tools/tw's build lock. Exit 0 PASS.
import argparse
import pathlib
import re
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
HELPER = "src/games/twattila/dlaa_helper"
PARTS = {
    "own": ("rt_d3d12.hpp", r"\n( *const auto cutoff_of = \[\]\(float own\) [^\n]+\n)"),
    "bake": ("rt_d3d12.hpp", r"\n(  static float BakeCutoff\(float cutoff\) [{]\n.+?\n  [}]\n)"),
    "bake_at": ("rt_d3d12.hpp", r"\n( *input->alphaCutoff = kept_below [^\n]+\n)"),
    "marks": ("rt_scene.hlsli", r"\n(static const uint RECORD_SEVERED = [^\n]+\n)"),
    "below": ("rt_scene.hlsli", r"\n(static const uint RECORD_KEPT_BELOW = [^\n]+\n)"),
    "hit": ("rt_scene.hlsli", r"\n(  const float cutoff = asfloat\(record\.w[^\n]+\n  const bool passes = [^\n]+\n)"),
}
FAULTS = {
    "as the game has it": ("own", "((own > 0.f) ? own : 0.f)", "own"),
    "the mark in the cut-off": ("hit", "record.w & ~RECORD_SEVERED", "record.w"),
    "a missing mask is a hole": ("hit", "mask.mips == 0u", "false"),
}


def cut(root):
  parts = {}
  for name, (file, pattern) in PARTS.items():
    found = re.findall(pattern, (root / HELPER / file).read_text(encoding="utf-8"), re.S)
    if len(found) != 1:
      sys.exit(f"FAIL {name}: {len(found)} places in {file}, one expected")
    parts[name] = found[0]
  for name, (part, right, _) in FAULTS.items():
    if parts[part].count(right) != 1:
      sys.exit(f"FAIL the planted fault's text ({name}) is not in the source once")
  return parts


# Every cut-off the bridge sends goes through cutoff_of, and only MayBeCut and AlphaPasses read a record's last word.
def text_faults(root):
  faults = []
  helper = (root / HELPER / "rt_d3d12.hpp").read_text(encoding="utf-8")
  sent = len(re.findall(r"\bshared\.rt_(?:capture|compact)_cutoffs\[", helper))
  clamped = len(re.findall(r"\bcutoff_of\(shared\.rt_(?:capture|compact)_cutoffs\[", helper))
  if sent == 0 or sent != clamped:
    faults.append(f"{sent} cut-offs read from the bridge, {clamped} of them through cutoff_of")
  readers = []
  for path in sorted((root / HELPER).glob("*.hlsl*")):
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
      code = line.split("//")[0]
      readers += [f"{path.name}:{number}"] * len(re.findall(r"\brecord\.[xyz]*w\b|\brecords\[.*?\]\.[xyz]*w\b", code))
  if len(readers) != 2 or any(not reader.startswith("rt_scene.hlsli:") for reader in readers):
    faults.append("a record's last word is read at " + ", ".join(readers) + "; one place each in MayBeCut and AlphaPasses expected")
  return faults


def main():
  parser = argparse.ArgumentParser()
  parser.add_argument("folder", type=pathlib.Path)
  parser.add_argument("--clang", default=r"C:\Program Files\LLVM\bin\clang-cl.exe")
  parser.add_argument("--root", type=pathlib.Path, default=HERE.parents[1])
  options = parser.parse_args()
  parts = cut(options.root)
  faults = text_faults(options.root)
  for fault in faults:
    print("FAIL", fault)
  codes = []
  for number, form in enumerate(["right", *FAULTS]):
    folder = options.folder.resolve() / str(number)
    folder.mkdir(parents=True, exist_ok=True)
    for name, text in parts.items():
      if form != "right" and FAULTS[form][0] == name:
        text = text.replace(FAULTS[form][1], FAULTS[form][2])
      text = text.replace("const bool passes = or(", "return hlsl_or(")  # `or`: a word of C++
      (folder / f"{name}.inc").write_text(text, encoding="utf-8", newline="\n")
    program = folder / "record_word.exe"
    subprocess.run([options.clang, "--target=x86_64-pc-windows-msvc", "/nologo", "/std:c++20", "/EHsc", "/Od", "/MT", "/W3", f"/I{folder}",
                    str(HERE / "record_word.cpp"), f"/Fo{folder}\\", f"/Fe{program}"], check=True)
    print(form, flush=True)
    codes.append(subprocess.run([str(program)], timeout=60).returncode)
  passed = codes == [0] + [1] * len(FAULTS) and not faults
  print("PASS" if passed else "FAIL", "record word: right", codes[0], "(0), planted", codes[1:], "(all 1)")
  sys.exit(0 if passed else 1)


if __name__ == "__main__":
  main()
