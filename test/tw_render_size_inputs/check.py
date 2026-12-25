"""The shared inputs at the render size (R-2535) belong to the 64-bit Attila add-on alone. Exit 1 and one FAIL line for each broken rule.
python -I test/tw_render_size_inputs/check.py [--base <commit before the feature>] [--plant]
1. Only twattila/addon.cpp writes `render_size_inputs`, once, and its value is ATTILA64: false in every other game's add-on.
2. No other place hands the bridge an input size of its own (PrepareOptions::input_size): without one a set has the display's size.
3. addon.cpp's frame end: SetWillChange, then DropTrace, and no lock is taken between the two.
4. With --base: no shader source differs from that commit, so no game's add-on holds other shader bytes.
--plant: each rule once more on a copy of the text that breaks it: that has to fail."""
import argparse
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]


def broken(sources, shaders):
  found = []
  setters = [(name, value) for name, text in sources.items() for value in re.findall(r"\brender_size_inputs\s*=\s*([^;,}]+)", text)
             if not (name.endswith("twattila/anti_aliasing.hpp") and value == "false")]
  if setters != [("src/games/twattila/addon.cpp", "ATTILA64")]:
    found.append(f"1. the flag's setters: {setters}")
  givers = [name for name, text in sources.items() if re.search(r"(?:\.|->)input_size\s*=(?!=)", text)]
  if set(givers) - {"src/games/twattila/anti_aliasing.hpp", "src/games/twattila/dlaa_bridge.hpp"}:
    found.append(f"2. an input size of its own: {givers}")
  end = re.search(r"SetWillChange\(swapchain\)\)\s*\{(.*?)\n  \}", sources["src/games/twattila/addon.cpp"], re.S)
  if end is None or "DropTrace()" not in end[1] or "lock" in re.sub(r"//.*", "", end[1]):
    found.append("3. SetWillChange, then DropTrace outside a lock")
  if shaders:
    found.append(f"4. shader sources differ: {shaders}")
  return found


parser = argparse.ArgumentParser()
parser.add_argument("--base")
parser.add_argument("--plant", action="store_true")
arguments = parser.parse_args()
sources = {path.relative_to(ROOT).as_posix(): path.read_text(encoding="utf-8", errors="replace")
           for path in sorted((ROOT / "src/games").rglob("*")) if path.suffix in (".cpp", ".hpp", ".h")}
shaders = []
if arguments.base:
  listed = subprocess.run(["git", "-C", str(ROOT), "diff", "--name-only", arguments.base, "--", "src"], capture_output=True, text=True, check=True).stdout
  shaders = [name for name in listed.split() if name.endswith((".hlsl", ".hlsli"))]
red = broken(sources, shaders)
if arguments.plant:
  addon = "src/games/twattila/addon.cpp"
  other = "src/games/twwarhammer3/addon.cpp"
  for rule, plant, bad_shaders in (
      ("1", {addon: sources[addon].replace("render_size_inputs = ATTILA64", "render_size_inputs = true")}, []),
      ("1", {other: sources[other] + "\naa_settings.render_size_inputs = true;\n"}, []),
      ("2", {other: sources[other] + "\noptions.input_size = {1920, 1080};\n"}, []),
      ("3", {addon: sources[addon].replace("twattila::rt_scene::DropTrace();", "const std::unique_lock lock(runtime.mutex); twattila::rt_scene::DropTrace();")}, []),
      ("3", {addon: sources[addon].replace("twattila::rt_scene::DropTrace();", "")}, []),
      ("4", {}, ["src/games/twattila/planted.hlsl"])):
    caught = [line for line in broken({**sources, **plant}, bad_shaders) if line.startswith(rule + ".")]
    print(f"planted fault against rule {rule}: {'caught' if caught else 'NOT CAUGHT'}")
    if not caught:
      red.append(f"rule {rule} does not see its planted fault")
for line in red:
  print("FAIL:", line)
print(f"{len(sources)} files read, {len(red)} rules broken" + ("" if arguments.base else "; rule 4 not asked (--base)"))
sys.exit(1 if red else 0)
