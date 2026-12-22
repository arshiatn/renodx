# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""sequence.py <play log>: what SHaRC's cache does where a game's frames are not whole (R-2380). The play: a recording with the paths'
and the reflections' requests, SHaRC and its reflections on, RENODX_TW_PLAY_HOLD=12 and
RENODX_TW_PLAY_SEQUENCE=n,cmt,n,mt,mt,n,r,cmw,n,mw,mw,n (rt_d3d12.hpp has the letters). Every held frame is held against the table
below: who filled the cache, who read it, when it was emptied, when its memory went back. A helper with the old lines (the first
request fills, the memory goes back after a clear) must fail."""
import re, sys

FILL, EMPTIED, READ, WITHOUT = "fill and read it", "fill and read it, emptied", "read it", "go without it"
# the held frame's story, its paths, its reflections, the memory after it; None: no such request
TABLE = [
    ("a whole frame", FILL, READ, "held"),
    ("a cut, its paths missed: nothing to read, and the reflections empty nothing by themselves", None, WITHOUT, "held"),
    ("whole again: the paths start from an empty cache", EMPTIED, READ, "held"),
    ("paths missed: the last frame's voxels", None, READ, "held"),
    ("missed again: too old", None, WITHOUT, "held"),
    ("whole again: the light of before is still there", FILL, READ, "held"),
    ("the reflections before the paths: the last frame's voxels", FILL, READ, "held"),
    ("a cut, its paths missed, reflections without the bit: the memory stays", None, WITHOUT, "held"),
    ("whole again: empty after the cut", EMPTIED, READ, "held"),
    ("nobody asks", None, WITHOUT, "held"),
    ("nobody asks for the second frame: the memory goes back", None, WITHOUT, "given back"),
    ("whole again: new memory", EMPTIED, READ, "held"),
]
frames = {}
for frame, who, what, memory in re.findall(r"sharc: frame (\d+): the (paths|reflections) ([^\r\n]*?), its memory (held|given back)", open(sys.argv[1], encoding="utf-8", errors="replace").read()):
    frames.setdefault(int(frame), {})[who] = (what, memory)
held = sorted(frames)[-len(TABLE):]
wrong = 0
if len(held) < len(TABLE):
    sys.exit(f"FAIL {len(held)} held frames in the log, {len(TABLE)} wanted")
for frame, (story, paths, reflections, memory) in zip(held, TABLE):
    said = {who: what for who, (what, _) in frames[frame].items()}
    after = frames[frame].get("paths" if (story.startswith("the reflections before") or "reflections" not in frames[frame]) else "reflections")[1]
    good = said.get("paths") == paths and said.get("reflections") == reflections and after == memory
    wrong += not good
    print(f"{'PASS' if good else 'FAIL'} frame {frame}, {story}: paths {said.get('paths')}, reflections {said.get('reflections')}, memory {after}")
print(f"{'PASS' if wrong == 0 else 'FAIL'}: {len(TABLE) - wrong} of {len(TABLE)} frames")
sys.exit(1 if wrong else 0)
