# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""runtime_numbers.py <tools/tw/reference> <base play> <play with the numbers as shader literals> <play with run-time numbers>:
the bar for SHaRC's numbers in b3 (R-2380 step 1), on plays of one recording with their outputs. NVIDIA's form is numbers read at
run time (RTX Remix, RTXPT); the compiler then no longer folds them, so not every byte can stay. Bar: with the numbers as literals
every chunk is byte-equal, and with run-time numbers at most 1 voxel of 10,000 differs, by at most one step of its 16-bit floats."""
import glob, os, sys
import numpy as np
sys.path.insert(0, sys.argv[1])
import rec_compare

def equal_chunks(a, b):
    same = total = 0
    for path in sorted(glob.glob(a + "/output_*.bin")):
        both = []
        for folder in (a, b):
            hashes = {}
            raw, _ = rec_compare.chunks(os.path.join(folder, os.path.basename(path)), hashes=hashes)
            both.append({**{k: bytes(v) for k, v in hashes.items()}, **{k: v for k, v in raw.items()}})
        assert both[0].keys() == both[1].keys()
        for name in both[0]:
            total += 1
            if name.startswith("sharc_"): same += sorted_table(a, name) == sorted_table(b, name)
            else: same += both[0][name] == both[1][name]
    return same, total

def table(folder):
    path, = glob.glob(folder + "/output_*_bounce.bin")
    found, _ = rec_compare.chunks(path)
    keys = np.frombuffer(found["sharc_0"], np.uint64, offset=16)
    used = np.flatnonzero(keys)
    order = used[np.argsort(keys[used])]
    return {"sharc_0": keys[order], "sharc_1": np.frombuffer(found["sharc_1"], np.uint32, offset=16).reshape(-1, 4)[order],
            "sharc_2": np.frombuffer(found["sharc_2"], np.uint32, offset=16).reshape(-1, 4)[order]}

kept = {}
def sorted_table(folder, name):
    if folder not in kept: kept[folder] = table(folder)
    return kept[folder][name].tobytes()

base, literal, runtime = sys.argv[2:5]
same, total = equal_chunks(base, literal)
print(f"{'PASS' if same == total else 'FAIL'} literals: {same} of {total} chunks equal")
sorted_table(base, "sharc_0"); sorted_table(runtime, "sharc_0")
a, b = kept[base], kept[runtime]
_, ia, ib = np.intersect1d(a["sharc_0"], b["sharc_0"], return_indices=True)
bits = [t["sharc_2"][i][:, :2].copy().view(np.uint16).reshape(len(i), 4)[:, :3].astype(np.int64) for t, i in ((a, ia), (b, ib))]
steps = np.abs(bits[0] - bits[1]).max(axis=1)
differ = int(np.count_nonzero(steps)); missing = max(len(a["sharc_0"]), len(b["sharc_0"])) - len(ia)
good = differ + missing <= len(ia) / 10000 and steps.max() <= 1
print(f"{'PASS' if good else 'FAIL'} run time: {differ} of {len(ia)} voxels differ, by {steps.max()} step(s) at most; {missing} in one play alone")
sys.exit(0 if good and same == total else 1)
