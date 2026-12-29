# Which cluster operations carry the opacity micromaps' flag (rt_d3d12.hpp; R-3326): the templates, their instances and the structure over
# all clusters, and the repaired clusters, built from triangles with their template's micromaps; not the other clusters built from triangles,
# which have none. The helper's own lines, cut out and compiled over flags.cpp's
# made driver. No graphics card.
# PLANTED, must fail: the room asked with the flag; the build with it while its room was asked without (it would write past its room: never on
# a card); the structure without it; the inputs lose it for good (the repaired clusters copy them); the flag for
# fast traces lost with it; the repaired clusters without it.
# Then the geometry flags of each kind (GeometryFlags, ClusterFlags; R-1613): a triangle handed to a ray once for smoke and cloth alone; and the word that says
# whether a structure may be updated in place (layout_word). PLANTED, must fail: cloth without the flag; a leaf with it; the word without the flags.
# Usage: python -I flags.py <build folder> [--clang <clang-cl.exe>] [--root <repo root whose src is read, default this one>] [--nvapi <folder>]
# Compiles: run it inside tools/tw's build lock. Exit 0 PASS.
import argparse
import pathlib
import re
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
NVAPI = "build/downloads/nvapi/r620_51e5aae4/extracted/nvapi-51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e"
PARTS = {
    "buffers": r"\n(  static constexpr size_t CLUSTER_ROOM_SWAY = [^\n]+\n  static constexpr size_t CLUSTER_ROOM_BUFFERS = [^\n]+\n)",  # how many the room has
    "runs": r"\n(  static constexpr size_t CLUSTER_BLASES = [^\n]+\n  static constexpr size_t CLUSTER_RUNS = [^\n]+\n)",
    "inputs": r"\n(      clas_inputs_ = [{]\n.+?\n)      // The test's limit after the operations' own",
    "allow": r"\n(      const auto allow_micromaps = .+?\n      [}];\n)",
    "count": r"\n(  static void SetRunCount[(].+?\n  [}]\n)",
    "question": r"\n(  \[\[nodiscard\]\] NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INPUTS SizeQuestionInputs[(].+?\n  [}]\n)",
    "without": r"\n(  bool ClusterRequirements[(].+?\n)  // Room for `room` clusters a frame",
    "size": r"\n(  bool SizeClusterRoom[(].+?\n  [}]\n)",
    "use": r"\n(    clas_inputs_ = made->clas_inputs;\n.+?\n    repair_inputs_ = [^\n]+\n)",
    "built": r"\n(    auto built_inputs = [^\n]+\n    if [^\n]+\n[^\n]+\n    [}]\n)",
    "run": r"\n(    const auto run_of = .+?\n    [}];\n)",
    "batch": r"\n(    const auto built_batch = .+?\n    [}];\n)",
    "words": r"\n(  static constexpr uint32_t RECORD_MASKED = 1;.+?\n  static constexpr D3D12_RAYTRACING_GEOMETRY_FLAGS GeometryFlags[(].+?\n  [}]\n)",
    "record_flags": r"\n(  static uint32_t RecordFlags[(].+?\n  [}]\n)",
    "cluster_flags": r"\n(  static constexpr NvU32 ClusterFlags[(].+?\n  [}]\n)",
    "severed": r"\n(      const auto severed_solid = .+?\n      [}];\n)",
    "captured": r"\n(        const D3D12_RAYTRACING_GEOMETRY_FLAGS geometry_flags =\n[^\n]+\n)",
    "layout": r"\n(          const uint64_t layout_word = [^\n]+\n)",
    "draws": r"\n(    const auto draw_flags = [^\n]+\n)",
}
TAKEN = {  # what the lists run with them, no part of the lines above, and how often it stands there
    r"_DESC clas_desc = [{]\n +[.]inputs = built_inputs,\n": 1,
    r"_DESC repair_desc = [{]\n +[.]inputs = repair_inputs_,\n": 1,
    r"_DESC blas_desc = [{]\n +[.]inputs = write_set->cluster_blas_inputs,\n": 1,
    r"_INPUTS slice = write_set->cluster_blas_inputs;\n": 1,  # one call each, where the driver refuses the three at once
    r"[.]cluster_blas_inputs = (?:first|set)[.]cluster_blas_inputs;\n": 2,  # both sets run with the same
    r"\n        auto instantiate_inputs = instantiate_inputs_;\n": 1,
    r"_DESC templates_desc = [{]\n +[.]inputs = template_inputs_,\n": 2,  # a recording's load, a request
    r"[.]inputs = SizeQuestionInputs[(][)],\n": 1,
    r"\bbuilt_inputs = ": 3,  # nothing puts the flag back behind the room's question: the others are the run that fits, copies of them (run_of)
    r"\bbuilt_inputs = run_of[(]built_fit[)];": 1,
    r"\bbuilt_inputs = run_of[(]built_fit, card_grants[.]built_triangles[)];": 1,  # a full card's
    r"\bbuilt_inputs[.]flags\b": 0,
    r"[.]baseGeometryIndexAndFlags = (?:cluster_count [|] cluster_flags|ClusterFlags[(]flags[)]),\n": 2,  # the captures' clusters, the templates
    r"[.]baseGeometryIndexAndFlags\b": 2,
    r"[.]opacityMicromapArray = ": 1,  # TemplateArguments: the captures' clusters name no micromap
    # Every cluster operation is one of those above. A new one: its flag, and its room asked with the same inputs, belong into this test.
    r"NvAPI_D3D12_RaytracingExecuteMultiIndirectClusterOperation[(]": 7,
}
# rt_compact's clusters built from triangles name no micromap either (the last word: rt_sway's mark, which that takes out), its repaired ones do.
COMPACT = "cluster_args.Store4(arguments + 48u, uint4(0u, 0u, 0u, "
REPAIRED = "cluster_args.Store4(repair + 48u, with_micromaps ? uint4(micromaps.xy, "
PLANTS = {  # form: part, text, planted
    "room_with": ("size", "ClusterRequirements(WithoutMicromaps(made->clas_inputs), ", "ClusterRequirements(made->clas_inputs, "),
    "build_with": ("built", "auto built_inputs = WithoutMicromaps(clas_inputs_);", "auto built_inputs = clas_inputs_;"),
    "structure_without": ("size", "made->blas_inputs = scene_sets_[0].cluster_blas_inputs;", "made->blas_inputs = WithoutMicromaps(scene_sets_[0].cluster_blas_inputs);"),
    "lost_for_good": ("size", "made->clas_inputs = clas_inputs_;", "made->clas_inputs = WithoutMicromaps(clas_inputs_);"),
    "speed_lost": ("without", "inputs.flags & ~NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_ALLOW_OMM",
                   "NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_NONE"),
    "cloth_not_once": ("words", "(RECORD_SMOKE | RECORD_THIN)", "RECORD_SMOKE"),
    "leaf_once": ("words", "? D3D12_RAYTRACING_GEOMETRY_FLAG_NONE : ", "? D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION : "),
    "layout_corners": ("layout", " | (uint64_t{static_cast<uint32_t>(geometry_flags)} << 32)", ""),
    "repair_without": ("size", "made->repair_inputs = repair_inputs(made->repairs);", "made->repair_inputs = WithoutMicromaps(repair_inputs(made->repairs));"),
}


def main():
  parser = argparse.ArgumentParser()
  parser.add_argument("folder", type=pathlib.Path)
  parser.add_argument("--clang", default=r"C:\Program Files\LLVM\bin\clang-cl.exe")
  parser.add_argument("--root", type=pathlib.Path, default=HERE.parents[1])
  parser.add_argument("--nvapi", type=pathlib.Path)
  options = parser.parse_args()
  helper = (options.root / "src/games/twattila/dlaa_helper/rt_d3d12.hpp").read_text(encoding="utf-8")
  parts = {}
  for name, pattern in PARTS.items():
    found = re.findall(pattern, helper, re.S)
    if len(found) != 1:
      sys.exit(f"FAIL {name}: {len(found)} places in the source, one expected")
    parts[name] = found[0]
  for pattern, times in TAKEN.items():
    if (found := len(re.findall(pattern, helper))) != times:
      sys.exit(f"FAIL the lists take other inputs: {pattern} {found} times, {times} expected")
  compact = (options.root / "src/games/twattila/dlaa_helper/rt_compact.cs_6_5.hlsl").read_text(encoding="utf-8")
  if compact.count(COMPACT) != 1:
    sys.exit("FAIL rt_compact's clusters built from triangles may name a micromap: then their build and its room need the flag")
  if compact.count(REPAIRED) != 1:
    sys.exit("FAIL rt_compact's repaired clusters name their template's micromaps in another form")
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
    program = folder / "flags.exe"
    subprocess.run([options.clang, "--target=x86_64-pc-windows-msvc", "/nologo", "/std:c++20", "/EHsc", "/Od", "/MT", "/W3", "/DNOMINMAX", f"/I{folder}",
                    f"/I{options.root.resolve()}", f"-imsvc{options.nvapi or options.root.resolve() / NVAPI}", str(HERE / "flags.cpp"), f"/Fo{folder}\\", f"/Fe{program}"], check=True)
    print(form, flush=True)
    codes.append(subprocess.run([str(program)], timeout=60).returncode)
  passed = codes == [0] + [1] * len(PLANTS)
  print("PASS" if passed else "FAIL", "cluster flags: right", codes[0], "(0), planted", codes[1:], "(1 each)")
  sys.exit(0 if passed else 1)


if __name__ == "__main__":
  main()
