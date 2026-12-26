# The rays' camera-distance settings on a campaign map (R-2655): the add-on sends every range in the map's own units (metres x
# RangeScale), and the helper keeps a short Units Ray Tracing Range a range. Cut out of rt_core.hpp, rt_d3d12.hpp and
# rt_compact.cs_6_5.hlsl and compiled, so the code's own expressions run: a battle (1), Attila's map (0.04), Pharaoh's (0.1).
# The helper's lowest ranges are metres too, the screen-space torch range follows the scale, and a map whose dry land lies
# under y = 0 starts no ray on the water above it (Host::campaign_sea_level). The soldiers' range follows their own scale (FigureScale), and
# the shaders get the map's with the eye (rt_camera.hlsli UnitsPerMetre).
# Usage: python -I ranges.py <build folder> [--clang <clang-cl.exe>] [--root <repo root whose src is read, default this one>]
# Compiles: run it inside tools/tw's build lock. No graphics card. Exit 0 PASS.
import argparse
import pathlib
import re
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
RANGES = ("sway_range", "grass_shadow_range", "grass_range", "units_range", "ambient_range", "light_size")


def cut(text, pattern, what):
  found = sorted(set(re.findall(pattern, text, re.S)))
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
  camera = (source / "dlaa_helper/rt_camera.hlsli").read_text(encoding="utf-8")
  screen = (source / "screen_space_lights.hpp").read_text(encoding="utf-8")
  lines = [f'  Sent{{"{name}", {cut(core, rf"      [.]{name} = (runtime[.]settings[.][^,]+),", name)}, runtime.settings.{name}}},' for name in RANGES]
  lines.append(f'  Sent{{"light_range", {cut(core, r"if [(]const float range = (runtime[.]settings[.]light_range[^;]*);", "light_range")}, runtime.settings.light_range}},')
  parts = {
      "sent": "\n".join(lines),
      "scale": cut(core, r"inline float RangeScale[(][)] [{]\n  return (.+?);\n[}]", "RangeScale"),
      "figures": cut(core, r"inline float FigureScale[(][)] [{]\n  return (.+?);\n[}]", "FigureScale"),
      "reach": cut(core, r"return distance_squared[(]light[)] > ([^;]+); [}][)]?;", "the lights' cut-off"),
      "packed": cut(helper, r"const uint32_t units_range =\s*(.+?);\n", "the helper's units range"),
      "flags": cut(helper, r"static_cast<uint32_t>[(]arguments_layout[.]Built[(][)][)], (sway_flags [^,]+), std::bit_cast<uint32_t>[(]shared[.]rt_sway_range[)]", "the dispatch's flags"),
      "asked": cut(compact, r"else if [(]([^\n]+DRAW_UNIT[^\n]+)[)] [{]\n", "the shader's test"),
      "read": cut(compact, r"!InViewRange[(]asfloat[(]place[)], sway_view\[2\], (f16tof32[(][^)]+[)])[)];\n", "the shader's units range"),
      "sea": cut(core, r"runtime[.]positions = [{]\n[^;]+?[.]size = [{]render_size\[0\], render_size\[1\], (.+?),\n", "rt_positions' sea"),
      "screen": cut(screen, r"settings[.]light_range = ([^;]+);", "the screen-space lights' range").replace(
          "settings.units_per_metre", f"""({cut(screen, r"settings[.]units_per_metre = ([^;]+);", "the screen-space lights' scale")})"""),
      "eye": cut(helper, r"if [(]eye_\[3\] != 0[.]f[)] constants->eye\[3\] = ([^;]+);", "the scale the shaders get"),
      "shader_units": cut(camera, r"static float UnitsPerMetre[(][)] [{]\n  return ([^;]+);", "the shaders' UnitsPerMetre"),
      "units": cut(helper, r"static float UnitsPerMetre[(][^\n]+\n    return ([^;]+);", "UnitsPerMetre"),
      "limit": cut(helper, r"static constexpr float (NO_RANGE_LIMIT = [^;]+);", "the longest range"),
      "bounce": cut(helper, r"const float bounce_range = (std::clamp[^;]+);", "the bounce's range"),
      "reflection": cut(helper, r"const float reflection_range = (std::clamp[^;]+);", "the reflections' range"),
      "path_ambient": cut(helper, r"reuse_reach_ : (std::clamp[(]shared[.]rt_ambient_range[^\n]+),\n", "the paths' AO range"),
      "ambient": cut(helper, r"(std::clamp[(]ambient_range, .+?, AMBIENT_RANGE_MAX[)])", "the AO's range (trace and denoiser alike)"),
  }
  options.folder.mkdir(parents=True, exist_ok=True)
  for name, text in parts.items():
    (options.folder / f"{name}.inc").write_text(text + "\n", encoding="utf-8")
  program = options.folder / "campaign_ranges.exe"
  subprocess.run([options.clang, "--target=x86_64-pc-windows-msvc", "/nologo", "/std:c++20", "/EHsc", "/Od", "/MT", "/DNOMINMAX", "/W3",
                  f"/I{options.folder}", str(HERE / "tests.cpp"), f"/Fo{options.folder}\\", f"/Fe{program}"], check=True)
  sys.exit(subprocess.run([str(program)], timeout=60).returncode)


if __name__ == "__main__":
  main()
