"""The calls around rt_materials_wait.hpp as they ship (R-2987), read from the sources: each once as it is, and once more with the fault
that leaves it out, which must be told. What only a play can show stands in tests.cpp's model.
lines.py <repository>"""
import pathlib
import re
import sys

code = pathlib.Path(sys.argv[1]) / "src/games/twattila"
MAIN, SCENE, CORE, TABLE = "dlaa_helper/main.cpp", "dlaa_helper/rt_d3d12.hpp", "rt_core.hpp", "rt_material_table.hpp"
sources = {name: (code / name).read_text(encoding="utf-8").replace("\r\n", "\n") for name in (MAIN, SCENE, CORE, TABLE)}


def body(text, head):
    """From the line `head` to its function's closing brace."""
    if text.count(head) != 1:
        sys.exit(f"{text.count(head)} times: {head}")
    start = text.index(head)
    indent = re.match(" *", head).group()
    return text[start:re.compile(f"\n{indent}}}").search(text, start).end()]


def told_first(text):
    lines = [line.strip() for line in text.split("\n")]
    steps = [index for index, line in enumerate(lines) if line.endswith("++shared->rt_device;")]
    return len(steps) >= 3 and all(lines[index - 1] == "publish_room(false);" for index in steps)


def in_order(text, *parts):
    places = [text.find(part) for part in parts]
    return -1 not in places and places == sorted(places)


TRACE_MASK = "~(twattila::dlaa_bridge::RT_DI_UNIFIED | twattila::dlaa_bridge::RT_DI_UNIFIED_EXPECTED)"
EXPECTED = "(di_flags & dlaa_bridge::RT_DI_UNIFIED_EXPECTED) != 0"
ROOM_KEPT = "hit_textures_.SetRoomKept(paths_room_, (paths_room_ != 0 ? VIDEO_ROOM_KEPT : 0u));"
TORCHES_NRD = "\n            || (shared.rt_di_flags & dlaa_bridge::RT_DI_NRD) != 0) {"
TORCHES = "          paths_room_ += TorchBytesToCome(shared, version);\n"
LEAVING = "|| !(scene_sets_[1].tlas || last_scene_making_.valid() || LastSceneLeaving())"
COMES_BACK = "+ (paths_room_ != 0 ? paths_room_ + (VIDEO_ROOM_KEPT - VIDEO_ROOM_FLOOR) : 0u)) {"
DECIDE = "materials_wait_.Decide(paths_room_ != 0 && !hit_materials_.Made()) != waited) {"
WAIT_ENDS = "if (waited && !hit_materials_refused_ && room < FirstMaterialBytes() + VIDEO_ROOM_KEPT) {"
STALE = "    stale_ = stale_ || (!on && !refused);\n"
FRESH = "    *fresh = on && (stale_ || helper != helper_);\n"
ADDED = "      for (const dlaa_bridge::RtAddedCorners& added : std::span(shared.rt_added_corners)"
COPIES = "    for (const auto& [first_corner, triangle, corner_triangles] : corner_copies) hit_materials_.CopyCorners(list, first_corner, triangle, corner_triangles);\n"
CLEARED = "      for (Mesh& mesh : std::views::values(meshes_)) mesh.has_corner_values = false;\n"
ERASED = "  std::erase_if(rt_material::surfaces.added_corners, [](const dlaa_bridge::RtAddedCorners& added) { return runtime.captured_keys.contains(added.key); });\n"
MARKED = "    for (const auto& added : request.materials.added_corners) {\n"
MARK_BACK = "        seen.held.corners = seen.corners_before;\n"
MAIN_VIEW = "\n          && (host.main_view == nullptr || host.main_view(native))) {\n        known->second.gone = true;\n"
SAID_OFF = "(hit_materials_.Made() || (materials_wait_.Began() && !hit_materials_refused_))"


def added_loop(text):
    """From the added meshes' loop to its closing brace."""
    start = text.index(ADDED)
    return text[start:text.index("\n      }\n", start)]


# What, the file, whether it holds, the fault: a line and what stands there instead.
CHECKS = (
    ("the word for the materials goes out before each new scene's number", MAIN, told_first,
     ("      publish_room(false);\n      ++shared->rt_device;", "      ++shared->rt_device;")),
    ("that word tells no trace as answered", MAIN, lambda text: "rt_trace_frame" not in body(text, "  const auto publish_room = [&](bool no_structures) {"),
     ("  const auto publish_room = [&](bool no_structures) {\n", "  const auto publish_room = [&](bool no_structures) {\n    shared->rt_trace_frame = 0;\n")),
    ("after a GPU reset ReSTIR PT is not expected any more", MAIN, lambda text: TRACE_MASK in text, (TRACE_MASK, "~twattila::dlaa_bridge::RT_DI_UNIFIED")),
    ("a stall leaves the materials out too", MAIN, lambda text: "const bool held_materials = !removed && scene->HeldHitMaterials();" in text,
     ("held_materials = !removed && scene", "held_materials = !removed && !stalled && scene")),
    ("the helper reads the bit in a trace, before it notes the trace as the last", SCENE,
     lambda text: in_order(text, "materials_wait_.BeginTrace(", EXPECTED, "unified_last_ = {.frame = shared.rt_frame"),
     (EXPECTED, "false")),
    ("the wait is decided before the materials are opened", SCENE,
     lambda text: in_order(text, "materials_wait_.Decide(", "      OpenHitMaterials(list, shared);", "&& OpenHitMaterials(list, shared);"),
     ("materials_wait_.Decide(", "static_cast<bool>(")),
    ("the first materials wait for ReSTIR PT on every card, whatever room it says", SCENE, lambda text: DECIDE in text,
     (DECIDE, DECIDE.replace("()) !=", "() && FreeVideoRoom().bytes < FirstMaterialBytes() + paths_room_ + VIDEO_ROOM_KEPT) !="))),
    ("materials that stand wait for nothing", SCENE, lambda text: DECIDE in text, (DECIDE, DECIDE.replace(" && !hit_materials_.Made()", ""))),
    ("nothing is opened while they wait", SCENE,
     lambda text: "if (hit_materials_refused_ || materials_wait_.Waits()) return false;" in body(text, "  bool OpenHitMaterials("),
     ("if (hit_materials_refused_ || materials_wait_.Waits())", "if (hit_materials_refused_)")),
    ("the add-on is told so", SCENE, lambda text: "TakesHitMaterials() const { return !hit_materials_refused_ && !material_pools_refused_ && !materials_wait_.Waits(); }" in text,
     (" && !material_pools_refused_ && !materials_wait_.Waits(); }", " && !material_pools_refused_; }")),
    ("a play's restored scene has no wait of the one before", SCENE, lambda text: text.count("    materials_wait_ = {};\n") == 1,
     ("    materials_wait_ = {};\n", "")),
    ("the add-on sends none while they are refused", CORE,
     lambda text: "(runtime.settings.path_tracing || runtime.settings.reflections), dlaa_bridge::RefusesHitMaterials(), &fresh)" in text,
     (", dlaa_bridge::RefusesHitMaterials(), &fresh)", ", false, &fresh)")),
    ("the helper's own word leaves the scene, a pause by the player does not", TABLE, lambda text: in_order(text, STALE, FRESH, "    stale_ = stale_ && !on;\n    on_ = on;\n"),
     ("(!on && !refused);\n    *fresh", "(!on);\n    *fresh")),
    ("a new scene is not stale", TABLE, lambda text: "    stale_ = false;\n" in body(text, "  void ForgetScene() {"), ("    stale_ = false;\n", "")),
    ("one captured behind its added values leaves the list before the request", CORE,
     lambda text: in_order(text, ERASED, "  const dlaa_bridge::TraceRequest request = {\n", "  const bool traced = dlaa_bridge::TraceScene(native, request);\n"), (ERASED, "")),
    ("a mesh holds its added values only once the request went", CORE, lambda text: in_order(text, "  if (traced) {\n    runtime.scene_gone = false;\n", MARKED), (MARKED, "    for (;;) {\n")),
    ("grass is given up for its values by a draw of the main view alone", CORE, lambda text: MAIN_VIEW in text, (MAIN_VIEW, ") {\n        known->second.gone = true;\n")),
    ("a refused capture leaves the mark of the mesh that stands", CORE,
     lambda text: in_order(text, "        const bool corners_before = seen.held.corners;\n", "          seen = {};\n", "        seen.corners_before = corners_before;\n", MARK_BACK),
     (MARK_BACK, "")),
    ("the added values are copied before the frame's draws ask for them, whatever was captured", SCENE,
     lambda text: in_order(text.partition("      list->ResourceBarrier(1, &back);\n    }\n")[2], ADDED, COPIES, '    CpuMark(L"instance descs");\n', "mesh.has_corner_values) ? hit_materials_.SurfaceNumber("),
     (COPIES, "")),
    ("all corners go in one round", SCENE, lambda text: text.count("hit_materials_.CornersCopied(list);") == 1 and text.count("hit_materials_.CopyCorners(") == 1,
     (COPIES, COPIES + COPIES)),
    ("a mesh with added values is not taken for a built one", SCENE, lambda text: "built_placed" not in added_loop(text),
     ("        corner_copies.push_back({added.first_corner, found->second.normal_offset, added.triangles});\n",
      "        corner_copies.push_back({added.first_corner, found->second.normal_offset, added.triangles});\n        built_placed.push_back({.key = added.key});\n")),
    ("materials made anew hold nobody's corners", SCENE, lambda text: in_order(body(text, "  bool OpenHitMaterials("), "|| !hit_materials_.Make(", CLEARED, "hit_materials_.UseRoom("), (CLEARED, "")),
    ("a cut-out built in the wait, and until they are there, can fade", SCENE, lambda text: SAID_OFF in body(text, "  [[nodiscard]] bool OmmsOff("), (SAID_OFF, "hit_materials_.Made()")),
    ("the ground's levels and the textures get the budget that leaves ReSTIR PT its room", SCENE,
     lambda text: in_order(text.partition("    paths_room_ = 0;\n")[2], "paths_room_ = PtBytesToCome(", ROOM_KEPT, "hit_materials_.OpenGround(", "ReadHitTextures(list"),
     (ROOM_KEPT, "hit_textures_.SetRoomKept(0u, 0u);")),
    ("NRD's for the torches and the paths is in that room, the torches' own ask too", SCENE,
     lambda text: in_order(text, "paths_room_ = PtBytesToCome(", TORCHES_NRD, "          paths_room_ += PairBytesToCome();", ROOM_KEPT), (TORCHES_NRD, ") {")),
    ("the torches' memory is in that room, the whole mode's from the first trace on", SCENE,
     lambda text: in_order(text, "paths_room_ = PtBytesToCome(", "RT_DI_UNIFIED_EXPECTED) != 0 && !pt_asked_hybrid_)", TORCHES, ROOM_KEPT), (TORCHES, "")),
    ("the first materials are asked for beside it", SCENE,
     lambda text: "video_room_before_) < FirstMaterialBytes() + paths_room_ + VIDEO_ROOM_KEPT) {" in body(text, "  bool OpenHitMaterials("),
     ("FirstMaterialBytes() + paths_room_ + VIDEO_ROOM_KEPT) {", "FirstMaterialBytes() + VIDEO_ROOM_KEPT) {")),
    ("and what grows, else with the lower number", SCENE,
     lambda text: "paths_room_ != 0 ? paths_room_ + VIDEO_ROOM_KEPT : VIDEO_ROOM_FLOOR);" in body(text, "  [[nodiscard]] bool MaterialsGrow("),
     ("paths_room_ + VIDEO_ROOM_KEPT : VIDEO_ROOM_FLOOR", "VIDEO_ROOM_FLOOR : VIDEO_ROOM_FLOOR")),
    ("what grows is asked for at four places", SCENE, lambda text: text.count("MaterialsGrow(") == 5,
     ("return MaterialsGrow(HitMaterialData::RoomBytes(capacity)", "return MaterialsFit(HitMaterialData::RoomBytes(capacity)")),
    ("a new heap for their corners is asked for with the one that comes ahead", SCENE, lambda text: "(tiles != 0 ? PoolHeapsFor(tiles + POOL_HEAP_TILES) : 0u);" in text,
     ("PoolHeapsFor(tiles + POOL_HEAP_TILES) : 0u", "PoolHeapsFor(tiles) : 0u")),
    ("while ReSTIR PT's room is to come, their part of a heap that stands too", SCENE, lambda text: "const bool asks = heaps != 0 || (tiles != 0 && paths_room_ != 0);" in text,
     ("asks = heaps != 0 || (tiles != 0 && paths_room_ != 0);", "asks = heaps != 0;")),
    ("last frame's scene goes before they do, and counts as free while it leaves", SCENE,
     lambda text: in_order(text.partition("const bool asks = ")[2], "last_scene_asked_back_frame_ = frame;", LEAVING, "LastSceneBytes());"), (LEAVING, "|| !false")),
    ("a scene on its way counts as well", SCENE, lambda text: LEAVING in text, (LEAVING, LEAVING.replace("last_scene_making_.valid() || ", ""))),
    ("last frame's scene comes back only beside ReSTIR PT's room", SCENE,
     lambda text: COMES_BACK in body(text, "  [[nodiscard]] bool DecideLastScene("), (COMES_BACK, ") {")),
    ("the first ones are asked for with the ground's levels", SCENE,
     lambda text: "+ (GROUND_LEAST - std::min(hit_materials_.GroundBytes(), GROUND_LEAST));" in body(text, "  [[nodiscard]] uint64_t FirstMaterialBytes() const {"),
     (" + (GROUND_LEAST - std::min(hit_materials_.GroundBytes(), GROUND_LEAST));", ";")),
    ("the last frame's number is read for them", SCENE, lambda text: "|| materials_wait_.Waits() || hit_materials_.Made()) {" in body(text, "  void ReadVideoRoom() {"),
     ("materials_wait_.Waits() || hit_materials_.Made()) {", "materials_wait_.Waits()) {")),
    ("no room for them where the wait ends is said there", SCENE,
     lambda text: in_order(text, "materials_wait_.Decide(", WAIT_ENDS, 'RefuseHitMaterials("too little video memory left free");\n      }\n    }\n', "      OpenHitMaterials(list, shared);"),
     (WAIT_ENDS, "if (false) {")),
    ("a stall says that they stay out", MAIN, lambda text: """values, (held_materials ? " without the hits' materials" : ""))""" in text,
     ("""(held_materials ? " without the hits' materials" : "")""", '""')),
)
failures = 0
for what, name, holds, (line, fault) in CHECKS:
    text = sources[name]
    if text.count(line) != 1:
        sys.exit(f"{name}: {text.count(line)} times: {line}")
    right, caught = holds(text), not holds(text.replace(line, fault))
    failures += (not right) + (not caught)
    print(f"{'right' if right else 'WRONG'}, its fault {'CAUGHT' if caught else 'MISSED'}: {what}")
print("LINES PASSED" if failures == 0 else "LINES FAILED")
sys.exit(failures != 0)
