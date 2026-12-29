"""The light request's sky as it ships (R-2545, R-3362), read from the sources: each line once as it is, and once more with the fault, which
must be told. That the cube comes with the request is tw_torch_di_host's; the picture out of it needs the real helper with the sun in the memory.
NVIDIA room: none, this reads our own lines.
lines.py <repository>"""
import pathlib
import re
import sys

SCENE = "src/games/twattila/dlaa_helper/rt_d3d12.hpp"
text = (pathlib.Path(sys.argv[1]) / SCENE).read_text(encoding="utf-8").replace("\r\n", "\n")
HEAD = "      if (with_sky) {\n        // The map of this frame's sky"
ASKED = "        if (sky_form_ == 2u && shared.rt_environment_size != 0 && shared.rt_environment_count != 0) {\n"
TAKES = "          EnsureEnvironment(list, shared.rt_environment_size, shared.rt_environment_count);\n        }\n"
BAKES = "        BakeSky(list, sky_form_, sky_fog_);\n"
RECORDS = "      if (environment_ && (request != 4 || shared.rt_environment_count != 0)) {\n"
SEGMENT = "      segments.AllocateSegment(LIGHT_POWER_TILE_SIZE * LIGHT_POWER_TILES);\n"
KEEPS = "    if ((regir_cells_ || light_pdf_) && !sky_tiles_used && ("
DRAWS = "        if (with_sky && decided.sky_by_map) {\n"
DRAWN = "          BuildSkyTiles(list);\n        }\n#endif\n"
WAITS = "    list->Dispatch(LIGHT_POWER_TILE_SIZE / 256, LIGHT_POWER_TILES, 1);\n    const D3D12_RESOURCE_BARRIER written = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};\n    list->ResourceBarrier(1, &written);\n"
# ReSTIR PT's paths out of the same tiles (CONTROL_SKY_TILES).
PATHS_PIPELINE = "                        || (PT_SKY_BY_TILES && pt_frame.sky_picked && !(sky_tiles_pipeline_ && regir_pipeline_)),\n"
PATHS_ROOM = "          if (words.empty() && !EnsurePt("
PATHS_ASK = "          if (PT_SKY_BY_TILES && words.empty() && pt_frame.sky_picked) {\n            pt_sky_tiles_frame_ = frame;\n"
PATHS_REFUSED = "            if (!EnsureTorchCells(frame)) {\n              words = \" memory\";\n            }\n"
PATHS_KEEP = "    bool sky_tiles_used = pt_sky_tiles_frame_ != UINT32_MAX && pt_sky_tiles_frame_ + unused_frames >= frame;\n"
PATHS_DRAW = "        if (PT_SKY_BY_TILES && pt_module && sky_form_ != 0) {\n          BuildSkyTiles(list);\n        }\n"
PATHS_PASS = "        if (pt_module) {\n          // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Source/RenderPasses/LightingPasses/ReSTIRPTRenderPasses.cpp:84-144.\n"
PATHS_BYTES = "    if (pt_reservoirs_) return sky_tiles;\n"
PASSES = "        for (size_t pass = 0; decided.neeat == nullptr && pass < di_passes.size(); ++pass) {\n"


def block(source):
    """The light request's own step, to its closing brace."""
    if source.count(HEAD) != 1:
        sys.exit(f"{source.count(HEAD)} times: {HEAD}")
    start = source.index(HEAD)
    return source[start:re.compile("\n      }").search(source, start).end()]


def cube_first(source):
    places = [block(source).find(part) for part in (ASKED, TAKES, BAKES)]
    return -1 not in places and places == sorted(places)


# What, whether it holds, the fault: lines and what stands there instead.
CHECKS = (
    ("the cube of this request, before the map is made of it", cube_first, (ASKED + TAKES, "")),
    ("not behind it", cube_first, (ASKED + TAKES + BAKES, BAKES + ASKED + TAKES)),
    ("for NVIDIA's Sky Light alone", lambda source: ASKED in block(source), (ASKED, ASKED.replace("sky_form_ == 2u && ", ""))),
    ("not without a cube", lambda source: ASKED in block(source), (ASKED, "        if (sky_form_ == 2u) {\n")),
    ("in the fog of the paths' last map", lambda source: BAKES in block(source), (BAKES, "        BakeSky(list, sky_form_, false);\n")),
    ("a recording's light request holds the cube it brings", lambda source: RECORDS in source, (RECORDS, "      if (environment_ && request != 4) {\n")),
    ("the sky's tiles have a part of their own in front of the torches' cells", lambda source: SEGMENT * 2 in source, (SEGMENT * 2, SEGMENT)),
    ("their buffer stays while the sky alone reads it", lambda source: KEEPS in source, (KEEPS, KEEPS.replace("!sky_tiles_used && ", ""))),
    ("they are drawn in every frame, and waited for, before the pass that takes them",
     lambda source: -1 < source.find(DRAWS) < source.find(DRAWN) < source.find(PASSES) and WAITS in source, (WAITS, WAITS.replace("    list->ResourceBarrier(1, &written);\n", ""))),
    ("the paths do not run without the tiles' pass: their pick would bring nothing and the leaving ray less", lambda source: PATHS_PIPELINE in source,
     (PATHS_PIPELINE, "                        ,\n")),
    ("the paths ask for the tiles' buffer behind their own room, and not at all without it",
     lambda source: -1 < source.find(PATHS_ROOM) < source.find(PATHS_ASK) < source.find(PATHS_REFUSED), (PATHS_REFUSED, "            EnsureTorchCells(frame);\n")),
    ("the buffer stays while the paths alone read it", lambda source: PATHS_KEEP in source, (PATHS_KEEP, "    bool sky_tiles_used = false;\n")),
    ("its bytes are still to come when the paths' own are there", lambda source: PATHS_BYTES in source, (PATHS_BYTES, "    if (pt_reservoirs_) return 0;\n")),
    ("the tiles are drawn before the paths' passes", lambda source: -1 < source.find(PATHS_DRAW) < source.find(PATHS_PASS), (PATHS_DRAW, "")),
)
failures = 0
for what, holds, (line, fault) in CHECKS:
    if text.count(line) != 1:
        sys.exit(f"{text.count(line)} times: {line}")
    right, caught = holds(text), not holds(text.replace(line, fault))
    failures += (not right) + (not caught)
    print(f"{'right' if right else 'WRONG'}, its fault {'CAUGHT' if caught else 'MISSED'}: {what}")
print("LINES PASSED" if failures == 0 else "LINES FAILED")
sys.exit(failures != 0)
