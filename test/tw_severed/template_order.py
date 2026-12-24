# Whose cluster templates take the room first (rt_d3d12.hpp Record; R-2939): each set's own, the grass's last, then the second ones for men who
# may be cut. The helper's own lines, cut out and compiled over template_order.cpp's made draws. No graphics card.
# PLANTED, must fail: the second ones taken at their set's first draw.
# Usage: python -I template_order.py <build folder> [--clang <clang-cl.exe>] [--root <repo root whose src is read, default this one>]
# Compiles: run it inside tools/tw's build lock. Exit 0 PASS.
import argparse
import pathlib
import re
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
PARTS = {
    "ranges": r"\n(  struct Ranges [{]\n.+?\n  [}];\n)",
    "pending": r"\n(  struct PendingSetFree [{]\n.+?\n  [}];\n)",
    "give": r"\n(  void GiveTemplates[(].+?\n  [}]\n  void FreeTemplates[(].+?\n  [}]\n)",
    "draws": r"\n(    const auto masked_draw = .+?\n    const auto asked_draw = [^\n]+\n)",
    "loops": r"\n(    // Before the draws' loop below.+?\n)#endif\n    for [(]const auto \[templated_run",
}
OWN = "          add_templates(draw.set, set, first_template, asked, masked && set.micromaps);\n"
AT_FIRST_DRAW = """          if (Severed(draw.flags) && template_builds + set.clusters <= TEMPLATE_BUILDS && free_templates_.Take(set.clusters, &set.twin_first)) {
            twinned_sets.push_back(&set);
            size_requests.push_back(NewTemplates(draw.set, &set, true));
            add_templates(draw.set, set, set.twin_first, true, false);
          }
"""


def main():
  parser = argparse.ArgumentParser()
  parser.add_argument("folder", type=pathlib.Path)
  parser.add_argument("--clang", default=r"C:\Program Files\LLVM\bin\clang-cl.exe")
  parser.add_argument("--root", type=pathlib.Path, default=HERE.parents[1])
  options = parser.parse_args()
  helper = (options.root / "src/games/twattila/dlaa_helper/rt_d3d12.hpp").read_text(encoding="utf-8")
  parts = {}
  for name, pattern in PARTS.items():
    found = re.findall(pattern, helper, re.S)
    if len(found) != 1:
      sys.exit(f"FAIL {name}: {len(found)} places in the source, one expected")
    parts[name] = found[0]
  if parts["loops"].count(OWN) != 1:
    sys.exit("FAIL the planted fault's line is not in the source once")
  codes = []
  for form in ("right", "planted"):
    folder = options.folder.resolve() / form
    folder.mkdir(parents=True, exist_ok=True)
    for name, text in parts.items():
      (folder / f"{name}.inc").write_text(text.replace(OWN, OWN + AT_FIRST_DRAW) if form == "planted" else text, encoding="utf-8", newline="\n")
    program = folder / "template_order.exe"
    subprocess.run([options.clang, "--target=x86_64-pc-windows-msvc", "/nologo", "/std:c++20", "/EHsc", "/Od", "/MT", "/W3", f"/I{folder}", f"/I{options.root.resolve()}",
                    str(HERE / "template_order.cpp"), f"/Fo{folder}\\", f"/Fe{program}"], check=True)
    print(form, flush=True)
    codes.append(subprocess.run([str(program)], timeout=60).returncode)
  passed = codes == [0, 1]
  print("PASS" if passed else "FAIL", "template order: right", codes[0], "(0), planted", codes[1], "(1)")
  sys.exit(0 if passed else 1)


if __name__ == "__main__":
  main()
