# layout.py <repo root> <output folder>: layout.cpp against dlaa_bridge.h in both builds (no code made, about 5 s), then against a
# copy of the header with each planted fault, which must not compile. Exit 0 PASS, 1 FAIL, 2 INVALID (a fault not planted).
import pathlib
import re
import subprocess
import sys

CLANG = "C:/Program Files/LLVM/bin/clang-cl.exe"
TARGETS = ("i686-pc-windows-msvc", "x86_64-pc-windows-msvc")
FAULTS = [
  ("v82's block read as v81's", "  if (version >= 82) return sizeof(Shared);\n", ""),
  ("v81's block read as v79's", "  if (version >= 81) return offsetof(Shared, set_exchange);\n", ""),
  ("v79's block read as v77's", "  if (version >= 79) return offsetof(Shared, rr_diffuse_albedo);\n", ""),
  ("v77's block read as v76's", "  if (version >= 77) return offsetof(Shared, rt_water_lobe);  // v78: no bytes\n", ""),
  ("v76's block read as v75's", "  if (version >= 76) return offsetof(Shared, rt_vertex_values);\n", ""),
  ("v75's block read as v74's", "  if (version >= 75) return offsetof(Shared, specular_f0);\n", ""),
  ("v74's block read as v73's", "  if (version >= 74) return offsetof(Shared, rt_volume_light);\n", ""),
  ("v73's block read as v72's", "  if (version >= 73) return offsetof(Shared, rt_capture_cutoffs);\n", ""),
  ("v72's block read as v71's", "  if (version >= 72) return offsetof(Shared, rt_bodies_texture);\n", ""),
  ("v71's block read as v69's", "  if (version >= 71) return offsetof(Shared, rt_late_depth);\n", ""),
  ("v69's block read as v68's", "  if (version >= 69) return offsetof(Shared, fg_haze);  // v70: no bytes\n", ""),
  ("v68's block read as v67's", "  if (version >= 68) return offsetof(Shared, fsr_masks);\n", ""),
  ("v67's block read as v65's", "  if (version >= 67) return offsetof(Shared, rt_smoke_map);\n", ""),
  ("v65's block read as v46's", "  if (version >= 65) return offsetof(Shared, rt_sun_share);  // v66: no bytes\n", ""),
  ("v46's block read as v43's", "  if (version >= 46) return offsetof(Shared, fg_world);  // v64: no bytes\n", ""),
  ("v43's block read as v42's", "  if (version >= 43) return offsetof(Shared, rt_light_total);  // v44, v45: no bytes\n", ""),
  ("v42's block read as v43's", "return offsetof(Shared, rt_eye);  // v42", "return sizeof(Shared);  // v42"),
  ("a field before the block's end", "  float rt_eye[4] = {};\n", "  uint32_t rt_new[2] = {};\n  float rt_eye[4] = {};\n"),
  ("a field after v65's without a version", "xyz, w 0 (v67's handles start on 8 bytes)\n", "\n  uint64_t rt_new = 0;\n"),
  ("a field after v67's without a version", "  uint64_t rt_sun_share_tint = 0;\n", "  uint64_t rt_sun_share_tint = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v68's without a version", "  uint64_t rt_smoke_views = 0;\n", "  uint64_t rt_smoke_views = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v69's without a version", "  uint32_t fsr_inputs = 0;\n", "  uint32_t fsr_inputs = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v71's without a version", "  uint32_t fg_haze_end = 0;  // 0 (the block ends on 8 bytes)\n", "  uint32_t fg_haze_end = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v72's without a version", "  uint32_t rt_late_fill = 0;\n", "  uint32_t rt_late_fill = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v73's without a version", "  uint32_t rt_bodies_end = 0;  // the block ends on 8 bytes\n", "  uint32_t rt_bodies_end = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v74's without a version", "  float rt_compact_cutoffs[RT_COMPACT_DRAWS] = {};\n", "  float rt_compact_cutoffs[RT_COMPACT_DRAWS] = {};\n  uint64_t rt_new = 0;\n"),
  ("a field after v75's without a version", "  uint32_t rt_volume_fill = 0;\n", "  uint32_t rt_volume_fill = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v76's without a version", "  uint64_t specular_f0 = 0;\n", "  uint64_t specular_f0 = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v77's without a version", "  uint32_t rt_capture_values[RT_CAPTURES] = {};\n", "  uint32_t rt_capture_values[RT_CAPTURES] = {};\n  uint64_t rt_new = 0;\n"),
  ("a field after v79's without a version", "  uint64_t rt_water_lobe = 0;\n", "  uint64_t rt_water_lobe = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v81's without a version", "  uint64_t rr_diffuse_albedo = 0;\n", "  uint64_t rr_diffuse_albedo = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v82's without a version", "  uint32_t set_exchange_end = 0;  // padding, the same end in both builds\n", "  uint32_t set_exchange_end = 0;\n  uint64_t rt_new = 0;\n"),
  ("padding before the handle", "  float rt_jitter[4] = {};\n", "  float rt_jitter[3] = {};\n"),
]


def compiles(root, include, target):
  result = subprocess.run([CLANG, f"--target={target}", "/nologo", "/std:c++20", "/W3", "/DNOMINMAX", "-fsyntax-only", "/I", str(include),
                           str(root / "test/tw_bridge_bits/layout.cpp")], capture_output=True, text=True)
  return result.returncode == 0, (result.stdout + result.stderr).strip()


def main(root, out):
  header = root / "src/games/twattila"
  failed = False
  for target in TARGETS:
    good, text = compiles(root, header, target)
    print(f"{'PASS' if good else 'FAIL'}: the layout, {target}")
    if not good:
      print(text[:2000])
      failed = True
  source = (header / "dlaa_bridge.h").read_text(encoding="utf-8")
  # The number moves with each merge: read here. The fault is the number before the last field's, no lower: another constant's own
  # assertion (RT_UNIFIED_PATHS) would answer for the block's. In the copies the poses' version is lowered for the same reason.
  version = re.search(r"^constexpr uint32_t VERSION = \d+;", source, re.M).group()
  fields = int(re.search(r"if \(version >= (\d+)\) return sizeof\(Shared\);", source).group(1))
  source = re.sub(r"^(constexpr uint32_t RT_SET_POSES_VERSION) = \d+;", r"\1 = 45;", source, flags=re.M)
  faults = [*FAULTS, ("the fields without their version", version, f"constexpr uint32_t VERSION = {fields - 1};")]
  for index, (name, old, new) in enumerate(faults):
    if source.count(old) != 1:
      print(f"INVALID: {name}: its text is there {source.count(old)} times")
      return 2
    include = out / f"fault_{index}"
    include.mkdir(parents=True, exist_ok=True)
    (include / "dlaa_bridge.h").write_text(source.replace(old, new), encoding="utf-8")
    for target in TARGETS:
      good, text = compiles(root, include, target)
      said = next((line.split("error: ", 1)[1] for line in text.splitlines() if "error: " in line and "static assertion" in line), None)
      if good or said is None:
        print(f"FAIL: planted {name}, {target}: {'compiles' if good else text[:500]}")
        failed = True
      else:
        print(f"  planted {name}, {target}: refused ({said[:110]})")
  print("FAIL" if failed else "PASS")
  return 1 if failed else 0


if __name__ == "__main__":
  sys.exit(main(pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])))
