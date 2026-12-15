"""R-1867 cost report from cost_job.ps1's six runs (tools\\tw\\nsight\\runs\\r1867_<P>_<A|B|A2>).

Usage: python cost_table.py <nsight runs folder>
Two sources a run:
- Nsight GPU Trace table (table.txt): GPU ms a frame by pass over the traced frames, and "all".
- The helper's own D3D12 timestamps (the harness's per-frame "GPU ms: scene .. TLAS .. trace .. bounce .. reflections ..
  DI .." lines in <name>_ngfx.txt), frames 120 .. the frame before the trace starts: median and max a frame.
Verdicts: opus_r1867_check_1215.md section 3 (per row, noise = max(|A - A'|, 1 % of mean A)) and the design's gate
(d_r1867_1215.md section 3: total B <= A + 2 sigma, scene build B <= A + max(0.10 ms, 2 sigma); sigma from the A/A pair,
|A - A'| / sqrt 2; A = mean of A and A').
"""
import math
import os
import re
import statistics
import sys

RUNS = sys.argv[1]
STAGES = ("scene", "TLAS", "trace", "bounce", "reflections", "DI")
SCENE_PASSES = ("clusters (NVAPI)", "AS builds (BLAS, TLAS)", "place", "sway", "compact", "scene data")


def table(name):
    rows = {}
    for line in open(os.path.join(RUNS, name, "table.txt"), encoding="utf-8", errors="replace"):
        m = re.match(r"(\S.*?)\s{2,}([\d.]+)(?:\s|$)", line)
        if m and not line.startswith(("columns", "naming", "PC-sample")):
            rows.setdefault(m[1].strip(), float(m[2]))
        if line.startswith("PC-sample"):
            break
    frames = re.search(r"traced, (\d+) frame", open(os.path.join(RUNS, name, "table.txt"), encoding="utf-8", errors="replace").read())
    rows["scene build (Nsight)"] = sum(rows.get(p, 0.0) for p in SCENE_PASSES)
    return rows, int(frames[1]) if frames else 0


def helper(name):
    text = open(os.path.join(RUNS, name, f"{name}_ngfx.txt"), encoding="utf-8", errors="replace").read()
    start = int(re.search(r"Starting GPU Trace at frame (\d+)", text)[1])
    per = {s: [] for s in STAGES}
    status = set()
    for m in re.finditer(r"(?m)^frame (\d+): traced.*?GPU ms: scene ([\d.]+) \(clusters [\d.]+\), TLAS ([\d.]+), trace ([\d.]+), bounce ([\d.]+), "
                         r"reflections ([\d.]+), DI ([\d.]+) \| every frame [\d.]+ M triangles \(([^;]*);", text):
        if 120 <= int(m[1]) < start:
            for s, v in zip(STAGES, m.groups()[1:7]):
                per[s].append(float(v))
            status.add(m[8])
    per["sum"] = [sum(v) for v in zip(*(per[s] for s in STAGES))]
    return {s: (statistics.median(v), max(v)) for s, v in per.items()}, len(per["sum"]), sorted(status)


for path in ("P1", "P2"):
    names = {tag: f"r1867_{path}_{tag}" for tag in ("A", "B", "A2")}
    tables = {tag: table(n) for tag, n in names.items()}
    helpers = {tag: helper(n) for tag, n in names.items()}
    print(f"== {path}: Nsight frames traced A {tables['A'][1]}, B {tables['B'][1]}, A' {tables['A2'][1]}; helper frames A {helpers['A'][1]}, "
          f"B {helpers['B'][1]}, A' {helpers['A2'][1]}; status B {helpers['B'][2][:3]}")
    print(f"{'row':28} {'A':>8} {'Aprime':>8} {'B':>8} {'B-A':>8} {'noise':>7} opus     {'2sig':>7} gate")
    rows = [(r, "nsight") for r in tables["A"][0] if r in tables["B"][0] and r in tables["A2"][0]]
    rows += [(s, "median") for s in STAGES + ("sum",)] + [(s, "max") for s in ("scene", "sum")]
    for row, kind in rows:
        if kind == "nsight":
            a, a2, b = (tables[t][0][row] for t in ("A", "A2", "B"))
            label = row
        else:
            i = 0 if kind == "median" else 1
            a, a2, b = (helpers[t][0][row][i] for t in ("A", "A2", "B"))
            label = f"helper {row} {kind}"
        mean_a = (a + a2) / 2
        noise = max(abs(a - a2), 0.01 * mean_a)
        d = b - mean_a
        opus = "SLOWER" if d > noise else "FASTER" if d < -noise else "same"
        sig2 = 2 * abs(a - a2) / math.sqrt(2)
        gate = ""
        if row == "all" or (kind == "median" and row == "sum"):
            gate = "PASS" if b <= mean_a + sig2 else "FAIL"
        elif row in ("scene build (Nsight)",) or (kind == "median" and row == "scene"):
            gate = ("PASS" if b <= mean_a + max(0.10, sig2) else "FAIL") + ("" if path == "P1" else " (P2: noise only)")
        print(f"{label:28} {a:8.3f} {a2:8.3f} {b:8.3f} {d:+8.3f} {noise:7.3f} {opus:8} {sig2:7.3f} {gate}")
