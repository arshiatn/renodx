# The screen-space effects' metres on a campaign map (R-2707): GT-VBAO's radius and thickness (step A), the screen-space bounce's
# and the reflections' hit thickness (step B) reach the depth samples in the map's own units (SI.units_per_metre,
# LB.units_per_metre), in a battle as before. The shaders' expressions are cut out of the sources and compiled as C++ (HLSL's
# are the same text), for a battle (1) and the maps' scales (0.1, 0.05, 0.04). Beside them, read in the sources: the field stands
# in the nine Total War games' ShaderInjectData behind the field it was added after (newer ones are added behind it), each game sets it from RangeScale() at present where the map's
# frames are counted down already, and every test that fills a radius sets it too (0: no radius, all open, without a word), and the bounce's constants take it on every way there.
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
# The field units_per_metre was added after: a new one in front of it would move it and every older shader's bytes.
FIELD_BEFORE = {"twattila": "game_mid_tones", "twwarhammer": "reflection_game_ao", "twwarhammer2": "reflection_game_ao"}  # the others: ssao_exact_depth
ATTILA = "src/games/twattila/bitmask_ssao.hlsli"  # Attila's, Thrones of Britannia's, Rome II's
WARHAMMER = "src/games/twwarhammer2/bitmask_ao.hlsli"  # the other six
CALLS = ("src/games/twpharaohdynasties/shaders/ssao01_0xD42C3523.ps_5_0.hlsl", "src/games/twtroy/shaders/ssao01_0xD42C3523.ps_5_0.hlsl",
         "src/games/twwarhammer2/ao_bitmask_blur.hlsli", "src/games/twwarhammer3/line_sweep_bitmask.hlsli",
         "src/games/twshogun2completeedition/ao_bitmask_collect.cs_5_0.hlsl")
EXACT = "test/tw_gtvbao_exact/tests.cpp"  # fills the constants by name, in a text
CORE = "src/games/twattila/rt_core.hpp"
BOUNCE = "src/games/twattila/light_bounce.hpp"
BOUNCE_TRACE = "src/games/twattila/light_bounce_trace.hlsli"
UE_BOUNCE = "src/games/talesofarise_dlss/ue_light_bounce.hpp"  # Tales of Arise's, Expeditions: Rome's, Divinity: Original Sin II's
ROWS = "src/games/twattila/lighting_settings.hpp"
MARCH = "src/games/twattila/ssr_march.hlsli"
# Read in the sources: (what, the file, the text that must stand there, how often; a text instead of the number: as often as that one).
LINES = (
    ("the total war bounce's constants take the scale", BOUNCE, "      .units_per_metre = sliders.units_per_metre,\n  };\n  internal::runtime.display_width", 1),
    ("the other engines' bounce constants take the scale", UE_BOUNCE, "      .units_per_metre = sliders.units_per_metre,\n  };\n", 1),
    ("the sliders' scale is 1 where no row holds it", BOUNCE, "  float units_per_metre = 1.f;", 1),
    ("the sliders take the scale from the rows", ROWS, "  if constexpr (requires { data.units_per_metre; }) {\n    sliders.units_per_metre = data.units_per_metre;\n  }\n  return sliders;", 1),
    ("Ryse's bounce has metres", "src/games/rysesonofrome/addon.cpp", ".units_per_metre = 1.f,", 1),
    ("the reflections' ray ends at the map's scale", "src/games/twattila/ssr_hiz.hlsli", "float ray_length = 10000.f * SI.units_per_metre;", 1),
    ("Rome II's water ray ends at the map's scale", "src/games/twrome2/shaders/waterreflection00_0x7C9C8ECF.ps_5_0.hlsl", "float ray_length = 10000.f * SI.units_per_metre;", 1),
    ("a distance that is no number is no hit", "src/games/twattila/ffx_sssr/ffx_sssr.h", "    if (!(distance < depth_buffer_thickness)) {\n        return 0;\n    }\n", 1),
    ("tw_bounce_reference fills it", "test/tw_bounce_reference/tests.cpp", "      .level0_width = static_cast<float>(TRACE_WIDTH),\n      .units_per_metre = 1.f,", 1),
    ("tw_bounce_sh fills it", "test/tw_bounce_sh/tests.cpp", ".units_per_metre = 1.f,", 1),
    ("tw_bounce_kept fills it", "test/tw_bounce_kept/tests_ryse.cpp", ".units_per_metre = 1.f}", 1),
    ("tw_bounce_composite fills it", "test/tw_bounce_composite/tests.cpp", "runtime.settings.radius = 1.f;\n  module::runtime.settings.units_per_metre = 1.f;", 1),
    ("tw_bounce_composite fills it with every radius", "test/tw_bounce_composite/tests.cpp", "runtime.settings.units_per_metre = ", "runtime.settings.radius = "),
    ("the replay reads an old recording's 0 as 1", "test/tw_d3d11_replay/replay.cpp", "if (settings.units_per_metre == 0.f) settings.units_per_metre = 1.f;", 1),
    ("the replay's self test fills it", "test/tw_d3d11_replay/replay.cpp", ".units_per_metre = 1.f}", 1),
    ("tw_sssr_hits' first march fills it", "test/tw_sssr_hits/sssr_hits.cs_5_0.hlsl", "SI = {1.f, (float)min(g_width, 1u)}", 1),
    ("tw_sssr_hits' second march fills it", "test/tw_sssr_hits/g1_march.cs_5_0.hlsl", "SI = {1.f, G1_FIELD * min(g_view_size.x, 1.f)}", 1),
    ("tw_rome2_shaders fills it", "test/tw_rome2_shaders/tests.cpp", "injection.units_per_metre = 1.f;", 1),
    ("tw_water_guides fills it", "test/tw_water_guides/tests.cpp", "data.units_per_metre = 1.f;", 1),
)
# The other engines' own ambient occlusion: no campaign map, their ShaderInjectData without the field.
OTHER_ENGINES = ("tw_d2_helper", "tw_ryse_path_ambient")
REFLECTIONS = ("twattila", "twthronesofbritannia", "twrome2")  # the march's games
NOTES = {
    "occlusion": "**Ambient Occlusion** (GT-VBAO) takes its Radius and Thickness at the map's scale",
    "bounce": "**Global Illumination** takes its Radius and Thickness at the map's scale",
    "reflections": "on the campaign map screen-space reflections stretch less behind trees and coasts",
}
PRESENT = "  shader_injection.units_per_metre = twattila::rt_scene::RangeScale();\n"
SLIDERS = "twattila::lighting_settings::LightBounceSliders(shader_injection)"  # copies it for the bounce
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
      "warhammer_thickness": cut(WARHAMMER, r"\n  const float thickness = ([^;]+);", "Warhammer II's thickness"),
      "trace_radius": cut(BOUNCE, r"\n      [.]radius = (sliders[^\n]+),\n", "the bounce's radius"),
      "trace_radius_ue": cut(UE_BOUNCE, r"\n      [.]radius = (sliders[^\n]+),\n", "the other engines' bounce radius"),
      "trace_thickness": cut(BOUNCE_TRACE, r"\n    const float thickness = ([^;]+);", "the bounce's thickness"),
      "hit_thickness": cut(MARCH, r"\n#define SSR_HIT_THICKNESS[(]hit_distance, ray_step[)] ([^\n]+)\n", "the reflections' hit thickness"),
  }
  calls = [cut(path, r"BitmaskVisibility[(][^;\n]*, (SI[.]ssao_radius[^;\n]*)[)];", "the radius' call") for path in CALLS]
  parts["calls"] = "\n".join(f'  Radius{{"{path.split("/")[2]}", {call}}},' for path, call in zip(CALLS, calls))
  for what, path, text, times in LINES:
    expected = (max(sources[path].count(times), 1) if isinstance(times, str) else times)
    if sources[path].count(text) != expected:
      failures.append(f"{what}: {sources[path].count(text)} places in {path}, {expected} expected")
  for game in GAMES:
    fields = re.search(r"struct ShaderInjectData [{]\n(.*?)\n[}];", sources[f"src/games/{game}/shared.h"], re.S).group(1)
    names = re.findall(r"^\s*\w+ (\w+)(?:\[\w+\])?;", fields, re.M)
    before = FIELD_BEFORE.get(game, "ssao_exact_depth")
    if names.count("units_per_metre") != 1 or f"{before} units_per_metre" not in " ".join(names):
      failures.append(f"{game}: units_per_metre does not stand once in ShaderInjectData, right behind {before}")
    addon = sources[f"src/games/{game}/addon.cpp"]
    behind = addon.partition("\n" + PRESENT.rstrip())[2].partition("\n}")[0]  # the rest of the function that sets it
    between = behind.partition(SLIDERS)[0]  # its #if whole or none: set in every build that copies it
    if (any(addon.count(text) != 1 for text in ("shader_injection.units_per_metre = ", SLIDERS, UPDATE)) or SLIDERS not in behind or UPDATE not in behind
        or between.count("#if") != between.count("#endif")):
      failures.append(f"{game}: the present doesn't set units_per_metre from RangeScale() before LightBounceSliders() copies it for light_bounce::Update")
    elif COUNTDOWN in addon and addon.index(COUNTDOWN) > addon.index(PRESENT):
      failures.append(f"{game}: units_per_metre is set before the map's frames are counted down")
    known = "campaign_metre = " in addon and COUNTDOWN in addon
    for effect, note in NOTES.items():
      said = note in sources[f"src/games/{game}/README.md"]
      wanted = known and (effect != "reflections" or game in REFLECTIONS)
      if said != wanted:
        failures.append(f"{game}: the README {'promises' if said else 'does not name'} the {effect} at the map's scale, the add-on {'has' if wanted else 'does not have'} them so")
  tests = sorted(path.relative_to(sources.root).as_posix() for path in (sources.root / "test").rglob("*.cpp"))
  filled = 0
  for path in tests:
    if path.split("/")[1] in (*OTHER_ENGINES, HERE.name):
      continue
    text = sources[path]
    names = re.findall(r"(\w+)[.]ssao_radius = ", text)
    filled += len(names)
    for name in sorted(set(names)):  # the same constants: another struct's scale doesn't count
      units = len(re.findall(rf"\b{name}[.]units_per_metre = 1[.]f;", text))
      if units < names.count(name):
        failures.append(f"{path}: {names.count(name)} radii filled in {name}, units_per_metre {units} times")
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
      ("Warhammer II's thickness in metres", WARHAMMER, "SI.ssao_thickness * (SI.units_per_metre + 0.02f * distance)", "SI.ssao_thickness * (1.f + 0.02f * distance)"),
      ("Warhammer II's thickness as thin as its constant", WARHAMMER, "SI.ssao_thickness * (SI.units_per_metre + 0.02f * distance)",
       "SI.ssao_thickness * SI.units_per_metre * (1.f + 0.02f * distance)"),
      ("the bounce trace's radius in metres", BOUNCE, ".radius = sliders.radius * sliders.units_per_metre,", ".radius = sliders.radius,"),
      ("the other engines' radius without it", UE_BOUNCE, ".radius = sliders.radius * sliders.units_per_metre,", ".radius = sliders.radius,"),
      ("the bounce trace's thickness in metres", BOUNCE_TRACE, "(LB.units_per_metre + 0.02f * distance)", "(1.f + 0.02f * distance)"),
      ("the bounce trace's thickness as thin as its constant", BOUNCE_TRACE, "LB.thickness * (LB.units_per_metre + 0.02f * distance)",
       "LB.thickness * LB.units_per_metre * (1.f + 0.02f * distance)"),
      ("the reflections' quarter metre", MARCH, "+ 0.25f * SI.units_per_metre", "+ 0.25f"),
      ("the reflections' share at the scale too", MARCH, "(0.02f * (hit_distance) + 0.25f * SI.units_per_metre)", "(SI.units_per_metre * (0.02f * (hit_distance) + 0.25f))"),
  ]
  found += [(f"not so: {what}", path, text, "") for what, path, text, _ in LINES]
  for game in GAMES:
    text = (root / f"src/games/{game}/README.md").read_text(encoding="utf-8", errors="surrogateescape")
    found += [(f"{game}'s README without the {effect}", f"src/games/{game}/README.md", note, "") for effect, note in NOTES.items() if note in text]
  found += [(f"{path.split('/')[2]}'s radius in metres", path, "SI.ssao_radius * SI.units_per_metre)", "SI.ssao_radius)") for path in CALLS]
  for game in GAMES:
    addon, shared = f"src/games/{game}/addon.cpp", f"src/games/{game}/shared.h"
    found.append((f"{game} never sets it", addon, PRESENT, ""))
    found.append((f"{game} sets 1", addon, PRESENT, PRESENT.replace("twattila::rt_scene::RangeScale()", "1.f")))
    copied = re.search(re.escape(PRESENT) + rf"(.*?{re.escape(SLIDERS)}[^\n]*\n)", (root / addon).read_text(encoding="utf-8", errors="surrogateescape"), re.S)
    found.append((f"{game} sets it behind the bounce's copy", addon, copied.group(0) if copied else "", copied.group(1) + PRESENT if copied else ""))
    found.append((f"{game}'s new field stands in front of it", shared, "  float units_per_metre;", "  float added;\n  float units_per_metre;"))
    found.append((f"{game} has no such field", shared, "  float units_per_metre;", "//"))
  found.append(("Attila sets it in another function", "src/games/twattila/addon.cpp", PRESENT, PRESENT + "}\n\nvoid Another() {\n"))
  found.append(("Attila sets it in one build alone", "src/games/twattila/addon.cpp", PRESENT, "#if defined(ONE_BUILD)\n" + PRESENT + "#endif\n"))
  found.append(("tw_gtvbao_exact leaves it 0", EXACT, " units_per_metre=1\"", "\""))
  for path in sorted((root / "test").rglob("*.cpp")):
    text = path.read_text(encoding="utf-8", errors="surrogateescape")
    if path.parent.name in (*OTHER_ENGINES, HERE.name):
      continue
    for name in sorted(set(re.findall(r"(\w+)[.]ssao_radius = ", text))):
      line = re.search(rf"\n[^\n]*\b{name}[.]units_per_metre = 1[.]f;", text)
      found.append((f"{path.parent.name} leaves {name}'s at 0", path.relative_to(root).as_posix(), line.group(0) if line else "", ""))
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
