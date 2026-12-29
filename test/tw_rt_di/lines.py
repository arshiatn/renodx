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
WAITS = "          list->Dispatch(LIGHT_POWER_TILE_SIZE / 256, LIGHT_POWER_TILES, 1);\n          list->ResourceBarrier(1, &uav_barrier);\n        }\n#endif\n"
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
     lambda source: -1 < source.find(DRAWS) < source.find(WAITS) < source.find(PASSES), (WAITS, WAITS.replace("          list->ResourceBarrier(1, &uav_barrier);\n", ""))),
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
