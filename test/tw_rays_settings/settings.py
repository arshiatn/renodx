# Each game's ray tracing asks for the same ReSTIR form (R-3080): a game's settings come from rt_scene.hpp's SettingsOf, or the game
# fills them itself and then names Balanced ReSTIR Light too: rt_core.hpp's own value is Basic (1), the games' is Ray Traced (2)
# [NV: RTXDI_BIAS_CORRECTION_RAY_TRACED]. Read in the sources, no compiler, no graphics card.
# Usage: python -I settings.py [<repo root, default this one>]. Every planted fault (the line left out, or Basic) must fail. Exit 0 PASS.
import pathlib
import re
import sys

ROOT = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[2]
OWN = r"[.]reuse_balanced = (\w+)"


def judge(sources):
  failures = []
  for game, text in sources.items():
    if re.search(r"rt_scene::SettingsOf[(]", text) or not re.search(r"[.]path_tracing = ", text):
      continue
    asked = re.findall(OWN, text)
    if asked != ["2"]:
      failures.append(f"{game} fills its ray tracing settings itself, Balanced ReSTIR Light: {asked or 'left at Basic'}")
  return failures


def main():
  sources = {}
  for folder in sorted((ROOT / "src" / "games").iterdir()):
    if folder.is_dir() and folder.name != "twattila":
      files = sorted(path for path in folder.iterdir() if path.suffix in (".cpp", ".hpp"))
      sources[folder.name] = "\n".join(path.read_text(encoding="utf-8", errors="replace") for path in files)
  failures = judge(sources)
  own = [game for game, text in sources.items() if re.search(OWN, text)]
  print(f"{len(sources)} games, their own settings: {', '.join(own) or 'none'}")
  for game in own:
    for name, new in (("left out", ""), ("Basic", ".reuse_balanced = 1")):
      if not judge({game: re.sub(OWN, new, sources[game])}):
        failures.append(f"planted fault passed: {game}, {name}")
  if not own:
    failures.append("no game with its own settings found: this test reads nothing")
  for line in failures:
    print("FAIL", line)
  print("FAIL" if failures else "PASS")
  return 1 if failures else 0


if __name__ == "__main__":
  sys.exit(main())
