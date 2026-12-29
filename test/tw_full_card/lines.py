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
