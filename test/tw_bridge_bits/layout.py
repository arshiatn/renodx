# layout.py <repo root> <output folder>: layout.cpp and turns.cpp against dlaa_bridge.h in both builds (no code made, about 10 s), then
# against a copy of the header with each planted fault, which must not compile. Exit 0 PASS, 1 FAIL, 2 INVALID (a fault not planted).
import pathlib
import re
import subprocess
import sys

CLANG = "C:/Program Files/LLVM/bin/clang-cl.exe"
TARGETS = ("i686-pc-windows-msvc", "x86_64-pc-windows-msvc")
FAULTS = [
  ("v119's block read as v118's", "  if (version >= RT_LAYERS_VERSION) return sizeof(Shared);\n", ""),
  ("v118's block read as v116's", "  if (version >= RT_SEE_THROUGH_VERSION) return offsetof(Shared, rt_layer_corners);\n", ""),
  ("v116's block read as v114's", "  if (version >= RT_PIECES_VERSION) return offsetof(Shared, rt_see_through);\n", ""),
  ("v114's block read as v113's", "  if (version >= 114) return offsetof(Shared, rt_pieces);  // RT_LATE_TORCHES_VERSION's; v115: no bytes\n", ""),
  ("v113's block read as v111's", "  if (version >= RT_LATE_REFLECTION_VERSION) return offsetof(Shared, rt_late_torches);\n", ""),
  ("v111's block read as v107's", "  if (version >= RT_LATE_BOUNCE_VERSION) return offsetof(Shared, rt_late_reflection);  // v112: no bytes\n", ""),
  ("v107's block read as v105's", "  if (version >= 107) return offsetof(Shared, rt_late_material);  // v109: no bytes\n", ""),
  ("v105's block read as v100's", "  if (version >= 105) return offsetof(Shared, rt_smooth_edges);\n", ""),
  ("v100's block read as v96's", "  if (version >= 100) return offsetof(Shared, rt_added_count);\n", ""),
  ("v96's block read as v94's", "  if (version >= 96) return offsetof(Shared, fg_hud_alpha);\n", ""),
  ("v94's block read as v91's", "  if (version >= MOVING_VERSION) return offsetof(Shared, rr_last_camera);  // v95: no bytes\n", ""),
  ("v91's block read as v90's", "  if (version >= RT_BOUNCE_STRENGTH_VERSION) return offsetof(Shared, rt_moving_surface_count);\n", ""),
  ("the fog march's block read as v89's", "  if (version >= RT_FOG_MARCH_VERSION) return offsetof(Shared, rt_bounce_strength);\n", ""),
  ("v89's block read as v87's", "  if (version >= 89) return offsetof(Shared, rt_fog_march);\n", ""),
  ("v87's block read as v86's", "  if (version >= 87) return offsetof(Shared, rt_volume_sun_frame);  // v88: no bytes\n", ""),
  ("v86's block read as v84's", "  if (version >= 86) return offsetof(Shared, rt_volume_all);\n", ""),
  ("v84's block read as v83's", "  if (version >= 84) return offsetof(Shared, rt_ground_sums);  // v85: no bytes\n", ""),
  ("v83's block read as v82's", "  if (version >= 83) return offsetof(Shared, rt_room);\n", ""),
  ("v82's block read as v81's", "  if (version >= 82) return offsetof(Shared, rt_places);\n", ""),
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
  ("a field after v75's without a version", "  uint32_t rt_volume_fill = 0;", "  uint64_t rt_new = 0;\n  uint32_t rt_volume_fill = 0;"),
  ("a field after v76's without a version", "  uint64_t specular_f0 = 0;\n", "  uint64_t specular_f0 = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v86's without a version", "  uint32_t rt_ground_padding = 0;  // the block ends on 8 bytes\n", "  uint32_t rt_ground_padding = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v79's without a version", "  uint64_t rt_water_lobe = 0;\n", "  uint64_t rt_water_lobe = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v81's without a version", "  uint64_t rr_diffuse_albedo = 0;\n", "  uint64_t rr_diffuse_albedo = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v82's without a version", "  uint32_t set_exchange_end = 0;  // padding, the same end in both builds\n", "  uint32_t set_exchange_end = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v83's without a version", "  uint32_t rt_places_last = 0;\n", "  uint32_t rt_places_last = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v84's without a version", "  RtRefused rt_refused[RT_REFUSED] = {};\n", "  RtRefused rt_refused[RT_REFUSED] = {};\n  uint64_t rt_new = 0;\n"),
  ("padding before v84's entries", "  uint32_t rt_room_back = 0;        // what the traces up to this rt_frame let go of still meshes is back, their structures too\n", ""),
  ("a field after v94's without a version", "  uint64_t rt_moving_values = 0;\n", "  uint64_t rt_moving_values = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v96's without a version", "  uint32_t rr_last_guides_fill = 0;\n", "  uint32_t rr_last_guides_fill = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v100's without a version", "  uint32_t fg_hud_alpha_end = 0;  // 0 (the block ends on 8 bytes)\n", "  uint32_t fg_hud_alpha_end = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v111's without a version", "  uint32_t rt_late_bounce_fill = 0;\n", "  uint32_t rt_late_bounce_fill = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v113's without a version", "  uint32_t rt_late_reflection_fill = 0;\n", "  uint32_t rt_late_reflection_fill = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v114's without a version", "  uint32_t rt_late_torches_fill = 0;\n", "  uint32_t rt_late_torches_fill = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v105's without a version", "  RtAddedCorners rt_added_corners[RT_CAPTURES] = {};\n", "  RtAddedCorners rt_added_corners[RT_CAPTURES] = {};\n  uint64_t rt_new = 0;\n"),
  ("a field after v87's without a version", "  uint64_t rt_volume_torches[2] = {};\n", "  uint64_t rt_volume_torches[2] = {};\n  uint64_t rt_new = 0;\n"),
  ("a field after v89's without a version", "  float rt_smoke_brightness = 0.f;", "  uint64_t rt_new = 0;\n  float rt_smoke_brightness = 0.f;"),
  ("a field after the fog march's without a version", "  uint32_t rt_air_fill = 0;\n", "  uint32_t rt_air_fill = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v99's without a version", "  uint32_t rt_bounce_strength_fill = 0;\n", "  uint32_t rt_bounce_strength_fill = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v107's without a version", "  uint32_t rt_smooth_edges_end = 0;  // the block ends on 8 bytes\n", "  uint32_t rt_smooth_edges_end = 0;\n  uint64_t rt_new = 0;\n"),
  ("a field after v116's without a version", "  uint32_t rt_capture_rows[RT_CAPTURES] = {};\n", "  uint32_t rt_capture_rows[RT_CAPTURES] = {};\n  uint64_t rt_new = 0;\n"),
  ("padding before the handle", "  float rt_jitter[4] = {};\n", "  float rt_jitter[3] = {};\n"),
]
# turns.cpp's: the formula, and what the add-on names for a request.
TURN_FAULTS = [
  ("an older frame taken for the last one", "(frame + 1 == next) ? texture", "(frame < next) ? texture"),
  ("last frame's places written over", "Take(count, {ground.Before(frame), paths.Before(frame), water.Before(frame)});", "Take(count, {paths.Before(frame), water.Before(frame)});"),
  ("the water's not kept", "Take(count, {ground.Before(frame), paths.Before(frame), water.Before(frame)});", "Take(count, {ground.Before(frame), paths.Before(frame)});"),
  ("the trace compares with its own places", "trace_last = ground.Before(frame);\n    ground = {.texture = now, .frame = frame};", "ground = {.texture = now, .frame = frame};\n    trace_last = now;"),
  ("the reflections compare with this frame's light", "      water_kept = water_softer;\n      return reflect_last;\n", "      water_kept = water_softer;\n"),
  ("a water kept whose request never went", "    water_kept = false;\n    water_softer = light_first && kept;", "    water_kept = water_softer = light_first && kept;"),
]


def compiles(root, include, target, file="layout.cpp"):
  result = subprocess.run([CLANG, f"--target={target}", "/nologo", "/std:c++20", "/W3", "/DNOMINMAX", "-fsyntax-only", "/I", str(include),
                           "/clang:-fconstexpr-steps=20000000", str(root / "test/tw_bridge_bits" / file)], capture_output=True, text=True)
  return result.returncode == 0, (result.stdout + result.stderr).strip()


def main(root, out):
  header = root / "src/games/twattila"
  failed = False
  for file, name in (("layout.cpp", "the layout"), ("turns.cpp", "the places' turns")):
    for target in TARGETS:
      good, text = compiles(root, header, target, file)
      print(f"{'PASS' if good else 'FAIL'}: {name}, {target}")
      if not good:
        print(text[:2000])
        failed = True
  source = (header / "dlaa_bridge.h").read_text(encoding="utf-8")
  # The number moves with each merge: read here. The fault is the number before the last field's, no lower: another constant's own
  # assertion (RT_UNIFIED_PATHS) would answer for the block's. In the copies the poses' version is lowered for the same reason.
  version = re.search(r"^constexpr uint32_t VERSION = \w+;", source, re.M).group()
  fields = re.search(r"if \(version >= (\w+)\) return sizeof\(Shared\);", source).group(1)
  source = re.sub(r"^(constexpr uint32_t RT_SET_POSES_VERSION) = \d+;", r"\1 = 45;", source, flags=re.M)
  faults = [*FAULTS, ("the fields without their version", version, f"constexpr uint32_t VERSION = {fields} - 1;")]
  faults = [(*fault, "layout.cpp") for fault in faults] + [(*fault, "turns.cpp") for fault in TURN_FAULTS]
  for index, (name, old, new, file) in enumerate(faults):
    if source.count(old) != 1:
      print(f"INVALID: {name}: its text is there {source.count(old)} times")
      return 2
    include = out / f"fault_{index}"
    include.mkdir(parents=True, exist_ok=True)
    (include / "dlaa_bridge.h").write_text(source.replace(old, new), encoding="utf-8")
    for target in TARGETS:
      good, text = compiles(root, include, target, file)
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
