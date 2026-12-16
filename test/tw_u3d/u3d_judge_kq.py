"""U3d judge for bars B7 (T-starve), B9 (K-U9-0), B10 (K-U9n) and B12 (Q-U3d) (b_u3d_1215.md 5.3, 5.4, 5.6; R-1865; fix
round of fable_u3d_judge_1216.md / opus_u3d_judge_check_1216.md: M3-M8, S7, S12-S14, reading 5; follow-ups F1, F3-F8, F10
of opus_u3d_judge_fix_check_1216.md).

Usage: python -I u3d_judge_kq.py <B7|B9|B10|B12> <pins.json> <bars.json> <job folder>
pins.json: u3d_common's pins file (+ "bias_tool": <sha8> only when u3d_common.ATN["q_word_from_numbers"] is False).
bars.json (sha-pinned before data: job.log's "pin bars <sha8>", checked; its sha8 printed):
  {"k_table": "<c6 k_table.json path>", "k_table_sha8": "<sha8>",
   "k1": {"E": 1.0, "a": 0.5, "scenes": {"k1": null, "k1h": 4, "k1h7": 7}},   # N (null = the infinite sum)
   "unit_offset": <int>,                         # [OURS] 25: maxBounceDepth = PathTracingBounces + offset (3.2); one
                                                 # key, shared with u3d_judge_units.py's B5 (S13)
   "stated": {"<K2 / K4 scene>": {"value": <number> | {"<region>": <number>}, "declared_exact": ["<region>", ...]}
              | "not a K scene for the module"},  # B9: each scene's GI-stream value, stated before data
   "pt_di_dumps": ["<dump name>", ...],          # B7 checks 1-3 (PT DI's dumps)
   "output": "helper", "torch_mask": "torch_lit", "bias_metric": "mean", "error_metric": "relMSE",
   "q_scenes": [...],                            # B12: the brief's six are in code (below); the bars may add, never drop
   "e4_occluded_masks": {"<E4 scene>": ["<mask>", ...]}}   # B12's control masks, named before data, every E4 scene
Minimum sets in code (M3; the bars file may add, never drop: a dropped one = INVALID): K1 scenes k1 (N = inf), k1h (4),
k1h7 (7); B12 scenes e4_1, e4_2, e4_3, e4_4, lights500, e6 (5.6: E4 x 4 + lights500 + E6); B7 scenes t_starve_3,
t_starve_crowded.

Job folder (besides job.log and dumps_<build>.tsv, u3d_common): runs and builds (u3d_common.BUILDS):
  run            build         arm row      log (M4)              run            build     arm row      log
  K: u9_0        u9_0          -   -        no +pt_module         Q: i, 0, fc, t u3d       arm medium   module
     mut_depth_m1 mut_depth_m1 -   -        no +pt_module            ctl         ctl       -   -        no +pt_module
     u3d_<a>     u3d           a   medium   module (a = i 0 u t s fc) mut_vis1   mut_vis1  0   medium   module (F3)
     u3d_0_matched u3d         0   matched  module                   e4x103      E4's synthetic x 1.03: no build, no log
     u3d_0_fast  u3d           0   lean     module (Fast = Lean)     tstarve_fc  u3d       fc  medium   module
                                                                     tstarve_twin ctl      -   -        no +pt_module
                                                                     tstarve_mut_vis1 mut_vis1 fc medium module
- k_<run>.json: one K run of c6's K pipeline: {"build", "arm", "row" (the table's, M4), "seeds": [ids], "frames": the
  run's mode-frame count (F1: the K pipeline fixes it; every scene's log is read with it), "scenes":
  {"<scene>": {"path_tracing_bounces": B, "max_bounce_depth": D, "regions": {"<region>": [per-seed mean]}}}}; B10's
  k1_ctl on u3d_0, B9's on u9_0. Regions, closed forms and declared_exact are c6's k_table.json's. k_<run>_rerun.json:
  a FAIL item's one re-run with fresh seeds (S12, ATN 7.4).
- q_<run>_<scene>.json: the gto Q-gate's result of one arm against the reference: {"build", "arm", "row", "frames" (the
  table's; the run's mode-frame count, F1; none of the four for e4x103), "verdict" OK / INVALID / REFUSED (gpu_gate.py
  --quality), "rows": [{"output", "metric", "mask", "a" (reference mean), "b" (arm mean), "floor", optional "verdict":
  AT FLOOR, BIAS, BETTER, WORSE or NO CHANGE, any other word INVALID (F6)}]} (+ "tool_sha8" when ATN q_word_from_numbers
  is False).
- <prefix>_<run>_<scene>_helper.log (prefix k / q; one launch a run and scene): read through u3d_common.run_problems
  (the one run rule, 5.0 / S1 / A1): a module run's every kernels line is "+pt_module set=rr row=<row> arm=<arm>", one
  entry, no "leaves" / "waits" before entry + the json's "frames", no "RR profile off"; a ctl / U9-0 run has a kernels
  line and no +pt_module; a B9 K run (builds u9_0, mut_depth_m1) also names rt_pt_bridge_lab in a kernels line and
  rt_path_probe_unified in none (J-e: the lab kernel ran, not the twin's fall-back). The judged runs of one scene (the cell: B9 u9_0 + mut_depth_m1; B10 the five judged runs; B12
  i, 0, fc, ctl, mut_vis1; B7 the three T-starve runs) share one entry frame and one first "leaves" frame (5.0, F1).
  Stated runs (u3d_t, u3d_s, u3d_fc, q t) are checked by the rule and printed, not in a cell.
- identity_<build>.json (B9, u9_0 and mut_replay_seed): {"build": <the file's build> (F5, M4's rule), "classes": {"rc2"
  | "rcgt2" | "light": {"count": n, "max_rel_target": x, "max_abs_jacobian_m1": y}}, "round_trip": {"paths": n,
  "mismatches": m}}.
Rules:
- Every judged number finite (M5): K region values, depths, identity numbers, round-trip paths and mismatches, Q rows'
  a / b / floor; else INVALID. Each rule reads "pass only if x <= bound".
- K (A00.5, U :3928-3931; d_g6 9.4): K >= 8 seeds; a region passes when |mean - closed| <= 5.00 SE (t(1 - 0.05 / 64, 7),
  used two-sided: 1.57e-3 a region); declared_exact regions by the same rule with c6's EXACT tolerance 1e-4 |c| + 1e-7 as
  the bound's floor (reading 5, u3d_common.ATN["k_exact_floor"]; never bit equality, 5.4); a region with SE = 0 not
  declared is UNJUDGED, and so is a declared region with SE = 0 when ATN says no to the floor ((0, 0): never bit
  equality, F10). B10 items: E x 1.02 must read BIAS, else UNJUDGED (power). Expected false-FAIL rate of a correct
  build (S12, printed): B9 ~1.9 % (12 noisy k1 regions); B10 ~9 % (60 noisy regions) up to ~25 % (180, if the module's
  k1h / k1h7 are noisy). ATN 7.4 (u3d_common.ATN["chance"]): "a" = a FAIL item's re-run is printed beside it as INFO,
  the word stays FAIL; "b" = only a second FAIL counts (no re-run, or a re-run that is not valid, = INVALID, as NF / NS:
  F8).
- [OURS] 25's unit rule on every K run but the depth mutant (S7: it reports its true depth; printed).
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
K1_MIN = {"k1": None, "k1h": 4, "k1h7": 7}  # 5.4: N = inf / 4 / 7 (M3)
Q_MIN = ("e4_1", "e4_2", "e4_3", "e4_4", "lights500", "e6")  # 5.6 (M3, Opus: + E6)
T_SCENES = ("t_starve_3", "t_starve_crowded")  # 5.3 (U :530)
RATE = {"B9": "~1.9 % (12 noisy k1 regions; k1h / k1h7 declared exact)",
        "B10": "~9 % (60 noisy regions) up to ~25 % (180 if the module's k1h / k1h7 are noisy)"}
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
}
RUNS |= {f"{r}_rerun": e for r, e in RUNS.items() if e[0] == "k"}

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
    job += [] if isinstance(bars.get("unit_offset"), int) else ["bars name no integer unit_offset ([OURS] 25's rule, S13)"]

LOGS = {}
# J-e (step-2 ruling F4, its Opus check: MUST): B9's K runs ran the lab kernel. A lab PSO that fails leaves the probe frame
# to rt_path_probe_unified (rt_d3d12.hpp:1508-1530 at 1fe17113f), whose k1h is also 0.9375; the probe frame's kernels text
# names the lab's stem in its place (rt_d3d12.hpp:6613-6626). The job reads every seed's log; the judge reads seed 0's.
LAB_BUILDS, LAB_STEM, TWIN_STEM = ("u9_0", "mut_depth_m1"), "rt_pt_bridge_lab", "rt_path_probe_unified"


def log_check(run, scene):
    """(problems, entry frame, first leaves frame) of <prefix>_<run>_<scene>_helper.log by the one run rule (M4, S1, A1),
    with the run's mode-frame count from its json's "frames" (F1); a B9 K run's also by J-e's stem rule."""
    if (run, scene) not in LOGS:
        prefix, build, arm, row, kind = RUNS[run]
        name = f"{prefix}_{run}_{scene}_helper.log"
        frames = (load(f"k_{run}.json" if prefix == "k" else f"q_{run}_{scene}.json") or {}).get("frames")
        log = uc.text(os.path.join(folder, name))
        LOGS[run, scene] = ([], None, None) if kind is None else uc.run_problems(
            log, name, module=("rr", row, arm) if kind == MODULE else None, frames=frames)
        if build in LAB_BUILDS and log:
            stems = [(k["frame"], k["names"]) for k in uc.kernel_lines(log)]
            if not any(LAB_STEM in names for _, names in stems):
                LOGS[run, scene][0].append(f"{name}: no kernels line names {LAB_STEM}: the lab kernel did not run (J-e)")
            LOGS[run, scene][0].extend(f"{name}: kernels line at frame {frame} names {TWIN_STEM}: the twin ran, not the lab kernel (J-e)"
                                       for frame, names in stems if TWIN_STEM in names)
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


def regions(values, ref, scale=1.0):
    """[(region, word, mean, closed, bound)] of per-seed `values` against `ref` x scale (A00.5)."""
    out = []
    for r, (closed, declared) in sorted(ref.items(), key=lambda x: int(x[0]) if x[0].isdigit() else x[0]):
        vals, c = values[r], closed * scale
        mean, se = statistics.fmean(vals), statistics.stdev(vals) / math.sqrt(len(vals))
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
    problems += [] if len(seeds) >= 8 else [f"k_{name} K {len(seeds)} seeds (want >= 8)"]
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
    if n is not None and bounces != n:
        problems.append(f"k_{name} {scene} PathTracingBounces {bounces} (want N = {n})")
    return problems, regs


def words(rows):
    return "FAIL" if any(w == "FAIL" for _, w, *_ in rows) else "UNJUDGED" if any(w == "UNJUDGED" for _, w, *_ in rows) else "PASS"


def detail(rows):
    worst = max(rows, key=lambda x: abs(x[2] - x[3]) / x[4] if x[4] else math.inf)
    return (f"{sum(w == 'PASS' for _, w, *_ in rows)} of {len(rows)} regions within 5.00 SE; worst region {worst[0]} mean "
            f"{worst[2]:.7g} closed {worst[3]:.7g} bound {worst[4]:.3g}")


def chance(name, scene, ref, n, seeds):
    """S12 / ATN 7.4: (word, note, info) of a FAIL item from its one re-run with fresh seeds (k_<name>_rerun.json)."""
    again, fixed = f"{name}_rerun", uc.ATN["chance"] == "b"
    if load(f"k_{again}.json") is None:  # F8: under (b) the fixed repeat is part of the bar
        return ("INVALID", " (no re-run: the fixed repeat of ATN 7.4 (b) is not in the job)", None) if fixed else ("FAIL", " (no re-run)", None)
    problems, values = k_run(again, scene, ref, n, unit=name != "mut_depth_m1")
    problems += [] if not set(seeds) & set(load(f"k_{again}.json").get("seeds", [])) else ["the re-run reuses seeds"]
    if problems:
        return ("INVALID", f" (the fixed repeat of ATN 7.4 (b): {'; '.join(problems)})", None) if fixed else ("FAIL", "", "; ".join(problems))
    rows = regions(values, ref)
    info = f"{words(rows)}: {detail(rows)} (fresh seeds; ATN 7.4 ({uc.ATN['chance']}))"
    if uc.ATN["chance"] == "b" and words(rows) != "FAIL":
        return words(rows), f"; re-run {words(rows)} (ATN 7.4 (b): only a second FAIL counts)", info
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
        word, note, info = chance(name, scene, ref, n, load(f"k_{name}.json").get("seeds", []))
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
    # K-U9-0 (5.4): K1 through RAB_PathTrace on the U9-0 build, N = 4 and 7 (U :1721), the unit rule in the bars file.
    v.info("B9 family rate", f"expected false-FAIL of a correct build {RATE['B9']}; ATN 7.4 ({uc.ATN['chance']}) on a FAIL")
    cell = ("u9_0", "mut_depth_m1")
    refs = k1_refs()
    for scene, n in K1.items():
        k_item("u9_0", scene, refs[scene], n, cell=cell)
    for scene, stated in bars.get("stated", {}).items():  # K2 / K4: a stated GI-stream value, else not run
        if stated == "not a K scene for the module":
            v.info(f"B9 {scene}", "not a K scene for the module (stated before data): not run")
        elif isinstance(stated.get("value"), dict) and set(stated["value"]) != set(ref_of(scene)):
            v.add("INVALID", f"B9 u9_0 {scene}", "the stated value does not name every c6 region of the scene")
        else:
            k_item("u9_0", scene, ref_of(scene, stated["value"], stated.get("declared_exact", [])), cell=cell)
    present = set((load("k_u9_0.json") or {}).get("scenes", {}))
    for scene in sorted(present - set(K1) - {"k1_ctl"} - {s for s, x in bars.get("stated", {}).items() if x != "not a K scene for the module"}):
        v.add("INVALID", f"B9 u9_0 {scene}", "a K scene without a GI-stream value stated before data was run (5.4)")
    k_control("k1_ctl", "u9_0", "k1_ctl", refs.get("k1", {}), lambda rows, _: words(rows) == "FAIL", cell=cell)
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
    # PT\SpatialResampling.hlsli:126-143) and the round trip (state that leaks into a replay).
    for build in ("u9_0", "mut_replay_seed"):
        ident = load(f"identity_{build}.json")
        classes = (ident or {}).get("classes", {})
        problems = list(job) + ([f"no identity_{build}.json"] if ident is None else []) + \
            [f"class {c} missing" for c in ("rc2", "rcgt2", "light") if c not in classes] + \
            ([f"identity_{build}.json names build {ident.get('build')!r} (want {build!r}: F5)"] if ident is not None and ident.get("build") != build else [])
        bad = {c: uc.not_finite({k: d.get(k) for k in ("count", "max_rel_target", "max_abs_jacobian_m1")}) for c, d in classes.items()}
        bad = {c: b for c, b in bad.items() if b}
        items = ["B9 control MUTANT_REPLAY_SEED"] if build == "mut_replay_seed" else \
            [f"B9 identity {c}" for c in ("rc2", "rcgt2", "light")] + ["B9 identity round trip"]
        if problems:
            for item in items:
                v.add("INVALID", item, "; ".join(problems))
            continue
        counts = ", ".join(f"{c} {d.get('count')}" for c, d in classes.items())
        broken = {c for c, d in classes.items() if c not in bad and d["count"]
                  and not (d["max_rel_target"] <= REL and d["max_abs_jacobian_m1"] <= REL)}
        if build == "mut_replay_seed":  # must break the "> 2" class, the only class that replays (HybridShift.hlsli:54-57)
            if "rcgt2" in bad:
                v.add("INVALID", items[0], f"class rcgt2: {bad['rcgt2']} missing or not finite (M5)")
                continue
            fired = classes["rcgt2"]["count"] > 0 and "rcgt2" in broken
            v.add("PASS" if fired else "UNJUDGED", items[0], f"{'breaks' if fired else 'does not break'} the > 2 class (counts {counts})")
            continue
        for c in ("rc2", "rcgt2", "light"):
            d = classes[c]
            if c in bad:
                v.add("INVALID", f"B9 identity {c}", f"{bad[c]} missing or not finite (M5)")
            elif not d["count"]:
                v.info(f"B9 identity {c}", "0 paths: dead on our content (stated)")
            else:
                v.add("FAIL" if c in broken else "PASS", f"B9 identity {c}",
                      f"{d['count']} paths, max relative targetFunction {d['max_rel_target']:.2g}, max |J - 1| {d['max_abs_jacobian_m1']:.2g} (bound {REL})")
        trip = ident.get("round_trip", {})
        if not uc.finite(trip.get("paths"), trip.get("mismatches")) or trip["paths"] <= 0:
            v.add("INVALID", "B9 identity round trip", f"round_trip paths {trip.get('paths')} / mismatches {trip.get('mismatches')} missing or not finite (M5)")
        else:
            v.add("FAIL" if trip["mismatches"] != 0 else "PASS", "B9 identity round trip",
                  f"{trip['mismatches']} of {trip['paths']} replayed replays differ from the base path (bit for bit)")

elif bar == "B10":
    # K-U9n (5.4): judged arms i, 0, u and rows Matched / Fast on arm 0; E x 1.02 must read BIAS on each item.
    v.info("B10 family rate", f"expected false-FAIL of a correct build {RATE['B10']}; ATN 7.4 ({uc.ATN['chance']}) on a FAIL")
    refs = k1_refs()
    runs = ("u3d_i", "u3d_0", "u3d_u", "u3d_0_matched", "u3d_0_fast")
    for name in runs:
        for scene, n in K1.items():
            k_item(name, scene, refs[scene], n, power=True, cell=runs)
    seen = {}  # key-blind check: arms / rows at the same seeds must not hold the same numbers (the switch was read)
    for name in runs:
        vals = json.dumps((load(f"k_{name}.json") or {}).get("scenes", {}).get("k1", {}).get("regions"), sort_keys=True)
        if vals != "null" and vals in seen:
            v.add("INVALID", f"B10 {name}", f"k1 numbers equal {seen[vals]}'s bit for bit: the arm / row switch was not read")
        seen.setdefault(vals, name)
    k_control("k1_ctl", "u3d_0", "k1_ctl", refs.get("k1", {}), lambda rows, _: words(rows) == "FAIL")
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
