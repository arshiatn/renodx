"""What a set can be asked for and what it holds, read from the add-on's own dlaa_bridge.hpp for tests.cpp: the fields of PrepareOptions and
of SharedSet. A line that is neither a field nor a comment nor a function: an error (tests.cpp counts the names once more against the
structures themselves).
lists.py <repository> <out file>"""
import pathlib
import re
import sys

BRIDGE = "src/games/twattila/dlaa_bridge.hpp"
# SharedSet's name -> Bridge's, where the two differ.
HELD = {"rr_extra": "rr_extra_textures", "rt_bodies_texture": "rt_bodies"}


def fields(text, structure):
    found = re.findall(r"^struct " + structure + r" \{\n(.*?)^\};", text, re.S | re.M)
    if len(found) != 1:
        sys.exit(f"lists.py: struct {structure} is {len(found)} times in {BRIDGE}")
    names = []
    for line in found[0].splitlines():
        code = line.split("//")[0].rstrip()
        if not code or "operator==" in code:
            continue
        field = re.fullmatch(r"  [\w:]+(?:<[\w:, ]+>)? (\w+)(?: = [^,;()]+)?;", code)
        if not field:
            sys.exit(f"lists.py: a line of {structure} is no field this reads: {line.strip()}")
        names.append(field[1])
    return names


repo, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
bridge = (repo / BRIDGE).read_text(encoding="utf-8")
options, handles = fields(bridge, "PrepareOptions"), fields(bridge, "SharedSet")
out.write_text(
    "// Made by lists.py.\n"
    f"#define BRIDGE_OPTIONS(VISIT) {' '.join(f'VISIT({name})' for name in options)}\n"
    f"#define BRIDGE_OPTION_NAMES {', '.join(options)}\n"
    f"#define BRIDGE_SET(VISIT) {' '.join(f'VISIT({name}, {HELD.get(name, name)})' for name in handles)}\n"
    f"#define BRIDGE_SET_NAMES {', '.join(handles)}\n",
    encoding="utf-8",
)
print(f"{len(options)} options, {len(handles)} fields of a set")
