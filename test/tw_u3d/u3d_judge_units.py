"""U3d judge for B1 (look-key rows), B5 (P-U3d parameters), B6 (smoke, resets, removal) and B8 (VRAM census):
b_u3d_1215.md 5.0, 5.3, 5.10 and 5.13 (R-1865; follow-ups F1, F2, F7 of opus_u3d_judge_fix_check_1216.md). Conventions,
job.log pins (S5: judge, u3d_common, bars and pins sha8s before data; F7: job scripts), the mode lines and the one run
rule: u3d_common.py.

Usage: python -I u3d_judge_units.py <B1|B5|B6|B8> <pins.json> <bars.json> <job folder>

bars.json (pinned by sha before data; the judge prints its sha8). The sets the brief fixes are minimums in code (M3):
the bars file may add to them, never drop.
  "sdk": {"restirpt_cpp": <path>, "user_interface_cpp": <path>}  B5 refuses (INVALID) other bytes than 0099490C / A881DEE8
  "unit_offset": n            [OURS] 25: maxBounceDepth = PathTracingBounces + n (written before data; one key for B5 and
                              the kq judge's B9, S13)
  "neighbor_offset_count": n  the PT offsets buffer's count (F: NeighborOffsetCount, 2 B an offset, RG8_SNORM)
  "b5_cell": {"render": [w, h], "rays": n, "bounces": n}   the job's declared cell: the dumps' render.* / player.* must
                              equal it (N8)
  "arms": [...], "rows": [...]          B5's dumps; minimum arms fc, s, 0, u, t, i; rows matched, near, lean, raytraced,
                              basic (3.2's harness, section 0's Q10 (c) rows; arm n is on ATN's ask)
  "key_runs": [...], "module_runs": [...]   B1: runs made with LightBounceResolutionUnderRR=1 / with the key unset;
                              minimum one of each
  "events": [...], "smoke_run", "control_run", "lookkey_run", "moving_run"   B6; minimum events: entry, cut, size,
                              stream, scene, gap, new_scene (A10.1, hab UNIFIED_EVENT_*), rr_away_back, removal,
                              recording_load, row_switch (Medium <-> Fast)
  "census": {"<label>": [w, h], ...}, "prev_gbuffer_bytes_per_texel": 0 when the previous G-buffer exists already  B8;
                              minimum 1080p 1920 x 1080, 1440p 2560 x 1440, 4k 3840 x 2160, each also "_matched"
  "run_frames": n | {"<run>": n}   the mode-frame count of B1's runs, B6's look-key and moving runs and B8's runs (F1,
                              5.13; u3d_common.run_frames): no "leaves" / "waits" before entry + n; none = INVALID

Job folder (besides job.log, u3d_common's contract):
  B1: <run>_helper.log; the helper logs "LightBounceResolutionUnderRR=<0|1>" when it reads the key; the last such line
      is the run's key (N9; none = unset). Key runs: every kernels line names its twin (+gi_twin=), no +pt_module.
      Module runs: every kernels line +pt_module set=rr. A line against that is the bar's FAIL; the run's structure
      (one entry, no leaves inside, a line without set / row / arm) is the one run rule's INVALID.
  B5: params_<arm>_<row>_f<1|3>.txt (build u3d) and params_ctl_medium_f<1|3>.txt (build ctl_nonrr): the bytes uploaded
      to the GPU after every setter, one "name = value" a line: RTXDI_PTParameters' members by path (reservoirBuffer.*,
      bufferIndices.*, initialSampling.*, decorrelation.*, reconnection.*, temporalResampling.*, hybridShift.*,
      boilingFilter.*, spatialResampling.*; pads left out), runtime.neighborOffsetMask / activeCheckerboardField /
      frameIndex, and four host lines: render.width, render.height, player.rays, player.bounces. Floats as decimals
      of the float32 bytes, enums as their integers. A value that is no number = INVALID; a non-finite float = FAIL
      (it is not the table's).
  B6: <run>_helper.log with the lab readback's lines "PTSMOKE event=<name> frame=<n> maxM0=<m> maxM2=<m> maxDup=<d>
      maxSmooth=<s>" (the first module frame after each event; maxDup / maxSmooth = the largest duplication-map byte and
      smoothed-map value read before that frame's passes: the reset list's maps, S2), "PTSMOKE nonfinite=<count>"
      (once at the run's end) and the module's memory line "[TW ray tracing] pt_module memory ..." (once). The smoke and
      control runs leave and enter the module by design (RR away and back, a recording load): their events are their
      non-vacuity, so the one-entry rule is not applied to them; their mode lines must parse, and in the smoke run each
      "enters" after the first sits on a PTSMOKE event's frame= (the helper's frame index), else INVALID (an unexplained
      re-entry); an "RR profile off" line in the smoke run = FAIL (a piece lost at an event: the recovery list, A10.1; F2).
  B8: census_<label>[_matched]_helper.log: the run's kernels line (+pt_module set=rr row=medium / matched arm=fc),
      "PTALLOC render <w>x<h>", "PTALLOC <resource> <bytes>" for reservoirs, dup_map, smoothed_0, smoothed_1,
      sample_ids, pt_neighbor_offsets, selection (Matched only), prev_gbuffer (when new), and "PTALLOC
      twin_gi_reservoirs <bytes> <allocated|released>". Bytes are the logical sizes (a buffer's byte width; a texture's
      width x height x texel bytes); a heap size may follow as "heap=<bytes>" (printed). A module resource logged twice,
      or the twin "allocated" twice without "released" between, is a double allocation: FAIL (S3).
"""
import math
import os
import re
import struct
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import u3d_common as uc  # noqa: E402

REQUIRED_ARMS, REQUIRED_ROWS = ("fc", "s", "0", "u", "t", "i"), ("matched", "near", "lean", "raytraced", "basic")
REQUIRED_EVENTS = ("entry", "cut", "size", "stream", "scene", "gap", "new_scene", "rr_away_back", "removal", "recording_load",
                   "row_switch")
REQUIRED_CENSUS = {"1080p": [1920, 1080], "1440p": [2560, 1440], "4k": [3840, 2160]}
KEY = re.compile(r"LightBounceResolutionUnderRR=(\d+)")

bar, pins_path, bars_path, folder = sys.argv[1].upper(), sys.argv[2], sys.argv[3], sys.argv[4]
pins, pins_sha = uc.load_pins(pins_path)
bars, bars_sha = uc.load_pins(bars_path)
v = uc.Verdicts(f"u3d units judge {bar}; job {os.path.basename(os.path.normpath(folder))}, pins {pins_sha}, bars {bars_sha}")
job = uc.file_pin_problems(folder, __file__, bars_path, pins_path)
log = lambda run: uc.text(os.path.join(folder, f"{run}_helper.log"))  # noqa: E731


def merged(required, extra):
    """The brief's minimum, then the bars file's additions (M3: the bars may add, never drop)."""
    return list(required) + [x for x in extra or () if x not in required]


if bar == "B1":
    # 5.0 (Opus check 3, changed for Q9 (a)): key rows run the twin, name it, no " +pt_module"; module rows need the key
    # unset and show " +pt_module" with its set (rr), row and arm (non-vacuity, 5.0).
    problems = job + uc.pin_problems(folder, pins, ["u3d"])
    key_runs, module_runs = bars.get("key_runs") or [], bars.get("module_runs") or []
    if not key_runs or not module_runs:  # M3: at least one key run and one module run
        v.add("INVALID", "B1 runs", f"key runs {key_runs}, module runs {module_runs} (want >= 1 of each)")
    for run in key_runs + module_runs:
        body = log(run)
        structure = uc.run_problems(body, run, module=uc.ANY, frames=uc.run_frames(bars, run))[0]
        lines, keys = uc.kernel_lines(body), KEY.findall(body)
        key = bool(keys) and keys[-1] == "1"  # N9: the last key line
        if run in key_runs:
            v.judge(f"B1 {run}", problems + structure + ([] if key else ["the key is not logged on (last key line)"]),
                    [f"kernels line '{k['tail']}' {'+pt_module' if '+pt_module' in k['tail'] else 'names no twin'}" for k in lines
                     if "+pt_module" in k["tail"] or not k["twin"]], f"twin {sorted({k['twin'] for k in lines}, key=str)}, no +pt_module")
        else:
            v.judge(f"B1 {run}", problems + structure, (["run with the key on"] if key else []) +
                    [f"kernels line '{k['tail']}' without +pt_module set=rr" for k in lines if not k["module"] or k["set"] != "rr"],
                    f"+pt_module {sorted({(k['set'], k['row'], k['arm']) for k in lines}, key=str)}, key unset")

elif bar == "B5":
    def jenkins(a):  # L Source\RtxdiUtils.cpp:182-192 (ReSTIRPT.cpp:207, :240: uniformRandomNumber = JenkinsHash(frameIndex))
        for op in (lambda a: (a + 0x7ed55d16) + (a << 12), lambda a: (a ^ 0xc761c23c) ^ (a >> 19),
                   lambda a: (a + 0x165667b1) + (a << 5), lambda a: (a + 0xd3a2646c) ^ (a << 9),
                   lambda a: (a + 0xfd7046c5) + (a << 3), lambda a: (a ^ 0xb55a4f09) ^ (a >> 16)):
            a = op(a) & 0xFFFFFFFF
        return a

    def parse(name):
        """({field: value}, [problems]): ints as ints, decimals as floats; a value that is no number is a problem."""
        rows, bad = {}, []
        for line in uc.text(os.path.join(folder, name)).splitlines():
            key, sep, value = line.partition("=")
            if not sep:
                continue
            value = value.strip()
            try:
                rows[key.strip()] = int(value)
            except ValueError:
                try:
                    rows[key.strip()] = float(value)
                except ValueError:
                    bad.append(f"{name}: {key.strip()} = '{value}' is no number")
        return rows, bad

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
    cell = bars.get("b5_cell") or {}
    render, rays, bounces, offsets = cell.get("render"), cell.get("rays"), cell.get("bounces"), bars.get("neighbor_offset_count")
    declared = isinstance(render, list) and len(render) == 2 and all(isinstance(x, int) and x > 0 for x in render + [rays, bounces]) \
        and isinstance(bars.get("unit_offset"), int) and isinstance(offsets, int) and offsets > 0
    HOST = {"render.width": render[0], "render.height": render[1], "player.rays": rays, "player.bounces": bounces} if declared else {}

    def expected(arm, row, got):
        """The table for (arm, row) at the declared cell (N8: the host inputs are the job's, not the dump's)."""
        want = BASE | DELTA[arm] | DELTA[row] | HOST
        f = got.get("runtime.frameIndex", 0)
        f = f if isinstance(f, int) else 0
        w, h, depth = HOST["render.width"], HOST["render.height"], HOST["player.bounces"] + bars["unit_offset"]  # [OURS] 25's rule
        want |= {"initialSampling.numInitialSamples": HOST["player.rays"], "initialSampling.maxBounceDepth": depth,
                 "initialSampling.maxRcVertexLength": depth + 1, "hybridShift.maxBounceDepth": depth,  # F :396, :2274
                 "hybridShift.maxRcVertexLength": depth + 1,  # F :2280-2284 (library default 3 / 5, L:70-71)
                 "reservoirBuffer.reservoirBlockRowPitch": -(-w // 16) * 256,  # RtxdiUtils.cpp:127-138, block 16
                 "reservoirBuffer.reservoirArrayPitch": -(-w // 16) * 256 * -(-h // 16),
                 "runtime.neighborOffsetMask": offsets - 1,
                 "temporalResampling.uniformRandomNumber": jenkins(f), "runtime.frameIndex": f}
        if row == "lean":  # L:264-269
            want |= {"bufferIndices.initialPathTracerOutputBufferIndex": f & 1, "bufferIndices.temporalResamplingInputBufferIndex": 1 - (f & 1),
                     "bufferIndices.temporalResamplingOutputBufferIndex": f & 1, "bufferIndices.spatialResamplingInputBufferIndex": 0,
                     "bufferIndices.spatialResamplingOutputBufferIndex": 0, "bufferIndices.finalShadingInputBufferIndex": f & 1}
        return want

    def same(a, b):
        """Equal uploads: floats by their float32 bytes (a non-finite float equals nothing); ints exactly."""
        if isinstance(a, float) or isinstance(b, float):
            return uc.finite(a, b) and struct.pack("<f", a) == struct.pack("<f", b)
        return a == b

    diff = lambda a, b: sorted(k for k in a.keys() | b.keys() if k not in a or k not in b or not same(a[k], b[k]))  # noqa: E731
    problems = job + uc.pin_problems(folder, pins, ["u3d", "ctl_nonrr"])
    problems += [] if declared else ["bars: b5_cell {render: [w, h], rays, bounces}, unit_offset or neighbor_offset_count not"
                                     " declared as positive integers (N8)"]
    for key, want in (("restirpt_cpp", "0099490C"), ("user_interface_cpp", "A881DEE8")):
        path = bars.get("sdk", {}).get(key, "")
        if uc.sha8(path) != want:
            problems.append(f"{key} {path or 'not named'} is not sha8 {want} (the table's source)")
    fc, _ = parse("params_fc_medium_f1.txt")
    items = [(a, "medium") for a in merged(REQUIRED_ARMS, bars.get("arms"))] + \
        [("fc", r) for r in merged(REQUIRED_ROWS, bars.get("rows")) if r != "medium"]
    for arm, row in items:
        (f1, bad1), (f3, bad3) = parse(f"params_{arm}_{row}_f1.txt"), parse(f"params_{arm}_{row}_f3.txt")
        own = problems + bad1 + bad3 + [f"no params_{arm}_{row}_f{n}.txt" for n, d in ((1, f1), (3, f3)) if not d]
        own += [] if arm in uc.ARMS and arm in DELTA and row in uc.ROWS and row in DELTA else [f"unknown arm {arm} or row {row}"]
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
    ctl, bad = parse("params_ctl_medium_f1.txt")
    own = list(problems) + bad + ([] if ctl else ["no params_ctl_medium_f1.txt"])
    want = expected("fc", "medium", ctl) if not own else {}
    if own:
        v.add("INVALID", "B5 control CONTROL_PT_PARAMS_NONRR", "; ".join(own))
    elif not diff(ctl, want):
        v.add("UNJUDGED", "B5 control CONTROL_PT_PARAMS_NONRR", "the control build uploads fc's bytes: the control did not fire")
    else:
        v.judge("B5 control CONTROL_PT_PARAMS_NONRR", [], [f"{k}: {ctl.get(k)} (want {(want | NONRR).get(k)})"
                for k in diff(ctl, want | NONRR)], f"exactly the 8 RR fields: {diff(ctl, want)}")

elif bar == "B6":
    # 5.3 smoke (d_g6 9.7 on the module route); the observable (Fable S4): on the first module frame after each event
    # max(M0) = max(M2) >= 1 (no history taken, something sampled) and the reset list's maps read 0 (S2); the lab control
    # keeping the history across a cut reads max(M0) > max(M2).
    EVENT = re.compile(r"PTSMOKE event=(\S+) (.*)$", re.M)
    FIELDS = re.compile(r"^frame=(\d+) maxM0=(\d+) maxM2=(\d+) maxDup=(\d+) maxSmooth=(\S+)$")
    problems = job + uc.pin_problems(folder, pins, ["u3d", "ctl_keep_history"])
    smoke_run, control_run = bars.get("smoke_run"), bars.get("control_run")
    smoke, control = log(smoke_run), log(control_run)

    def events_of(body, name):
        """({event: (m0, m2, dup, smooth, frame)}, problems): a line in another form or an event logged twice = a problem."""
        out, bad = {}, []
        for m in EVENT.finditer(body):
            f = FIELDS.match(m[2].strip())
            if not f:
                bad.append(f"{name}: PTSMOKE event={m[1]} line '{m[2].strip()}' not in the form of the contract")
            elif m[1] in out:
                bad.append(f"{name}: event {m[1]} logged twice (S2)")
            else:
                out[m[1]] = (int(f[2]), int(f[3]), int(f[4]), float(f[5]) if re.fullmatch(r"[-+0-9.eE]+|nan|inf", f[5]) else math.nan,
                             int(f[1]))
        return out, bad

    events, own = events_of(smoke, "smoke")
    own = problems + own + [f"no event line for {e}" for e in merged(REQUIRED_EVENTS, bars.get("events")) if e not in events]
    own += [f"{e}: max(M2) {x[1]} (want >= 1: nothing was sampled)" for e, x in events.items() if x[1] < 1]
    for run, body in ((smoke_run, smoke), (control_run, control)):
        own += [f"{run}: {k['problem']}" for k in uc.kernel_lines(body) if k["problem"]] + ([] if body else [f"{run}: no helper log"])
    frames = {x[4] for x in events.values()}  # F2: a re-entry sits on an event's frame (hab :5953: a gap, a removal, a load)
    own += [f"smoke: 'enters' at frame {f} on no PTSMOKE event's frame (an unexplained re-entry: F2)"
            for f in [k["frame"] for k in uc.mode_lines(smoke) if k["word"] == "enters"][1:] if f not in frames]
    rows = {k["row"] for k in uc.kernel_lines(smoke) if k["module"]}
    nonfinite = [int(n) for n in re.findall(r"PTSMOKE nonfinite=(\d+)", smoke)]
    own += [] if nonfinite else ["no 'PTSMOKE nonfinite=' line (run did not end)"]
    own += [] if {"medium", "lean"} <= rows else [f"module rows {sorted(r for r in rows if r)} (want medium and lean: the row switch)"]
    fails = [f"{e}: max(M0) {x[0]} != max(M2) {x[1]} (history taken)" for e, x in events.items() if x[0] != x[1]]
    fails += [f"{e}: maxDup {x[2]}, maxSmooth {x[3]} (want 0: the maps not reset)" for e, x in events.items() if x[2] or not x[3] == 0]
    fails += [f"{sum(nonfinite)} non-finite texels"] if sum(nonfinite) else []
    fails += [f"memory line {smoke.count('pt_module memory')} times (want once)"] if smoke.count("pt_module memory") != 1 else []
    fails += [f"smoke: 'RR profile off: {m}' (a piece lost at an event: the recovery list; F2)" for m in uc.OFF_LINE.findall(smoke)]
    for run, want_module in ((bars.get("lookkey_run"), False), (bars.get("moving_run"), True)):
        own += uc.run_problems(log(run), run, module=uc.ANY, frames=uc.run_frames(bars, run))[0]
        lines = uc.kernel_lines(log(run))
        if lines and (any(("+pt_module" in k["tail"]) != want_module for k in lines) or not want_module and not all(k["twin"] for k in lines)):
            fails.append(f"{run}: {'the twin runs' if want_module else 'the module runs or the twin is not named'}")
    ctl_events, bad = events_of(control, "control")
    own += bad
    caught = [e for e, x in ctl_events.items() if x[0] > x[1]]
    v.judge("B6 smoke", own, fails, f"{len(events)} events start empty with the maps at 0, rows {sorted(rows)}, 0 non-finite,"
            f" memory line once; control caught at {caught}",
            silent=[] if caught else ["the keep-history control reads max(M0) = max(M2) at every event: it did not fire"])

elif bar == "B8":
    # 5.3 census (Fable S5): the CPU formula = the helper's allocation log to the byte; one allocation a resource (S3).
    ALLOC = re.compile(r"PTALLOC (\S+) (\d+)(?: (allocated|released))?(?: heap=(\d+))?")
    problems = job + uc.pin_problems(folder, pins, ["u3d"])
    census = dict(REQUIRED_CENSUS)
    for label, size in (bars.get("census") or {}).items():
        if label in census and census[label] != size:
            problems.append(f"bars census {label} {size} is not the brief's {census[label]}")
        census.setdefault(label, size)
    offsets = bars.get("neighbor_offset_count")
    problems += [] if isinstance(offsets, int) and offsets > 0 else ["bars: neighbor_offset_count not a positive integer"]
    for label, (w, h) in census.items():
        pitch = -(-w // 16) * 256 * -(-h // 16)  # RtxdiUtils.cpp:127-138 (block 16)
        texels = w * h
        want = {"reservoirs": pitch * 3 * 64,  # F RtxdiResources.cpp:175-177; ReSTIRPTParameters.h:62-73 (64 B), ReSTIRPT.h:24 (3)
                "dup_map": texels * 2, "smoothed_0": texels * 2, "smoothed_1": texels * 2,  # F RenderTargets.cpp:133-143
                "sample_ids": texels * 4, "pt_neighbor_offsets": (offsets or 0) * 2}  # F RtxdiResources.cpp:113
        if bars.get("prev_gbuffer_bytes_per_texel"):
            want["prev_gbuffer"] = texels * bars["prev_gbuffer_bytes_per_texel"]
        for matched in ("", "_matched"):
            run = f"census_{label}{matched}"
            body = log(run)
            structure = uc.run_problems(body, run, module=("rr", "matched" if matched else "medium", "fc"), frames=uc.run_frames(bars, run))[0]
            got = {}
            for m in ALLOC.finditer(body):
                got.setdefault(m[1], []).append((int(m[2]), m[3], m[4]))
            need = want | ({"selection": pitch * 4 * 4} if matched else {})  # F RtxdiResources.cpp:184-185 (4 neighbours, 4 B)
            twin, _ = got.pop("twin_gi_reservoirs", []), got.pop("render", None)
            renders = set(re.findall(r"PTALLOC render (\d+x\d+)", body))
            own = problems + structure + ([] if renders == {f"{w}x{h}"} else [f"render lines {sorted(renders)} (want one {w}x{h})"])
            own += [] if twin and all(t[1] for t in twin) else ["no twin_gi_reservoirs state line"]
            wrong = [f"{k}: {got[k][0][0] if k in got else 'missing'} (want {n})" for k, n in need.items() if got.get(k, [(None,)])[0][0] != n]
            wrong += [f"unexpected {k}" for k in got if k not in need]
            wrong += [f"{k} allocated {len(x)} times (S3)" for k, x in got.items() if len(x) > 1]
            wrong += [f"twin_gi_reservoirs allocated twice without released between (S3)" for a, b in zip(twin, twin[1:])
                      if a[1] == b[1] == "allocated"]
            last = twin[-1] if twin else None
            if last and last[1] == "allocated" and last[0] != texels * 64:  # 2 x 32 B a texel (5.3, 6)
                wrong.append(f"twin_gi_reservoirs {last[0]} allocated (want {texels * 64})")
            v.judge(f"B8 {run}", own, wrong, f"{sum(need.values()):,} B module ({sum(need.values()) / 1e9:.3f} GB), twin"
                    f" {last[1] if last else '?'}; heap sizes {sum(int(g[0][2]) for g in got.values() if g[0][2]) or 'not logged'}")
else:
    v.add("INVALID", f"bar {bar}", "unknown bar (B1, B5, B6 or B8)")
v.finish()
