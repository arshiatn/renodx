# Whose cluster templates take the room first (rt_d3d12.hpp Record; R-2939): each set's own, the grass's last, then the second ones for men who
# may be cut. The helper's own lines, cut out and compiled over template_order.cpp's made draws. No graphics card.
# Then their sizes (NewTemplates, TakeTemplateSizes): a second one beside sized templates leaves the places as they are and no draw takes it
# until its answer is back.
# PLANTED, must fail: the second ones taken at their set's first draw; the places back at the driver's most; a draw takes it at once; a draw without one names
# template 0, another set's (on the card a stranger's cluster over its neighbours: tested here alone); a set that stands from triangles on a
# full card gets templates; a cloth set's templates made as a solid's.
# Usage: python -I template_order.py <build folder> [--clang <clang-cl.exe>] [--root <repo root whose src is read, default this one>]
# Compiles: run it inside tools/tw's build lock. Exit 0 PASS.
import argparse
import pathlib
import re
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
PARTS = {
    "pending": r"\n(  struct PendingSetFree [{]\n.+?\n  [}];\n)",
    "give": r"\n(  void GiveTemplates[(].+?\n  [}]\n  void FreeTemplates[(].+?\n  [}]\n)",
    "words": r"\n(  static constexpr uint32_t RECORD_MASKED = 1;.+?\n  static constexpr D3D12_RAYTRACING_GEOMETRY_FLAGS GeometryFlags[(].+?\n  [}]\n)",
    "record_flags": r"\n(  static uint32_t RecordFlags[(].+?\n  [}]\n)",
    "draws": r"\n(    const auto draw_flags = [^\n]+\n)",
    "loops": r"\n(    // Before the draws' loop below.+?\n)#endif\n    const auto skip_for_pools",
    "new": r"\n(  SizeRequest NewTemplates[(].+?\n  [}]\n)",
    "take": r"\n(  void TakeTemplateSizes[(].+?\n  [}]\n)",
    "picked": r"templated_run [?] set[.]places[.]blocks : 0u, ([^\n]+),\n",
}
OWN = "          add_templates(draw.set, set, first_template, set.template_flags, masked && static_cast<bool>(set.micromaps));\n"
AT_FIRST_DRAW = """          if (Severed(draw.flags) && template_builds + set.clusters <= TEMPLATE_BUILDS && free_templates_.Take(set.clusters, &set.twin_first)) {
            twinned_sets.push_back(&set);
            size_requests.push_back(NewTemplates(draw.set, &set, true));
            add_templates(draw.set, set, set.twin_first, GeometryFlags(0u, true), false);
          }
"""
STANDS = "        if (full_card_requests_ != 0 && !room_opening && stood_in_.sets.contains(draw.set)) continue;\n"
FITS = "      set->twin_fits = !set->places.asked;\n"
PLANTS = {  # form: part, text, planted
    "planted": ("loops", OWN, OWN + AT_FIRST_DRAW),
    "full_card": ("loops", STANDS, ""),
    "back_at_most": ("new", FITS, FITS + "      set->places = WorstPlaces(set->clusters, cluster_most_blocks_);\n"),
    "too_early": ("new", FITS, "      set->twin_fits = true;\n"),
    "cloth_as_solid": ("draws", "RecordFlags({.flags = flags}, ", "RecordFlags({.flags = flags & ~dlaa_bridge::RT_THIN}, "),
    "none_is_0": ("picked", "set.twin_first : UINT32_MAX", "set.twin_first : 0u"),
}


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
  for form, (name, text, _) in PLANTS.items():
    if parts[name].count(text) != 1:
      sys.exit(f"FAIL the planted fault's line is not in the source once: {form}")
  codes = []
  for form in ("right", *PLANTS):
    part, old, new = PLANTS.get(form, ("", "", ""))
    folder = options.folder.resolve() / form
    folder.mkdir(parents=True, exist_ok=True)
    for name, text in parts.items():
      (folder / f"{name}.inc").write_text(text.replace(old, new) if name == part else text, encoding="utf-8", newline="\n")
    program = folder / "template_order.exe"
    subprocess.run([options.clang, "--target=x86_64-pc-windows-msvc", "/nologo", "/std:c++20", "/EHsc", "/Od", "/MT", "/W3", "/DNOMINMAX", f"/I{folder}", f"/I{options.root.resolve()}",
                    str(HERE / "template_order.cpp"), f"/Fo{folder}\\", f"/Fe{program}"], check=True)
    print(form, flush=True)
    codes.append(subprocess.run([str(program)], timeout=60).returncode)
  passed = codes == [0] + [1] * len(PLANTS)
  print("PASS" if passed else "FAIL", "template order: right", codes[0], "(0), planted", codes[1:], "(1 each)")
  sys.exit(0 if passed else 1)


if __name__ == "__main__":
  main()
