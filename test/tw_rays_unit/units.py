# The bridge's one unit of length (dlaa_bridge.h Shared::metres_per_unit), host by host (R-2668): what each game's add-on
# sends, read from its source, through the helper's own UnitsPerMetre (cut out of rt_d3d12.hpp, compiled) and NRD's settings
# (nrd_d3d12.hpp), against the unit of the positions it traces (HOSTS, from its code). tests.cpp has the bars.
# A game with a bridge that HOSTS lacks fails: add it with its ray scene's unit. The planted faults: 0.01 beside a ray scene
# in metres (what Tales of Arise, Expeditions: Rome and R.U.S.E. sent until 2026-12-22), and a UnitsPerMetre turned over.
# WAITING: a game still sending 0.01, its fix on another branch: said, and a failure with --merged (after those merges).
# Usage: python -I units.py <build folder> --nrd <NRD's Include folder> [--clang <clang-cl.exe>] [--merged] [--games <repo root
# whose src/games is read, default this one>]. Compiles: run it inside tools/tw's build lock. No graphics card. Exit 0 PASS.
import argparse
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
HELPER = ROOT / "src/games/twattila/dlaa_helper"
# The positions' unit in metres where the game sends one number all along (every battle; the games without campaign maps).
# The two with a campaign map's own unit take it from their campaign_metre.
HOSTS = ("divinity2originalsindefinitive", "divinityoriginalsinenhanced", "expeditionsrome", "ruse", "rysesonofrome", "talesofarise",
         "twattila", "twpharaohdynasties", "twrome2", "twromeremastered", "twshogun2completeedition", "twthronesofbritannia",
         "twtroy", "twwarhammer", "twwarhammer2", "twwarhammer3")
FIXED_ELSEWHERE = {"talesofarise": "fix_tales_1222", "expeditionsrome": "fix_expeditions_1222", "ruse": "fix_ruse_1222"}
BRIDGE = re.compile(r"\bdlaa_bridge::")
SENT = re.compile(r"\bmetres_per_unit = ([^;]+);")
CENTIMETRES = ("0.01f", "static_cast<float>(ruse::ray_tracing::HELPER_METRES)")
CAMPAIGN = re.compile(r"1\.f / twattila::rt_scene::(?:internal::)?RangeScale\(\)")
CAMPAIGN_METRE = re.compile(r"\.campaign_metre = ([0-9.]+f)[,;]")


def fail(text):
  print("FAIL " + text)
  sys.exit(1)


def sources(folder):
  return "\n".join(path.read_text(encoding="utf-8", errors="replace") for path in sorted(folder.rglob("*"))
                   if path.suffix in (".cpp", ".hpp") and not {"tests", "attila64_plugin", "dlaa_helper"} & set(path.parts))


# (name, what it sends, its positions' unit in metres), C++ expressions.
def read_hosts(games, merged):
  found = {}
  for folder in sorted(path for path in games.iterdir() if path.is_dir()):
    # The shared files of twattila write the bridge's number into the block; what a game sends is in its addon.cpp there.
    text = (folder / "addon.cpp").read_text(encoding="utf-8", errors="replace") if folder.name == "twattila" else sources(folder)
    if (folder / "addon.cpp").exists() and BRIDGE.search(text):
      found[folder.name] = text
  if set(found) != set(HOSTS):
    fail(f"the games with a bridge are not HOSTS: new {sorted(set(found) - set(HOSTS))}, gone {sorted(set(HOSTS) - set(found))}")
  rows = []
  for name, text in found.items():
    sent = SENT.findall(text)
    if not sent:
      rows.append((name, "1.f", "1.f"))
    elif len(sent) == 1 and sent[0] in CENTIMETRES and name in FIXED_ELSEWHERE and not merged:
      print(f"WAITING {name}: sends {sent[0]} beside a ray scene in metres; the fix is on {FIXED_ELSEWHERE[name]}")
    elif len(sent) == 1 and CAMPAIGN.fullmatch(sent[0]):
      metre = CAMPAIGN_METRE.findall(text)
      if len(metre) != 1:
        fail(f"{name}: its campaign_metre is not one number: {metre}")
      rows += [(name + ", battle", "1.f / 1.f", "1.f"), (name + ", campaign map", f"1.f / {metre[0]}", f"1.f / {metre[0]}")]
    else:
      rows.append((name, sent[0] if sent[0] not in CENTIMETRES else "0.01f", "1.f"))
      if len(sent) != 1:
        fail(f"{name}: more than one metres_per_unit: {sent}")
  return rows


def main():
  parser = argparse.ArgumentParser()
  parser.add_argument("build", type=pathlib.Path)
  parser.add_argument("--nrd", required=True)
  parser.add_argument("--clang", default=r"C:\Program Files\LLVM\bin\clang-cl.exe")
  parser.add_argument("--merged", action="store_true")
  parser.add_argument("--games", type=pathlib.Path, default=ROOT)
  options = parser.parse_args()
  options.build.mkdir(parents=True, exist_ok=True)
  rows = read_hosts(options.games / "src/games", options.merged)

  helper = (HELPER / "rt_d3d12.hpp").read_text(encoding="utf-8")
  function = re.findall(r"^  static float UnitsPerMetre\(.*?^  }\n", helper, re.M | re.S)
  if len(function) != 1:
    fail("rt_d3d12.hpp has no single UnitsPerMetre")
  # Every length of the rays that NRD's constant makes goes through it: a second reader of the field would need its own row.
  if len(re.findall(r"\bmetres_per_unit\b", re.sub(r"//.*", "", helper))) != function[0].count("metres_per_unit"):
    fail("rt_d3d12.hpp reads metres_per_unit outside UnitsPerMetre")
  (options.build / "rt_recorder_build.h").write_text("#pragma once\n")
  (options.build / "hosts.h").write_text(
      "#pragma once\n// Written by units.py.\nconstexpr HostRow HOSTS[] = {\n"
      + "".join(f'    {{"{name}", {sent}, {positions}}},\n' for name, sent, positions in rows) + "};\n")
  whole = function[0]
  turned = whole.replace("1.f / shared.metres_per_unit", "shared.metres_per_unit")
  if turned == whole:
    fail("the planted fault does not apply to UnitsPerMetre")
  results = []
  for name, text in (("rays_unit", whole), ("rays_unit_turned", turned)):
    folder = options.build / name
    folder.mkdir(exist_ok=True)
    (folder / "units_per_metre.h").write_text("#pragma once\n// UnitsPerMetre of rt_d3d12.hpp, written by units.py.\n" + text)
    program = options.build / f"{name}.exe"
    subprocess.run([options.clang, "--target=x86_64-pc-windows-msvc", "/nologo", "/std:c++20", "/EHsc", "/Od", "/MT", "/DNOMINMAX",
                    f"/I{folder}", f"/I{options.build}", f"/I{HELPER}", f"-imsvc{options.nrd}", str(pathlib.Path(__file__).with_name("tests.cpp")),
                    f"/Fo{options.build / name}.obj", f"/Fe{program}"], check=True)
    results.append(subprocess.run([str(program)], capture_output=True, text=True, timeout=60))
  print(results[0].stdout, end="")
  caught = [line for line in results[1].stdout.splitlines() if line.startswith("FAIL") and "campaign map" in line]
  print(f"planted fault (UnitsPerMetre turned over): {len(caught)} campaign rows fail")
  if results[0].returncode != 0 or results[1].returncode != 1 or len(caught) == 0:
    fail("rays_unit")
  print("PASS rays_unit")


main()
