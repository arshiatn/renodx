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
COUNTS = "  [[nodiscard]] uint64_t FrameBytesToCome("
PATHS_ROOM = "&& !hit_materials_refused_) ? FrameBytesToCome(shared, version) : 0u);"
ROOM_KEPT = "hit_textures_.SetRoomKept(paths_room_, (paths_room_ != 0 ? VIDEO_ROOM_KEPT : 0u));"
TORCHES_NRD = "\n        || (shared.rt_di_flags & dlaa_bridge::RT_DI_NRD) != 0) {"
TORCHES = "      bytes += TorchBytesToCome(shared, version);\n"
TORCHES_ROOM = "torches_room_ = PairBytesToCome(PairTakesBounce(shared)) + TorchBytesToCome(shared, version);"
STANDS = "if (scene_sets_[1].tlas) return LastSceneBytes();"
LEAVING = "    if (LastSceneLeaving()) {  // each thing once"
LEFT = "bytes += release.last_scene_bytes;"
ON_ITS_WAY = "return (LastSceneOnItsWay() ? LastSceneBytes() : 0u);"
SET_LEFT = "const uint64_t top_bytes = second.tlas->GetDesc().Width;"
STEP_LEFT = "const uint64_t cluster_bytes = ClusterBytesOf(set);"
FIRST_ASK = "if (LacksFirstMaterials(std::min(FreeVideoRoom().bytes, video_room_before_), shared.rt_frame)) {"
LANDS = " || MaterialsGrow(grows, AskLastSceneBack(frame))) && MakeMaterialRoom("
GROWS = "if (asks && !MaterialsGrow(grows) && !MaterialsGrow(grows, AskLastSceneBack(frame))) {"
FRAME_ROOM = "const uint64_t frame_bytes = ((wanted || second.tlas) ? FrameBytesToCome(shared, version) : 0u);"
SHOWN = " && worker_free && shown && "
PICTURE = "const bool shown = (paths_frame_ == last_scene_user_frame_ || di_frame_ == last_scene_user_frame_) && last_scene_user_frame_ + 1 == frame;"
TO_COME = "const uint64_t to_come = frame_bytes + (materials_wait_.Waits() ? FirstMaterialBytes() : 0u);"
KEPT = "const uint64_t kept = VIDEO_ROOM_KEPT + (to_come != 0 ? to_come + (VIDEO_ROOM_KEPT - VIDEO_ROOM_FLOOR) : 0u);"
ITS_ROOM = "last_scene_refused_ = room.bytes < LastSceneBytes() + (frame_bytes != 0 ? 0u : sun_bytes) + kept + corners_to_come;"
ITS_STEP = "&& room.bytes >= LastSceneStepBytes(second, sized) + hits_bytes + kept) {"
BEGINS = "} else if (!second.tlas && wanted && !asked_back && worker_free && "
NEW_SCENE = "const bool row = version >= 24 && !new_scene && (shared.rt_scene_flags & dlaa_bridge::RT_SCENE_KEEP_LAST) != 0"
SUN_ASKS = "    if (const uint64_t sun_bytes = (sun_asked ? DiMissingBytes("
SUN_WAITS = "      if (paths_first || di_refusal_.Waits(DiMissingBytes(true, false, di_layout, DiPages::Asked(di_gradient)), frame)\n"
SUN_REFUSED = " && !di_sun_refusal_.Waits(DiMissingBytes(true, true, layout, DiPages::Asked(false)), shared.rt_frame);"
SUN_SAID = "The sun in the torches' memory has no room ("
SUN_KEEPS = "      sun_asked = !sun_left_out;\n"
SUN_MARKS = "    if (sun_asked) last_scene_user_frame_ = frame;\n"
# ReSTIR PT's temporal pass is the third that asks it (C6h), and only where its kernels do.
PATHS_MARK = "          if (PathsAskLastScene() && pt_passes.temporal) {\n            last_scene_user_frame_ = frame;\n"
SUN_LIGHTS = "&& (lights_sent || sun_in || last_torch);"
SUN_NEEAT = "&& !unified_ready && !sun_in && !di_nrd_asked && EnsureNeeat("
SUN_MEMORY = "(listed_lights_ != 0 || sun_in || last_torch) && EnsureDi("
SUN_TOLD = ".sun_left_out = sun_left_out || (sun_asked && !sun_in),"
SUN_WAITED = "      if (!di_sun_refusal_.Waits(DiMissingBytes(true, true, layout, DiPages::Asked(false)), frame)) {"
DECIDE = "materials_wait_.Decide(paths_room_ != 0 && !hit_materials_.Made()) != waited) {"
WAIT_ENDS = "if (waited && !hit_materials_refused_ && LacksFirstMaterials(room, frame)) {"
STALE = "    stale_ = stale_ || (!(on && textures) && !refused);\n"
FRESH = "    *fresh = on && ((textures && stale_) || helper != helper_);\n"
ADDED = "      for (const dlaa_bridge::RtAddedCorners& added : std::span(shared.rt_added_corners)"
COPIES = "    for (const auto& [first_corner, triangle, corner_triangles] : corner_copies) hit_materials_.CopyCorners(list, first_corner, triangle, corner_triangles);\n"
CLEARED = "      for (Mesh& mesh : std::views::values(meshes_)) mesh.has_corner_values = false;\n"
ERASED = "  std::erase_if(rt_material::surfaces.added_corners, [](const dlaa_bridge::RtAddedCorners& added) { return runtime.captured_keys.contains(added.key); });\n"
MARKED = "    for (const auto& added : request.materials.added_corners) {\n"
MARK_BACK = "        seen.held.corners = seen.corners_before;\n"
MAIN_VIEW = "\n          && (host.main_view == nullptr || host.main_view(native))) {\n        known->second.gone = true;\n"
SAID_OFF = "(hit_materials_.Made() || ((materials_wait_.Began() || hit_materials_asked_again_) && !hit_materials_refused_))"
LATE_REFUSAL = "      if (std::exchange(material_pools_refused_, false) && hit_materials_.Made()) {\n        RefuseHitMaterials(\"no memory for their pools\");\n      }\n"
SAID_AGAIN = "        hit_materials_asked_again_ = true;\n"
AGAIN = "      if (!hit_materials_left_out_ && std::exchange(hit_materials_refused_, false)) {\n        hit_materials_.AskGroundAgain();\n        materials_wait_ = MaterialsWait{};\n" + SAID_AGAIN + "      }\n"
CORNERS_KEPT = "      if (!material_corners_) {\n        material_corners_ = PoolBuffer("
BLENDS_KEPT = "      if (!material_blends_) {\n        material_blends_ = PoolBuffer("
HELD_CORNERS = "Align(corners - std::min(corners, pool_regions_[POOL_STATIC_CORNERS].mapped), "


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
     lambda text: "runtime.settings.local_lights),\n                                                         dlaa_bridge::RefusesHitMaterials(), &fresh)" in text,
     ("dlaa_bridge::RefusesHitMaterials(), &fresh)", "false, &fresh)")),
    ("the helper's own word leaves the scene, a pause by the player does not", TABLE,
     lambda text: in_order(text, STALE, FRESH, "    stale_ = stale_ && !(on && textures);\n    on_ = on;\n"),
     ("(!(on && textures) && !refused);\n    *fresh", "(!(on && textures));\n    *fresh")),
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
     lambda text: in_order(text.partition(PATHS_ROOM)[2], ROOM_KEPT, "hit_materials_.OpenGround(", "ReadHitTextures(list"),
     (ROOM_KEPT, "hit_textures_.SetRoomKept(0u, 0u);")),
    ("NRD's for the torches and the paths is in that room, the torches' own ask too", SCENE,
     lambda text: in_order(body(text, COUNTS), "bytes = PtBytesToCome(", TORCHES_NRD, "      bytes += PairBytesToCome(PairTakesBounce(shared));"), (TORCHES_NRD, ") {")),
    ("the torches' memory is in that room, the whole mode's from the first trace on", SCENE,
     lambda text: in_order(body(text, COUNTS), "bytes = PtBytesToCome(", "RT_DI_UNIFIED_EXPECTED) != 0 && !pt_asked_hybrid_)", TORCHES), (TORCHES, "")),
    ("the first materials are asked for by the smaller of two numbers", SCENE, lambda text: FIRST_ASK in body(text, "  bool OpenHitMaterials("),
     (FIRST_ASK, "if (LacksFirstMaterials(FreeVideoRoom().bytes, shared.rt_frame)) {")),
    ("and beside it", SCENE,
     lambda text: "= FirstMaterialBytes() + paths_room_ + torches_room_ + VIDEO_ROOM_KEPT;" in body(text, "  [[nodiscard]] bool LacksFirstMaterials("),
     ("FirstMaterialBytes() + paths_room_ + torches_room_ + VIDEO_ROOM_KEPT;", "FirstMaterialBytes() + torches_room_ + VIDEO_ROOM_KEPT;")),
    ("in the hybrid NRD's for the torches and their own memory, which come behind the look unasked", SCENE,
     lambda text: in_order(text, PATHS_ROOM, TORCHES_ROOM, "materials_wait_.Decide(", "&& OpenHitMaterials(list, shared);"), (TORCHES_ROOM, "torches_room_ = 0;")),
    ("last frame's scene goes before they are refused", SCENE,
     lambda text: "return room + AskLastSceneBack(frame) < needed;" in body(text, "  [[nodiscard]] bool LacksFirstMaterials("),
     ("return room + AskLastSceneBack(frame) < needed;", "return true;")),
    ("ReSTIR PT's memory gone after 600 frames unused, it is to come again", SCENE,
     lambda text: "DropPt();\n      materials_wait_.ForgetPaths();" in body(text, "  void ExpireHistory("),
     ("DropPt();\n      materials_wait_.ForgetPaths();", "DropPt();")),
    ("the sun in the torches' memory asks for room, and is told refused, only behind ReSTIR PT's memory", SCENE,
     lambda text: in_order(body(text, SUN_ASKS), "RT_DI_UNIFIED) != 0 && !pt_reservoirs_;", SUN_WAITS, "sun_left_out = true;\n      } else {", SUN_SAID),
     (SUN_WAITS, SUN_WAITS.replace("paths_first || ", ""))),
    ("nor while the torches' own memory waits for its next look", SCENE, lambda text: in_order(body(text, SUN_ASKS), SUN_WAITS, "|| di_sun_refusal_.Waits(sun_bytes, frame)) {", SUN_SAID),
     (SUN_WAITS, "      if (paths_first\n")),
    ("a sun that was refused does not count as coming memory", SCENE,
     lambda text: in_order(body(text, "  [[nodiscard]] uint64_t TorchBytesToCome("), "const bool sun = (", SUN_REFUSED, "DiRoomToTake(sun, layout, "), (SUN_REFUSED, ";")),
    ("a sun without room keeps no scene of last frame", SCENE,
     lambda text: in_order(text, SUN_SAID, SUN_KEEPS, SUN_MARKS) and text.count("last_scene_user_frame_ = frame;") == 2 + text.count(PATHS_MARK) == 3, (SUN_MARKS, "    last_scene_user_frame_ = frame;\n")),
    ("nor does last frame's scene leave it room", SCENE, lambda text: SUN_WAITED in body(text, "  [[nodiscard]] bool DecideLastScene("), (SUN_WAITED, "      {")),
    ("the lights, NEE-AT and the memory ask whether the sun is in, not whether it was asked for", SCENE,
     lambda text: in_order(text, SUN_LIGHTS, SUN_NEEAT, SUN_MEMORY, "    bool di_sun = di && sun_in;\n", SUN_TOLD), (SUN_NEEAT, SUN_NEEAT.replace("!sun_in", "!sun_asked"))),
    ("and what grows, else with the lower number", SCENE,
     lambda text: "paths_room_ != 0 ? paths_room_ + VIDEO_ROOM_KEPT : VIDEO_ROOM_FLOOR);" in body(text, "  [[nodiscard]] bool MaterialsGrow("),
     ("paths_room_ + VIDEO_ROOM_KEPT : VIDEO_ROOM_FLOOR", "VIDEO_ROOM_FLOOR : VIDEO_ROOM_FLOOR")),
    ("what grows is asked for at four places (the see-through layers' too), two of them without last frame's scene too", SCENE, lambda text: text.count("MaterialsGrow(") == 7,
     ("return MaterialsGrow(HitMaterialData::RoomBytes(capacity)", "return MaterialsFit(HitMaterialData::RoomBytes(capacity)")),
    ("a new heap for their corners is asked for with the one that comes ahead", SCENE, lambda text: "(tiles != 0 ? PoolHeapsFor(tiles + POOL_HEAP_TILES) : 0u);" in text,
     ("PoolHeapsFor(tiles + POOL_HEAP_TILES) : 0u", "PoolHeapsFor(tiles) : 0u")),
    ("while ReSTIR PT's room is to come, their part of a heap that stands too", SCENE, lambda text: "const bool asks = heaps != 0 || (tiles != 0 && paths_room_ != 0);" in text,
     ("asks = heaps != 0 || (tiles != 0 && paths_room_ != 0);", "asks = heaps != 0;")),
    ("last frame's scene goes before they do", SCENE, lambda text: GROWS in text, (GROWS, "if (asks && !MaterialsGrow(grows)) {")),
    ("and where a grown room of theirs comes in", SCENE, lambda text: LANDS in text, (LANDS, ") && MakeMaterialRoom(")),
    ("it is asked back, and counts as free while it leaves", SCENE,
     lambda text: in_order(body(text, "  [[nodiscard]] uint64_t AskLastSceneBack("), "last_scene_asked_back_frame_ = frame;", "return LastSceneSpare();")
     and in_order(body(text, "  [[nodiscard]] uint64_t LastSceneSpare() const {"), STANDS, LEAVING, ON_ITS_WAY),
     (LEAVING, "    if (LastSceneLeaving()) return 0u;\n    if (false) {  // each thing once")),
    ("with the bytes that leave, not a new one's", SCENE, lambda text: LEFT in text, (LEFT, "bytes = LastSceneBytes();")),
    ("noted before the set lets go of them", SCENE,
     lambda text: in_order(body(text, "  void GiveLastSceneBack() {"), SET_LEFT, "std::move(second.tlas)", "std::move(second.heaps)"), (SET_LEFT, "const uint64_t top_bytes = 0;")),
    ("a step thrown away beside its leaving set adds to them", SCENE, lambda text: in_order(body(text, "  void ThrowLastSceneAway() {"), STEP_LEFT, "std::move(set.heaps)", ".last_scene_bytes = cluster_bytes"),
     (STEP_LEFT, "constexpr uint64_t cluster_bytes = 0;")),
    ("a scene on its way counts as well", SCENE, lambda text: ON_ITS_WAY in text, (ON_ITS_WAY, "return 0u;")),
    ("last frame's scene comes back only beside ReSTIR PT's room", SCENE,
     lambda text: in_order(body(text, "  [[nodiscard]] bool DecideLastScene("), KEPT, ITS_ROOM), (KEPT, "const uint64_t kept = VIDEO_ROOM_KEPT;")),
    ("its own room asks for what it leaves", SCENE, lambda text: ITS_ROOM in body(text, "  [[nodiscard]] bool DecideLastScene("),
     (ITS_ROOM, ITS_ROOM.replace("+ kept +", "+ VIDEO_ROOM_KEPT +"))),
    ("the sun's memory is asked for once", SCENE, lambda text: ITS_ROOM in body(text, "  [[nodiscard]] bool DecideLastScene("),
     (ITS_ROOM, ITS_ROOM.replace("(frame_bytes != 0 ? 0u : sun_bytes)", "sun_bytes"))),
    ("a step of its clusters leaves the same room", SCENE, lambda text: in_order(body(text, "  [[nodiscard]] bool DecideLastScene("), KEPT, ITS_STEP),
     (ITS_STEP, ITS_STEP.replace("+ kept)", "+ VIDEO_ROOM_KEPT)"))),
    ("and is asked about while that scene stands, wanted or not", SCENE, lambda text: FRAME_ROOM in body(text, "  [[nodiscard]] bool DecideLastScene("),
     (FRAME_ROOM, FRAME_ROOM.replace("(wanted || second.tlas)", "wanted"))),
    ("and, while they wait, beside the first materials", SCENE, lambda text: TO_COME in body(text, "  [[nodiscard]] bool DecideLastScene("),
     (TO_COME, "const uint64_t to_come = frame_bytes;")),
    ("ReSTIR PT's room is left free by it with Hit Materials off too", SCENE, lambda text: FRAME_ROOM in body(text, "  [[nodiscard]] bool DecideLastScene("),
     (FRAME_ROOM, "const uint64_t frame_bytes = paths_room_;")),
    ("it does not begin before a battle's first picture", SCENE, lambda text: SHOWN in body(text, "  [[nodiscard]] bool DecideLastScene("), (SHOWN, " && worker_free && ")),
    ("that is a picture with a request behind its trace, whoever makes the Light Bounce", SCENE, lambda text: PICTURE in body(text, "  [[nodiscard]] bool DecideLastScene("),
     (PICTURE, PICTURE.replace("(paths_frame_ == last_scene_user_frame_ || di_frame_ == last_scene_user_frame_)", "(frame_bytes == 0 || pt_unasked_ == 0)"))),
    ("and the last trace's, not the last battle's", SCENE, lambda text: PICTURE in body(text, "  [[nodiscard]] bool DecideLastScene("),
     (PICTURE, PICTURE.replace(" && last_scene_user_frame_ + 1 == frame", ""))),
    ("it goes with the scene before a new one", SCENE,
     lambda text: in_order(body(text, "  [[nodiscard]] bool DecideLastScene("), "const bool new_scene = version >= 24 && shared.rt_kept_frames == 1;", NEW_SCENE),
     (NEW_SCENE, NEW_SCENE.replace("!new_scene && ", ""))),
    ("it does not wait with them", SCENE, lambda text: BEGINS in body(text, "  [[nodiscard]] bool DecideLastScene("),
     (BEGINS, BEGINS.replace("worker_free", "!materials_wait_.Waits() && worker_free"))),
    ("the first ones are asked for with the ground's levels", SCENE,
     lambda text: "+ (GROUND_LEAST - std::min(hit_materials_.GroundBytes(), GROUND_LEAST))" in body(text, "  [[nodiscard]] uint64_t FirstMaterialBytes() const {"),
     (" + (GROUND_LEAST - std::min(hit_materials_.GroundBytes(), GROUND_LEAST))", "")),
    ("and with the add-on's own buffers, which it has let go", SCENE,
     lambda text: "+ (materials_on_ ? 0u : dlaa_bridge::RT_VALUE_BUFFER_BYTES);" in body(text, "  [[nodiscard]] uint64_t FirstMaterialBytes() const {"),
     ("\n           + (materials_on_ ? 0u : dlaa_bridge::RT_VALUE_BUFFER_BYTES);", ";")),
    ("a trace without materials lets go of the add-on's buffers", SCENE,
     lambda text: in_order(text, "    materials_on_ = version", "    if (!materials_on_) {\n      hit_materials_.CloseShared(", "&& OpenHitMaterials(list, shared);"),
     ("    if (!materials_on_) {\n      hit_materials_.CloseShared(", "    if (false) {\n      hit_materials_.CloseShared(")),
    ("the last frame's number is read for them", SCENE, lambda text: "|| materials_wait_.Waits() || hit_materials_.Made()) {" in body(text, "  void ReadVideoRoom() {"),
     ("materials_wait_.Waits() || hit_materials_.Made()) {", "materials_wait_.Waits()) {")),
    ("no room for them where the wait ends is said there", SCENE,
     lambda text: in_order(text, "materials_wait_.Decide(", WAIT_ENDS, 'RefuseHitMaterials("too little video memory left free");\n      }\n    }\n', "      OpenHitMaterials(list, shared);"),
     (WAIT_ENDS, "if (false) {")),
    ("a stall says that they stay out", MAIN, lambda text: """values, (held_materials ? " without the hits' materials" : ""))""" in text,
     ("""(held_materials ? " without the hits' materials" : "")""", '""')),
    ("a new scene asks for the refused materials again", SCENE,
     lambda text: in_order(text, "    if (version >= 24 && shared.rt_kept_frames == 1) {\n", AGAIN, "materials_wait_.BeginTrace("), (AGAIN, "")),
    ("its first cut-outs can fade", SCENE, lambda text: AGAIN in text and SAID_OFF in body(text, "  [[nodiscard]] bool OmmsOff("), (SAID_AGAIN, "")),
    ("what the old scene's last trace could not map is refused before that", SCENE, lambda text: LATE_REFUSAL + AGAIN in text, (LATE_REFUSAL + AGAIN, AGAIN + LATE_REFUSAL)),
    ("not for those that a failed request left out", SCENE,
     lambda text: AGAIN in text and "    hit_materials_left_out_ = true;\n" in body(text, "  void LeaveOutHitMaterials() {"),
     ("    hit_materials_left_out_ = true;\n", "")),
    ("the corners' buffer outlives a refusal, for its tiles do", SCENE, lambda text: CORNERS_KEPT in body(text, "  bool OpenHitMaterials("),
     (CORNERS_KEPT, "      {\n        material_corners_ = PoolBuffer(")),
    ("so does the blends'", SCENE, lambda text: BLENDS_KEPT in body(text, "  bool OpenHitMaterials("), (BLENDS_KEPT, "      {\n        material_blends_ = PoolBuffer(")),
    ("the tiles that it kept are not asked for once more", SCENE, lambda text: HELD_CORNERS in body(text, "  [[nodiscard]] uint64_t FirstMaterialBytes() const {"),
     (HELD_CORNERS, "Align(corners, ")),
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
