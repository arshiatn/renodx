"""U3d judge for bars B7 (T-starve), B9 (K-U9-0), B10 (K-U9n) and B12 (Q-U3d) (b_u3d_1215.md 5.3, 5.4, 5.6; R-1865; fix
round of fable_u3d_judge_1216.md / opus_u3d_judge_check_1216.md: M3-M8, S7, S12-S14, reading 5; follow-ups F1, F3-F8, F10
of opus_u3d_judge_fix_check_1216.md; step-2 round J-a..J-g of fable_u3d_step2_ruling_1216.md as amended by its Opus check
opus_u3d_step2_ruling_check_1216.md: N = PathTracingBounces + 1, k1h_ctl for k1, the identity floor, the equivalence; delta
round of fable_u3d_judge_delta_1216.md as amended by its Opus check opus_u3d_judge_delta_check_1216.md: M1 one texel set S a
cell (R7.4 amended), M2 non-finite texels (R7.4a), S1-S3, S6-S8, N4, X2).

Usage: python -I u3d_judge_kq.py <B7|B9|B10|B12> <pins.json> <bars.json> <job folder>
pins.json: u3d_common's pins file (+ "bias_tool": <sha8> only when u3d_common.ATN["q_word_from_numbers"] is False).
bars.json (sha-pinned before data: job.log's "pin bars <sha8>", checked; its sha8 printed):
  {"k_table": "<c6 k_table.json path>", "k_table_sha8": "<sha8>",
   "k1": {"E": 1.0, "a": 0.5, "scenes": {"k1h": 4, "k1h7": 7},   # N (null = the infinite sum: no bridge run makes it, R2)
          "control": {"scene": "k1h_ctl", "against": "k1h", "n": 4, "own_value": true}},   # R2: in code, the bars repeat it
   "unit_offset": <int>,                         # [OURS] 25: maxBounceDepth = PathTracingBounces + offset (3.2; 3: R1);
                                                 # one key, shared with u3d_judge_units.py's B5 (S13)
   "stated": {"<K2 / K4 scene>": {"value": <number> | {"<region>": <number>}, "declared_exact": ["<region>", ...]}
              | "not a K scene for the module"},  # B9: each scene's GI-stream value, stated before data (k1, k1_ctl: R2)
   "identity": {"scene": "<harness scene + env>", "min_count": {"rcgt2": <int >= 1000>}, ...},   # B9 (R4 (d))
   "eq": {"build": "u9_0", "streams": {"bridge": {"stem": "rt_pt_bridge_lab", ...}, "twin": {"stem": "rt_path_probe_unified",
          ...}}, "scene": {"env": "<lit scene env>", ...}, "cells": {"<cell>": {"probe_kind": <int>, "bounces": <int: the
          PATH_BOUNCES its paths read>, "env": "<cell env>", ...}}, "seeds": 8, "tiles": [6, 4], "min_texels": 4096,
          "min_tiles": 12, "bound_se": 5.0, "power_scale": 1.02},   # B9's equivalence (R7); a missing number = the code's;
                                                 # exactly one RENODX_TW_PATH_PROBE=<probe_kind>,<rays 1-94> token a cell
                                                 # across the scene, cell and stream envs (Fable S3, Opus check S3)
   "pt_di_dumps": ["<dump name>", ...],          # B7 checks 1-3 (PT DI's dumps)
   "output": "helper", "torch_mask": "torch_lit", "bias_metric": "mean", "error_metric": "relMSE",
   "q_scenes": [...],                            # B12: the brief's six are in code (below); the bars may add, never drop
   "e4_occluded_masks": {"<E4 scene>": ["<mask>", ...]}}   # B12's control masks, named before data, every E4 scene
  A text value of "identity" or "eq" (keys without a leading _; a string, or a string in a list: Opus check X2) still
  holding a "<letter...>" placeholder (Opus check S8: "1 << 27 ... ->" is text) = INVALID: the job author writes the
  scenes and envs before the pin (step-2 ruling 3.2) [OURS: a bars file pinned with its scene unwritten states nothing].
Minimum sets in code (M3; the bars file may add or tighten, never drop or loosen: that = INVALID): K1 scenes k1h (N 4),
k1h7 (7) and the k1h_ctl control (against k1h, n 4, its own value too: R2); identity rcgt2 >= 1000 paths (R4 (d));
equivalence cells at probe kinds 8 (PROBE_ESTIMATOR) and 10 (PROBE_REFERENCE: Opus N3), >= 8 seeds, the 6 x 4 tiles and
4096 texels a judged tile (both fixed: raising min_texels turns judged tiles empty, a loosening: Fable S1), >= 12 judged
tiles, bound <= 5.00 SE, power scale <= 1.02 (R7); B12 scenes e4_1, e4_2, e4_3, e4_4,
lights500, e6 (5.6: E4 x 4 + lights500 + E6); B7 scenes t_starve_3, t_starve_crowded.

Job folder (besides job.log and dumps_<build>.tsv, u3d_common): runs and builds (u3d_common.BUILDS):
  run            build         arm row      log (M4)              run            build     arm row      log
  K: u9_0        u9_0          -   -        no +pt_module         Q: i, 0, fc, t u3d       arm medium   module
     mut_depth_m1 mut_depth_m1 -   -        no +pt_module            ctl         ctl       -   -        no +pt_module
     u3d_<a>     u3d           a   medium   module (a = i 0 u t s fc) mut_vis1   mut_vis1  0   medium   module (F3)
     u3d_0_matched u3d         0   matched  module                   e4x103      E4's synthetic x 1.03: no build, no log
     u3d_0_fast  u3d           0   lean     module (Fast = Lean)     tstarve_fc  u3d       fc  medium   module
                                                                     tstarve_twin ctl      -   -        no +pt_module
                                                                     tstarve_mut_vis1 mut_vis1 fc medium module
  eq: bridge     u9_0          -   -        no +pt_module (the equivalence's two streams, R7.1; one launch a cell; _rerun:
      twin       u9_0          -   -        no +pt_module  a FAIL cell's re-run with fresh seeds)
- k_<run>.json: one K run of c6's K pipeline: {"build", "arm", "row" (the table's, M4), "seeds": [ids], "frames": the
  run's mode-frame count (F1: the K pipeline fixes it; every scene's log is read with it), "scenes":
  {"<scene>": {"path_tracing_bounces": B, "max_bounce_depth": D, "regions": {"<region>": [per-seed mean]}}}}; k1h_ctl
  (R2) in B9's u9_0 and B10's five judged runs (its own value; u3d_0's and u9_0's also the control). Regions, closed forms
  and declared_exact are c6's k_table.json's. k_<run>_rerun.json: a FAIL item's one re-run with fresh seeds (S12, ATN 7.4).
- q_<run>_<scene>.json: the gto Q-gate's result of one arm against the reference: {"build", "arm", "row", "frames" (the
  table's; the run's mode-frame count, F1; none of the four for e4x103), "verdict" OK / INVALID / REFUSED (gpu_gate.py
  --quality), "rows": [{"output", "metric", "mask", "a" (reference mean), "b" (arm mean), "floor", optional "verdict":
  AT FLOOR, BIAS, BETTER, WORSE or NO CHANGE, any other word INVALID (F6)}]} (+ "tool_sha8" when ATN q_word_from_numbers
  is False).
- <prefix>_<run>_<scene>_helper.log (prefix k / q / eq; one launch a run and scene, an eq run's "scene" its cell; the K
  and eq jobs copy seed 0's, the jobs read every seed's): read through u3d_common.run_problems (the one run rule, 5.0 /
  S1 / A1): a module run's every kernels line is "+pt_module set=rr row=<row> arm=<arm>", one entry, no "leaves" /
  "waits" before entry + the json's "frames", no "RR profile off"; a ctl / U9-0 run has a kernels line and no
  +pt_module; a B9 K run (builds u9_0, mut_depth_m1) and an eq bridge run also name rt_pt_bridge_lab in a kernels line
  and rt_path_probe_unified in none (J-e: the lab kernel ran, not the twin's fall-back), an eq twin run the reverse
  (R7.1). The judged runs of one scene (the cell: B9 u9_0 + mut_depth_m1; B9 eq bridge + twin; B10 the five judged runs;
  B12 i, 0, fc, ctl, mut_vis1; B7 the three T-starve runs) share one entry frame and one first "leaves" frame (5.0, F1).
  Stated runs (u3d_t, u3d_s, u3d_fc, q t) are checked by the rule and printed, not in a cell.
- identity_<build>.json (B9, u9_0 and mut_replay_seed): {"build": <the file's build> (F5, M4's rule), "classes": {"rc2"
  | "rcgt2" | "light": {"count": n, "max_rel_target": x, "max_abs_jacobian_m1": y}}, "round_trip": {"paths": n,
  "mismatches": m}, "saturated": {<class>: n}, "nonfinite": {<class>: n}} (the converter's FP16 read: R4 (b), Opus N7).
- eq_<stream>.json (B9, stream bridge / twin; eq_<stream>_rerun.json: a FAIL cell's one re-run, fresh seeds): {"build":
  "u9_0", "stream", "stem" (the stream's), "seeds": [ids, one distinct list for both streams], "frames": the launch's
  mode-frame count, "cells": {"<cell>": {"probe_kind", "path_tracing_bounces" (the bars cell's), "mask_sha8": 8 upper-case
  hex digits, the sha8 of the cell's texel set S (R7.4 as amended: the texels finite and not all zero at >= 1 seed of either
  stream; one converter call cuts both streams' jsons with it), "tiles": {"<x>_<y>" (x 0-5 across, y 0-3 down: the 6 x 4
  tiles of the bounce texels, bounce_width x bounce_height, Opus N9): {"texels": |S in the tile|, "values": [a seed: the K
  scalar (k_table.py's BT.709 Y) summed over the tile's texels of S finite at that seed / texels], "nonfinite": [a seed:
  the tile's texels, every one, in S or not, with a non-finite r, g, b or w (R7.4a)], "rgb": [[r, g, b] a seed] (optional:
  INFO only, Opus N11)}}}}}.
  [OURS: probe_kind is the job's label, tied to the launch by the bars env check (Fable S3) and by the plan check (its eq
  rows merge the scene, cell and stream envs); mask_sha8 proves both jsons were cut with one S.]
Rules:
- Every judged number finite (M5): K region values, depths, identity numbers, round-trip paths and mismatches, Q rows'
  a / b / floor; else INVALID. Each rule reads "pass only if x <= bound".
- K (A00.5, U :3928-3931; d_g6 9.4): K >= 8 seeds; a region passes when |mean - closed| <= 5.00 SE (t(1 - 0.05 / 64, 7),
  used two-sided: 1.57e-3 a region); declared_exact regions by the same rule with c6's EXACT tolerance 1e-4 |c| + 1e-7 as
  the bound's floor (reading 5, u3d_common.ATN["k_exact_floor"]; never bit equality, 5.4); a region with SE = 0 not
  declared is UNJUDGED, and so is a declared region with SE = 0 when ATN says no to the floor ((0, 0): never bit
  equality, F10). B10 items: E x 1.02 must read BIAS, else UNJUDGED (power). Expected false-FAIL rate of a correct
  build (S12, printed; RATE below). ATN 7.4 (u3d_common.ATN["chance"]): "a" = a FAIL item's re-run (K, equivalence) is
  printed beside it as INFO, the word stays FAIL; "b" = only a second FAIL counts (no re-run, or a re-run that is not
  valid, = INVALID, as NF / NS: F8).
- K1 (step-2 ruling R2): k1h (N 4) and k1h7 (N 7) against c6's closed forms; k1h_ctl (albedo 0.51) must FAIL against
  k1h's (the data control: a control that does not FAIL = UNJUDGED) and is judged against its own c6 entry
  (0.97021484375, declared exact), never through k1_refs' E a (1 - a^N) / (1 - a) at the bars' a (Opus N4).
- [OURS] 25's unit rule on every K run but the depth mutant (S7: it reports its true depth; printed): maxBounceDepth =
  PathTracingBounces + unit_offset and N = PathTracingBounces + 1 (R1: the player's row b, a path meets b + 1 surfaces;
  k1h 3 / 4, k1h7 6 / 7, k1h_ctl 3 / 4); both exact equalities.
- B9 identity (R4 (d), Opus N8): the "> 2" class (the only one that replays: the only one MUTANT_REPLAY_SEED can break)
  needs >= max(1000, bars min_count.rcgt2) paths, else "B9 identity rcgt2" and the control read UNJUDGED (a FAIL
  stands); the class counts of u9_0 and mut_replay_seed are equal, else every identity item and the control are INVALID
  (the lab kernel's class is the initial reservoir's, rt_pt_bridge_lab.cs_6_5.hlsl:80, :96 at 6e428bdd9; the mutant
  moves only the replay's seed, rt_rtxdi_pt_bridge.hlsli:410-413; N8 names rcgt2, [OURS] all three classes: the same
  reason holds for each); a saturated or non-finite texel breaks its class (5.0: a non-finite SDK-written float at a
  valid texel = FAIL, R4 (b)).
- B9 equivalence (R7 as amended by Opus N3, N6, N9, N11, N12, and R7.4 / R7.4a by the Opus check of 12-16; part of B9):
  per cell, the bridge stream against the twin stream at the same seeds, both cut with one texel set S (R7.4: a texel that
  one stream lights and the other leaves dark is judged as light by the tile rule, FAIL, not INVALID [OURS, test design:
  the tile rule and the power control are unchanged by one common scale, so the shared count moves no word]); a tile with
  < 4096 texels is empty (printed, not judged); a judged tile passes iff |mean_b - mean_t| <= bound_se x sqrt(SE_b^2 +
  SE_t^2) (unpaired, K >= 8 a stream [OURS] (ruling 4, Opus N12): conservative, the shared per-seed state only costs
  power, which the power control checks); SE_b = SE_t = 0 = UNJUDGED (never bit equality); one SE 0 cannot PASS (one
  sample, not K >= 8: UNJUDGED, a FAIL stands; Fable S2); the twin x power_scale must read FAIL by the same rule, else the
  tile is UNJUDGED, but a tile's FAIL stands whatever its power control reads (N6). Cell: FAIL if a tile fails; UNJUDGED
  under min_tiles judged tiles or with an unjudged tile; else PASS; its power item PASS iff the control reads FAIL in
  every judged tile (>= min_tiles). Non-finite texels (R7.4a) and problems, in this order (Opus check 2.2): (1) the job's,
  the bars' or the bridge's own problem (its json's build / stream / stem / kind / bounces, its log, its seeds, a malformed
  tile, value or nonfinite) = INVALID; (2) else a bridge count > 0 in any tile (empty ones too) at any seed = FAIL with
  the count, tiles and seeds (5.0, R4 (b)), whatever the twin's json, the tile rule or the power control reads (a
  non-finite FAIL is no chance word: its re-run is printed, the word stays); (3) else any other problem = INVALID; (4)
  else a twin count > 0 = both items INVALID with the count (the reference stream is broken: a twin defect for ATN); (5)
  else the tile rule. The power item is INVALID on any problem or a twin count, else as computed. Other problems: a seed
  list, texel set (mask_sha8, 8 hex digits) or tile texel count that differs (not cut with one S), a bridge value
  bit-equal to the twin's at the same seed and judged tile (the key did not take, R7.1) [OURS: empty tiles are not
  compared], the cell's entry rule, a missing or malformed twin json, cell, tile, value or count.
- B10: the key-blind check is gone (Opus N5): the grey furnace is noise-free through the module, so correct arms read
  the same K values; the arms' parameter uploads are judged by B5 (u3d_judge_units.py), not here (Fable S6).
- Q word (M7; 5.6 and 5.3 check 4, under u3d_common.ATN["q_word_from_numbers"]): the judge decides from each row's
  numbers. Error rows (relMSE, FLIP: lower is better, against the reference): AT FLOOR iff b <= 2 x floor (gpu_gate.py's
  rule applied to the arm); signed rows (mean over a mask): AT FLOOR iff |b - a| <= 2 x floor (gto B.5: within 2 x the
  floor from two reference seeds); else BIAS. A floor not finite or <= 0, an unknown metric, a duplicate (output,
  metric, mask) key (M6), a row word AT FLOOR / BIAS that disagrees with the numbers, or a row word outside AT FLOOR,
  BIAS, BETTER, WORSE, NO CHANGE (F6) = INVALID (gpu_gate's own comparison words BETTER / WORSE / NO CHANGE are not bias
  words and are not compared). ATN False: the row's word (AT
  FLOOR / BIAS) from the tool pinned as pins "bias_tool" (the json's "tool_sha8").
- B12 (5.6): i and 0 AT FLOOR on every row; fc: |fc - ref| <= |ctl - ref| + floor on every bias-metric row, the control's
  row with fc's reference a and floor (S14; one reference, one floor) else INVALID. MUTANT_BRIDGE_VIS_1, run on arm 0
  row medium (F3: the judged arm, AT FLOOR by this bar, so a BIAS is the mutant's own; fc's own bias could fake it), must
  read BIAS on every named occluded mask (M8 (a)); E4 x 1.03 must read BIAS on every judged (output, metric, mask) row of
  arms i and 0 in each E4 scene (M8 (b), d_g6 9.3), each x 1.03 row with arms i / 0's reference a and floor on its key
  (F4; one reference, one floor, else INVALID): a silent or missing key makes the control UNJUDGED (INVALID when
  missing) and the i / 0 items whose rows include it UNJUDGED (a BIAS there stays FAIL).
- B7 (5.3): check 4 on tstarve_fc AT FLOOR on (output, bias metric, torch mask) and (output, error metric, torch mask);
  checks 1-3 PT DI dumps sha256-equal to the ctl build's; MUTANT_BRIDGE_VIS_1 (on fc: B7's judged arm) BIAS on the torch
  mask of t_starve_crowded.
A control that does not fire makes its item UNJUDGED (5.0), never PASS. Exit codes: u3d_common.
"""
import json
import math
import os
import re
import statistics
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import u3d_common as uc  # noqa: E402

BOUND = 5.00
REL = 1e-5  # identity shift: targetFunction relative, Jacobian - 1 absolute (5.4; RTXDI_DEBUG's retrace)
EXACT = uc.ATN["k_exact_floor"]  # reading 5 (ATN 7.5)
ERROR_METRICS, SIGNED_METRICS = ("relmse", "flip"), ("mean",)  # M7's two kinds
ROW_WORDS = ("AT FLOOR", "BIAS", "BETTER", "WORSE", "NO CHANGE")  # gpu_gate.py:655-660's words (F6); absent allowed
K1_MIN = {"k1h": 4, "k1h7": 7}  # step-2 ruling R2: N 4 / 7 through the bridge (M3); k1 / k1_ctl are not K scenes for it
# R2: the data control k1h_ctl (albedo 0.51, N 4) against k1h's closed form, and its own c6 value [OURS] (ruling 4: the only
# albedo-changed helper stream c6 has)
K1_CTL = {"scene": "k1h_ctl", "against": "k1h", "n": 4, "own_value": True}
IDENTITY_MIN = 1000  # R4 (d): rcgt2 paths [OURS] (ruling 4: 0.012 % of a 4K frame; enough to stand for the class)
EQ_STEMS = {"bridge": "rt_pt_bridge_lab", "twin": "rt_path_probe_unified"}  # R7.1: RENODX_TW_PT_BRIDGE=1 / unset
EQ_KINDS = (8, 10)  # R7.2 + Opus N3: PROBE_ESTIMATOR, PROBE_REFERENCE (no screen, no cache: every copied rule each vertex)
EQ_GRID = (6, 4)  # R7.4 [OURS] (ruling 4: fixed before data, not tuned to a picture; 24 tiles keep the K rule's family size)
EQ_TILES = [f"{x}_{y}" for y in range(EQ_GRID[1]) for x in range(EQ_GRID[0])]
EQ_MIN = {"seeds": 8, "min_tiles": 12}  # R7.5 [OURS] (ruling 4): the bars may raise these
EQ_TEXELS = 4096  # R7.4 [OURS] (ruling 4): fixed like the tiles (Fable S1: raising it turns judged tiles empty, a loosening)
EQ_RAYS = 94  # RENODX_TW_PATH_PROBE's rays a texel a frame: 1-94 (Opus check S3; rays above 94 stop there)
EQ_MAX = {"bound_se": BOUND, "power_scale": 1.02}  # R7.5 / R7.6 [OURS] (ruling 4; 1.02 = 5.4's K-U9n number): may lower
Q_MIN = ("e4_1", "e4_2", "e4_3", "e4_4", "lights500", "e6")  # 5.6 (M3, Opus: + E6)
T_SCENES = ("t_starve_3", "t_starve_crowded")  # 5.3 (U :530)
RATE = {"B9": "K1 ~0 (k1h, k1h7, k1h_ctl: 36 regions, declared exact, judged by the floor; 5.5 % if they were noisy); the"
              " equivalence at most 7.5 % (union bound over 48 tiles; 7.2 % if independent), ~0.9 % with like variances (Y has"
              " them); a systematic difference FAILs by design, not by chance",
        "B10": "~0 by the floor (k1h, k1h7, k1h_ctl declared exact); up to 24.6 % (180 regions: 5 runs x 3 scenes x 12) if"
               " the module's values are noisy"}
BUILDS = {"B7": ("u3d", "ctl", "mut_vis1"), "B9": ("u9_0", "mut_depth_m1", "mut_replay_seed"), "B10": ("u3d",),
          "B12": ("u3d", "ctl", "mut_vis1")}
MODULE, PLAIN = "module", "plain"
RUNS = {  # run: (file prefix, build, arm, row, log kind); None kind: no build, no log (E4's synthetic x 1.03)
    "u9_0": ("k", "u9_0", "-", "-", PLAIN), "mut_depth_m1": ("k", "mut_depth_m1", "-", "-", PLAIN),
    **{f"u3d_{a}": ("k", "u3d", a, "medium", MODULE) for a in ("i", "0", "u", "t", "s", "fc")},
    "u3d_0_matched": ("k", "u3d", "0", "matched", MODULE), "u3d_0_fast": ("k", "u3d", "0", "lean", MODULE),
    **{a: ("q", "u3d", a, "medium", MODULE) for a in ("i", "0", "fc", "t")},
    "ctl": ("q", "ctl", "-", "-", PLAIN), "mut_vis1": ("q", "mut_vis1", "0", "medium", MODULE),  # F3: arm 0
    "e4x103": ("q", None, None, None, None),
    "tstarve_fc": ("q", "u3d", "fc", "medium", MODULE), "tstarve_twin": ("q", "ctl", "-", "-", PLAIN),
    "tstarve_mut_vis1": ("q", "mut_vis1", "fc", "medium", MODULE),
    **{stream: ("eq", "u9_0", "-", "-", PLAIN) for stream in EQ_STEMS},
}
RUNS |= {f"{r}_rerun": e for r, e in RUNS.items() if e[0] in ("k", "eq")}

bar, pins_path, bars_path, folder = sys.argv[1].upper(), sys.argv[2], sys.argv[3], sys.argv[4]
pins, pins_sha = uc.load_pins(pins_path)
bars, bars_sha = uc.load_pins(bars_path)
v = uc.Verdicts(f"u3d kq judge {bar}; job {os.path.basename(os.path.normpath(folder))}; pins {pins_sha}; bars {bars_sha}")
job = uc.pin_problems(folder, pins, BUILDS.get(bar, ())) + uc.file_pin_problems(folder, os.path.abspath(__file__), bars_path, pins_path)
if bar not in BUILDS:
    job.append(f"unknown bar {bar}")


def load(name):
    path = os.path.join(folder, name)
    return json.loads(uc.text(path)) if os.path.exists(path) else None


kt_path = bars.get("k_table", "")
kt_ok = os.path.exists(kt_path) and uc.sha8(kt_path) == str(bars.get("k_table_sha8", "")).upper()
if bar in ("B9", "B10") and not kt_ok:
    job.append(f"k_table {kt_path} missing or not sha8 {bars.get('k_table_sha8')}")
kt = json.loads(uc.text(kt_path)) if bar in ("B9", "B10") and kt_ok else {}
E, A = bars.get("k1", {}).get("E", 1.0), bars.get("k1", {}).get("a", 0.5)
K1 = {**K1_MIN, **bars.get("k1", {}).get("scenes", {})}
if bar in ("B9", "B10"):
    job += [f"bars k1 scenes drop or change the brief's {s} (N = {n}; M3)" for s, n in K1_MIN.items()
            if s not in bars.get("k1", {}).get("scenes", {}) or bars["k1"]["scenes"][s] != n]
    k1_ctl = bars.get("k1", {}).get("control")
    job += [] if isinstance(k1_ctl, dict) and all(k1_ctl.get(k) == x for k, x in K1_CTL.items()) else \
        [f"bars k1.control {k1_ctl!r} is not the brief's {K1_CTL} (step-2 ruling R2; the bars may add keys, never change these)"]
    job += [] if isinstance(bars.get("unit_offset"), int) else ["bars name no integer unit_offset ([OURS] 25's rule, S13)"]

LOGS = {}
# J-e (step-2 ruling F4, its Opus check: MUST) and R7.1: a lab kernel run (B9's K runs, the eq bridge) names its stem and
# never the twin's; an eq twin run the reverse. A lab PSO that fails leaves the probe frame to rt_path_probe_unified
# (rt_d3d12.hpp:1508-1530 at 1fe17113f), whose k1h is also 0.9375; the probe frame's kernels text names the stem that ran
# (rt_d3d12.hpp:6613-6626). The jobs read every seed's log; the judge reads seed 0's.
STEMS = {**{r: (EQ_STEMS["bridge"], EQ_STEMS["twin"]) for r in ("u9_0", "mut_depth_m1", "bridge")},
         "twin": (EQ_STEMS["twin"], EQ_STEMS["bridge"])}  # run: (the stem it names, the stem it never names)
STEMS |= {f"{r}_rerun": s for r, s in STEMS.items()}


def log_check(run, scene):
    """(problems, entry frame, first leaves frame) of <prefix>_<run>_<scene>_helper.log by the one run rule (M4, S1, A1),
    with the run's mode-frame count from its json's "frames" (F1); a lab or twin run's also by its stems (J-e, R7.1)."""
    if (run, scene) not in LOGS:
        prefix, build, arm, row, kind = RUNS[run]
        name = f"{prefix}_{run}_{scene}_helper.log"
        frames = (load({"k": f"k_{run}.json", "eq": f"eq_{run}.json"}.get(prefix, f"q_{run}_{scene}.json")) or {}).get("frames")
        log = uc.text(os.path.join(folder, name))
        LOGS[run, scene] = ([], None, None) if kind is None else uc.run_problems(
            log, name, module=("rr", row, arm) if kind == MODULE else None, frames=frames)
        if run in STEMS and log:
            (want, never), stems = STEMS[run], [(k["frame"], k["names"]) for k in uc.kernel_lines(log)]
            if not any(want in names for _, names in stems):
                LOGS[run, scene][0].append(f"{name}: no kernels line names {want}: its kernel did not run (J-e, R7.1)")
            LOGS[run, scene][0].extend(f"{name}: kernels line at frame {frame} names {never}: the other kernel ran (J-e, R7.1)"
                                       for frame, names in stems if never in names)
    return LOGS[run, scene]


def cell_problems(scene, runs):
    """5.0: the judged runs of one scene share one entry frame and one first leaves frame (F1)."""
    return uc.entry_problems({r: log_check(r, scene)[1:] for r in runs}, f"{bar} {scene} cell")


def json_problems(run, body, name):
    """M4: the json's own build / arm / row are the run table's."""
    _, build, arm, row, kind = RUNS[run]
    got = tuple(body.get(k) for k in ("build", "arm", "row"))
    return [] if kind is None or got == (build, arm, row) else [f"{name} names build / arm / row {got} (want {(build, arm, row)}, M4)"]


def closed_k1(n):
    """U :549, :1721: L_N = E a (1 - a^N) / (1 - a); N None = the infinite sum E a / (1 - a)."""
    return E * A * (1 - (0 if n is None else A ** n)) / (1 - A)


def ref_of(scene, value=None, declared=None):
    """{region: (closed, declared)} from c6's k_table; `value` (number or {region: number}) replaces the closed form."""
    regs = kt.get(scene, {}).get("regions", {})
    pick = (lambda r: value.get(r)) if isinstance(value, dict) else (lambda r: value)
    return {r: (d["closed"] if value is None else pick(r), d["declared_exact"] if declared is None else r in declared)
            for r, d in regs.items()}


def mean_se(values):
    """(mean, standard error) of per-seed values (A00.5)."""
    return statistics.fmean(values), statistics.stdev(values) / math.sqrt(len(values))


def regions(values, ref, scale=1.0):
    """[(region, word, mean, closed, bound)] of per-seed `values` against `ref` x scale (A00.5)."""
    out = []
    for r, (closed, declared) in sorted(ref.items(), key=lambda x: int(x[0]) if x[0].isdigit() else x[0]):
        vals, c = values[r], closed * scale
        mean, se = mean_se(vals)
        floor = EXACT[0] * abs(c) + EXACT[1] if declared else 0.0
        bound = max(BOUND * se, floor)
        word = "UNJUDGED" if se == 0 and not floor > 0 else "PASS" if abs(mean - c) <= bound else "FAIL"  # F10: never bit equality
        out.append((r, word, mean, c, bound))
    return out


def k_run(name, scene, ref, n=None, unit=True):
    """(problems, per-region values) of scene `scene` in k_<name>.json against `ref`: seeds, regions, finite numbers (M5),
    the json's build / arm / row and helper log (M4), the unit rule (not for the depth mutant, S7), N."""
    run = load(f"k_{name}.json")
    sc = (run or {}).get("scenes", {}).get(scene)
    if sc is None:
        return [f"no scene {scene} in k_{name}.json"], None
    problems = json_problems(name, run, f"k_{name}.json") + log_check(name, scene)[0]
    seeds = run.get("seeds", [])
    problems += [] if len(seeds) >= 8 and len(set(map(str, seeds))) == len(seeds) else [f"k_{name} K seeds {seeds!r} (want >= 8 distinct, N4)"]
    regs = sc.get("regions", {})
    if not ref:
        problems.append(f"no c6 regions for scene {scene}")
    elif set(regs) != set(ref):
        problems.append(f"k_{name} {scene} regions {sorted(regs)[:4]}... not c6's {sorted(ref)[:4]}...")
    elif any(not isinstance(x, list) or len(x) != len(seeds) for x in regs.values()):
        problems.append(f"k_{name} {scene}: a region without one value a seed")
    else:
        problems += [f"k_{name} {scene} region {r}: a value missing or not finite (M5)" for r, x in sorted(regs.items()) if not uc.finite(*x)]
        problems += [f"{scene} region {r}: the closed or stated value {c} not finite" for r, (c, _) in sorted(ref.items()) if not uc.finite(c)]
    depth, bounces = sc.get("max_bounce_depth"), sc.get("path_tracing_bounces")
    if not uc.finite(depth, bounces):
        problems.append(f"k_{name} {scene} maxBounceDepth {depth} / PathTracingBounces {bounces} missing or not finite")
    elif unit and depth != bounces + bars.get("unit_offset", math.inf):
        problems.append(f"k_{name} {scene} maxBounceDepth {depth} != PathTracingBounces {bounces} + {bars.get('unit_offset')}"
                        " ([OURS] 25's rule)")
    if n is not None and uc.finite(bounces) and bounces + 1 != n:  # step-2 ruling R1: N = PathTracingBounces + 1 (an exact equality, J-a)
        problems.append(f"k_{name} {scene} PathTracingBounces {bounces} (want N = PathTracingBounces + 1 = {n})")
    return problems, regs


def words(rows):
    return "FAIL" if any(w == "FAIL" for _, w, *_ in rows) else "UNJUDGED" if any(w == "UNJUDGED" for _, w, *_ in rows) else "PASS"


def detail(rows):
    worst = max(rows, key=lambda x: abs(x[2] - x[3]) / x[4] if x[4] else math.inf)
    return (f"{sum(w == 'PASS' for _, w, *_ in rows)} of {len(rows)} regions within 5.00 SE; worst region {worst[0]} mean "
            f"{worst[2]:.7g} closed {worst[3]:.7g} bound {worst[4]:.3g}")


def chance(rerun, seeds):
    """S12 / ATN 7.4: (word, note, info) of a FAIL item from its one re-run with fresh seeds. `rerun`: None (the job holds
    no re-run) or (problems, word, the re-run's seeds, detail), judged by the item's own rule (K regions, eq tiles)."""
    fixed = uc.ATN["chance"] == "b"
    if rerun is None:  # F8: under (b) the fixed repeat is part of the bar
        return ("INVALID", " (no re-run: the fixed repeat of ATN 7.4 (b) is not in the job)", None) if fixed else ("FAIL", " (no re-run)", None)
    problems, word, again, text = rerun
    problems = problems + ([] if not set(seeds) & set(again) else ["the re-run reuses seeds"])
    if problems:
        return ("INVALID", f" (the fixed repeat of ATN 7.4 (b): {'; '.join(problems)})", None) if fixed else ("FAIL", "", "; ".join(problems))
    info = f"{word}: {text} (fresh seeds; ATN 7.4 ({uc.ATN['chance']}))"
    if fixed and word != "FAIL":
        return word, f"; re-run {word} (ATN 7.4 (b): only a second FAIL counts)", info
    return "FAIL", "", info


def k_item(name, scene, ref, n=None, power=False, cell=()):
    """One judged K item: every region by A00.5; with `power`, E x 1.02 must read BIAS or the item is UNJUDGED (B10)."""
    problems, values = k_run(name, scene, ref, n)
    problems = job + problems + cell_problems(scene, cell)
    item = f"{bar} {name} {scene}"
    if problems:
        return v.add("INVALID", item, "; ".join(problems))
    rows, ctl = regions(values, ref), words(regions(values, ref, 1.02))
    if power and ctl != "FAIL" and words(rows) != "FAIL":
        return v.add("UNJUDGED", item, f"E x 1.02 not read as BIAS ({ctl}): the item cannot see 2 %; " + detail(rows))
    word, note, info = words(rows), "", None
    if word == "FAIL":
        again = load(f"k_{name}_rerun.json")
        p, vals = k_run(f"{name}_rerun", scene, ref, n, unit=name != "mut_depth_m1") if again is not None else ([], None)
        redo = [] if p or again is None else regions(vals, ref)
        word, note, info = chance(None if again is None else (p, words(redo), again.get("seeds", []), redo and detail(redo)),
                                  load(f"k_{name}.json").get("seeds", []))
    word = v.add(word, item, detail(rows) + note)
    if info:
        v.info(f"{item} re-run", info)
    return word


def k_control(label, name, scene, ref, fires, unit=True, cell=()):
    """A control row: `fires(rows, values)` must hold on k_<name>.json's scene, else UNJUDGED (5.0)."""
    problems, values = k_run(name, scene, ref, unit=unit)
    problems = job + problems + cell_problems(scene, cell)
    if problems:
        return v.add("INVALID", f"{bar} control {label}", "; ".join(problems))
    rows = regions(values, ref)
    hit = fires(rows, values)
    return v.add("PASS" if hit else "UNJUDGED", f"{bar} control {label}", ("fires: " if hit else "did not fire: ") + detail(rows))


def k1_refs():
    """K1's region refs from c6, each checked against the closed form at its N (bars must agree with c6)."""
    refs = {}
    for scene, n in K1.items():
        refs[scene] = ref_of(scene)
        if not refs[scene] or any(not uc.finite(c) or abs(c - closed_k1(n)) > 1e-9 * max(1.0, abs(c)) for c, _ in refs[scene].values()):
            job.append(f"{scene}: c6's closed form is not E a (1 - a^N) / (1 - a) at N = {n} (bars E {E}, a {A})")
    return refs


def unfilled(block, where):
    """Problems for a bars text value (a string, or a string in a list: Opus check X2) still holding a "<letter...>"
    placeholder (keys with a leading _ are notes; docstring; S8: "1 << 27 ... ->" is text, not a placeholder)."""
    out = []
    for key, x in block.items():
        if isinstance(x, dict):
            out += unfilled(x, f"{where}.{key}")
        elif not key.startswith("_") and any(isinstance(s, str) and re.search(r"<[A-Za-z][^<>]*>", s) for s in (x if isinstance(x, list) else [x])):
            out.append(f"bars {where}.{key} is still a placeholder ({str(x)[:48]!r}): written before the pin (step-2 ruling 3.2)")
    return out


def eq_rules():
    """(problems, numbers, cells) of bars "eq" against R7's minimums in code: the bars may tighten, never loosen (M3)."""
    eq = bars.get("eq") if isinstance(bars.get("eq"), dict) else {}
    cells = eq.get("cells") if isinstance(eq.get("cells"), dict) else {}
    rules = {**EQ_MIN, **EQ_MAX, "min_texels": EQ_TEXELS, **{k: eq[k] for k in (*EQ_MIN, *EQ_MAX, "min_texels") if k in eq}}
    streams = eq.get("streams") if isinstance(eq.get("streams"), dict) else {}
    problems = ([] if eq else ["bars name no eq block (R7: the equivalence, written before data)"]) + unfilled(eq, "eq")
    problems += [f"bars eq {k} {rules[k]!r} is not an integer >= R7's {d} (the bars may raise it, never lower it)"
                 for k, d in EQ_MIN.items() if not (isinstance(rules[k], int) and not isinstance(rules[k], bool) and rules[k] >= d)]
    problems += [] if type(rules["min_texels"]) is int and rules["min_texels"] == EQ_TEXELS else \
        [f"bars eq min_texels {rules['min_texels']!r} is not R7.4's {EQ_TEXELS} (fixed like the tiles: raising it turns judged tiles empty, Fable S1)"]
    problems += [f"bars eq {k} {rules[k]!r} is not in ({1.0 if k == 'power_scale' else 0.0}, {d}] (R7: the bars may lower it, never"
                 " raise it)" for k, d in EQ_MAX.items() if not (uc.finite(rules[k]) and (1.0 if k == "power_scale" else 0.0) < rules[k] <= d)]
    problems += [] if eq.get("tiles", list(EQ_GRID)) == list(EQ_GRID) else [f"bars eq tiles {eq.get('tiles')} (want R7.4's {list(EQ_GRID)})"]
    problems += [] if eq.get("build") == "u9_0" else [f"bars eq build {eq.get('build')!r} (want u9_0: the u9_0 probe build, R7.1)"]
    problems += [f"bars eq stream {s} {streams.get(s)!r} does not name the stem {stem} (R7.1)" for s, stem in EQ_STEMS.items()
                 if not isinstance(streams.get(s), dict) or streams[s].get("stem") != stem]
    problems += [f"bars eq cell {c}: probe_kind and bounces must be integers (R7.2)" for c, x in cells.items()
                 if not isinstance(x, dict) or not all(isinstance(x.get(k), int) and not isinstance(x.get(k), bool) for k in ("probe_kind", "bounces"))]
    kinds = [x.get("probe_kind") for x in cells.values() if isinstance(x, dict)]
    problems += [f"bars eq cells {sorted(cells)}: none at probe kind {k} (R7.2, Opus N3: kinds {EQ_KINDS} in code)" for k in EQ_KINDS if k not in kinds]
    # Fable S3 / Opus check S3: probe_kind is the job's label (the helper logs no kind); the bars env that launches the cell
    # holds exactly one RENODX_TW_PATH_PROBE=<probe_kind>,<rays> across the scene, cell and stream envs (the plan check ties
    # each eq row's env to these).
    shared = " ".join(str(x.get("env", "")) for x in (eq.get("scene"), *streams.values()) if isinstance(x, dict))
    for c, x in ((c, x if isinstance(x, dict) else {}) for c, x in cells.items()):
        probes = [t for t in f"{shared} {x.get('env', '')}".split() if t.startswith("RENODX_TW_PATH_PROBE=")]
        form = re.fullmatch(r"RENODX_TW_PATH_PROBE=(\d+),(\d+)", probes[0]) if len(probes) == 1 else None
        problems += [] if form and int(form[1]) == x.get("probe_kind") and 1 <= int(form[2]) <= EQ_RAYS else \
            [f"bars eq cell {c}: env tokens {probes} (want exactly one RENODX_TW_PATH_PROBE=<probe_kind {x.get('probe_kind')}>,<rays 1-{EQ_RAYS}>"
             " across the scene, cell and stream envs: Fable S3)"]
    return problems, rules, cells


def eq_cell(cell, spec, rules, again=""):
    """(own, other, counts, tile rows [(tile, word, |b - t|, bound)], empty tiles, power-silent tiles, seeds, R / G / B note)
    of one equivalence cell (R7) in eq_<stream><again>.json and its two logs (docstring's rule). R7.4a's order (Opus check
    2.2): own = the bridge's own problems, other = every other problem, counts = {stream: [(tile, seed, n)]} of non-finite
    texels of a stream whose json is well formed (all 24 tiles, empty ones too, every seed)."""
    own, other, got = [], [], {}
    for stream, stem in EQ_STEMS.items():
        mine = own if stream == "bridge" else other
        name = f"eq_{stream}{again}.json"
        body = load(name)
        cells = body.get("cells") if isinstance(body, dict) and isinstance(body.get("cells"), dict) else {}
        c = cells.get(cell)
        if not isinstance(c, dict):
            mine.append(f"no {name}" if body is None else f"{name} has no cell {cell}")
            continue
        seeds, tiles = body.get("seeds"), c.get("tiles") if isinstance(c.get("tiles"), dict) else {}
        mine += [f"{name} names {k} {body.get(k)!r} (want {w!r}; M4 / F5's rule)" for k, w in
                 (("build", "u9_0"), ("stream", stream), ("stem", stem)) if body.get(k) != w]
        mine += [f"{name} cell {cell} {k} {c.get(k)!r} (want the bars cell's {b} {spec.get(b)!r})" for k, b in
                 (("probe_kind", "probe_kind"), ("path_tracing_bounces", "bounces")) if c.get(k) != spec.get(b)]
        mine += log_check(stream + again, cell)[0]
        if not (isinstance(seeds, list) and len(seeds) >= rules["seeds"] and len(set(map(str, seeds))) == len(seeds)):
            mine.append(f"{name}: seeds {seeds!r} (want >= {rules['seeds']} distinct ones, R7.5)")
        elif set(tiles) - set(EQ_TILES):
            mine.append(f"{name} cell {cell}: tiles {sorted(set(tiles) - set(EQ_TILES))[:4]} outside the 6 x 4 grid {EQ_TILES[0]} .. {EQ_TILES[-1]} (R7.4)")
        else:
            bad = [t for t in EQ_TILES if not (isinstance(tiles.get(t), dict) and isinstance(tiles[t].get("texels"), int) and tiles[t]["texels"] >= 0
                                               and isinstance(tiles[t].get("values"), list) and len(tiles[t]["values"]) == len(seeds)
                                               and uc.finite(*tiles[t]["values"])
                                               and isinstance(tiles[t].get("nonfinite"), list) and len(tiles[t]["nonfinite"]) == len(seeds)
                                               and all(isinstance(n, int) and not isinstance(n, bool) and n >= 0 for n in tiles[t]["nonfinite"]))]
            if bad:
                mine.append(f"{name} cell {cell}: {len(bad)} tiles ({bad[:4]}) missing or without a texel count, one finite value and one"
                            " non-negative integer nonfinite count a seed (M5, R7.4a)")
            else:
                got[stream] = (seeds, c.get("mask_sha8"), tiles)
    other += cell_problems(cell, [f"{s}{again}" for s in EQ_STEMS])
    counts = {s: [(t, ids[i], n) for t in EQ_TILES for i, n in enumerate(tiles[t]["nonfinite"]) if n] for s, (ids, _, tiles) in got.items()}
    if len(got) < 2:
        return own, other + ([] if own or other else ["a stream without numbers"]), counts, [], [], [], [], "not read (one stream without numbers)"
    (sb, mb, tb), (st, mt, tt) = got["bridge"], got["twin"]
    other += [] if sb == st else [f"the streams' seeds differ ({sb} / {st}): one seed list, the key the only change (R7.1)"]
    other += [] if isinstance(mb, str) and re.fullmatch("[0-9A-F]{8}", mb) and mb == mt else \
        [f"cell {cell}: texel set mask_sha8 {mb!r} / {mt!r} differ or not 8 upper-case hex digits (R7.4: not cut with one S; Fable S7)"]
    differ = [t for t in EQ_TILES if tb[t]["texels"] != tt[t]["texels"]]
    other += [f"cell {cell}: texel counts differ in tiles {differ[:4]} (R7.4: not cut with one S)"] if differ else []
    rows, empty, silent, rgb = [], [], [], {}
    scale, bound = rules["power_scale"], rules["bound_se"]
    for t in EQ_TILES:
        if tb[t]["texels"] < rules["min_texels"]:
            empty.append(t)
            continue
        vb, vt = tb[t]["values"], tt[t]["values"]
        other += [f"cell {cell} tile {t}: a bridge value equals the twin's bit for bit at the same seed (the key did not take,"
                  " R7.1)"] if any(x == y for x, y in zip(vb, vt)) else []
        (m_b, e_b), (m_t, e_t) = mean_se(vb), mean_se(vt)
        diff, lim = abs(m_b - m_t), bound * math.hypot(e_b, e_t)
        fires = abs(m_b - scale * m_t) > bound * math.hypot(e_b, scale * e_t)  # R7.6: the twin x power_scale reads FAIL
        word = "UNJUDGED" if e_b == e_t == 0 else "FAIL" if diff > lim else "UNJUDGED" if 0 in (e_b, e_t) else "PASS" if fires else "UNJUDGED"  # N6: a FAIL stands; S2
        rows.append((t, word, diff, lim))
        silent += [] if fires else [t]
        for side, data in (("b", tb[t].get("rgb")), ("t", tt[t].get("rgb"))):  # Opus N11: INFO only, no word
            ok = isinstance(data, list) and len(data) == len(sb) and all(isinstance(p, list) and len(p) == 3 and uc.finite(*p) for p in data)
            rgb.setdefault(t, {})[side] = list(zip(*data)) if ok else None
    note = "R / G / B not in both jsons at every judged tile, or malformed (Opus N11: printed when the converter writes them; no word)"
    if rows and all(None not in x.values() for x in rgb.values()):
        worst = {}
        for t, x in rgb.items():
            for i, ch in enumerate("RGB"):
                (m_b, e_b), (m_t, e_t) = mean_se(x["b"][i]), mean_se(x["t"][i])
                r = abs(m_b - m_t) / (bound * math.hypot(e_b, e_t)) if e_b or e_t else 0.0 if m_b == m_t else math.inf
                worst[ch] = max(worst.get(ch, (-1.0, "")), (r, t))
        note = "largest |b - t| / bound a channel (no word): " + ", ".join(f"{ch} {r:.3g} (tile {t})" for ch, (r, t) in worst.items())
    return own, other, counts, rows, empty, silent, sb, note


def eq_verdict(rows, empty, rules):
    """(word, detail) of one cell's judged tiles (docstring: FAIL; UNJUDGED under min_tiles or with an unjudged tile; PASS)."""
    word = words(rows)
    word = "UNJUDGED" if word == "PASS" and len(rows) < rules["min_tiles"] else word
    worst = max(rows, key=lambda r: r[2] / r[3] if r[3] else math.inf, default=None)
    named = "; ".join(f"{w} tiles {[t for t, x, *_ in rows if x == w][:6]}" for w in ("FAIL", "UNJUDGED") if any(x == w for _, x, *_ in rows))
    return word, (f"{sum(w == 'PASS' for _, w, *_ in rows)} of {len(rows)} judged tiles pass (want every one, >= {rules['min_tiles']} judged), "
                  f"{len(empty)} empty (< {rules['min_texels']} texels){'; ' + named if named else ''}"
                  + (f"; worst tile {worst[0]} |b - t| {worst[2]:.4g}, bound {worst[3]:.4g}" if worst else ""))


def eq_words(parts, rules, first=()):
    """(word, detail, power word, power detail) of one cell from eq_cell's parts by R7.4a's order (docstring; Opus check
    2.2): `first` (the job's and the bars' problems) and the bridge's own problems INVALID; a bridge non-finite count FAIL;
    any other problem INVALID; a twin non-finite count INVALID (both items); else the tile rule. The power item: INVALID on
    any problem or a twin count, else as computed."""
    own, other, counts, rows, empty, silent, _, _ = parts
    own = [*first, *own]
    if own:
        return "INVALID", "; ".join(own), "INVALID", "; ".join(own)
    seen = {s: f"{sum(n for *_, n in found)} non-finite texels in the {s} stream (tiles {sorted({t for t, *_ in found})[:6]}, seeds"
               f" {sorted({k for _, k, _ in found}, key=str)})" for s, found in counts.items() if found}
    blocked = other + ([seen["twin"] + ": the reference stream is broken (R7.4a: a twin defect, to ATN)"] if "twin" in seen else [])
    if "bridge" in seen:
        word, text = "FAIL", "; ".join(seen.values()) + " (R7.4a, 5.0: a non-finite SDK-written float at a texel = FAIL, whatever the twin's" \
            " json or the tile rule reads)" + "".join(f"; also {p}" for p in other)
    elif blocked:
        return "INVALID", "; ".join(blocked), "INVALID", "; ".join(blocked)
    else:
        word, text = eq_verdict(rows, empty, rules)
    if blocked:
        return word, text, "INVALID", "; ".join(blocked)
    return word, text, "PASS" if len(rows) >= rules["min_tiles"] and not silent else "UNJUDGED", \
        (f"the twin x {rules['power_scale']} reads FAIL in {len(rows) - len(silent)} of {len(rows)} judged tiles (want every one,"
         f" >= {rules['min_tiles']} judged; N6: a tile's FAIL stands); silent {silent or 'none'}")


def eq_item(cell, spec, rules, problems):
    """B9's equivalence item and power item of one cell (R7, R7.4a; a tile FAIL's one re-run: ATN 7.4 as K's)."""
    parts = eq_cell(cell, spec, rules)
    word, text, power, power_text = eq_words(parts, rules, job + problems)
    item = f"B9 eq {cell}"
    if word == "INVALID":
        v.add(word, item, text)
        return v.add(power, f"{item} power", power_text)
    note_rerun, info = "", None
    if word == "FAIL":
        redo = None
        if any(load(f"eq_{s}_rerun.json") is not None for s in EQ_STEMS):
            again = eq_cell(cell, spec, rules, "_rerun")
            again_word, again_text, *_ = eq_words(again, rules)
            redo = ([again_text] if again_word == "INVALID" else [], again_word, again[6], again_text)
        if parts[2].get("bridge"):  # R7.4a: a non-finite FAIL is no chance word; its re-run is printed, the word stays
            info = redo and f"{redo[1]}: {redo[3]} (fresh seeds; no word: R7.4a)"
        else:
            word, note_rerun, info = chance(redo, parts[6])
    v.add(word, item, text + note_rerun)
    if info:
        v.info(f"{item} re-run", info)
    v.info(f"{item} R / G / B", parts[7])
    return v.add(power, f"{item} power", power_text)


def q_word(row):
    """M7 (ATN 7.1): error rows AT FLOOR iff b <= 2 x floor; signed rows iff |b - a| <= 2 x floor; else BIAS."""
    if str(row["metric"]).lower() in ERROR_METRICS:
        return "AT FLOOR" if row["b"] <= 2 * row["floor"] else "BIAS"
    return "AT FLOOR" if abs(row["b"] - row["a"]) <= 2 * row["floor"] else "BIAS"


def q_rows(run, scene):
    """(problems, {(output, metric, mask): row with its "word"}) of q_<run>_<scene>.json (M4-M7)."""
    name = f"q_{run}_{scene}.json"
    q = load(name)
    if q is None:
        return [f"no {name}"], {}
    problems = ([f"{name} gate verdict {q.get('verdict')}"] if q.get("verdict") != "OK" else []) + json_problems(run, q, name) + \
        log_check(run, scene)[0] + ([f"{name} has no rows"] if not q.get("rows") else [])
    if not uc.ATN["q_word_from_numbers"] and str(q.get("tool_sha8", "")).upper() != str(pins.get("bias_tool", "?")).upper():
        problems.append(f"{name} tool {q.get('tool_sha8')} is not the pinned bias tool {pins.get('bias_tool')}")
    rows, seen = {}, set()
    for r in q.get("rows", []):
        key = (r.get("output"), r.get("metric"), r.get("mask"))
        bad = uc.not_finite({k: r.get(k) for k in ("a", "b", "floor")})
        if key in seen:
            problems.append(f"{name}: row {key} twice (M6)")
        elif None in key or str(key[1]).lower() not in ERROR_METRICS + SIGNED_METRICS:
            problems.append(f"{name}: row {key}: no output / mask, or a metric outside relMSE, FLIP (error) and mean (signed)")
        elif bad:
            problems.append(f"{name}: row {key}: {bad} missing or not finite (M5)")
        elif r["floor"] <= 0:
            problems.append(f"{name}: row {key}: floor {r['floor']} <= 0")
        elif r.get("verdict") is not None and r["verdict"] not in ROW_WORDS:
            problems.append(f"{name}: row {key} word {r['verdict']!r} is not one of {', '.join(ROW_WORDS)} (F6)")
        elif uc.ATN["q_word_from_numbers"]:
            word = q_word(r)
            if r.get("verdict") in ("AT FLOOR", "BIAS") and r["verdict"] != word:
                problems.append(f"{name}: row {key} says {r['verdict']}, its numbers read {word} (b {r['b']:.5g}, a {r['a']:.5g},"
                                f" floor {r['floor']:.3g})")
            rows[key] = r | {"word": word}
        elif r.get("verdict") not in ("AT FLOOR", "BIAS"):
            problems.append(f"{name}: row {key} word {r.get('verdict')} (want AT FLOOR or BIAS from the pinned tool)")
        else:
            rows[key] = r | {"word": r["verdict"]}
        seen.add(key)
    return problems, rows


def q_judged(run, scene, keys=None, cell=(), deaf=()):
    """A judged Q item: every row (or the `keys` rows) AT FLOOR; a row on a key in `deaf` (E4 x 1.03 silent there) cannot
    PASS (UNJUDGED; M8 (b)). Returns the verdict."""
    problems, rows = q_rows(run, scene)
    missing = [f"no row {k}" for k in keys or () if k not in rows]
    problems = job + problems + missing + cell_problems(scene, cell)
    item = f"{bar} {run} {scene}"
    if problems:
        return v.add("INVALID", item, "; ".join(problems))
    sel = {k: rows[k] for k in keys} if keys else rows
    bias = [f"{' '.join(map(str, k))}: b {r['b']:.5g} ref {r['a']:.5g} floor {r['floor']:.3g}" for k, r in sel.items() if r["word"] == "BIAS"]
    if bias:
        return v.add("FAIL", item, "BIAS " + "; ".join(bias))
    blind = [k for k in sel if k in deaf]
    if blind:
        return v.add("UNJUDGED", item, f"{len(sel)} rows AT FLOOR, but E4 x 1.03 reads no BIAS on {blind}: the gate cannot see 3 % there")
    return v.add("PASS", item, f"{len(sel)} rows AT FLOOR")


def q_control(label, run, scenes_masks, cell=()):
    """A Q control (M8 (a)): BIAS on >= 1 row of every named (scene, mask), else UNJUDGED (5.0)."""
    problems, hit, silent = [], [], []
    for scene, masks in scenes_masks.items():
        p, rows = q_rows(run, scene)
        problems += p + cell_problems(scene, cell) + \
            [f"q_{run}_{scene} has no row for named mask {m}" for m in sorted(masks) if m not in {k for _, _, k in rows}]
        for m in sorted(masks):
            (hit if any(r["word"] == "BIAS" for (_, _, k), r in rows.items() if k == m) else silent).append(f"{scene} {m}")
    named = sum(len(m) for m in scenes_masks.values())
    if problems or job or not named:
        return v.add("INVALID", f"{bar} control {label}", "; ".join(job + problems) or "no named masks")
    return v.add("UNJUDGED" if silent else "PASS", f"{bar} control {label}",
                 f"BIAS on {len(hit)} of {named} named masks (want every one); silent {silent or 'none'}")


if bar == "B9":
    # K-U9-0 (5.4): K1 through RAB_PathTrace on the U9-0 build, N = 4 and 7 (U :1721), the unit rule in the bars file;
    # k1h_ctl's own value (step-2 ruling R2, Opus N4: c6's entry, never k1_refs' form at the bars' a).
    v.info("B9 family rate", f"expected false-FAIL of a correct build {RATE['B9']}; ATN 7.4 ({uc.ATN['chance']}) on a FAIL")
    cell = ("u9_0", "mut_depth_m1")
    refs = k1_refs()
    for scene, n in K1.items():
        k_item("u9_0", scene, refs[scene], n, cell=cell)
    k_item("u9_0", K1_CTL["scene"], ref_of(K1_CTL["scene"]), K1_CTL["n"], cell=cell)
    for scene, stated in bars.get("stated", {}).items():  # K2 / K4: a stated GI-stream value, else not run
        if stated == "not a K scene for the module":
            v.info(f"B9 {scene}", "not a K scene for the module (stated before data): not run")
        elif isinstance(stated.get("value"), dict) and set(stated["value"]) != set(ref_of(scene)):
            v.add("INVALID", f"B9 u9_0 {scene}", "the stated value does not name every c6 region of the scene")
        else:
            k_item("u9_0", scene, ref_of(scene, stated["value"], stated.get("declared_exact", [])), cell=cell)
    present = set((load("k_u9_0.json") or {}).get("scenes", {}))
    for scene in sorted(present - set(K1) - {K1_CTL["scene"]} - {s for s, x in bars.get("stated", {}).items() if x != "not a K scene for the module"}):
        v.add("INVALID", f"B9 u9_0 {scene}", "a K scene without a GI-stream value stated before data was run (5.4)")
    k_control(K1_CTL["scene"], "u9_0", K1_CTL["scene"], refs.get(K1_CTL["against"], {}), lambda rows, _: words(rows) == "FAIL", cell=cell)
    # MUTANT_BRIDGE_DEPTH_M1: k1h reads its N - 1 value (0.875 at the defaults) and leaves the true one; the mutant cuts the
    # loop and may report its true (one short) depth: the unit rule is not read on it (S7), its depth is printed.
    n = K1.get("k1h", 4)
    short = {r: (c * (1 - A ** (n - 1)) / (1 - A ** n), d) for r, (c, d) in refs.get("k1h", {}).items()}
    k_control("MUTANT_BRIDGE_DEPTH_M1 k1h", "mut_depth_m1", "k1h", refs.get("k1h", {}),
              lambda rows, vals: words(rows) == "FAIL" and words(regions(vals, short)) == "PASS", unit=False, cell=cell)
    depth = (load("k_mut_depth_m1.json") or {}).get("scenes", {}).get("k1h", {})
    v.info("B9 MUTANT_BRIDGE_DEPTH_M1 depth", f"maxBounceDepth {depth.get('max_bounce_depth')}, PathTracingBounces "
           f"{depth.get('path_tracing_bounces')} (S7: not judged by the unit rule)")
    # The identity shift per path class (S3; RTXDI_DEBUG's retrace, PT\TemporalResampling.hlsli:270-288,
    # PT\SpatialResampling.hlsli:126-143) and the round trip (state that leaks into a replay); J-c (step-2 ruling R4 (d),
    # Opus N8): the "> 2" class's floor, one class count on both builds, saturated / non-finite reads (docstring).
    classes_named = ("rc2", "rcgt2", "light")
    spec = bars.get("identity") if isinstance(bars.get("identity"), dict) else None
    floor = spec["min_count"].get("rcgt2") if isinstance((spec or {}).get("min_count"), dict) else None
    id_rules = (["bars name no identity block (its scene and min_count, written before data: R4 (d))"] if spec is None else unfilled(spec, "identity")) + \
        ([] if isinstance(floor, int) and not isinstance(floor, bool) and floor >= IDENTITY_MIN else
         [f"bars identity.min_count.rcgt2 {floor!r} is not an integer >= {IDENTITY_MIN} (R4 (d): the bars may raise it, never lower it)"])
    idents = {b: load(f"identity_{b}.json") for b in ("u9_0", "mut_replay_seed")}
    counts = {b: tuple((x or {}).get("classes", {}).get(c, {}).get("count") for c in classes_named) for b, x in idents.items()}
    pair = [] if None in idents.values() or counts["u9_0"] == counts["mut_replay_seed"] else \
        [f"class counts {counts['u9_0']} (u9_0) / {counts['mut_replay_seed']} (mut_replay_seed) of {classes_named} differ: not one scene and"
         " frame (the classes are the initial reservoir's; the mutant moves only the replay's seed: Opus N8)"]
    for build, ident in idents.items():
        classes = (ident or {}).get("classes", {})
        marks = {k: (ident or {}).get(k) for k in ("saturated", "nonfinite")}
        problems = list(job) + id_rules + pair + ([f"no identity_{build}.json"] if ident is None else []) + \
            [f"class {c} missing" for c in classes_named if c not in classes] + \
            ([f"identity_{build}.json names build {ident.get('build')!r} (want {build!r}: F5)"] if ident is not None and ident.get("build") != build else []) + \
            [f"identity_{build}.json {k} {m!r} is not a non-negative integer a class (J-c, R4 (b))" for k, m in marks.items() if ident is not None
             and not (isinstance(m, dict) and all(isinstance(m.get(c), int) and not isinstance(m.get(c), bool) and m[c] >= 0 for c in classes_named))]
        bad = {c: uc.not_finite({k: d.get(k) for k in ("count", "max_rel_target", "max_abs_jacobian_m1")}) for c, d in classes.items()}
        bad = {c: b for c, b in bad.items() if b}
        items = ["B9 control MUTANT_REPLAY_SEED"] if build == "mut_replay_seed" else \
            [f"B9 identity {c}" for c in classes_named] + ["B9 identity round trip"]
        if problems:
            for item in items:
                v.add("INVALID", item, "; ".join(problems))
            continue
        v.info(f"B9 identity {build} FP16 reads", f"saturated {marks['saturated']}, nonfinite {marks['nonfinite']} (R4 (b): each breaks its class)")
        listed = ", ".join(f"{c} {d.get('count')}" for c, d in classes.items())
        broken = {c for c, d in classes.items() if c not in bad and d["count"]
                  and not (d["max_rel_target"] <= REL and d["max_abs_jacobian_m1"] <= REL and not (marks["saturated"] or {}).get(c) and not (marks["nonfinite"] or {}).get(c))}
        short = {b: not (uc.finite(n[1]) and n[1] >= floor) for b, n in counts.items()}  # R4 (d): rcgt2 under the floor
        if build == "mut_replay_seed":  # must break the "> 2" class, the only class that replays (HybridShift.hlsli:54-57)
            if "rcgt2" in bad:
                v.add("INVALID", items[0], f"class rcgt2: {bad['rcgt2']} missing or not finite (M5)")
                continue
            fired = classes["rcgt2"]["count"] > 0 and "rcgt2" in broken
            v.add("PASS" if fired and not any(short.values()) else "UNJUDGED", items[0], f"{'breaks' if fired else 'does not break'} the > 2"
                  f" class (counts {listed})" + (f"; rcgt2 under {floor} paths: the control cannot show its power (R4 (d))" if any(short.values()) else ""))
            continue
        for c in classes_named:
            d = classes[c]
            if c in bad:
                v.add("INVALID", f"B9 identity {c}", f"{bad[c]} missing or not finite (M5)")
            elif c == "rcgt2" and c not in broken and short[build]:  # [OURS: a FAIL stands under the floor: any broken path fails]
                v.add("UNJUDGED", f"B9 identity {c}", f"{d['count']} paths, under {floor} (R4 (d): a PASS on so few paths proves little)")
            elif not d["count"]:
                v.info(f"B9 identity {c}", "0 paths: dead on our content (stated)")
            else:
                v.add("FAIL" if c in broken else "PASS", f"B9 identity {c}",
                      f"{d['count']} paths, max relative targetFunction {d['max_rel_target']:.2g}, max |J - 1| {d['max_abs_jacobian_m1']:.2g} (bound {REL}),"
                      f" saturated {(marks['saturated'] or {}).get(c)}, nonfinite {(marks['nonfinite'] or {}).get(c)}")
        trip = ident.get("round_trip", {})
        if not uc.finite(trip.get("paths"), trip.get("mismatches")) or trip["paths"] <= 0:
            v.add("INVALID", "B9 identity round trip", f"round_trip paths {trip.get('paths')} / mismatches {trip.get('mismatches')} missing or not finite (M5)")
        else:
            v.add("FAIL" if trip["mismatches"] != 0 else "PASS", "B9 identity round trip",
                  f"{trip['mismatches']} of {trip['paths']} replayed replays differ from the base path (bit for bit)")
    # K-U9-0 equivalence (step-2 ruling R7; part of B9): one item and one power item a bars cell (docstring's rule).
    problems, rules, cells = eq_rules()
    for name, spec in sorted(cells.items()):
        eq_item(name, spec if isinstance(spec, dict) else {}, rules, problems)
    if not cells:
        v.add("INVALID", "B9 eq", "; ".join(job + problems) or "no eq cells")

elif bar == "B10":
    # K-U9n (5.4): judged arms i, 0, u and rows Matched / Fast on arm 0; E x 1.02 must read BIAS on each item; k1h_ctl's own
    # value on each judged run and its control on u3d_0 (step-2 ruling R2, Opus N4 / N10).
    v.info("B10 family rate", f"expected false-FAIL of a correct build {RATE['B10']}; ATN 7.4 ({uc.ATN['chance']}) on a FAIL")
    refs = k1_refs()
    runs = ("u3d_i", "u3d_0", "u3d_u", "u3d_0_matched", "u3d_0_fast")
    for name in runs:
        for scene, n in K1.items():
            k_item(name, scene, refs[scene], n, power=True, cell=runs)
        k_item(name, K1_CTL["scene"], ref_of(K1_CTL["scene"]), K1_CTL["n"], power=True, cell=runs)
    v.info("B10 arms read", "no key-blind check on the furnace (Opus N5): it is noise-free through the module, so correct arms / rows"
           " read equal K values; the arms' parameter uploads are judged by B5 (u3d_judge_units.py), not here (Fable S6)")
    k_control(K1_CTL["scene"], "u3d_0", K1_CTL["scene"], refs.get(K1_CTL["against"], {}), lambda rows, _: words(rows) == "FAIL")
    for name in ("u3d_t", "u3d_s", "u3d_fc"):  # stated, no bar
        for scene, n in K1.items():
            problems, values = k_run(name, scene, refs[scene], n)
            v.info(f"B10 {name} {scene}", "; ".join(problems) if problems else f"{words(regions(values, refs[scene]))}: {detail(regions(values, refs[scene]))}")

elif bar == "B7":
    # T-starve (5.3; U :2756-2772): check 4 on the module (fc) AT FLOOR; checks 1-3 = PT DI's dumps vs the ctl build.
    output, torch = bars.get("output", "helper"), bars.get("torch_mask", "torch_lit")
    keys = [(output, bars.get(m, d), torch) for m, d in (("bias_metric", "mean"), ("error_metric", "relMSE"))]
    cell = ("tstarve_fc", "tstarve_twin", "tstarve_mut_vis1")
    for scene in T_SCENES:
        q_judged("tstarve_fc", scene, keys, cell=cell)
        p, rows = q_rows("tstarve_twin", scene)
        v.info(f"B7 twin {scene}", "; ".join(p) or "; ".join(f"{k}: {r['word']} b {r['b']:.5g} ref {r['a']:.5g}" for k, r in rows.items() if k in keys))
    mine, ctl, names = uc.dumps(folder, "u3d"), uc.dumps(folder, "ctl"), bars.get("pt_di_dumps", [])
    missing = [n for n in names if n not in (mine or {}) or n not in (ctl or {})]
    differ = [n for n in names if n not in missing and mine[n] != ctl[n]]
    v.judge("B7 checks 1-3 PT DI dumps", job + ([f"PT DI dumps missing {missing[:4]}"] if missing else []) +
            ([] if names else ["no PT DI dumps listed in the bars file"]),
            [f"differ from the ctl build: {differ[:6]}"] if differ else [], f"{len(names)} PT DI dumps sha256-equal to the ctl build's")
    q_control("MUTANT_BRIDGE_VIS_1 check 4", "tstarve_mut_vis1", {"t_starve_crowded": {torch}}, cell=cell)

elif bar == "B12":
    # Q-U3d (5.6): i and 0 AT FLOOR on every row; fc not more biased than the ctl build; VIS_1 and x 1.03 must fire.
    listed, occluded = bars.get("q_scenes", []), bars.get("e4_occluded_masks", {})
    scenes = list(Q_MIN) + [s for s in listed if s not in Q_MIN]
    e4 = [s for s in scenes if s.startswith("e4")]
    job += [f"bars q_scenes drop the brief's {s} (M3)" for s in Q_MIN if s not in listed]
    job += [f"no occluded masks named for {s} in the bars file before data" for s in e4 if not occluded.get(s)]
    cell = ("i", "0", "fc", "ctl", "mut_vis1")
    x103 = {}  # scene: (word, detail, keys that cannot see 3 %)
    for scene in e4:  # M8 (b): E4's x 1.03 reads BIAS on every judged row of arms i and 0 (d_g6 9.3: "the same masks")
        p, rows = q_rows("e4x103", scene)
        arms = {arm: q_rows(arm, scene)[1] for arm in ("i", "0")}
        judged = sorted(set(arms["i"]) | set(arms["0"]), key=str)
        missing, silent = [k for k in judged if k not in rows], [k for k in judged if k in rows and rows[k]["word"] != "BIAS"]
        other = [f"x 1.03 row {k}: reference a {rows[k]['a']:.6g} / floor {rows[k]['floor']:.3g} != arm {arm}'s {mine[k]['a']:.6g} /"
                 f" {mine[k]['floor']:.3g} (one reference, one floor: F4)" for arm, mine in arms.items() for k in judged
                 if k in rows and k in mine and (rows[k]["a"] != mine[k]["a"] or rows[k]["floor"] != mine[k]["floor"])]
        problems = job + p + [f"x 1.03 has no row {k}" for k in missing] + other + ([] if judged else ["no judged rows of arms i / 0"])
        x103[scene] = ("INVALID", "; ".join(problems), set(judged)) if problems else \
            ("UNJUDGED", f"x 1.03 not BIAS on judged rows {silent}", set(silent)) if silent else \
            ("PASS", f"BIAS on every judged row ({len(judged)})", set())
    got = {arm: [q_judged(arm, scene, cell=cell, deaf=x103.get(scene, (0, 0, set()))[2]) for scene in scenes] for arm in ("i", "0")}
    metric = bars.get("bias_metric", "mean")
    for scene in scenes:
        (pf, fc), (pc, ctl) = q_rows("fc", scene), q_rows("ctl", scene)
        keys = [k for k in fc if k[1] == metric]
        missing = [f"ctl has no row {k}" for k in keys if k not in ctl] + ([f"no {metric} rows"] if not keys else [])
        other = [f"{k}: ctl reference a {ctl[k]['a']:.6g} / floor {ctl[k]['floor']:.3g} != fc's {fc[k]['a']:.6g} / {fc[k]['floor']:.3g}"
                 " (one reference, one floor: S14)" for k in keys if k in ctl and (ctl[k]["a"] != fc[k]["a"] or ctl[k]["floor"] != fc[k]["floor"])]
        worse = [f"{k}: |fc - ref| {abs(fc[k]['b'] - fc[k]['a']):.4g} > |ctl - ref| {abs(ctl[k]['b'] - fc[k]['a']):.4g} + floor {fc[k]['floor']:.3g}"
                 for k in keys if k in ctl and not abs(fc[k]["b"] - fc[k]["a"]) <= abs(ctl[k]["b"] - fc[k]["a"]) + fc[k]["floor"]]
        v.judge(f"B12 fc {scene}", job + pf + pc + missing + other + cell_problems(scene, cell), worse,
                f"{len(keys)} rows not more biased than the ctl build")
    if all(w == "PASS" for w in got["i"]) and any(w == "FAIL" for w in got["0"]):
        v.add("FAIL", "B12 attribution", "i passes and 0 reads BIAS: merge block until the cause is named (identity shift, "
              "temporal-only / spatial-only runs; SDK approximations PT\\HybridShift.hlsli:218-221, PT\\SpatialResampling.hlsli:92-95)")
    q_control("MUTANT_BRIDGE_VIS_1", "mut_vis1", {s: set(occluded.get(s, ())) for s in e4}, cell=cell)
    for scene in e4:
        v.add(x103[scene][0], f"B12 control E4 x 1.03 {scene}", x103[scene][1])
    for scene in scenes:
        p, rows = q_rows("t", scene)
        v.info(f"B12 t {scene}", "; ".join(p) or f"{sum(r['word'] == 'BIAS' for r in rows.values())} of {len(rows)} rows BIAS (D3's bias alone, stated)")
else:
    v.add("INVALID", bar, "; ".join(job))
v.finish()
