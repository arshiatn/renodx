"""U3d judge for B1 (look-key rows), B5 (P-U3d parameters), B6 (smoke, resets, removal) and B8 (VRAM census):
b_u3d_1215.md 5.0, 5.3 and 5.10 (R-1865). Conventions and exit codes: u3d_common.py.

Usage: python -I u3d_judge_units.py <B1|B5|B6|B8> <pins.json> <bars.json> <job folder>

bars.json (pinned by sha before data; the judge prints its sha8):
  "sdk": {"restirpt_cpp": <path>, "user_interface_cpp": <path>}  B5 refuses (INVALID) other bytes than 0099490C / A881DEE8
  "unit_offset": n            [OURS] 25: maxBounceDepth = PathTracingBounces + n (written before data)
  "neighbor_offset_count": n  the PT offsets buffer's count (F: NeighborOffsetCount, 2 B an offset, RG8_SNORM)
  "arms": [...], "rows": [...]          B5's dumps (arms of 3.2's harness, reuse rows of section 0)
  "key_runs": [...], "module_runs": [...]   B1: runs made with LightBounceResolutionUnderRR=1 / with the key unset
  "events": [...], "smoke_run", "control_run", "lookkey_run", "moving_run"   B6
  "census": {"<label>": [w, h], ...}, "prev_gbuffer_bytes_per_texel": 0 when the previous G-buffer exists already  B8

Job folder (besides job.log, u3d_common's contract):
  B1: <run>_helper.log; a run with the key on logs "LightBounceResolutionUnderRR=1" once when the helper reads it.
  B5: params_<arm>_<row>_f<1|3>.txt (build u3d) and params_ctl_medium_f<1|3>.txt (build ctl_nonrr): the bytes uploaded
      to the GPU after every setter, one "name = value" a line: RTXDI_PTParameters' members by path (reservoirBuffer.*,
      bufferIndices.*, initialSampling.*, decorrelation.*, reconnection.*, temporalResampling.*, hybridShift.*,
      boilingFilter.*, spatialResampling.*; pads left out), runtime.neighborOffsetMask / activeCheckerboardField /
      frameIndex, and four host lines: render.width, render.height, player.rays, player.bounces. Floats as decimals
      of the float32 bytes, enums as their integers.
  B6: <run>_helper.log with the lab readback's lines "PTSMOKE event=<name> frame=<n> maxM0=<m> maxM2=<m>" (the first
      module frame after each event), "PTSMOKE nonfinite=<count>" (once at the run's end) and the module's memory line
      "[TW ray tracing] pt_module memory ..." (once).
  B8: census_<label>[_matched]_helper.log: "PTALLOC render <w>x<h>", "PTALLOC <resource> <bytes>" for reservoirs,
      dup_map, smoothed_0, smoothed_1, sample_ids, pt_neighbor_offsets, selection (Matched only), prev_gbuffer (when
      new), and "PTALLOC twin_gi_reservoirs <bytes> <allocated|released>". Bytes are the logical sizes (a buffer's
      byte width; a texture's width x height x texel bytes); a heap size may follow as "heap=<bytes>" (printed).
"""
import math
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from u3d_common import Verdicts, kernel_lines, load_pins, pin_problems, sha256_file, text  # noqa: E402

bar, pins_path, bars_path, folder = sys.argv[1].upper(), sys.argv[2], sys.argv[3], sys.argv[4]
pins, pins_sha = load_pins(pins_path)
bars, bars_sha = load_pins(bars_path)
v = Verdicts(f"u3d units judge {bar}; job {os.path.basename(os.path.normpath(folder))}, pins {pins_sha}, bars {bars_sha}")
log = lambda run: text(os.path.join(folder, f"{run}_helper.log"))  # noqa: E731

if bar == "B1":
    # 5.0 (Opus check 3, changed for Q9 (a)): key rows run the twin, name it, no " +pt_module"; module rows need the key
    # unset and show " +pt_module" with its set, row and arm (non-vacuity, 5.0).
    problems = pin_problems(folder, pins, ["u3d"])
    for run in bars["key_runs"] + bars["module_runs"]:
        lines, key = kernel_lines(log(run)), "LightBounceResolutionUnderRR=1" in log(run)
        if not lines:
            v.add("INVALID", f"B1 {run}", "no kernels line (run missing or did not start)")
        elif run in bars["key_runs"]:
            v.judge(f"B1 {run}", problems + ([] if key else ["the key is not logged on"]),
                    [f"kernels line '{k['names']}' {'+pt_module' if k['module'] else 'names no twin'}" for k in lines
                     if k["module"] or not k["twin"]], f"twin {sorted({k['twin'] for k in lines})}, no +pt_module")
        else:
            v.judge(f"B1 {run}", problems, (["run with the key on"] if key else []) +
                    [f"kernels line '{k['names']}' without +pt_module" for k in lines if not k["module"]],
                    f"+pt_module {sorted({(k['set'], k['row'], k['arm']) for k in lines})}, key unset")

elif bar == "B5":
    def jenkins(a):  # L Source\RtxdiUtils.cpp:182-192 (ReSTIRPT.cpp:207, :240: uniformRandomNumber = JenkinsHash(frameIndex))
        for op in (lambda a: (a + 0x7ed55d16) + (a << 12), lambda a: (a ^ 0xc761c23c) ^ (a >> 19),
                   lambda a: (a + 0x165667b1) + (a << 5), lambda a: (a + 0xd3a2646c) ^ (a << 9),
                   lambda a: (a + 0xfd7046c5) + (a << 3), lambda a: (a ^ 0xb55a4f09) ^ (a >> 16)):
            a = op(a) & 0xFFFFFFFF
        return a

    def parse(name):
        rows = {}
        for line in text(os.path.join(folder, name)).splitlines():
            key, sep, value = line.partition("=")
            if sep:
                rows[key.strip()] = float(value) if "." in value or "e" in value.lower() else int(value)
        return rows

    # The shipped set (fc, all rows off), literals with their source: L = ReSTIRPT.cpp (0099490C), F = UserInterface.cpp
    # (A881DEE8), F SceneRenderer.cpp:992-997 (age rejection off whenever a duplication map is needed).
    BASE = {
        "decorrelation.decorrelationFactor": 0.4, "decorrelation.decorrelationStagnancyExponent": 0.5,  # L:41-42
        "decorrelation.decorrelationEmaFactor": 0.2, "decorrelation.fireflyReplacementFilterStrength": 0.7,  # L:43-44
        "decorrelation.fireflyReplacementBiasReduction": 1, "decorrelation.fireflyReplacementMultiplyBound": 15.0,  # L:45-46
        "decorrelation.decorrelationMode": 2, "decorrelation.fireflyReplacementFilterEnable": 1,  # L:48-49 (Stagnancy = 2)
        "reconnection.minConnectionFootprint": 0.02, "reconnection.minConnectionFootprintSigma": 0.2,  # L:56-57
        "reconnection.minPdfRoughness": 0.1, "reconnection.minPdfRoughnessSigma": 0.01,  # L:58-59
        "reconnection.roughnessThreshold": 0.1, "reconnection.distanceThreshold": 0.0,  # L:60-61
        "reconnection.reconnectionMode": 1,  # L:62 Footprint (RtxdiParameters.h:53)
        "temporalResampling.depthThreshold": 0.1, "temporalResampling.enableFallbackSampling": 1,  # L:78-79
        "temporalResampling.enablePermutationSampling": 0, "temporalResampling.maxReservoirAge": 30,  # L:80-81 (Q1 (a))
        "temporalResampling.normalThreshold": 0.6, "temporalResampling.historyReductionStrength": 0.5,  # L:82-83
        "temporalResampling.maxHistoryLength": 20, "temporalResampling.duplicationBasedHistoryReduction": 1,  # L:87-88
        "temporalResampling.enableAgeBasedRejection": 0,  # L:89; F SceneRenderer.cpp:992-997
        "temporalResampling.enableVisibilityBeforeCombine": 0,  # ReSTIRPTParameters.h:146, no default sets it
        "boilingFilter.boilingFilterStrength": 0.2, "boilingFilter.enableBoilingFilter": 0,  # L:96, :98
        "spatialResampling.numSpatialSamples": 1, "spatialResampling.depthThreshold": 0.1,  # L:105-106; F:400
        "spatialResampling.normalThreshold": 0.6, "spatialResampling.samplingRadius": 32.0,  # L:107-108; F:399
        "spatialResampling.numDisocclusionBoostSamples": 4,  # F Medium :398 (L:109 has 8)
        "spatialResampling.enableSpatialHeuristicMode": 0, "spatialResampling.duplicationBasedHistoryReduction": 1,  # L:110, :112
        "spatialResampling.maxTemporalHistory": 20,  # L:113
        "runtime.activeCheckerboardField": 0,
        # bufferIndices, TemporalAndSpatial (F Medium :385): L:276-288 (initial, temporal in / out, spatial in / out,
        # final shading, preserved)
        **dict(zip((f"bufferIndices.{n}" for n in ("initialPathTracerOutputBufferIndex", "temporalResamplingInputBufferIndex",
                    "temporalResamplingOutputBufferIndex", "spatialResamplingInputBufferIndex", "spatialResamplingOutputBufferIndex",
                    "finalShadingInputBufferIndex", "initialPathTracerPreservedBufferIndex")), (0, 1, 0, 0, 1, 1, 2))),
    }
    NONRR = {"temporalResampling.maxHistoryLength": 8, "temporalResampling.duplicationBasedHistoryReduction": 0,  # L:87-89
             "temporalResampling.enableAgeBasedRejection": 1, "boilingFilter.enableBoilingFilter": 1,  # L:98
             "decorrelation.decorrelationMode": 0, "decorrelation.fireflyReplacementFilterEnable": 0,  # L:48-49
             "spatialResampling.duplicationBasedHistoryReduction": 0, "spatialResampling.maxTemporalHistory": 8}  # L:112-113
    THIN_OFF = {"temporalResampling.duplicationBasedHistoryReduction": 0, "spatialResampling.duplicationBasedHistoryReduction": 0}
    PLAIN = {"decorrelation.decorrelationMode": 0, "decorrelation.fireflyReplacementFilterEnable": 0,
             "temporalResampling.enableVisibilityBeforeCombine": 1}
    # 3.2 "Harness" (arms) and section 0's Q10 (c) table (rows), each a delta from fc / all rows off.
    DELTA = {
        "fc": {}, "s": {"decorrelation.fireflyReplacementFilterEnable": 0},
        "0": PLAIN | THIN_OFF, "t": PLAIN,
        "u": PLAIN | THIN_OFF | {"decorrelation.decorrelationMode": 1, "decorrelation.fireflyReplacementBiasReduction": 0},
        "i": {"decorrelation.decorrelationMode": 1, "decorrelation.decorrelationFactor": 1.0,
              "decorrelation.fireflyReplacementFilterEnable": 0, "decorrelation.fireflyReplacementBiasReduction": 0},
        "n": {"temporalResampling.enablePermutationSampling": 1},
        "medium": {}, "basic": {},  # Basic: the module's NVIDIA default (ATN 12-15 17:5x (2)): no field
        "matched": {"spatialResampling.enableSpatialHeuristicMode": 1},  # F Ultra :419
        "near": {"spatialResampling.samplingRadius": 16.0},  # [OURS] 29
        "raytraced": {"temporalResampling.enableVisibilityBeforeCombine": 1},  # [OURS] 29
        # Lean = F Fast's module fields (:366-383): Temporal mode; L:264-269 (slots alternate on frameIndex & 1)
        "lean": {"spatialResampling.numDisocclusionBoostSamples": 2},
    }

    def expected(arm, row, got):
        want = BASE | DELTA[arm] | DELTA[row] | {k: got[k] for k in got if k.split(".")[0] in ("render", "player")}  # host inputs
        w, h, f = got.get("render.width", 0), got.get("render.height", 0), got.get("runtime.frameIndex", 0)
        depth = got.get("player.bounces", -99) + bars["unit_offset"]  # [OURS] 25's unit rule
        want |= {"initialSampling.numInitialSamples": got.get("player.rays", -1), "initialSampling.maxBounceDepth": depth,
                 "initialSampling.maxRcVertexLength": depth + 1, "hybridShift.maxBounceDepth": depth,  # F :396, :2274
                 "hybridShift.maxRcVertexLength": depth + 1,  # F :2280-2284 (library default 3 / 5, L:70-71)
                 "reservoirBuffer.reservoirBlockRowPitch": -(-w // 16) * 256,  # RtxdiUtils.cpp:127-138, block 16
                 "reservoirBuffer.reservoirArrayPitch": -(-w // 16) * 256 * -(-h // 16),
                 "runtime.neighborOffsetMask": bars["neighbor_offset_count"] - 1,
                 "temporalResampling.uniformRandomNumber": jenkins(f), "runtime.frameIndex": f}
        if row == "lean":  # L:264-269
            want |= {"bufferIndices.initialPathTracerOutputBufferIndex": f & 1, "bufferIndices.temporalResamplingInputBufferIndex": 1 - (f & 1),
                     "bufferIndices.temporalResamplingOutputBufferIndex": f & 1, "bufferIndices.spatialResamplingInputBufferIndex": 0,
                     "bufferIndices.spatialResamplingOutputBufferIndex": 0, "bufferIndices.finalShadingInputBufferIndex": f & 1}
        return want

    same = lambda a, b: struct.pack("<f", a) == struct.pack("<f", b) if isinstance(a, float) or isinstance(b, float) else a == b  # noqa: E731
    diff = lambda a, b: sorted(k for k in a.keys() | b.keys() if k not in a or k not in b or not same(a[k], b[k]))  # noqa: E731
    problems = pin_problems(folder, pins, ["u3d", "ctl_nonrr"])
    for key, want in (("restirpt_cpp", "0099490C"), ("user_interface_cpp", "A881DEE8")):
        path = bars.get("sdk", {}).get(key, "")
        if not os.path.exists(path) or sha256_file(path)[:8].upper() != want:
            problems.append(f"{key} {path or 'not named'} is not sha8 {want} (the table's source)")
    fc = parse("params_fc_medium_f1.txt")
    for arm, row in [(a, "medium") for a in bars["arms"]] + [("fc", r) for r in bars["rows"] if r != "medium"]:
        f1, f3 = parse(f"params_{arm}_{row}_f1.txt"), parse(f"params_{arm}_{row}_f3.txt")
        own = problems + [f"no params_{arm}_{row}_f{n}.txt" for n, d in ((1, f1), (3, f3)) if not d]
        if not own and f3.get("runtime.frameIndex") != f1.get("runtime.frameIndex", -9) + 2:
            own.append(f"frame indices {f1.get('runtime.frameIndex')} / {f3.get('runtime.frameIndex')} are not module frames 1 / 3")
        wrong = [] if own else [f"f{n} {k}: {d.get(k)} (want {expected(arm, row, d).get(k)})" for n, d in ((1, f1), (3, f3))
                                for k in diff(d, expected(arm, row, d))]
        if not own and diff(f1, f3) != ["runtime.frameIndex", "temporalResampling.uniformRandomNumber"]:
            wrong.append(f"f1 / f3 differ in {diff(f1, f3)} (want frameIndex and uniformRandomNumber only)")
        v.judge(f"B5 {arm} {row}", own, wrong[:6] + ([f"... {len(wrong) - 6} more"] if len(wrong) > 6 else []),
                f"{len(f1)} fields as the table; differs from fc in {diff(f1, fc) if fc else '?'}")
    # Control: the (false) set under RR differs from the table in exactly the 8 RR fields (L:48-49, :87-89, :98, :112-113);
    # judged against the literal table, not against the fc dump, so a wrong fc does not move the control's verdict.
    ctl = parse("params_ctl_medium_f1.txt")
    own, want = list(problems) + ([] if ctl else ["no params_ctl_medium_f1.txt"]), expected("fc", "medium", ctl) if ctl else {}
    if own:
        v.add("INVALID", "B5 control CONTROL_PT_PARAMS_NONRR", "; ".join(own))
    elif not diff(ctl, want):
        v.add("UNJUDGED", "B5 control CONTROL_PT_PARAMS_NONRR", "the control build uploads fc's bytes: the control did not fire")
    else:
        v.judge("B5 control CONTROL_PT_PARAMS_NONRR", [], [f"{k}: {ctl.get(k)} (want {(want | NONRR).get(k)})"
                for k in diff(ctl, want | NONRR)], f"exactly the 8 RR fields: {diff(ctl, want)}")

elif bar == "B6":
    # 5.3 smoke (d_g6 9.7 on the module route); the observable (Fable S4): on the first module frame after each event
    # max(M0) = max(M2); the lab control keeping the history across a cut reads max(M0) > max(M2).
    EVENT = re.compile(r"PTSMOKE event=(\S+) frame=(\d+) maxM0=(\d+) maxM2=(\d+)")
    problems = pin_problems(folder, pins, ["u3d", "ctl_keep_history"])
    smoke, control = log(bars["smoke_run"]), log(bars["control_run"])
    events = {m[1]: (int(m[3]), int(m[4])) for m in EVENT.finditer(smoke)}
    rows = {k["row"] for k in kernel_lines(smoke) if k["module"]}
    nonfinite = [int(n) for n in re.findall(r"PTSMOKE nonfinite=(\d+)", smoke)]
    own = problems + [f"no event line for {e}" for e in bars["events"] if e not in events]
    own += [] if nonfinite else ["no 'PTSMOKE nonfinite=' line (run did not end)"]
    own += [] if {"medium", "lean"} <= rows else [f"module rows {sorted(r for r in rows if r)} (want medium and lean: the row switch)"]
    fails = [f"{e}: max(M0) {m0} != max(M2) {m2} (history taken)" for e, (m0, m2) in events.items() if m0 != m2]
    fails += [f"{sum(nonfinite)} non-finite texels"] if sum(nonfinite) else []
    fails += [f"memory line {smoke.count('pt_module memory')} times (want once)"] if smoke.count("pt_module memory") != 1 else []
    for run, want_module in ((bars["lookkey_run"], False), (bars["moving_run"], True)):
        lines = kernel_lines(log(run))
        if not lines:
            own.append(f"{run}: no kernels line")
        elif any(k["module"] != want_module for k in lines) or not want_module and not all(k["twin"] for k in lines):
            fails.append(f"{run}: {'the twin runs' if want_module else 'the module runs or the twin is not named'}")
    caught = [e for e, m0, m2 in ((m[1], int(m[3]), int(m[4])) for m in EVENT.finditer(control)) if m0 > m2]
    if own:
        v.add("INVALID", "B6 smoke", "; ".join(own))
    elif fails:
        v.add("FAIL", "B6 smoke", "; ".join(fails))
    elif not caught:
        v.add("UNJUDGED", "B6 smoke", "the keep-history control reads max(M0) = max(M2) at every event: it did not fire")
    else:
        v.add("PASS", "B6 smoke", f"{len(events)} events start empty, rows {sorted(rows)}, 0 non-finite, memory line once;"
              f" control caught at {caught}")

elif bar == "B8":
    # 5.3 census (Fable S5): the CPU formula = the helper's allocation log to the byte.
    ALLOC = re.compile(r"PTALLOC (\S+) (\d+)(?: (allocated|released))?(?: heap=(\d+))?")
    problems = pin_problems(folder, pins, ["u3d"])
    for label, (w, h) in bars["census"].items():
        pitch = -(-w // 16) * 256 * -(-h // 16)  # RtxdiUtils.cpp:127-138 (block 16)
        texels = w * h
        want = {"reservoirs": pitch * 3 * 64,  # F RtxdiResources.cpp:175-177; ReSTIRPTParameters.h:62-73 (64 B), ReSTIRPT.h:24 (3)
                "dup_map": texels * 2, "smoothed_0": texels * 2, "smoothed_1": texels * 2,  # F RenderTargets.cpp:133-143
                "sample_ids": texels * 4, "pt_neighbor_offsets": bars["neighbor_offset_count"] * 2}  # F RtxdiResources.cpp:113
        if bars.get("prev_gbuffer_bytes_per_texel"):
            want["prev_gbuffer"] = texels * bars["prev_gbuffer_bytes_per_texel"]
        for matched in ("", "_matched"):
            run = f"census_{label}{matched}"
            body = log(run)
            got = {m[1]: (int(m[2]), m[3], m[4]) for m in ALLOC.finditer(body)}
            need = want | ({"selection": pitch * 4 * 4} if matched else {})  # F RtxdiResources.cpp:184-185 (4 neighbours, 4 B)
            twin, _ = got.pop("twin_gi_reservoirs", None), got.pop("render", None)
            own = problems + ([] if f"PTALLOC render {w}x{h}" in body else [f"no 'PTALLOC render {w}x{h}' line"])
            own += [] if twin and twin[1] else ["no twin_gi_reservoirs state line"]
            wrong = [f"{k}: {got[k][0] if k in got else 'missing'} (want {n})" for k, n in need.items() if got.get(k, (None,))[0] != n]
            wrong += [f"unexpected {k}" for k in got if k not in need]
            if twin and twin[1] == "allocated" and twin[0] != texels * 64:  # 2 x 32 B a texel (5.3, 6)
                wrong.append(f"twin_gi_reservoirs {twin[0]} allocated (want {texels * 64})")
            v.judge(f"B8 {run}", own, wrong, f"{sum(need.values()):,} B module ({sum(need.values()) / 1e9:.3f} GB), twin"
                    f" {twin[1] if twin else '?'}; heap sizes {sum(int(g[2]) for g in got.values() if g[2]) or 'not logged'}")
else:
    sys.exit(f"bar {bar}: B1, B5, B6 or B8")
v.finish()
