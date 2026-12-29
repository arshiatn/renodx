"""NVIDIA room: none, as tests.cpp. The calls around rt_full_card.hpp as they ship, read from the sources: each once as it is, and once more with
the fault that leaves it out, which must be told.
lines.py <repository>"""
import pathlib
import sys

code = pathlib.Path(sys.argv[1]) / "src/games/twattila"
SCENE, MAIN = "dlaa_helper/rt_d3d12.hpp", "dlaa_helper/main.cpp"
sources = {name: (code / name).read_text(encoding="utf-8").replace("\r\n", "\n") for name in (SCENE, MAIN)}


def part(text, first, last):
    """From `first`, which stands there once, to the next `last`."""
    if text.count(first) != 1:
        sys.exit(f"{text.count(first)} times: {first}")
    start = text.index(first)
    return text[start:text.index(last, start)]


def in_order(text, *parts):
    places = [text.find(one) for one in parts]
    return -1 not in places and places == sorted(places)


READ = "      const uint64_t heaps_made = heap_count_.Made();"
BEGIN = "      if (!heap_count_.Begin(POOL_HEAP_BYTES, allowed)) {\n"
END = "      heap_count_.End(POOL_HEAP_BYTES, heap != nullptr);\n"
HEAPS = "  PoolHeapsMade PoolHeaps(uint32_t count, HeapAllowance allowed) const {"
AHEAD = "&& heap_count_.Fits(POOL_HEAP_BYTES, heaps_allowed_.spare)) {"
AHEAD_BY_VALUE = "[this, allowed = heaps_allowed_.spare] { return PoolHeaps(1, allowed); }"
WANT = "    const auto pools_want = [&](const CardSum& sum, bool ahead) {"
OWN_END = "      add_pool(POOL_VERTICES, Align(std::max<uint64_t>(sum.own_end, 1), dlaa_bridge::RT_TRANSFER_WIDTH) * 16);\n"
CUT = "PoolTilesFor(region, std::min(end, pool_regions_[region].room)).taken; };"
STREAMED = "asks.own_corners = (in_pieces ? 0 : set.vertices);"
ASKED = "      const auto [refused, was_short] = MakeTilesFree(tiles_ahead, pools_allowed);\n"
SHORT = "    bool card_short = tiled_pools_ && tiles_ahead > FreePoolTiles();\n"
CLUSTERS = "      card_short = !ChecksPlaces() && (card_short || clusters_wanted_ > cluster_room_ || memory.known + memory.waiting > clas_budget_.mapped);\n"
TABLE = "    const StoodIn stood_in = std::exchange(stood_in_, {});\n"
HOLDS = "      const auto card_holds = [&](const CardSum& sum) {"
REPAIRS = "StartsOf(repair_bytes, 0, sum.blocks, 0).end;"
BUILT = "clas_budget_.Fits(taken, built_run(sum.built), 0);"
POOLS = "(tiled_pools_ && pools_want(sum, false) > tiles_free)"
DOOR = "            still_left_out = still_left_out || full_card;\n"
TOLD = "            refuse_still(index);\n" + DOOR
ANSWER = "        room_answer_.no_structures = structure_refused || still_left_out;\n"
IN_SCENE = "        stood_in_.sets[draw.set] += instances;\n"
MISSING = "need_missing(draw.flags, (!corners_there || cluster_room) ? no_corners : no_room, asked_whole);"
CAPTURE_IN = "          ++stood_in_.captures[capture.key];\n"
NEEDED_FIRST = "          make(needed_tiles, clusters_allowed);\n"
LIMIT = "      cluster_limit_ = (tiled_pools_ || video_memory > (size_t{28} << 30)) ? CLUSTER_TIERS[0]\n"
UVS = "      shared->rt_dynamic_uvs = twattila::dlaa_bridge::RT_DYNAMIC_UVS;\n"
LOOP = "    // The templates' instances so far, in blocks: the two runs behind the one from triangles.\n"
GIVEN_BACK = "pool_heaps_.clear();"
TILES_FIRST = "      if (sets_have_tiles()) return true;\n      free_templates_.Give("
SHARES = "      for (size_t slot_share = 0; slot_share < SLOTS; ++slot_share) {\n        tiles += PoolTilesFor(POOL_CLUSTER_RECORDS + slot_share, clusters * 16).taken + PoolTilesFor(POOL_CLUSTER_PLACES + slot_share, clusters * 8).taken;\n"
SHARE_IN = "      uint64_t tiles = share_tiles(sum.clusters);\n"
STAND = "PoolTilesFor(POOL_SETS, sets_end()).taken + share_tiles(clusters_last);"
LAST = "    const uint64_t clusters_last = std::exchange(cluster_records_used_, {})[1];"
BAKES = "      if (ahead) {\n        add_pool(POOL_MICROMAP_UVS, uint64_t{MICROMAP_UVS} * 4);\n"
BAKED = "micromap_uvs_used + (set.triangles * 3) <= micromap_uvs_most) {"
BAKES_MOST = "    uint64_t micromap_uvs_most = (card_short ? pool_regions_[POOL_MICROMAP_UVS].mapped / 4 : MICROMAP_UVS);\n"
HOLE = ".still_triangles = (dynamic ? 0u : still_triangles.Behind(capture.vertex_count / 3)),"
HOLE_UVS = "? still_uvs.Behind(capture.vertex_count / 3 * 3) : 0u)});"
BOUND = """        if (card_short
            && (TakenEnd(free_triangles_, STATIC_TRIANGLES) > still_triangles.taken + card_grants.still_triangles
                || TakenEnd(free_uvs_, STATIC_UVS) > still_uvs.taken + card_grants.still_corners)) {
"""
STEP_FIRST = "        const bool step_first = needed_steps != 0 && !heap_count_.Fits(POOL_HEAP_BYTES, heaps_allowed_.spare);\n"
STEP_AHEAD = "const uint64_t heap_ahead = (step_first ? 0u : POOL_HEAP_TILES); FreePoolTiles() < tiles + heap_ahead) {"
BAKES_WAY = "          pools_ahead -= PoolTilesFor(POOL_MICROMAP_UVS, uint64_t{MICROMAP_UVS} * 4).taken;\n"
BAKES_STAY = "          micromap_uvs_most = pool_regions_[POOL_MICROMAP_UVS].mapped / 4;\n"
STEP_WHOLE = "&& heap_count_.Fits(heaps * POOL_HEAP_BYTES, allowed)) {"
ROOM_FIRST = "UseClusterRoom(&made, (heap_ahead ? POOL_HEAP_TILES : pools_need()))"
STOOD_FIRST = "(tiled_pools_ && !heap_count_.Fits(POOL_HEAP_BYTES, heaps_allowed_.spare)) ? &stood_in_.captures : nullptr);"
OWED = "        sets_owed_.Refused(frame, (let_go ? own_value_ + 1 : 0));\n"
OWED_ASKS = "      if (sets_owed_.AskAgain(frame, oldest_held)) {\n        ++set_drops_;\n"
LET_GO = "        if (let_go) {\n          ++set_drops_;\n        }\n"
GRANTED_ENDS = "      for (const uint32_t index : card_captures) vertex_end = std::max(vertex_end, request_corners.capture_ends[index]);\n"
AGAIN = "    } else if (left_out_triangles == 0 && full_card_requests_ != 0 && --full_card_requests_ == 0) {\n"
PAUSE = "[[nodiscard]] bool OfNeed() const { return FAILED(failure) || (kept != 0 && kept != VIDEO_ROOM_KEPT); }"


def before_the_clusters(text):
    """The pools' heaps are asked for in every request: behind the draws, before the block that only Mega Geometry has."""
    return in_order(text, WANT, ASKED, SHORT, "    auto built_inputs = WithoutMicromaps(clas_inputs_);", "    if (clusters_) {\n      // What the room lets in", TABLE, LOOP)


# What, the file, whether it holds, the fault: a line and what stands there instead.
CHECKS = (
    ("the heaps' bytes are read before the card's free memory", SCENE,
     lambda text: in_order(part(text, READ, "\n    }\n"), "heap_count_.Made()", "HeapsAllowedFor(heaps_made, std::min(FreeVideoRoom().bytes, video_room_before_))"),
     ("HeapsAllowedFor(heaps_made,", "HeapsAllowedFor(heap_count_.Made(),")),
    ("a heap is asked for before it is made", SCENE, lambda text: in_order(part(text, HEAPS, "\n  }\n"), BEGIN, "device_->CreateHeap("), (BEGIN, "      if (false) {\n")),
    ("and counted where it is made, a refused one not", SCENE, lambda text: in_order(part(text, HEAPS, "\n  }\n"), "device_->CreateHeap(", END, "made.heaps.push_back("), (END, "")),
    ("the heap made ahead is to spare", SCENE, lambda text: AHEAD in text, (AHEAD, ") {")),
    ("a worker has the allowance by value: the next trace writes a new one", SCENE, lambda text: AHEAD_BY_VALUE in text,
     (AHEAD_BY_VALUE, "[this] { return PoolHeaps(1, heaps_allowed_.spare); }")),
    ("a pause of what is to spare is no refusal of the need", SCENE, lambda text: PAUSE in text, (PAUSE, PAUSE.replace(" && kept != VIDEO_ROOM_KEPT", ""))),
    ("the own piece's end is in the sum", SCENE, lambda text: OWN_END in part(text, WANT, "\n    };\n"), (OWN_END, "")),
    ("an end is cut to its region", SCENE, lambda text: CUT in part(text, WANT, "\n    };\n"), (CUT, "PoolTilesFor(region, end).taken; };")),
    ("streamed soldiers take none of the own piece", SCENE, lambda text: STREAMED in text, (STREAMED, "asks.own_corners = set.vertices;")),
    ("the pools' heaps are asked for in every request, before the clusters' block and the loops", SCENE, before_the_clusters, (ASKED, "")),
    ("the table by the pools' need", SCENE, lambda text: SHORT in text, (SHORT, "    bool card_short = false;\n")),
    ("and by the clusters', not by what was refused last", SCENE, lambda text: CLUSTERS in text, (CLUSTERS, "      card_short = card_short || clas_budget_.refused;\n")),
    ("its sum holds the repairs' bytes", SCENE, lambda text: REPAIRS in part(text, HOLDS, "\n      };\n"), (REPAIRS, "StartsOf(0, 0, sum.blocks, 0).end;")),
    ("the clusters from triangles count as those let in, not as all asked", SCENE, lambda text: BUILT in part(text, HOLDS, "\n      };\n"), (BUILT, "clas_budget_.Fits(taken, built_run(built_fit), 0);")),
    ("and the pools", SCENE, lambda text: POOLS in part(text, HOLDS, "\n      };\n"), (POOLS, "false")),
    ("a still capture left out is told to the add-on", SCENE, lambda text: TOLD in text, (TOLD, DOOR)),
    ("as memory, not as places", SCENE, lambda text: "if (structure_refused || structure_made || still_left_out) {\n" + ANSWER in text, (ANSWER, "        room_answer_.no_structures = structure_refused;\n")),
    ("only a draw that is in the scene counts as standing", SCENE, lambda text: in_order(part(text, MISSING, "        ++compact_drawn;\n"), MISSING, "          continue;\n", IN_SCENE),
     (IN_SCENE, "")),
    ("a capture too", SCENE, lambda text: CAPTURE_IN in text, (CAPTURE_IN, "")),
    ("what the scene needs is asked for before what is to spare", SCENE, lambda text: in_order(text, NEEDED_FIRST, "            make(tiles, heaps_allowed_.spare);\n"), (NEEDED_FIRST, "")),
    ("sets on a card without tiles for them: the pool is full, the scene stays", SCENE, lambda text: TILES_FIRST in text, ("      if (sets_have_tiles()) return true;\n", "      return true;\n")),
    ("every slot's share is asked for, so nobody who comes in by one slot is out again in the next", SCENE,
     lambda text: SHARES in text and SHARE_IN in part(text, WANT, "\n    };\n"), (SHARES, SHARES.replace("slot_share < SLOTS", "slot_share < 1"))),
    ("and counts in the sum", SCENE, lambda text: SHARE_IN in part(text, WANT, "\n    };\n"), (SHARE_IN, "      uint64_t tiles = 0;\n")),
    ("new sets leave those who stand their tiles", SCENE, lambda text: STAND in text and in_order(text, LAST, STAND, "      const uint64_t tiles = pools_need();\n"),
     (STAND, STAND.replace(" + share_tiles(clusters_last)", ""))),
    ("nobody leaves the rays for the bakes' UVs", SCENE, lambda text: BAKES in part(text, WANT, "\n    };\n") and text.count("add_pool(POOL_MICROMAP_UVS") == 1,
     (BAKES, "      add_pool(POOL_MICROMAP_UVS, uint64_t{MICROMAP_UVS} * 4);\n      if (ahead) {\n")),
    ("the bakes keep to the tiles that are mapped then", SCENE, lambda text: in_order(text, SHORT, BAKES_MOST, BAKED), (BAKED, BAKED.replace("micromap_uvs_most", "MICROMAP_UVS"))),
    ("by the pools' need alone, before the clusters' is known", SCENE, lambda text: in_order(text, SHORT, BAKES_MOST, CLUSTERS), (BAKES_MOST, "")),
    ("a still mesh that finds a hole asks for no tile", SCENE, lambda text: HOLE in text, (HOLE, ".still_triangles = (dynamic ? 0u : capture.vertex_count / 3),")),
    ("nor its UVs", SCENE, lambda text: HOLE_UVS in text, (HOLE_UVS, "? capture.vertex_count : 0u)});")),
    ("and none is placed behind what was granted", SCENE, lambda text: in_order(text, "free_uvs_.Take(triangles * 3, &placement.uv_offset)", BOUND, "        placement.record = free_records_.back();\n"),
     (BOUND, "        if (false) {\n")),
    ("a step for those who wait goes before the pools' heap ahead", SCENE, lambda text: in_order(text, STEP_FIRST, STEP_AHEAD), (STEP_AHEAD, STEP_AHEAD.replace("step_first ? 0u : ", ""))),
    ("on a card without a heap to spare alone", SCENE, lambda text: STEP_FIRST in text, (STEP_FIRST, "        const bool step_first = needed_steps != 0;\n")),
    ("and before the bakes' UVs", SCENE, lambda text: in_order(text, STEP_FIRST, BAKES_WAY, "TilesKept(pools_ahead,"), (BAKES_WAY, "")),
    ("which then stay where they are: else the pools' mapping asks for tiles that the step took, and the scene is lost", SCENE,
     lambda text: BAKES_WAY + BAKES_STAY in text, (BAKES_STAY, "")),
    ("its heaps all or none", SCENE, lambda text: STEP_WHOLE in text, (STEP_WHOLE, "&& heap_count_.Fits(POOL_HEAP_BYTES, allowed)) {")),
    ("the count's room too", SCENE, lambda text: ROOM_FIRST in text, (ROOM_FIRST, "UseClusterRoom(&made)")),
    ("captures that stand have the front of the own piece on a full card", SCENE, lambda text: STOOD_FIRST in text, (STOOD_FIRST, "nullptr);")),
    ("a set without a place is remembered", SCENE, lambda text: OWED in text, (OWED, "")),
    ("and asked for again", SCENE, lambda text: in_order(text, OWED_ASKS, "    for (uint32_t index = 0; index < new_set_count; ++index) {\n"), (OWED_ASKS, OWED_ASKS.replace("        ++set_drops_;\n", ""))),
    ("the count changes at once only where something was let go", SCENE, lambda text: LET_GO in text, (LET_GO, "        ++set_drops_;\n")),
    ("the own piece is mapped as far as the captures let in go", SCENE, lambda text: GRANTED_ENDS in text,
     (GRANTED_ENDS, "      for (const uint32_t capture_end : request_corners.capture_ends) vertex_end = std::max(vertex_end, capture_end);\n")),
    ("the log says that nothing is left out only when nothing is", SCENE, lambda text: AGAIN in text, (AGAIN, AGAIN.replace("left_out_triangles == 0 && ", ""))),
    ("no heap is given back while the scene lives: nothing that a structure lies in goes away under the rays", SCENE,
     lambda text: not any(f"pool_heaps_{word}" in text for word in (".clear", ".erase", ".pop_back", ".resize", " = ")), (ASKED, ASKED + "      " + GIVEN_BACK + "\n")),
    ("no count by the card's size", SCENE, lambda text: LIMIT in text, (LIMIT, LIMIT.replace("tiled_pools_ || ", ""))),
    ("nor of the leaves' corners", MAIN, lambda text: UVS in text, (UVS, "      shared->rt_dynamic_uvs = twattila::dlaa_bridge::RT_DYNAMIC_UVS / 4;\n")),
)
failures = 0
for what, name, holds, (line, fault) in CHECKS:
    text = sources[name]
    if text.count(line) != 1:
        sys.exit(f"{name}: {text.count(line)} times: {line}")
    right, caught = holds(text), not holds(text.replace(line, fault))
    failures += (not right) + (not caught)
    print(f"{'right' if right else 'WRONG'}, its fault {'CAUGHT' if caught else 'MISSED'}: {what}")
print("LINES PASSED" if failures == 0 else f"LINES FAILED: {failures}")
sys.exit(failures != 0)
