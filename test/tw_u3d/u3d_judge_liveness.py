"""U3d L-U3d liveness judge: bar B15 (b_u3d_1215.md 5.3 "L-U3d liveness", L1-L11 and Rows; opus_u3d_check_1215.md 3 B15
and 4's cap table; fix round of fable_u3d_judge_1216.md M1 / M5 / S8 / S9 / N4 / N5 and opus_u3d_judge_check_1216.md
section 6 items 1-4). Proves on the GPU that the RTXDI ReSTIR PT module's RR profile runs: history 20, thinning by the
duplication count, age reset, preserved sample, duplication inputs, count, smoothed map, firefly flag, swap probability.

Usage: python -I u3d_judge_liveness.py <pins.json> <job folder>

Runs (5090, 4K Performance, RR's request bits, the look key unset, simulation paused, 60 module frames each; build u3d
with its lab readback switch RENODX_TW_PT_LIVENESS, which compacts SDK-written buffers and edits no SDK line):
  run           build (pins file)  arm    row      set    view   dumped module frames
  fc            u3d                fc     medium   rr     still  39, 40, 60
  fc_pan        u3d                fc     medium   rr     pan    39, 40 (c5's swim path: L2 and L8 at a moving prevPos)
  s, u, 0       u3d                s/u/0  medium   rr     still  40 (L9's arm s, L11)
  lean          u3d                fc     lean     rr     still  39, 40 (Lean = F Fast: temporal only, slots 0 / 1 alternate)
  matched       u3d                fc     matched  rr     still  40 (the selection buffer)
  ctl           ctl_nonrr          fc     medium   nonrr  still  40 (CONTROL_PT_PARAMS_NONRR: L1 reads 8, L4 shows violations)
  mut_dup0      mut_dup0           fc     medium   rr     still  39, 40 (MUTANT_DUP_COUNT_0: L2 shows violations)
  mut_smooth    mut_smooth         fc     medium   rr     still  39, 40 (MUTANT_SMOOTH_PREV_OFF: L8 fails)
  mut_nodefine  mut_nodefine       fc     medium   rr     still  40 (MUTANT_NO_FIREFLY_DEFINE: the define left out)

Job contract (u3d_common): job.log pins this judge, u3d_common.py, the pins file and every build before data; each run's
lu_<run>_helper.log (Log Details on) passes u3d_common.run_problems with the run's set, row and arm and 60 module frames
(every kernels line a module line of that set / row / arm, one entry, no "leaves" / "waits" before entry + 60, no "RR
profile off" line); all runs share one entry frame and one first "leaves" frame (5.0; F1); job.log pins >= 1 job
script (F7).

Dump contract: one numpy file a run and module frame, lu_<run>_f<frame>.npz. H x W = the viewport (render size);
Ha x Wa >= H x W = the textures' allocated size.
  M uint32, age uint8, flag uint8 (the reservoir's shared flag bit), seed uint32 (randomSeed), ws float32 (weightSum),
  w float32 (RTXDI_Luminance(targetFunction) x weightSum, as Decorrelation.hlsli:68): each [3, H, W], first index = the
  reservoir buffer slot; valid uint8 [H, W] (a valid surface); mv float32 [H, W, 2] (the pixel-space motion vector .xy
  the temporal pass took); bufidx int32 [7] (uploaded that frame: initial out, temporal in, temporal out, spatial in,
  spatial out, final shading in, preserved); maps uint8 [] = 1 when the host made the duplication map, both smoothed
  maps and the sample IDs that frame (brief 3.2 "Resources": the maps only when RTXDI_PTNeedsDuplicationMap), else 0;
  with maps = 1: ids uint32 [Ha, Wa] (the sample-ID texture), dmap uint8 [Ha, Wa, 2] (the RG8_UNORM duplication map's
  bytes .x, .y), smooth float16 [Ha, Wa] (this frame's smoothed map, the one final shading read); with maps = 0 the
  three fields are absent. p float32 [H, W] (runs fc, s, u, 0: RTXDI_PTApplyDecorrelation's return value written by the
  final kernel to a lab target); sel uint32 [H, W, 4] (run matched only: the selection buffer, entry k of texel (x, y)
  at ((y W + x) 4 + k) x 4 bytes).
  Runs u and 0 (thinning off, decorrelation not Stagnancy) and ctl (the (false) set: no thinning, decorrelation None)
  must read maps = 0 (Opus M1's second observable, absorbs Fable S8); every other run reads maps = 1.

Bars (texels with a valid surface; slots by the frame's bufidx; every rule written "pass only if within the bound", so a
non-finite value is a violation, M5):
  L1 max over texels of M(temporal out) - M(slot 2) = 20 at every dumped frame of fc and lean; control ctl reads 8.
  L2 (fc on fc_pan, and lean) M(temporal out) - M(slot 2) <= cap(c) at every texel, c = the frame-39 map's .x byte at
     prevPos = round(pixel + mv.xy), 0 outside the viewport; 0 violations; c >= 1 at >= 1 % of texels else INVALID;
     fc_pan: round(mv) != 0 at >= 1 % of valid texels else INVALID (a still view cannot tell prevPos from the texel,
     Fable S9 as Opus amended); mut_dup0 shows violations.
  L3 information: slot 1's age histogram per run.
  L4 where the spatial output's seed differs from the temporal output's, the spatial output's age = 0; 0 violations; such
     texels exist (else INVALID: the reset is never exercised); control ctl shows violations.
  L5 slot 2's ages all 0; its seed at 40 differs from 39 at >= 99 % of texels with a reservoir in slot 2 at both frames.
  L6 sample ID = the final-shading slot's seed (0 where its weightSum = 0); map .y = UNORM8(min(1, age / 40)) (a byte within
     0.6 of the integer-scale value, D3D11.3 3.2.3.6); 0 mismatches.
  L7 map .x = min(count, 255) for a recount of the sample IDs over 17 x 17 without the centre on the allocated texture,
     taps outside it 0; 0 mismatches; recount >= 1 at >= 1 % of texels (pooled over the run's frames) else INVALID.
  L8 (fc on fc_pan, and lean) interior texels (prevPos >= 4 and < viewport - 4): smooth(40) = 0.2 x .y(40) / 255 + 0.8 x
     the mean of the 25 step-2 taps of smooth(39) around prevPos, |difference| <= 0.002; fc_pan's moving share as L2;
     mut_smooth fails it.
  L9 per 8 x 8 spatial group, threshold = 5.2857 x the mean of the group's non-zero w over valid texels (N5; slot:
     spatial out): w above 1.02 x threshold flagged, w < 0.98 x threshold not; >= 1 flagged texel in run fc else
     INVALID; arm s: 0 flags (else FAIL); mut_nodefine: 0 flags (else UNJUDGED: the mutant did not fire).
  L10 run fc: p = 1 on flagged texels, saturate(1.6 x smooth^0.5) on the others, within 1e-4; mean p, the flagged share
     and mean cap(c) (fc_pan's L2) printed.
  L11 the arms differ (ATN pick u3d_common.ATN["l11_by_p"], Opus section 7 item 2; True: by p, Opus M1 as amended):
     frame 40 of each arm by its own formula at valid texels within 1e-4: fc = L10's; s = saturate(1.6 x smooth^0.5) at
     every texel and 0 flags in the final-shading slot; u = 0.4 (Uniform, factor 0.4); 0 = exactly 0 (None); runs u and 0
     with maps = 1 FAIL (thinning on or Stagnancy mode on the host). Non-vacuity, else INVALID: fc's frame 40 holds >= 1
     flagged texel whose stagnancy value saturate(1.6 x smooth^0.5) is < 1 (fc vs s can differ: Fable M1's frame-40
     flag), and p > 0 somewhere in fc and in s. The frame-40 buffer digest is printed (INFO: a determinism print, never a
     bar; arms u and 0 write the same buffers by design: Decorrelation.hlsli:76-136 reads decorrelationMode and
     fireflyReplacementBiasReduction only in final shading, F FinalShading.hlsl:113-124 writes no swap back).
     False: the frame-40 digests of the SDK-written buffers differ on every pair but u / 0.
  Rows: L1, L2, L5-L8 on lean (no L4, no L9: no spatial pass); matched: every viewport texel's first selection entry is
     0xFFFFFFFF or a pixel inside the viewport within 50 px of the texel and not the texel (a zeroed, unwritten entry
     reads pixel (0, 0)), and >= 1 texel holds a pixel.
INVALID: a missing or misshaped dump, a pin, judge pin or kernels line that is not the run's (5.0), entry frames that
differ, buffer indices outside 0-2, non-finite mv at a valid texel (a harness field), a non-vacuity clause.
FAIL: buffer indices that are not the run's mode (TemporalAndSpatial's, or Fast's slot not alternating: N4, a build
fault), a non-finite SDK-written field (ws, w, smooth, p) at a valid texel (M5), maps = 1 in run u or 0, each bar's
rule. Readings (for the checks): such a fault in a control or mutant run (ctl, mut_*) makes the bar it controls INVALID
(the control itself is broken), and maps = 1 in ctl too; a control or mutant that does not fire makes its bar UNJUDGED
(5.0), never PASS. L2 / L8 on lean stay on the still view: their prevPos part is vacuous there (the cap and EMA identities
are judged; the moving share is printed). Exit codes as u3d_common.
"""
import hashlib
import itertools
import os
import sys

import numpy as np

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import u3d_common as uc  # noqa: E402

RUNS = {  # run: (build, arm, row, set, dumped frames)
    "fc": ("u3d", "fc", "medium", "rr", (39, 40, 60)),
    "fc_pan": ("u3d", "fc", "medium", "rr", (39, 40)),
    "s": ("u3d", "s", "medium", "rr", (40,)),
    "u": ("u3d", "u", "medium", "rr", (40,)),
    "0": ("u3d", "0", "medium", "rr", (40,)),
    "lean": ("u3d", "fc", "lean", "rr", (39, 40)),
    "matched": ("u3d", "fc", "matched", "rr", (40,)),
    "ctl": ("ctl_nonrr", "fc", "medium", "nonrr", (40,)),
    "mut_dup0": ("mut_dup0", "fc", "medium", "rr", (39, 40)),
    "mut_smooth": ("mut_smooth", "fc", "medium", "rr", (39, 40)),
    "mut_nodefine": ("mut_nodefine", "fc", "medium", "rr", (40,)),
}
MODULE_FRAMES = 60  # every run's module frames (the dumps' last frame is 60)
MAPLESS = ("u", "0", "ctl")  # RTXDI_PTNeedsDuplicationMap false (Decorrelation.hlsli:31-39): no maps made
WITH_P = ("fc", "s", "u", "0")
MAP_FIELDS = ("ids", "dmap", "smooth")
TS = (0, 1, 0, 0, 1, 1, 2)  # TemporalAndSpatial's buffer indices (ReSTIRPT.cpp:276-283, preserved 2 at :288)
SDK_BUFFERS = ("M", "age", "flag", "seed", "ws", "w", "ids", "dmap", "smooth")
SDK_FLOATS = ("ws", "w", "smooth", "p")  # M5: non-finite at a valid texel = FAIL
HISTORY, CONTROL_HISTORY = 20, 8  # maxHistoryLength RR / non-RR (ReSTIRPT.cpp:87)
FACTOR, EMA = np.float32(0.4), np.float32(0.2)  # decorrelationFactor, decorrelationEmaFactor (ReSTIRPT.cpp:41, :43)
MULT = np.float32(10) / np.float32(0.7) - np.float32(9)  # BoilingFilter.hlsli:34 at strength 0.7 (ReSTIRPT.cpp:44)
TOL_P = 1e-4
# cap(c) = max(1, int(lerp(20, 1, saturate(c / 288) ^ 0.1))): TemporalAndSpatial's count at prevPos (TemporalResampling.hlsli
# :409-414; power factor 0.1 x 2^(6 (1 - 0.5) - 3) = 0.1 at historyReductionStrength 0.5, ReSTIRPT.cpp:83). The literal
# table of opus_u3d_check_1215.md 4 (nearest integer boundary 1.99698 at c = 168); checked against the formula below.
CAP = np.array([20, 9, 8] + [7] * 4 + [6] * 7 + [5] * 14 + [4] * 24 + [3] * 43 + [2] * 73 + [1] * 88)
for ftype in (np.float32, np.float64):
    t = (np.arange(256, dtype=ftype) / ftype(288)) ** ftype(0.1)
    if not np.array_equal(np.maximum(1, (ftype(HISTORY) + t * ftype(1 - HISTORY)).astype(np.int64)), CAP):
        raise RuntimeError(f"the literal cap table disagrees with the SDK formula in {ftype.__name__}")  # N3: INVALID
# map .y = UNORM8(min(1, float(age) / 40)) (DuplicationMap.hlsli:38; 5-bit age, Reservoir.hlsli:32): the float32 quotient on
# the integer scale; a byte within 0.6 of it is a correct conversion (D3D11.3 functional spec 3.2.3.6, FLOAT -> UNORM).
Y = np.minimum(1, np.arange(32, dtype=np.float32) / np.float32(40)).astype(np.float64) * 255

pins_path, folder = sys.argv[1], sys.argv[2]
pins, pins_sha = uc.load_pins(pins_path)
V = uc.Verdicts(f"L-U3d liveness judge (B15); job {os.path.basename(os.path.normpath(folder))}, pins {pins_sha}")
JOB = uc.file_pin_problems(folder, __file__, None, pins_path)


def load(run):
    """({frame: arrays}, problems, faults, (entry, first leaves frame)) of one run: its pin, its log, every dump's fields and
    buffer indices.
    Faults are build faults of the run (wrong mode indices, non-finite SDK fields, maps made where none may be)."""
    build, arm, row, route, frames = RUNS[run]
    problems = list(JOB) + uc.pin_problems(folder, pins, [build])
    own, *mark = uc.run_problems(uc.text(os.path.join(folder, f"lu_{run}_helper.log")), f"lu_{run}_helper.log",
                                 module=(route, row, arm), frames=MODULE_FRAMES)
    problems += own
    faults, dumps = [], {}
    for f in frames:
        name = f"lu_{run}_f{f}.npz"
        if not os.path.exists(os.path.join(folder, name)):
            problems.append(f"no {name}")
            continue
        d = dict(np.load(os.path.join(folder, name)))  # an unreadable file raises: the crash hook reads INVALID (N3)
        h, w = d["valid"].shape if "valid" in d and d["valid"].ndim == 2 else (0, 0)
        maps = int(d["maps"].reshape(-1)[0]) if "maps" in d and d["maps"].size == 1 else None
        present = maps == 1 or any(k in d for k in MAP_FIELDS)
        ha, wa = d["ids"].shape if "ids" in d and d["ids"].ndim == 2 else (0, 0)
        want = {**{k: (3, h, w) for k in ("M", "age", "flag", "seed", "ws", "w")}, "mv": (h, w, 2), "bufidx": (7,),
                **({"ids": (ha, wa), "dmap": (ha, wa, 2), "smooth": (ha, wa)} if run not in MAPLESS else {}),
                **({"p": (h, w)} if run in WITH_P else {}), **({"sel": (h, w, 4)} if run == "matched" else {})}
        bad = [k for k, s in want.items() if k not in d or d[k].shape != s]
        if maps not in (0, 1) or bad or not h or (run not in MAPLESS and (maps != 1 or ha < h or wa < w)) or not d["valid"].any():
            problems.append(f"{name}: fields {bad} missing or misshaped, maps {maps}, or no valid texel (viewport {w} x {h},"
                            f" texture {wa} x {ha})")
            continue
        v = d["valid"] != 0
        if not np.isfinite(d["mv"][v]).all():
            problems.append(f"{name}: non-finite mv at {int((~np.isfinite(d['mv'][v])).any(-1).sum())} valid texels (harness field)")
            continue
        d["mv"] = np.where(np.isfinite(d["mv"]), d["mv"], 0).astype(np.float32)
        idx = tuple(int(i) for i in d["bufidx"])
        if any(i not in (0, 1, 2) for i in idx):
            problems.append(f"{name}: buffer indices {idx} outside the three slots")
            continue
        t = idx[2]
        if idx != TS if row != "lean" else not (t in (0, 1) and idx == (t, 1 - t, t, idx[3], idx[3], t, 2)):
            faults.append(f"{name}: buffer indices {idx} are not {'Fast' if row == 'lean' else 'TemporalAndSpatial'}'s"
                          " (ReSTIRPT.cpp:264-288; N4)")
        for k in SDK_FLOATS:
            if k in d:
                field = d[k][..., :h, :w] if k == "smooth" else d[k]
                n = int((~np.isfinite(field.astype(np.float64)) & v).sum())
                if n:
                    faults.append(f"{name}: {k} non-finite at {n} valid texels (M5)")
        if run in MAPLESS and present:
            faults.append(f"{name}: maps {maps} with fields {[k for k in MAP_FIELDS if k in d]} (want none: thinning off, not"
                          " Stagnancy, RTXDI_PTNeedsDuplicationMap false)")
        dumps[f] = d
    if len({(d["valid"].shape, d["ids"].shape if "ids" in d else None) for d in dumps.values()}) > 1:
        problems.append("frames of other sizes")
    if row == "lean" and len({int(d["bufidx"][2]) for d in dumps.values()}) != len(dumps):
        faults.append("Fast's temporal output slot does not alternate (ReSTIRPT.cpp:264-269; N4)")
    return dumps, problems, faults, tuple(mark)


R = {run: load(run) for run in RUNS}
for problem in uc.entry_problems({run: r[3] for run, r in R.items()}, "L-U3d runs"):
    for r in R.values():
        r[1].append(problem)


def with_runs(main, others=()):
    """(dumps of the first main run, problems, failures): problems of every run named; the main runs' faults are
    failures, the control / mutant runs' faults are problems (the control is broken)."""
    mains = (main,) if isinstance(main, str) else main
    problems = [p if o in mains[:1] else f"{o}: {p}" for o in mains + tuple(others) for p in R[o][1]]
    problems += [f"{o}: {p}" for o in others for p in R[o][2]]
    return R[mains[0]][0], problems, [f for o in mains for f in R[o][2]]


def history(d):
    """M of the temporal output minus M of the preserved initial sample (slot 2): the history the temporal pass took
    (TemporalResampling.hlsli:217; F GenerateInitialSamples.hlsl:70-77 writes one reservoir to slots 0 and 2)."""
    return d["M"][int(d["bufidx"][2])].astype(np.int64) - d["M"][2].astype(np.int64)


def max_history(dumps):
    return {f: int(history(d)[d["valid"] != 0].max()) for f, d in dumps.items()}


def prev_pixel(d):
    """round(pixel + mv.xy) as the temporal pass and F's smoothed-map pass take it (TemporalResampling.hlsli:391, F
    ComputeSmoothedDuplicationMap.hlsl:52); HLSL round is round to nearest even, as numpy rint."""
    ys, xs = np.mgrid[0:d["valid"].shape[0], 0:d["valid"].shape[1]].astype(np.float32)
    return np.rint(xs + d["mv"][..., 0]).astype(np.int64), np.rint(ys + d["mv"][..., 1]).astype(np.int64)


def moving(d):
    """The share of valid texels whose prevPos is not the texel (round(mv) != 0, Fable S9)."""
    v = d["valid"] != 0
    return float((np.rint(d["mv"][v]) != 0).any(-1).mean())


def thinning(prev, cur):
    """(L2 violations, c): c = the previous frame's map .x byte at prevPos, 0 outside the viewport (F RAB_Buffers.hlsli
    :142-148); the one count serves every temporal tap, fallback included (TemporalResampling.hlsli:68-92, :409)."""
    h, w = cur["valid"].shape
    px, py = prev_pixel(cur)
    c = np.where((px >= 0) & (px < w) & (py >= 0) & (py < h), prev["dmap"][py.clip(0, h - 1), px.clip(0, w - 1), 0], 0)
    return (cur["valid"] != 0) & ~(history(cur) <= CAP[c.astype(np.int64)]), c


def recount(ids):
    """Per texel, how many of its 17 x 17 neighbours (centre excluded) share its non-zero sample ID, over the allocated
    texture with taps outside it 0: the tile loads have no viewport test (DuplicationMap.hlsli:127-135, :142-155)."""
    ha, wa = ids.shape
    pad = np.zeros((ha + 16, wa + 16), ids.dtype)
    pad[8:-8, 8:-8] = ids
    count = sum((pad[8 + dy:8 + dy + ha, 8 + dx:8 + dx + wa] == ids).astype(np.int32)
                for dy, dx in itertools.product(range(-8, 9), repeat=2) if dy or dx)
    return np.where(ids != 0, count, 0)


def smoothing(prev, cur):
    """L8 violations: interior texels (filterInBounds, DuplicationMap.hlsli:63) against the EMA of :72-76, :95, :98."""
    h, w = cur["valid"].shape
    px, py = prev_pixel(cur)
    interior = (px >= 4) & (px < w - 4) & (py >= 4) & (py < h - 4)
    qx, qy = np.where(interior, px, 4), np.where(interior, py, 4)
    sp = prev["smooth"].astype(np.float32)
    taps = sum(sp[qy + 2 * dy, qx + 2 * dx] for dy, dx in itertools.product(range(-2, 3), repeat=2)) / np.float32(25)
    want = EMA * np.clip(cur["dmap"][:h, :w, 1] / np.float32(255), 0, 1) + (1 - EMA) * taps
    return (cur["valid"] != 0) & interior & ~(np.abs(cur["smooth"][:h, :w].astype(np.float32) - want) <= 0.002)


def stagnancy(d):
    """saturate(4 x 0.4 x smooth^0.5): the stagnancy swap probability (Decorrelation.hlsli:104-114)."""
    h, w = d["valid"].shape
    return np.clip(4 * FACTOR * np.sqrt(np.clip(d["smooth"][:h, :w].astype(np.float32), 0, 1)), 0, 1)


def final_flag(d):
    return d["flag"][int(d["bufidx"][5])] != 0


def flagged(dumps):
    """Flagged valid texels in the spatial output slot (the firefly flag, F PT\\SpatialResampling.hlsl:77)."""
    return sum(int(((d["flag"][int(d["bufidx"][4])] != 0) & (d["valid"] != 0)).sum()) for d in dumps.values())


def first(mask):
    ys, xs = np.nonzero(mask)
    return f"{int(mask.sum())} texels, first (x, y) ({xs[0]}, {ys[0]})"


# L1 history 20 (ReSTIRPT.cpp:87; the spatial pass adds M without a cap, SpatialResampling.hlsli:320, so M0 - M2 tops at 20).
for run in ("fc", "lean"):
    dumps, problems, failures = with_runs(run, ("ctl",) if run == "fc" else ())
    silent, detail = [], ""
    if not problems:
        maxes = max_history(dumps)
        failures += [f"frame {f} max M0 - M2 {m} (want {HISTORY})" for f, m in maxes.items() if m != HISTORY]
        control = max_history(R["ctl"][0]) if run == "fc" else {}
        silent = [f"control frame {f} max {m} (want {CONTROL_HISTORY})" for f, m in control.items() if m != CONTROL_HISTORY]
        detail = f"max M0 - M2 {maxes}" + (f"; control {control}" if control else "")
    V.judge(f"L1 {run}", problems, failures, detail, silent)

# L2 thinning by the duplication count (TemporalResampling.hlsli:406-415): fc at the pan's moving prevPos (S9).
mean_cap = {}
for bar, run in (("fc", "fc_pan"), ("lean", "lean")):
    dumps, problems, failures = with_runs(run, ("mut_dup0",) if bar == "fc" else ())
    silent, detail = [], ""
    if not problems:
        viol, c = thinning(dumps[39], dumps[40])
        v = dumps[40]["valid"] != 0
        share, move = float((c[v] >= 1).mean()), moving(dumps[40])
        mean_cap[bar] = float(CAP[c[v].astype(np.int64)].mean())
        problems = ([f"c >= 1 at {share:.2%} of texels (want >= 1 %)"] if share < 0.01 else []) + \
                   ([f"{run}: round(mv) != 0 at {move:.2%} of valid texels (want >= 1 %: a still view cannot tell prevPos)"]
                    if bar == "fc" and move < 0.01 else [])
        failures += [f"M0 - M2 > cap(c) at {first(viol)}"] if viol.any() else []
        silent = ["MUTANT_DUP_COUNT_0 shows no violation"] if bar == "fc" and not thinning(*R["mut_dup0"][0].values())[0].any() else []
        detail = f"{run}: 0 violations; c >= 1 at {share:.2%} of texels; moving texels {move:.2%}; mean cap {mean_cap[bar]:.3f}"
    V.judge(f"L2 {bar}", problems, failures, detail, silent)

# L3 information: age is 5 bits (Reservoir.hlsli:269, :291), so "<= 31" cannot fail; the proof that age rejection is off is L4.
for run, (dumps, problems, _, _) in R.items():
    if not problems:
        d = dumps[max(dumps)]
        V.info(f"L3 {run}", f"frame {max(dumps)} slot 1 ages 0..31: "
               f"{np.bincount(d['age'][1][d['valid'] != 0].astype(np.int64), minlength=32).tolist()}")

# L4 age reset where the spatial pass took a neighbour's sample (F PT\SpatialResampling.hlsl:67-68, age rejection off).
dumps, problems, failures = with_runs("fc", ("ctl",))
silent, detail = [], ""
if not problems:
    counts = {}
    for run in ("fc", "ctl"):
        took = [(d["valid"] != 0) & (d["seed"][int(d["bufidx"][4])] != d["seed"][int(d["bufidx"][2])]) for d in R[run][0].values()]
        counts[run] = (sum(int(m.sum()) for m in took),
                       sum(int((m & (d["age"][int(d["bufidx"][4])] != 0)).sum()) for m, d in zip(took, R[run][0].values())))
    problems = [] if counts["fc"][0] else ["no texel took a neighbour's sample (the reset is never exercised)"]
    failures += [f"{counts['fc'][1]} of {counts['fc'][0]} texels keep a non-zero age"] if counts["fc"][1] else []
    silent = [] if counts["ctl"][1] else [f"control: 0 of {counts['ctl'][0]} texels keep an age (want > 0)"]
    detail = f"0 of {counts['fc'][0]} texels; control {counts['ctl'][1]} of {counts['ctl'][0]}"
V.judge("L4 fc", problems, failures, detail, silent)

for run in ("fc", "lean"):
    # L5 the preserved sample is rewritten every frame (F GenerateInitialSamples.hlsl:74-77).
    dumps, problems, faults = with_runs(run)
    failures, own, detail = list(faults), [], ""
    if not problems:
        a, b = dumps[39], dumps[40]
        stale = sum(int((d["age"][2][d["valid"] != 0] != 0).sum()) for d in dumps.values())
        res = (a["valid"] != 0) & (b["valid"] != 0) & (a["ws"][2] > 0) & (b["ws"][2] > 0)
        share = float((a["seed"][2][res] != b["seed"][2][res]).mean()) if res.any() else 0.0
        own = [] if res.any() else ["no texel with a reservoir in slot 2 at frames 39 and 40"]
        failures += ([f"{stale} non-zero ages in slot 2"] if stale else []) + ([f"seed new at {share:.2%} (want >= 99 %)"] if share < 0.99 else [])
        detail = f"ages 0; seed new at {share:.2%} of {int(res.sum())} texels"
    V.judge(f"L5 {run}", problems + own, failures, detail)

    # L6 the duplication inputs of the final-shading slot (DuplicationMap.hlsli:34-39).
    failures = list(faults)
    for f, d in dumps.items() if not problems else ():
        h, w = d["valid"].shape
        fin, v = int(d["bufidx"][5]), d["valid"] != 0
        ids_bad = v & (d["ids"][:h, :w] != np.where(d["ws"][fin] == 0, 0, d["seed"][fin]))
        y_bad = v & ~(np.abs(d["dmap"][:h, :w, 1] - Y[np.minimum(d["age"][fin], 31).astype(np.int64)]) <= 0.6)
        failures += ([f"frame {f} sample ID at {first(ids_bad)}"] if ids_bad.any() else []) + ([f"frame {f} map .y at {first(y_bad)}"] if y_bad.any() else [])
    V.judge(f"L6 {run}", problems, failures, "0 mismatches")

    # L7 the count (DuplicationMap.hlsli:124-156).
    failures, hits, texels = list(faults), 0, 0
    for f, d in dumps.items() if not problems else ():
        h, w = d["valid"].shape
        count, v = recount(d["ids"])[:h, :w], d["valid"] != 0
        bad = v & (d["dmap"][:h, :w, 0] != np.minimum(count, 255))
        failures += [f"frame {f} map .x at {first(bad)}"] if bad.any() else []
        hits, texels = hits + int((v & (count >= 1)).sum()), texels + int(v.sum())
    share = hits / max(texels, 1)
    V.judge(f"L7 {run}", problems or ([f"recount >= 1 at {share:.2%} of texels (want >= 1 %)"] if share < 0.01 else []),
            failures, f"0 mismatches; recount >= 1 at {share:.2%} of texels")

# L8 the smoothed map, frames 39 -> 40: fc at the pan's moving prevPos (S9).
for bar, run in (("fc", "fc_pan"), ("lean", "lean")):
    dumps, problems, failures = with_runs(run, ("mut_smooth",) if bar == "fc" else ())
    silent, detail = [], ""
    if not problems:
        move = moving(dumps[40])
        problems = [f"{run}: round(mv) != 0 at {move:.2%} of valid texels (want >= 1 %)"] if bar == "fc" and move < 0.01 else []
        viol = smoothing(dumps[39], dumps[40])
        failures += [f"|difference| > 0.002 at {first(viol)}"] if viol.any() else []
        silent = ["MUTANT_SMOOTH_PREV_OFF passes"] if bar == "fc" and not smoothing(*R["mut_smooth"][0].values()).any() else []
        detail = f"{run}: 0 violations; moving texels {move:.2%}"
    V.judge(f"L8 {bar}", problems, failures, detail, silent)

# L9 the firefly flag (Decorrelation.hlsli:59-72, BoilingFilter.hlsli:34-71; group = RTXDI_SCREEN_SPACE_GROUP_SIZE 8 as F).
dumps, problems, failures = with_runs(("fc", "s"), ("mut_nodefine",))
silent, detail = [], ""
if not problems:
    missed = wrong = 0
    for d in dumps.values():
        h, w = d["valid"].shape
        so, v = int(d["bufidx"][4]), d["valid"] != 0
        gh, gw = -(-h // 8), -(-w // 8)
        groups = np.zeros((gh * 8, gw * 8), np.float64)
        groups[:h, :w] = np.where(v, d["w"][so], 0)  # N5: the group mean over valid texels
        groups = groups.reshape(gh, 8, gw, 8)
        nonzero = (groups > 0).sum((1, 3))
        thr = np.kron(np.where(nonzero > 0, groups.sum((1, 3)) / np.maximum(nonzero, 1), 0) * MULT, np.ones((8, 8)))[:h, :w]
        flag = d["flag"][so] != 0
        missed += int((v & ~(d["w"][so] <= 1.02 * thr) & ~flag).sum())
        wrong += int((v & (d["w"][so] < 0.98 * thr) & flag).sum())
    flags = {run: flagged(R[run][0]) for run in ("fc", "s", "mut_nodefine")}
    problems = [] if flags["fc"] else ["0 flagged texels in run fc (want >= 1 on the torch view)"]
    failures += ([f"{missed} texels above 1.02 x the threshold not flagged"] if missed else []) + \
                ([f"{wrong} texels below 0.98 x the threshold flagged"] if wrong else []) + \
                ([f"arm s: {flags['s']} flagged texels (want 0)"] if flags["s"] else [])
    silent = [f"the define left out: {flags['mut_nodefine']} flagged texels (want 0)"] if flags["mut_nodefine"] else []
    detail = f"{flags['fc']} flagged texels in the band rule; arm s 0; the define left out 0"
V.judge("L9 fc", problems, failures, detail, silent)


def p_fc_bad(d):
    """L10's rule: p = 1 on flagged texels, the stagnancy value on the others, within 1e-4 (Decorrelation.hlsli:104-114)."""
    want = np.where(final_flag(d), 1, stagnancy(d))
    return (d["valid"] != 0) & ~(np.abs(d["p"] - want) <= TOL_P)


# L10 the swap probability: saturate(4 x 0.4 x smooth^0.5), 1 when flagged.
dumps, problems, failures = with_runs("fc")
prints = []
for f, d in dumps.items() if not problems else ():
    v, bad = d["valid"] != 0, p_fc_bad(d)
    failures += [f"frame {f} p at {first(bad)}"] if bad.any() else []
    prints.append(f"frame {f} mean p {float(d['p'][v].mean()):.4f}, flagged {float(final_flag(d)[v].mean()):.3%}")
V.judge("L10 fc", problems, failures, "; ".join(prints + [f"mean cap (fc_pan) {mean_cap.get('fc', float('nan')):.3f}"]))

# L11 the arms differ (fc, s, u, 0 at the same seeds; ATN pick l11_by_p).
ARMS4 = ("fc", "s", "u", "0")
_, problems, failures = with_runs(ARMS4)
if not problems:
    f40 = {a: R[a][0][40] for a in ARMS4}
    digest = {a: hashlib.sha256(b"".join(d[k].tobytes() for k in SDK_BUFFERS if k in d)).hexdigest()[:8] for a, d in f40.items()}
    V.info("L11 digests", f"frame 40 SDK-written buffers {digest} (determinism print; u and 0 write the same buffers by design)")
    if uc.ATN["l11_by_p"]:
        valid = {a: d["valid"] != 0 for a, d in f40.items()}
        fc, s = f40["fc"], f40["s"]
        bad = {"fc": p_fc_bad(fc), "s": valid["s"] & ~(np.abs(s["p"] - stagnancy(s)) <= TOL_P),
               "u": valid["u"] & ~(np.abs(f40["u"]["p"] - FACTOR) <= TOL_P), "0": valid["0"] & ~(f40["0"]["p"] == 0)}
        failures += [f"{a} p off its formula at {first(m)}" for a, m in bad.items() if m.any()]
        s_flags = int((valid["s"] & final_flag(s)).sum())
        failures += [f"arm s: {s_flags} flagged texels in the final-shading slot (want 0)"] if s_flags else []
        split = int((valid["fc"] & final_flag(fc) & (stagnancy(fc) < 1)).sum())
        problems = ([] if split else ["fc frame 40: no flagged texel with stagnancy value < 1 (fc and s cannot differ)"]) + \
                   [f"{a}: p > 0 nowhere (cannot differ from arm 0)" for a in ("fc", "s") if not (valid[a] & (f40[a]["p"] > 0)).any()]
        detail = (f"each arm by its formula at frame 40; fc vs s at {split} flagged texels; mean p "
                  f"{ {a: round(float(d['p'][valid[a]].mean()), 4) for a, d in f40.items()} }; maps absent in u, 0")
    else:
        failures += [f"{a} = {b}" for a, b in itertools.combinations(ARMS4, 2) if {a, b} != {"u", "0"} and digest[a] == digest[b]]
        detail = f"frame 40 digests differ on every pair but u / 0: {digest}"
else:
    detail = ""
V.judge("L11 arms", problems, failures, detail)

# Rows: matched's selection buffer written (SpatialNeighborSelection.hlsli:56-62 invalid centre, :70-75 initial value,
# :84-89 candidates inside the viewport, not the centre, within radius 50, :101 packing, :119-124 store).
dumps, problems, failures = with_runs("matched")
detail = ""
if not problems:
    d = dumps[40]
    h, w = d["valid"].shape
    e = d["sel"][..., 0].astype(np.int64)
    ys, xs = np.mgrid[0:h, 0:w]
    nx, ny = e & 0xFFFF, e >> 16
    held = e != 0xFFFFFFFF
    bad = held & ~((nx < w) & (ny < h) & ((nx - xs) ** 2 + (ny - ys) ** 2 <= 2500) & ((nx != xs) | (ny != ys)))
    problems = [] if held.any() else ["no texel holds a selected neighbour"]
    failures += [f"unwritten or impossible entries at {first(bad)}"] if bad.any() else []
    detail = f"every entry written; a neighbour at {float(held[d['valid'] != 0].mean()):.2%} of valid texels"
V.judge("Rows matched", problems, failures, detail)
V.finish()
