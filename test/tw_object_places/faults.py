# The planted faults: object_places.hpp and rt_core.hpp with all of them, each behind tw_fault, given to one build by the compiler's
# file overlay. Run as `object_places_faults.exe fault <n> <bar>`: each must FAIL, `fault 0` must PASS.
# faults.py <repository> <out folder>: writes the two files and overlay.yaml.   faults.py --list: "<n> <bar> <what>" a line.
import json, pathlib, sys

PLACES, CORE = "object_places.hpp", "rt_core.hpp"
FAULTS = [
    # n, bar, what, file, text, text in its place
    (1, "B2", "a place not compared", PLACES, "if (found == nullptr && thing.mesh == mesh && SamePlace(thing.place, place)) {", "if (found == nullptr && thing.mesh == mesh && (tw_fault == 1 || SamePlace(thing.place, place))) {"),
    (2, "B2", "a new mesh's rows not written", CORE, "for (const Runtime::BuildRows& build : runtime.build_rows) WriteRows(native, build.texel, {&build.rows, 1});",
     "for (const Runtime::BuildRows& build : runtime.build_rows) { if (tw_fault != 2) WriteRows(native, build.texel, {&build.rows, 1}); }"),
    (3, "B2", "what was seen once stays", PLACES, "if (thing.first_frame == thing.last_frame) {", "if (tw_fault != 3 && thing.first_frame == thing.last_frame) {"),
    (4, "B2", "what moved stays", PLACES, "} else if (thing.moved_frame == thing.last_frame) {", "} else if (tw_fault != 4 && thing.moved_frame == thing.last_frame) {"),
    (5, "B2", "what is gone in view stays", PLACES, "} else if (view.Holds(box->box, PlaceRows(thing.place))) {", "} else if (tw_fault != 5 && view.Holds(box->box, PlaceRows(thing.place))) {"),
    (6, "B2", "only last frame's things are looked at", PLACES, "if (thing.last_frame == frame || !thing.boxed) return;", "if (thing.last_frame == frame || !thing.boxed || (tw_fault == 6 && thing.last_frame + 1 != frame)) return;"),
    (7, "B6", "the pivot in place of the box's middle", PLACES, "    for (size_t row = 0; row < own.size(); ++row) {\n      for (size_t axis = 0; axis < own.size(); ++axis) middle.point[row]",
     "    for (size_t row = 0; tw_fault != 7 && row < own.size(); ++row) {\n      for (size_t axis = 0; axis < own.size(); ++axis) middle.point[row]"),
    (8, "B2", "only what was drawn is sent", CORE, "    if (thing.alone_frame == runtime.frame) return;\n", "    if (thing.alone_frame == runtime.frame || (tw_fault == 8 && thing.last_frame != runtime.frame)) return;\n"),
    (9, "B3", "kept 300 frames", PLACES, "        if (thing.last_frame == frame) return false;\n", "        if (thing.last_frame == frame) return false;\n        if (tw_fault == 9 && thing.last_frame + 300 < frame) return true;\n"),
    (10, "B4", "the cut not asked", CORE, "PlaceObjects(native, camera, kept_cut);", "PlaceObjects(native, camera, tw_fault != 10 && kept_cut);"),
    (11, "B4", "a turn counted as a cut", CORE, "PlaceObjects(native, camera, kept_cut);", None),
    (12, "B5", "the drawn ones not counted", PLACES, "if (cut || count_ >= OBJECTS_TO_KEEP) {", "if (cut || count_ - (tw_fault == 12 ? tw_drawn(groups_, frame) : 0) >= OBJECTS_TO_KEEP) {"),
    (13, "B8", "the lines for an endless view left out", PLACES, "(std::abs(slope) < 1e-6f ? 1e6f : (-start / slope))", "((tw_fault != 13 && std::abs(slope) < 1e-6f) ? 1e6f : (-start / slope))"),
    (48, "B26", "a still mesh asks for the moving ones' room", CORE, "const bool cut_out_room = !(dynamic || sway) || ", "const bool cut_out_room = (tw_fault != 48 && !(dynamic || sway)) || "),
    (14, "B9", "a tiny first copy's mesh for the large ones, too", CORE, "if (smallest < SMALL && smallest > 0.f) {", "if (tw_fault != 14 && smallest < SMALL && smallest > 0.f) {"),
    (41, "B5", "the inverse's rows for the offsets from the eye", CORE, "(host.clip_relative ? camera.relative_inverse : camera.inverse_view_projection)", "(host.clip_relative ? (tw_fault == 41 ? camera.inverse_view_projection : camera.relative_inverse) : camera.inverse_view_projection)"),
    (42, "I", "the read-backs never taken", CORE, "      object_places::TakeReadbacks(native);\n", "      if (tw_fault != 42) object_places::TakeReadbacks(native);\n"),
    (15, "B10", "a mesh's range by its count of indices", CORE, "vertices = (index_format == DXGI_FORMAT_R16_UINT ? 65536u : 0u);", "vertices = (tw_fault == 15 ? arguments.index_count : (index_format == DXGI_FORMAT_R16_UINT ? 65536u : 0u));"),
    (16, "B10", "vertex buffers not watched", CORE, "      if (const auto meshes = runtime.mesh_buffers.find(dest.handle); meshes != runtime.mesh_buffers.end()) {", "      if (const auto meshes = runtime.mesh_buffers.find(dest.handle); tw_fault != 16 && meshes != runtime.mesh_buffers.end()) {"),
    (17, "B11", "a matrix not read taken as still", CORE, "dynamic = dynamic || other_camera || !world_object.read;", "dynamic = dynamic || other_camera || (tw_fault != 17 && !world_object.read);"),
    (18, "B12", "rows past one texture row", CORE, "    texels += size_t{width} * height;\n", "    texels += size_t{width} * (tw_fault == 18 ? 0 : height);\n"),
    (19, "B12", "mapped counts as written", PLACES, None, None),
    (20, "B12", "another level keeps the things", CORE, "  runtime.things.Clear();\n  runtime.mesh_ranges.clear();\n  runtime.new_sets.clear();",
     "  if (tw_fault != 20) runtime.things.Clear();\n  runtime.mesh_ranges.clear();\n  runtime.new_sets.clear();"),
    (21, "B13", "a new shape is a new thing", PLACES, "if (standing == 1 && found->last_frame + 1 == frame) {", "if (tw_fault != 21 && standing == 1 && found->last_frame + 1 == frame) {"),
    (22, "B14", "the pass's streams in the mesh's key", CORE, "uint64_t{first_corner}, uint64_t{vertex_count}", "uint64_t{first_corner} + (tw_fault == 22 ? world_object.vertex_slots : 0u), uint64_t{vertex_count}"),
    (23, "B17", "a mesh for each place", CORE, "      mix(world_object.place.shape);\n", "      mix(world_object.place.shape);\n      if (tw_fault == 23) mix(object_places::PlaceKey(world_object.place));\n"),
    (24, "B19", "the sky test by the flag", CORE, "(world_captures && capture.first_vertex >= world_first)) continue;", "(tw_fault == 24 ? (capture.flags & dlaa_bridge::RT_INSTANCED) != 0 : (world_captures && capture.first_vertex >= world_first))) continue;"),
    (25, "B20", "a new shape takes any thing at its point", PLACES, "if (standing == 1 && found->last_frame + 1 == frame) {", None),
    (26, "B21", "a full room counts from the next frame", CORE, "runtime.things.ForgetUndrawn(runtime.frame - 1);  // the frame just drawn", "runtime.things.ForgetUndrawn(runtime.frame - (tw_fault == 26 ? 0 : 1));  // the frame just drawn"),
    (27, "B22", "the view not known without a capture", CORE, "      if (!cascade_draw && runtime.settings.casters_out_of_view && runtime.main_view_frame != runtime.frame) {\n        if (const Camera* view = object_camera(); view != nullptr) {",
     "      if (tw_fault != 27 && !cascade_draw && runtime.settings.casters_out_of_view && runtime.main_view_frame != runtime.frame) {\n        if (const Camera* view = object_camera(); view != nullptr) {"),
    (28, "L", "a mask's scale not in the shape", CORE, "for (const MaskTransform::Register& constant : shader.mask_transform->registers) {\n        ComPtr<ID3D11Buffer> material;",
     "for (const MaskTransform::Register& constant : shader.mask_transform->registers) {\n        if (tw_fault == 28) break;\n        ComPtr<ID3D11Buffer> material;"),
    (29, "B14", "the pass's cut-off in the mesh's key", CORE, "MaskKey(read_mask_resource(), shader.mask_channel, nullptr, 0u) : 0ull", "MaskKey(read_mask_resource(), shader.mask_channel, tw_fault == 29 ? mask_limit : nullptr, 0u) : 0ull"),
    (30, "I", "its place not in the key of what is captured every frame", CORE, "  if (own_place) mix(*own_place);\n", "  if (own_place && tw_fault != 30) mix(*own_place);\n"),
    (31, "B11", "a run of instances taken as one thing", CORE, "&& (arguments.instance_count <= 1 || host.object_engine->scatter_shader != 0);", "&& (tw_fault == 31 || arguments.instance_count <= 1 || host.object_engine->scatter_shader != 0);"),
    (33, "B10", "a write beside a mesh drops what is unseen of it", CORE, "over_gone = known->second.gone && !known->second.reshaped;", "over_gone = known->second.gone && (tw_fault == 33 || !known->second.reshaped);"),
    (32, "B11", "a mesh's base vertex not in its key (CryEngine's)", CORE, "base_vertex = static_cast<uint32_t>(arguments.vertex_offset);", "base_vertex = (tw_fault == 32 ? 0u : static_cast<uint32_t>(arguments.vertex_offset));"),
    (34, "B10", "what waits stands there in a gone mesh's shape", CORE, "        if (!own_shape) {\n          thing.without_frame = runtime.frame;", None),
    (35, "B10", "a capture that no trace took counts", CORE, "  if (!traced) {\n    ForgetLostCaptures();", "  if (!traced && tw_fault != 35) {\n    ForgetLostCaptures();"),
    (36, "B10", "a mesh captured in this frame isn't there yet", CORE, "runtime.known.contains(mesh) || runtime.captured_keys.contains(mesh); });", "runtime.known.contains(mesh) || (tw_fault != 36 && runtime.captured_keys.contains(mesh)); });"),
    (37, "B13", "two signs turned are the same shape", PLACES, "  constexpr uint32_t SHIFT = 47;\n",
     "  constexpr uint32_t SHIFT = 47;\n  if (tw_fault == 37) {\n    std::array<uint64_t, 2> old = {};\n    std::memcpy(old.data(), bytes, sizeof(old));\n    for (const uint64_t value : old) key = (key ^ value) * 1099511628211ull;\n    return key;\n  }\n"),
    (39, "B11", "a mesh's base vertex not in its key (Unreal's)", CORE, "uint64_t{static_cast<uint32_t>(arguments.vertex_offset)}, uint64_t{first_instance}}) {", "uint64_t{tw_fault == 39 ? 0u : static_cast<uint32_t>(arguments.vertex_offset)}, uint64_t{first_instance}}) {"),
    (40, "B10", "a write beside a mesh and a lost capture drop what is unseen of it", CORE, "known->second.gone && (!known->second.reshaped || known->second.triangles == 0)) {\n      runtime.known.erase(known);", "known->second.gone && (tw_fault == 40 || !known->second.reshaped || known->second.triangles == 0)) {\n      runtime.known.erase(known);"),
    (43, "B10", "a rewritten mesh that waits is missing", CORE, "        if (!own_shape) {\n          thing.without_frame = runtime.frame;", None),
    (44, "B10", "a mesh written and then gone counts as rewritten", CORE, "        known->second.reshaped = false;\n", "        if (tw_fault != 44) known->second.reshaped = false;\n"),
    (45, "B11", "the index buffer still bound in a mesh's key without indices", CORE, "(INDEXED ? uint64_t{reinterpret_cast<uintptr_t>(index_buffer)} : 0ull)", "((INDEXED || tw_fault == 45) ? uint64_t{reinterpret_cast<uintptr_t>(index_buffer)} : 0ull)"),
    (46, "B5", "the list has no limit in a frame without a trace", CORE, "      && runtime.things.Count() >= object_places::OBJECTS_TO_KEEP) {", "      && tw_fault != 46 && runtime.things.Count() >= object_places::OBJECTS_TO_KEEP) {"),
    (47, "B24", "what a frame without a trace captured goes on into the next one", CORE, None, None),
    (48, "B23", "a scene that nobody draws stays", CORE, "internal::Enabled() && sceneless == internal::SCENE_GONE_FRAMES;", "internal::Enabled() && sceneless == internal::SCENE_GONE_FRAMES && tw_fault != 48;"),
    (49, "B10", "a mask written makes another mesh", CORE, "    seen.reshaped = true;  // the same mesh", "    seen.reshaped = tw_fault != 49;  // the same mesh"),
    # A mesh the helper has no room for (R-3017). S27: streams.cpp's.
    (50, "S27", "granted although it does not fit", CORE, "if (mesh.triangles > room.run[0] || mesh.corners > room.run[1] || left[0] == 0 || mesh.triangles > left[1] || mesh.corners > left[2]) {",
     None),
    (51, "B27", "an answer of an older capture counts", CORE, "if (known == runtime.known.end() || known->second.captured_frame != entry.frame) continue;",
     "if (known == runtime.known.end() || (tw_fault != 51 && known->second.captured_frame != entry.frame)) continue;"),
    (52, "B27", "a new mesh under a key not told", CORE, "      runtime.captures.back().flags |= dlaa_bridge::RT_NEW_MESH;\n", "      if (tw_fault != 52) runtime.captures.back().flags |= dlaa_bridge::RT_NEW_MESH;\n"),
    (53, "B27", "whether it stood there read after it is known anew", CORE, "        seen.over_old = over_old;\n", "        seen.over_old = over_old && tw_fault != 53;\n"),
    (54, "B27", "a request that nobody took is waited for", CORE, "        waiting->second.asked_frame = 0;\n", "        if (tw_fault != 54) waiting->second.asked_frame = 0;\n"),
    (55, "S27", "new ones go past the list", CORE, "  if (runtime.waiting.empty() || runtime.granted.contains(key)) return false;", None),
    (56, "S27", "without structures the pools' free places count", CORE, "          less(coming);\n          cut();\n", "          less(coming);\n          if (tw_fault == 56) less({room.left[0], room.left[1], room.left[2]});\n          cut();\n"),
    (57, "S27", "what is on its way isn't taken off", CORE, "for (const auto& sent : runtime.sent_stills) take(", "if (tw_fault != 57) for (const auto& sent : runtime.sent_stills) take("),
    (58, "S27", "one with a grant keeps its place in front", CORE, "  if (runtime.waiting.empty() || runtime.granted.contains(key)) return false;", None),
    (59, "S27", "the longest run as the whole room", CORE, "std::array<uint64_t, 3> left = {room.left[0], room.left[1], room.left[2]};",
     "std::array<uint64_t, 3> left = {room.left[0], (tw_fault == 59 ? room.run[0] : room.left[1]), room.left[2]};"),
    (60, "S27", "the longest run not looked at", CORE, "if (mesh.triangles > room.run[0] || mesh.corners > room.run[1] || left[0] == 0 || mesh.triangles > left[1] || mesh.corners > left[2]) {", None),
    (61, "S27", "the next cut and try do not wait for the last one's memory", CORE, "static_cast<int32_t>(room.back - runtime.room_cut_frame) >= 0;", "tw_fault == 61 || static_cast<int32_t>(room.back - runtime.room_cut_frame) >= 0;"),
    (62, "S27", "a rewritten one that waits is not placed", CORE, "    if (world_object.read || known == runtime.known.end() ||", "    if (tw_fault == 62 || world_object.read || known == runtime.known.end() ||"),
    (63, "S27", "captured once more and refused: counted as captured", CORE, "        seen.triangles = seen.triangles_before;\n", "        if (tw_fault != 63) seen.triangles = seen.triangles_before;\n"),
    (64, "S27", "nothing stands, not looked at", CORE, "      if (entry.stands == 0) {", "      if (entry.stands == 0 && tw_fault != 64) {"),
    (65, "S27", "a cut for room takes the kept instances of the meshes in view, too", CORE, "      runtime.room_cut = static_cast<uint32_t>(runtime.frame - runtime.room_drawn_before);\n",
     "      runtime.room_cut = static_cast<uint32_t>(runtime.frame - runtime.room_drawn_before);\n      if (tw_fault == 65) runtime.kept_frames = std::min(runtime.kept_frames, runtime.room_cut);\n"),
    # The helper's part: tests.cpp HelperFault.
    (101, "B6", "the claim asked for things of the list", None, None, None),
    (102, "B6", "RT_PLACE_LISTED not known to the helper", None, None, None),
    (103, "B7", "a mesh's mark only while it is placed", None, None, None),
    # The game's part: seen as long as the driver mixes up two stream outputs to one place in one submission (tests.cpp Frame).
    (104, "B24", "no present between two frames", None, None, None),
    (105, "B25", "another capture's read", None, None, None),
]
SHARED = {  # two faults in one text
    (CORE, "if (mesh.triangles > room.run[0] || mesh.corners > room.run[1] || left[0] == 0 || mesh.triangles > left[1] || mesh.corners > left[2]) {"):
        "if (tw_fault != 50 && ((tw_fault != 60 && mesh.triangles > room.run[0]) || mesh.corners > room.run[1] || left[0] == 0 || mesh.triangles > left[1] || mesh.corners > left[2])) {",
    (CORE, "  if (runtime.waiting.empty() || runtime.granted.contains(key)) return false;"):
        "  if (tw_fault == 58 && runtime.granted.contains(key)) runtime.waiting.at(key).last_frame = runtime.frame;\n"
        "  if (runtime.waiting.empty() || runtime.granted.contains(key) || (tw_fault == 55 && !runtime.waiting.contains(key))) return false;",
    (CORE, "        if (!own_shape) {\n          thing.without_frame = runtime.frame;"): "        if (tw_fault != 34 && (tw_fault == 43 || !own_shape)) {\n          thing.without_frame = runtime.frame;",
    (CORE, "PlaceObjects(native, camera, kept_cut);"): "PlaceObjects(native, camera, (tw_fault != 10 && kept_cut) || (tw_fault == 11 && tw_turned(camera.view_projection)));",
    (PLACES, "if (standing == 1 && found->last_frame + 1 == frame) {"): "if (tw_fault != 21 && (standing == 1 || (tw_fault == 25 && standing != 0)) && (found->last_frame + 1 == frame || tw_fault == 25) && found->last_frame != frame) {",
}
ADDED = """#pragma once

inline int tw_fault = 0;
inline bool tw_turned(const auto& now) {
  static auto before = now;
  const bool turned = now[12] * before[12] + now[13] * before[13] + now[14] * before[14] < 0.5f;
  before = now;
  return turned;
}
inline size_t tw_drawn(const auto& groups, unsigned long long frame) {
  size_t drawn = 0;
  for (const auto& [key, group] : groups) {
    for (const auto& thing : group.things) drawn += thing.last_frame == frame ? 1 : 0;
  }
  return drawn;
}
"""
if sys.argv[1] == "--list":
    for number, bar, what, *_ in FAULTS:
        print(number, bar, what)
    sys.exit(0)
repo, out = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2]).resolve()
source = repo / "src/games/twattila"
texts = {name: (source / name).read_bytes().decode("utf-8").replace("\r\n", "\n") for name in (PLACES, CORE)}
# 19: what a mapping leaves is known at once.
mapped = "content->second.valid = false;"
swaps = dict(SHARED)
for number, bar, what, name, text, new in FAULTS:
    if name and text and (name, text) not in SHARED:
        swaps[name, text] = new
if texts[PLACES].count(mapped) == 1:
    swaps[PLACES, mapped] = "content->second.valid = tw_fault == 19;"
else:
    sys.exit(f"fault 19: its text is {texts[PLACES].count(mapped)} times in {PLACES}")
# 47: Update's clearing of the captures, its lines from the first to the last.
first, last = "  internal::ForgetLostCaptures();\n", "  runtime.captured_vertices = 0;\n  runtime.world_vertices = internal::WORLD_BASE;\n"
if texts[CORE].count(first) != 1 or texts[CORE].count(last) != 1:
    sys.exit(f"fault 47: its lines are {texts[CORE].count(first)} and {texts[CORE].count(last)} times in {CORE}")
cleared = texts[CORE][texts[CORE].index(first):texts[CORE].index(last) + len(last)]
swaps[CORE, cleared] = f"  if (tw_fault != 47 || runtime.traced_frame + 1 == runtime.frame) {{\n{cleared}  }}\n"
swaps[PLACES, "#pragma once\n"] = ADDED
for (name, text), new in swaps.items():
    if texts[name].count(text) != 1:
        sys.exit(f"{texts[name].count(text)} times in {name}: {text}")
    texts[name] = texts[name].replace(text, new)
(out / "planted").mkdir(parents=True, exist_ok=True)
for name, text in texts.items():
    (out / "planted" / name).write_text(text, encoding="utf-8", newline="\n")
overlay = {"version": 0, "case-sensitive": "false", "use-external-names": "false", "roots": [
    {"name": str(source).replace("\\", "/"), "type": "directory", "contents": [
        {"name": name, "type": "file", "external-contents": str(out / "planted" / name).replace("\\", "/")} for name in texts]}]}
(out / "overlay.yaml").write_text(json.dumps(overlay, indent=1), encoding="utf-8")
print(len(FAULTS), "faults")
