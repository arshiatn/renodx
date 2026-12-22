# GT-VBAO's metres on a campaign map (R-2707, step A): its radius and thickness reach the depth samples in the map's own units
# (SI.units_per_metre), in a battle as before. The shaders' expressions are cut out of the sources and compiled as C++ (HLSL's
# are the same text), for a battle (1) and the maps' scales (0.1, 0.05, 0.04). Beside them, read in the sources: the field is
# the last one of the nine Total War games' ShaderInjectData, each game sets it from RangeScale() at present where the map's
# frames are counted down already, and every test that fills a radius sets it too (0: no radius, all open, without a word).
# Usage: python -I -B screen.py <build folder> [--clang <clang-cl.exe>] [--root <repo root read, default this one>] [--plants]
# --plants: each changed line put back or wrong, one at a time; every one must fail. Compiles: run it inside tools/tw's build
# lock. No graphics card. Exit 0 PASS.
import argparse
import pathlib
import re
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
GAMES = ("twattila", "twrome2", "twthronesofbritannia", "twwarhammer", "twwarhammer2", "twwarhammer3", "twpharaohdynasties", "twtroy", "twshogun2completeedition")
ATTILA = "src/games/twattila/bitmask_ssao.hlsli"  # Attila's, Thrones of Britannia's, Rome II's
WARHAMMER = "src/games/twwarhammer2/bitmask_ao.hlsli"  # the other six
CALLS = ("src/games/twpharaohdynasties/shaders/ssao01_0xD42C3523.ps_5_0.hlsl", "src/games/twtroy/shaders/ssao01_0xD42C3523.ps_5_0.hlsl",
         "src/games/twwarhammer2/ao_bitmask_blur.hlsli", "src/games/twwarhammer3/line_sweep_bitmask.hlsli",
         "src/games/twshogun2completeedition/ao_bitmask_collect.cs_5_0.hlsl")
EXACT = "test/tw_gtvbao_exact/tests.cpp"  # fills the constants by name, in a text
CORE = "src/games/twattila/rt_core.hpp"
# The other engines' own ambient occlusion: no campaign map, their ShaderInjectData without the field.
OTHER_ENGINES = ("tw_d2_helper", "tw_ryse_path_ambient")
PRESENT = "  shader_injection.units_per_metre = twattila::rt_scene::RangeScale();\n"
UPDATE = "  twattila::light_bounce::Update("
COUNTDOWN = "campaign_frames.fetch_sub(1"


class Sources:
  def __init__(self, root, planted):
    self.root = root
    self.planted = planted  # path -> text

  def __getitem__(self, path):
    if path in self.planted:
      return self.planted[path]
    return (self.root / path).read_text(encoding="utf-8", errors="surrogateescape")


def judge(sources, folder, clang):
  """The failures, each a line."""
  failures = []

  def cut(path, pattern, what):
    found = re.findall(pattern, sources[path], re.S)
    if len(found) == 1:
      return found[0]
    failures.append(f"{what}: {len(found)} places in {path}, one expected")
    return "0.f"

  parts = {
      "scale": cut(CORE, r"inline float RangeScale[(][)] [{]\n  return (.+?);\n[}]", "RangeScale"),
      "attila_radius": cut(ATTILA, r"\n  const float radius = ([^;]+);", "Attila's radius"),
      "attila_thickness": cut(ATTILA, r"\n    const float thickness = ([^;]+);", "Attila's thickness"),
      "bounce_reach": cut(ATTILA, r"\n    const float gi_reach = min[(](.+?) [*] 0[.]5f [*] g_viewport", "the one pass's bounce reach"),
      "bounce_sample": cut(ATTILA, r"\n          const bool gi_sample = [^\n]+? && delta_length <= ([^\n]+)\n", "the one pass's bounce samples"),
      "warhammer_thickness": cut(WARHAMMER, r"\n  const float thickness = ([^;]+);", "Warhammer II's thickness"),
  }
  calls = [cut(path, r"BitmaskVisibility[(][^;\n]*, (SI[.]ssao_radius[^;\n]*)[)];", "the radius' call") for path in CALLS]
  parts["calls"] = "\n".join(f'  Radius{{"{path.split("/")[2]}", {call}}},' for path, call in zip(CALLS, calls))
  for game in GAMES:
    fields = re.search(r"struct ShaderInjectData [{]\n(.*?)\n[}];", sources[f"src/games/{game}/shared.h"], re.S).group(1)
    names = re.findall(r"^\s*float (\w+);", fields, re.M)
    if not names or names[-1] != "units_per_metre":
      failures.append(f"{game}: ShaderInjectData ends with {names[-1] if names else 'nothing'}, not units_per_metre")
    addon = sources[f"src/games/{game}/addon.cpp"]
    if addon.count("shader_injection.units_per_metre") != 1 or addon.count(UPDATE) != 1 or PRESENT + UPDATE not in addon:
      failures.append(f"{game}: the present doesn't set units_per_metre from RangeScale() right before light_bounce::Update")
    elif COUNTDOWN in addon and addon.index(COUNTDOWN) > addon.index(PRESENT):
      failures.append(f"{game}: units_per_metre is set before the map's frames are counted down")
    said = "takes its Radius and Thickness at the map's scale" in sources[f"src/games/{game}/README.md"]
    known = "campaign_metre = " in addon and COUNTDOWN in addon
    if said != known:
      failures.append(f"{game}: the README {'promises' if said else 'does not name'} the map's scale, the add-on {'sets' if known else 'never sets'} it")
  tests = sorted(path.relative_to(sources.root).as_posix() for path in (sources.root / "test").rglob("*.cpp"))
  filled = 0
  for path in tests:
    if path.split("/")[1] in (*OTHER_ENGINES, HERE.name):
      continue
    text = sources[path]
    radii = len(re.findall(r"[.]ssao_radius = ", text))
    units = len(re.findall(r"[.]units_per_metre = 1[.]f;", text))
    filled += radii
    if units < radii:
      failures.append(f"{path}: {radii} radii filled, units_per_metre {units} times")
  constants = re.search(r"DEFAULTS =\n([^;]+);", sources[EXACT])
  if constants is None or "ssao_radius=1 " not in constants.group(1) or "units_per_metre=1\"" not in constants.group(1):
    failures.append(f"{EXACT}: its DEFAULTS fill a radius without units_per_metre=1")
  if filled == 0:
    failures.append("no test fills a radius: the search is wrong")

  folder.mkdir(parents=True, exist_ok=True)
  for name, text in parts.items():
    (folder / f"{name}.inc").write_text(text + "\n", encoding="utf-8")
  program = folder / "campaign_screen.exe"
  built = subprocess.run([clang, "--target=x86_64-pc-windows-msvc", "/nologo", "/std:c++20", "/EHsc", "/Od", "/MT", "/DNOMINMAX", "/W3",
                          f"/I{folder}", str(HERE / "tests.cpp"), f"/Fo{folder}\\", f"/Fe{program}"], capture_output=True, text=True)
  if built.returncode != 0:
    failures.append(f"the expressions don't compile: {(built.stdout + built.stderr)[:600]}")
    return failures
  ran = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
  lines = [line for line in ran.stdout.splitlines() if line]
  failures += lines[:-1] if lines else []
  if ran.returncode != 0 and len(lines) < 2 or ran.returncode == 0 and (not lines or not lines[-1].startswith("numbers: ")):
    failures.append(f"the numbers' program ended with {ran.returncode}: {ran.stdout[-200:]}")
  elif ran.returncode == 0:
    print(f"  {lines[-1]}; {filled} radii in the tests, {len(GAMES)} games")
  return failures


def plants(root):
  """What is wrong, the file, the right text and the wrong one."""
  found = [
      ("Attila's radius in metres", ATTILA, "SI.ssao_radius * SI.units_per_metre", "SI.ssao_radius"),
      ("Attila's thickness in metres", ATTILA, "SI.ssao_thickness * (SI.units_per_metre + 0.02f * position.z)", "SI.ssao_thickness * (1.f + 0.02f * position.z)"),
      ("Attila's thickness as thin as its constant", ATTILA, "SI.ssao_thickness * (SI.units_per_metre + 0.02f * position.z)",
       "SI.ssao_thickness * SI.units_per_metre * (1.f + 0.02f * position.z)"),
      ("the bounce's reach in metres", ATTILA, "min((SI.light_bounce_radius * SI.units_per_metre)", "min(SI.light_bounce_radius"),
      ("the bounce's samples in metres", ATTILA, "delta_length <= (SI.light_bounce_radius * SI.units_per_metre)", "delta_length <= SI.light_bounce_radius"),
      ("Warhammer II's thickness in metres", WARHAMMER, "SI.ssao_thickness * (SI.units_per_metre + 0.02f * distance)", "SI.ssao_thickness * (1.f + 0.02f * distance)"),
      ("Warhammer II's thickness as thin as its constant", WARHAMMER, "SI.ssao_thickness * (SI.units_per_metre + 0.02f * distance)",
       "SI.ssao_thickness * SI.units_per_metre * (1.f + 0.02f * distance)"),
  ]
  found += [(f"{path.split('/')[2]}'s radius in metres", path, "SI.ssao_radius * SI.units_per_metre)", "SI.ssao_radius)") for path in CALLS]
  for game in GAMES:
    addon, shared = f"src/games/{game}/addon.cpp", f"src/games/{game}/shared.h"
    found.append((f"{game} never sets it", addon, PRESENT, ""))
    found.append((f"{game} sets 1", addon, PRESENT, PRESENT.replace("twattila::rt_scene::RangeScale()", "1.f")))
    found.append((f"{game}'s field isn't the last", shared, "  float units_per_metre;", "  float units_per_metre;\n  float appended;\n//"))
  found.append(("tw_gtvbao_exact leaves it 0", EXACT, " units_per_metre=1\"", "\""))
  for path in sorted((root / "test").rglob("*.cpp")):
    text = path.read_text(encoding="utf-8", errors="surrogateescape")
    if HERE in path.parents or not re.search(r"[.]ssao_radius = ", text) or path.parent.name in OTHER_ENGINES:
      continue
    line = re.search(r"\n[^\n]*[.]units_per_metre = 1[.]f;", text)
    found.append((f"{path.parent.name} leaves it 0", path.relative_to(root).as_posix(), line.group(0) if line else "", ""))
  return found


def main():
  parser = argparse.ArgumentParser()
  parser.add_argument("folder", type=pathlib.Path)
  parser.add_argument("--clang", default=r"C:\Program Files\LLVM\bin\clang-cl.exe")
  parser.add_argument("--root", type=pathlib.Path, default=HERE.parents[1])
  parser.add_argument("--plants", action="store_true")
  options = parser.parse_args()
  failures = judge(Sources(options.root, {}), options.folder, options.clang)
  for line in failures:
    print(f"FAIL {line}")
  print(f"{'FAIL' if failures else 'PASS'} campaign screen: {len(failures)} failures")
  missed = 0
  if options.plants and not failures:
    faults = plants(options.root)
    for index, (what, path, right, wrong) in enumerate(faults):
      text = Sources(options.root, {})[path]
      seen = judge(Sources(options.root, {path: text.replace(right, wrong, 1)}), options.folder / f"plant_{index}", options.clang) if right and right in text else []
      missed += 0 if seen else 1
      print(f"{'CAUGHT' if seen else 'MISSED'} {what}{': ' + seen[0][:140] if seen else ''}")
    print(f"{'FAIL' if missed else 'PASS'} planted faults: {len(faults) - missed} of {len(faults)} caught")
  sys.exit(1 if failures or missed else 0)


if __name__ == "__main__":
  main()
