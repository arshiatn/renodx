"""The planted faults of tests.cpp: each is written into a copy of the add-on's headers, and the row must then be red, by its own lines alone.
plants.py names                          one a line
plants.py write <name> <repository> <copy>   the copy's bridge = the repository's with this fault
plants.py judge <name> <output>          the row's output: each expected line is there and no other FAIL line; or the build's (STOPS)"""
import pathlib
import re
import sys

FOLDER = "src/games/twattila/"
BRIDGE, BLOCK = FOLDER + "dlaa_bridge.hpp", FOLDER + "dlaa_bridge.h"
LAST_OPTION = "  bool operator==(const PrepareOptions&) const = default;\n"
# name: its changes (file, text, new text), the FAIL lines it must bring.
PLANTS = {
    # Far Water as it was: D3D11 shares no texture of two 32-bit channels.
    "water_format": (
        [(BRIDGE, "make_drawn(DXGI_FORMAT_R32G32B32A32_UINT, &bridge.rt_water_lobe", "make_drawn(DXGI_FORMAT_R32G32_UINT, &bridge.rt_water_lobe")],
        [r"1 .*missing: rt_water_lobe$", r"1 .*the log: .*the rivers' waves could not be made: .* R32G32_UINT, \d+ x \d+ x 1: error 0x80070057", r"2 water_lobe, .*no texture of any set changes", r"3 \d+ of \d+ other shapes"],
    ),
    # The same in a texture without which there is no set at all.
    "whole_set_format": (
        [(BRIDGE, "make(DXGI_FORMAT_R32G32B32A32_UINT, &bridge.rt_light_surface", "make(DXGI_FORMAT_R32G32_UINT, &bridge.rt_light_surface")],
        [r"1 .*not made: ", r"1 .*the log: ", r"1 .* 0 of 0 handles", r"1 .*the output stays", r"2 the whole set is not made; it is made when one of these changes: torch_di$", r"3 \d+ of \d+ other shapes"],
    ),
    # A new option with a texture of its own in every list, in that format, and no line in the log.
    "new_option_format": (
        [
            (BRIDGE, LAST_OPTION, "  bool planted_light = false;\n" + LAST_OPTION),
            (BRIDGE, "  Texture rt_tint; ", "  Texture planted_light;\n  Texture rt_tint; "),
            (BRIDGE, "  uint64_t rt_tint = 0;\n", "  uint64_t planted_light = 0;\n  uint64_t rt_tint = 0;\n"),
            (BRIDGE, "  shared.rt_tint = set.rt_tint;\n", "  shared.planted_light = set.planted_light;\n  shared.rt_tint = set.rt_tint;\n"),
            (BRIDGE, "return std::to_array<const Texture*>({", "return std::to_array<const Texture*>({&bridge.planted_light, "),
            (BRIDGE, "  if (options.water_lobe) {\n", "  if (options.planted_light && !make(DXGI_FORMAT_R32G32_SINT, &bridge.planted_light, &shared.planted_light)) {\n    bridge.planted_light = {};\n  }\n  if (options.water_lobe) {\n"),
            (BLOCK, "  uint64_t rt_moving_values = 0;\n", "  uint64_t planted_light = 0;\n  uint64_t rt_moving_values = 0;\n"),
        ],
        [r"1 .*missing: planted_light$", r"2 planted_light, .*no texture of any set changes"],
    ),
    # A new option whose texture this row never reaches.
    "new_option_unseen": ([(BRIDGE, LAST_OPTION, "  bool planted_option = false;\n" + LAST_OPTION)], [r"2 planted_option, .*no texture of any set changes"]),
    # A new option that is no switch.
    "new_option_untold": ([(BRIDGE, LAST_OPTION, "  uint32_t planted_count = 0;\n" + LAST_OPTION)], [r"2 planted_count: no switch"]),
    "block_forgets": ([(BRIDGE, "  shared.rt_tint = set.rt_tint;\n", "")], [r"1 .*rt_tint: the add-on holds it, the block does not name it", r"1 .*missing: rt_tint$", r"3 \d+ of \d+ other shapes"]),
    # The inputs' size changes: the helper keeps the sun's texture, the add-on lets it go.
    "exchange_forgets": ([(BRIDGE, "auto lasting = std::tie(bridge.output, bridge.rt_vertices, bridge.rt_sun, ", "auto lasting = std::tie(bridge.output, bridge.rt_vertices, ")],
                         [r"1 .*the rest kept: rt_sun: the block names it, the add-on holds none", r"1 .*the rest kept: \d+ of \d+ handles", r"1 .*, again: \d+ of \d+ handles"]),
    "old_texture_stays": ([(BRIDGE, "\n    bridge.rt_tint = {};\n", "\n")], [r"2 .*rt_tint: the add-on holds it, the block does not name it", r"3 \d+ of \d+ other shapes", r"3 the smallest set"]),
    "views_left": ([(BRIDGE, "&bridge.rt_volume_torches[1], &bridge.rt_fog_march,", "&bridge.rt_volume_torches[1],")],
                   [r"1 .*rt_fog_march: not in SetTextures", r"1 .*\d+ of \d+ handles", r"3 \d+ of \d+ other shapes", r"3 the smallest set", r"3 let go"]),
    # More handles than a set has room for: no set at all, so part 4 finds that reason in place of its own.
    "table_full": ([(BRIDGE, "    if (transferred_count == transferred.size()) {\n", "    if (transferred_count == 40) {\n")], [r"1 .*not made: ", r"[1234] "]),
    # A set that can not be made: the log without what was refused, the refused one asked for again by the clock, the helper's own status on the page.
    "reason_left_out": ([(BRIDGE, 'renodx::utils::log::w("[Total War] ", bridge.status, unmade);', 'renodx::utils::log::w("[Total War] ", bridge.status);')],
                        [r"4 a refused format: the log", r"4 no video memory: the log", r"4 another error: the log"]),
    "refused_by_the_clock": ([(BRIDGE, "      bridge.set_again.at = UINT64_MAX;\n", "")],
                             [r"4 a refused format: not asked for again"]),
    "page_without_reason": ([(BRIDGE, "  return bridge.failed || bridge.set_again.failures != 0;\n", "  return bridge.failed;\n")],
                            [r"4 (a refused format|no video memory|another error): (the page|the reason stays)"]),
    # A lack of memory taken for the driver's no: never asked for again.
    "memory_refused": ([(BRIDGE, "const bool refused = unmade_answer == E_INVALIDARG", "const bool refused = unmade_answer == E_OUTOFMEMORY || unmade_answer == E_INVALIDARG")],
                       [r"4 no video memory: the log", r"4 no video memory: the page", r"4 no video memory: asked for again", r"4 no video memory: the reason stays"]),
    # The reason outlives the failure for the games that show Bridge::status itself.
    "reason_outlives": ([(BRIDGE, "  if (std::exchange(bridge.refused_set, {}) != SetAsked{}) {\n", "  if (false) {\n")], [r"4 .*: then a set that can be made"]),
}
# Those that must stop the build: the changes, what lists.py or the compiler then says.
STOPS = {
    "new_parameter": ([(BRIDGE, "                    PrepareOptions options = {}) {", "                    PrepareOptions options = {}, [[maybe_unused]] bool planted = false) {")], "Prepare has another parameter"),
    "two_on_a_line": ([(BRIDGE, LAST_OPTION, "  bool planted_a = false, planted_b = false;\n" + LAST_OPTION)], "a line of PrepareOptions is no field"),
    # 65 handles with the room for 64 that a set had before.
    "room_for_64": ([(BRIDGE, "  std::array<uint64_t, 96> published_handles = {};\n", "  std::array<uint64_t, 64> published_handles = {};\n"),
                     (BRIDGE, "  uint64_t rt_tint = 0;\n", "  std::array<uint64_t, 5> planted_handles = {};\n  uint64_t rt_tint = 0;\n")], "has no room for all handles of a SharedSet"),
}

words = sys.argv[1:]
if words == ["names"]:
    print("\n".join(PLANTS))
elif words == ["stops"]:
    print("\n".join(STOPS))
elif len(words) == 4 and words[0] == "write":
    changes = {**PLANTS, **STOPS}[words[1]][0]
    for path in (BRIDGE, BLOCK):
        text = (pathlib.Path(words[2]) / path).read_text(encoding="utf-8")
        for file, old, new in changes:
            if file != path:
                continue
            if text.count(old) != 1:
                sys.exit(f"plants.py: {words[1]}: {text.count(old)} times in {path}: {old}")
            text = text.replace(old, new)
        (pathlib.Path(words[3]) / path).write_text(text, encoding="utf-8")
elif len(words) == 3 and words[0] == "judge":
    output = pathlib.Path(words[2]).read_text(encoding="utf-8", errors="replace")
    if words[1] in STOPS:
        if STOPS[words[1]][1] not in output:
            sys.exit(f"FAIL plant {words[1]}: the build does not say '{STOPS[words[1]][1]}'")
        print(f"PASS plant {words[1]}: the build stops")
        sys.exit()
    red = [line[5:] for line in output.splitlines() if line.startswith("FAIL ")]
    wanted = PLANTS[words[1]][1]
    absent = [text for text in wanted if not any(re.match(text, line) for line in red)]
    other = [line for line in red if not any(re.match(text, line) for text in wanted)]
    if absent or other or "tw_bridge_textures: " not in output:
        sys.exit(f"FAIL plant {words[1]}: not there: {absent}; not of this fault: {other}; {'ended' if 'tw_bridge_textures: ' in output else 'broke off'}")
    print(f"PASS plant {words[1]}: {red[0]}")
else:
    sys.exit(__doc__)
