"""The calls around rt_materials_wait.hpp as they ship (R-2987), read from the sources: each once as it is, and once more with the fault
that leaves it out, which must be told. What only a play can show stands in tests.cpp's model.
lines.py <repository>"""
import pathlib
import re
import sys

code = pathlib.Path(sys.argv[1]) / "src/games/twattila"
MAIN, SCENE, CORE = "dlaa_helper/main.cpp", "dlaa_helper/rt_d3d12.hpp", "rt_core.hpp"
sources = {name: (code / name).read_text(encoding="utf-8").replace("\r\n", "\n") for name in (MAIN, SCENE, CORE)}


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
    ("nothing is opened while they wait", SCENE,
     lambda text: "if (hit_materials_refused_ || materials_wait_.Waits()) return false;" in body(text, "  bool OpenHitMaterials("),
     ("if (hit_materials_refused_ || materials_wait_.Waits())", "if (hit_materials_refused_)")),
    ("the add-on is told so", SCENE, lambda text: "TakesHitMaterials() const { return !hit_materials_refused_ && !material_pools_refused_ && !materials_wait_.Waits(); }" in text,
     (" && !material_pools_refused_ && !materials_wait_.Waits(); }", " && !material_pools_refused_; }")),
    ("a play's restored scene has no wait of the one before", SCENE, lambda text: text.count("    materials_wait_ = {};\n") == 1,
     ("    materials_wait_ = {};\n", "")),
    ("the add-on sends none while they are refused", CORE,
     lambda text: "(runtime.settings.path_tracing || runtime.settings.reflections) && !dlaa_bridge::RefusesHitMaterials(), &fresh)" in text,
     (" && !dlaa_bridge::RefusesHitMaterials(), &fresh)", ", &fresh)")),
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
