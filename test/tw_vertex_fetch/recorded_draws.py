"""Where the soldier draws of recorded battles have their vertices and rows, for tests.cpp's part "real": every draw of the recordings, in order.

python -I recorded_draws.py <out.bin> <tw_map_trace_v3.txt> ...

The file: mark 0x2603, number of draws, then 12 numbers a draw: recording, vertex shader, vertex buffer (counted within the recording), its offset, its stride,
row buffer, its offset, its stride, indices, instances, base vertex, first instance. Never in the repository: it is made from the game's own frames.
A draw that also reads a slot besides 0 and 1 would show as "other slots" below; the recordings are the 32-bit game's and have none.
"""
import collections
import re
import struct
import sys

SHADERS = set(
    "5F9CD405 0ECFE74C DAC80ECC C2AA8FDA A691CFF4 372628AB EA1AEB0E 31B66A15 "
    "DC9FBA4A 76682C60 0D8C2A96 61DED001 25839CC5 FF473BE8 C9F9DBA5 65C0AE28".split())
DRAW = re.compile(r"^draw seq=\d+ frame=\d+ .*?kind=(\S+) index=\d+ vs=(\w+) ps=\w+ args=([\d,\-]+)")
SLOT = re.compile(r"(\d+):(0x[0-9a-fA-F]+)/(\d+)/(\d+)")

out, traces = sys.argv[1], sys.argv[2:]
draws = []
for recording, path in enumerate(traces):
    held = {}
    buffers = ({}, {})
    count = collections.Counter()
    for line in open(path, encoding="utf-8", errors="replace"):
        if not line.startswith("draw "):
            continue
        at = line.find(" vbs=")
        if at >= 0:
            for slot, buffer, stride, offset in SLOT.findall(line[at:]):
                held[int(slot)] = (buffer, int(stride), int(offset))
        match = DRAW.match(line)
        if not match or match[2] not in SHADERS:
            continue
        if match[1] != "indexed_instanced" and match[1] != "indexed":
            sys.exit(f"a draw of another kind: {line[:200]}")
        if 0 not in held or 1 not in held:
            sys.exit(f"a draw whose buffers are not known: {line[:200]}")
        count["draws"] += 1
        count["other slots"] += any(slot > 1 and int(buffer, 16) != 0 for slot, (buffer, _, _) in held.items())
        indices, instances, _, base_vertex, first_instance = (int(value) for value in match[3].split(","))
        places = []
        for slot in (0, 1):
            buffer, stride, offset = held[slot]
            places += [buffers[slot].setdefault(buffer, len(buffers[slot])), offset, stride]
        count["vertices between two"] += places[1] % places[2] != 0
        count["rows between two"] += places[4] % places[5] != 0
        count["either"] += places[1] % places[2] != 0 or places[4] % places[5] != 0
        draws.append((recording, int(match[2], 16), *places, indices, instances, base_vertex, first_instance))
    print(path.split("/runs/")[-1], dict(count), "buffers", len(buffers[0]), len(buffers[1]))
with open(out, "wb") as file:
    file.write(struct.pack("<2I", 0x2603, len(draws)))
    for draw in draws:
        file.write(struct.pack("<10IiI", *draw))
strides_at = collections.defaultdict(set)
for draw in draws:
    strides_at[(draw[0], draw[2], draw[3])].add(draw[4])
print(len(draws), "draws;", len(strides_at), "different places of vertices,", len({(d[0], d[5], d[6]) for d in draws}), "of rows; places with two strides:", sum(len(s) > 1 for s in strides_at.values()),
      "; instances at most", max(d[9] for d in draws), "all", sum(d[9] for d in draws))
