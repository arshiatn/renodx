"""U3d judge for bars B7 (T-starve), B9 (K-U9-0), B10 (K-U9n) and B12 (Q-U3d) (b_u3d_1215.md 5.3, 5.4, 5.6; R-1865).

Usage: python -I u3d_judge_kq.py <B7|B9|B10|B12> <pins.json> <bars.json> <job folder>
pins.json: u3d_common's pins file. bars.json (sha-pinned before data, its sha8 printed):
  {"k_table": "<c6 k_table.json path>", "k_table_sha8": "<sha8>",
   "k1": {"E": 1.0, "a": 0.5, "scenes": {"k1": null, "k1h": 4, "k1h7": 7}},   # N (null = the infinite sum)
   "unit_rule_offset": <int>,                    # [OURS] 25: maxBounceDepth = PathTracingBounces + offset (3.2)
   "stated": {"<K2 / K4 scene>": {"value": <number> | {"<region>": <number>}, "declared_exact": ["<region>", ...]}
              | "not a K scene for the module"},  # B9: each scene's GI-stream value, stated before data
   "pt_di_dumps": ["<dump name>", ...],          # B7 checks 1-3 (PT DI's dumps)
   "torch_mask": "torch_lit", "bias_metric": "mean", "error_metric": "relMSE",
   "q_scenes": ["e4_1", "e4_2", "e4_3", "e4_4", "lights500", "e6"],
   "e4_occluded_masks": {"<E4 scene>": ["<mask>", ...]}}   # B12's control masks, named before data
Job folder (besides job.log and dumps_<build>.tsv, u3d_common):
- k_<run>.json, a K run of c6's K pipeline on one build / arm / row: {"build": b, "arm": a, "row": r, "seeds": [ids],
  "scenes": {"<scene>": {"path_tracing_bounces": B, "max_bounce_depth": D, "regions": {"<region>": [per-seed mean]}}}}.
  Runs: B9 u9_0 (k1, k1h, k1h7, k1_ctl, stated K2 / K4), mutant_bridge_depth_m1 (k1h); B10 u3d_i, u3d_0, u3d_u (k1,
  k1h, k1h7; u3d_0 also k1_ctl), u3d_0_matched, u3d_0_fast, stated u3d_t, u3d_s, u3d_fc. Regions, closed forms and the
  declared_exact set are c6's k_table.json's ({scene: {"regions": {id: {"closed", "seeds", "declared_exact"}}}}).
- identity_<build>.json (B9, u9_0 and mutant_replay_seed): {"classes": {"rc2" | "rcgt2" | "light": {"count": n,
  "max_rel_target": x, "max_abs_jacobian_m1": y}}, "round_trip": {"paths": n, "mismatches": m}}.
- q_<run>_<scene>.json: the gto Q-gate's result for one arm against the reference (gpu_gate.py --quality form:
  "verdict" OK / INVALID / REFUSED, "rows" [{"output", "metric", "mask", "a" (reference mean), "b" (arm mean), "floor",
  "verdict" (the bias word: AT FLOOR or BIAS)}]). Runs: B12 i, 0, fc, t (stated), control (CONTROL_RR_PROFILE_OFF),
  mutant_bridge_vis_1, e4x103 (E4's synthetic x 1.03, E4 scenes only); B7 tstarve_fc, tstarve_twin (the control build),
  tstarve_mutant_bridge_vis_1 (crowded only) on scenes t_starve_3 / t_starve_crowded (check 4, U :2770-2772).
Rules: K (A00.5, U :3928-3931; d_g6 9.4): K >= 8 seeds, a region passes when |mean - closed| <= 5.00 SE (the
family-wise Bonferroni-t bound, t(1 - 0.05 / 64, 7)); declared_exact regions by the same rule with c6's EXACT tolerance
1e-4 |c| + 1e-7 as the bound's floor (never bit equality, 5.4); a region with SE = 0 not declared is UNJUDGED. A control
that does not fire makes its item UNJUDGED (5.0), never PASS. Exit codes: u3d_common.
"""
import json
import math
import os
import statistics
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from u3d_common import Verdicts, dumps, load_pins, pin_problems, sha256_file, text  # noqa: E402

BOUND = 5.00
REL = 1e-5  # identity shift: targetFunction relative, Jacobian - 1 absolute (5.4; RTXDI_DEBUG's retrace)
BUILDS = {"B7": ("u3d", "control", "mutant_bridge_vis_1"), "B9": ("u9_0", "mutant_bridge_depth_m1", "mutant_replay_seed"),
          "B10": ("u3d",), "B12": ("u3d", "control", "mutant_bridge_vis_1")}

bar, pins_path, bars_path, folder = sys.argv[1].upper(), sys.argv[2], sys.argv[3], sys.argv[4]
pins, pins_sha = load_pins(pins_path)
bars = json.loads(text(bars_path) or "{}")
v = Verdicts(f"u3d kq judge {bar}; job {os.path.basename(os.path.normpath(folder))}; pins {pins_sha}; bars "
             f"{sha256_file(bars_path)[:8].upper() if os.path.exists(bars_path) else 'none'}")
job = pin_problems(folder, pins, BUILDS.get(bar, ()))
if bar not in BUILDS:
    job.append(f"unknown bar {bar}")


def load(name):
    path = os.path.join(folder, name)
    return json.loads(text(path)) if os.path.exists(path) else None


kt_path = bars.get("k_table", "")
kt_ok = os.path.exists(kt_path) and sha256_file(kt_path)[:8].upper() == bars.get("k_table_sha8", "").upper()
if bar in ("B9", "B10") and not kt_ok:
    job.append(f"k_table {kt_path} missing or not sha8 {bars.get('k_table_sha8')}")
kt = json.loads(text(kt_path)) if bar in ("B9", "B10") and kt_ok else {}
E, A = bars.get("k1", {}).get("E", 1.0), bars.get("k1", {}).get("a", 0.5)
K1 = bars.get("k1", {}).get("scenes", {})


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
        bound = max(BOUND * se, 1e-4 * abs(c) + 1e-7) if declared else BOUND * se
        word = "UNJUDGED" if se == 0 and not declared else "PASS" if abs(mean - c) <= bound else "FAIL"
        out.append((r, word, mean, c, bound))
    return out


def k_run(name, scene, ref, n=None):
    """(problems, per-region values) of scene `scene` in k_<name>.json against `ref`; `n` checks the unit rule."""
    run = load(f"k_{name}.json")
    sc = (run or {}).get("scenes", {}).get(scene)
    if sc is None:
        return [f"no scene {scene} in k_{name}.json"], None
    problems = [] if len(run.get("seeds", [])) >= 8 else [f"k_{name} K {len(run.get('seeds', []))} seeds (want >= 8)"]
    if set(sc.get("regions", {})) != set(ref):
        problems.append(f"k_{name} {scene} regions {sorted(sc.get('regions', {}))[:4]}... not c6's {sorted(ref)[:4]}...")
    elif any(len(x) != len(run["seeds"]) for x in sc["regions"].values()):
        problems.append(f"k_{name} {scene}: a region without one value a seed")
    if sc.get("max_bounce_depth") != (sc.get("path_tracing_bounces") or 0) + bars.get("unit_rule_offset", 1 << 30):
        problems.append(f"k_{name} {scene} maxBounceDepth {sc.get('max_bounce_depth')} != PathTracingBounces "
                        f"{sc.get('path_tracing_bounces')} + {bars.get('unit_rule_offset')} ([OURS] 25's rule)")
    if n is not None and sc.get("path_tracing_bounces") != n:
        problems.append(f"k_{name} {scene} PathTracingBounces {sc.get('path_tracing_bounces')} (want N = {n})")
    return problems, sc.get("regions")


def words(rows):
    return "FAIL" if any(w == "FAIL" for _, w, *_ in rows) else "UNJUDGED" if any(w == "UNJUDGED" for _, w, *_ in rows) else "PASS"


def detail(rows):
    worst = max(rows, key=lambda x: abs(x[2] - x[3]) / x[4] if x[4] else math.inf)
    return (f"{sum(w == 'PASS' for _, w, *_ in rows)} of {len(rows)} regions within 5.00 SE; worst region {worst[0]} mean "
            f"{worst[2]:.7g} closed {worst[3]:.7g} bound {worst[4]:.3g}")


def k_item(name, scene, ref, n=None, power=False):
    """One judged K item: every region by A00.5; with `power`, E x 1.02 must read BIAS or the item is UNJUDGED (B10)."""
    problems, values = k_run(name, scene, ref, n)
    if problems or job:
        return v.add("INVALID", f"{bar} {name} {scene}", "; ".join(job + problems))
    rows, ctl = regions(values, ref), words(regions(values, ref, 1.02))
    if power and ctl != "FAIL" and words(rows) != "FAIL":
        return v.add("UNJUDGED", f"{bar} {name} {scene}", f"E x 1.02 not read as BIAS ({ctl}): the item cannot see 2 %; " + detail(rows))
    return v.add(words(rows), f"{bar} {name} {scene}", detail(rows))


def k_control(label, name, scene, ref, fires):
    """A control row: `fires(rows)` must hold on k_<name>.json's scene, else UNJUDGED (5.0)."""
    problems, values = k_run(name, scene, ref)
    if problems or job:
        return v.add("INVALID", f"{bar} control {label}", "; ".join(job + problems))
    rows = regions(values, ref)
    return v.add("PASS" if fires(rows, values) else "UNJUDGED", f"{bar} control {label}",
                 ("fires: " if fires(rows, values) else "did not fire: ") + detail(rows))


def k1_refs():
    """K1's region refs from c6, each checked against the closed form at its N (bars must agree with c6)."""
    refs = {}
    for scene, n in K1.items():
        refs[scene] = ref_of(scene)
        if not refs[scene] or any(abs(c - closed_k1(n)) > 1e-9 * max(1.0, abs(c)) for c, _ in refs[scene].values()):
            job.append(f"{scene}: c6's closed form is not E a (1 - a^N) / (1 - a) at N = {n} (bars E {E}, a {A})")
    return refs


def q_rows(run, scene):
    """(problems, {(metric, mask): row}) of q_<run>_<scene>.json."""
    q = load(f"q_{run}_{scene}.json")
    if q is None:
        return [f"no q_{run}_{scene}.json"], {}
    rows = {(r["metric"], r["mask"]): r for r in q.get("rows", [])}
    bad = [f"{k}: {r['verdict']}" for k, r in rows.items() if r.get("verdict") not in ("AT FLOOR", "BIAS")]
    return ([f"q_{run}_{scene} gate verdict {q.get('verdict')}"] if q.get("verdict") != "OK" else []) + bad + \
        ([f"q_{run}_{scene} has no rows"] if not rows else []), rows


def q_judged(run, scene, keys=None):
    """A judged Q item: every row (or the `keys` rows) AT FLOOR. Returns the verdict."""
    problems, rows = q_rows(run, scene)
    missing = [f"no row {k}" for k in keys or () if k not in rows]
    if problems or missing or job:
        return v.add("INVALID", f"{bar} {run} {scene}", "; ".join(job + problems + missing))
    sel = {k: rows[k] for k in keys} if keys else rows
    bias = [f"{m} {k}: b {r['b']:.5g} ref {r['a']:.5g} floor {r['floor']:.3g}" for (m, k), r in sel.items() if r["verdict"] == "BIAS"]
    return v.add("FAIL" if bias else "PASS", f"{bar} {run} {scene}", ("BIAS " + "; ".join(bias)) if bias else f"{len(sel)} rows AT FLOOR")


def q_control(label, run, scenes_masks, need):
    """A Q control: at least `need` of the named (scene, mask) pairs read BIAS on a row, else UNJUDGED (5.0, M4)."""
    problems, hit = [], []
    for scene, masks in scenes_masks.items():
        p, rows = q_rows(run, scene)
        problems += p + [f"q_{run}_{scene} has no row for named mask {m}" for m in sorted(masks) if m not in {k for _, k in rows}]
        hit += [f"{scene} {m}" for m in sorted(masks) if any(r["verdict"] == "BIAS" for (_, k), r in rows.items() if k == m)]
    named = sum(len(m) for m in scenes_masks.values())
    if problems or job or not named:
        return v.add("INVALID", f"{bar} control {label}", "; ".join(job + problems) or "no named masks")
    return v.add("PASS" if len(hit) >= need else "UNJUDGED", f"{bar} control {label}",
                 f"BIAS on {len(hit)} of {named} named masks ({', '.join(hit[:6]) or 'none'}; want >= {need})")


if bar == "B9":
    # K-U9-0 (5.4): K1 through RAB_PathTrace on the U9-0 build, N = 4 and 7 (U :1721), the unit rule in the bars file.
    refs = k1_refs()
    for scene, n in K1.items():
        k_item("u9_0", scene, refs[scene], n)
    for scene, stated in bars.get("stated", {}).items():  # K2 / K4: a stated GI-stream value, else not run
        if stated == "not a K scene for the module":
            v.info(f"B9 {scene}", "not a K scene for the module (stated before data): not run")
        elif isinstance(stated.get("value"), dict) and set(stated["value"]) != set(ref_of(scene)):
            v.add("INVALID", f"B9 u9_0 {scene}", "the stated value does not name every c6 region of the scene")
        else:
            k_item("u9_0", scene, ref_of(scene, stated["value"], stated.get("declared_exact", [])))
    present = set((load("k_u9_0.json") or {}).get("scenes", {}))
    for scene in sorted(present - set(K1) - {"k1_ctl"} - {s for s, x in bars.get("stated", {}).items() if x != "not a K scene for the module"}):
        v.add("INVALID", f"B9 u9_0 {scene}", "a K scene without a GI-stream value stated before data was run (5.4)")
    k_control("k1_ctl", "u9_0", "k1_ctl", refs.get("k1", {}), lambda rows, _: words(rows) == "FAIL")
    # MUTANT_BRIDGE_DEPTH_M1: k1h reads its N - 1 value (0.875 at the defaults) and leaves the true one.
    n = K1.get("k1h", 4)
    short = {r: (c * (1 - A ** (n - 1)) / (1 - A ** n), d) for r, (c, d) in refs.get("k1h", {}).items()}
    k_control("MUTANT_BRIDGE_DEPTH_M1 k1h", "mutant_bridge_depth_m1", "k1h", refs.get("k1h", {}),
              lambda rows, vals: words(rows) == "FAIL" and words(regions(vals, short)) == "PASS")
    # The identity shift per path class (S3; RTXDI_DEBUG's retrace, PT\TemporalResampling.hlsli:270-288,
    # PT\SpatialResampling.hlsli:126-143) and the round trip (state that leaks into a replay).
    for build in ("u9_0", "mutant_replay_seed"):
        ident = load(f"identity_{build}.json")
        classes = (ident or {}).get("classes", {})
        problems = list(job) + ([f"no identity_{build}.json"] if ident is None else []) + \
            [f"class {c} missing" for c in ("rc2", "rcgt2", "light") if c not in classes]
        if problems:
            v.add("INVALID", f"B9 identity {build}", "; ".join(problems))
            continue
        broken = {c: d for c, d in classes.items() if d["count"] and (d["max_rel_target"] > REL or d["max_abs_jacobian_m1"] > REL)}
        counts = ", ".join(f"{c} {d['count']}" for c, d in classes.items())
        if build == "mutant_replay_seed":  # must break the "> 2" class, the only class that replays (HybridShift.hlsli:54-57)
            fired = classes["rcgt2"]["count"] > 0 and "rcgt2" in broken
            v.add("PASS" if fired else "UNJUDGED", "B9 control MUTANT_REPLAY_SEED",
                  f"{'breaks' if fired else 'does not break'} the > 2 class (counts {counts})")
            continue
        for c, d in classes.items():
            if not d["count"]:
                v.info(f"B9 identity {c}", "0 paths: dead on our content (stated)")
            else:
                v.add("FAIL" if c in broken else "PASS", f"B9 identity {c}",
                      f"{d['count']} paths, max relative targetFunction {d['max_rel_target']:.2g}, max |J - 1| {d['max_abs_jacobian_m1']:.2g} (bound {REL})")
        trip = ident.get("round_trip", {})
        v.add("INVALID" if not trip.get("paths") else "FAIL" if trip.get("mismatches") else "PASS", "B9 identity round trip",
              f"{trip.get('mismatches')} of {trip.get('paths')} replayed replays differ from the base path (bit for bit)")

elif bar == "B10":
    # K-U9n (5.4): judged arms i, 0, u and rows Matched / Fast on arm 0; E x 1.02 must read BIAS on each item.
    refs = k1_refs()
    runs = ("u3d_i", "u3d_0", "u3d_u", "u3d_0_matched", "u3d_0_fast")
    for name in runs:
        for scene, n in K1.items():
            k_item(name, scene, refs[scene], n, power=True)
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
    # T-starve (5.3; U :2756-2772): check 4 on the module (fc) AT FLOOR; checks 1-3 = PT DI's dumps vs the control build.
    keys = [(bars.get(m, d), bars.get("torch_mask", "torch_lit")) for m, d in (("bias_metric", "mean"), ("error_metric", "relMSE"))]
    for scene in ("t_starve_3", "t_starve_crowded"):
        q_judged("tstarve_fc", scene, keys)
        p, rows = q_rows("tstarve_twin", scene)
        v.info(f"B7 twin {scene}", "; ".join(p) or "; ".join(f"{k}: {r['verdict']} b {r['b']:.5g} ref {r['a']:.5g}" for k, r in rows.items() if k in keys))
    mine, ctl, names = dumps(folder, "u3d"), dumps(folder, "control"), bars.get("pt_di_dumps", [])
    missing = [n for n in names if n not in (mine or {}) or n not in (ctl or {})]
    differ = [n for n in names if n not in missing and mine[n] != ctl[n]]
    v.judge("B7 checks 1-3 PT DI dumps", job + ([f"PT DI dumps missing {missing[:4]}"] if missing else []) +
            ([] if names else ["no PT DI dumps listed in the bars file"]),
            [f"differ from the control build: {differ[:6]}"] if differ else [], f"{len(names)} PT DI dumps sha256-equal to the control build's")
    q_control("MUTANT_BRIDGE_VIS_1 check 4", "tstarve_mutant_bridge_vis_1", {"t_starve_crowded": {bars.get("torch_mask", "torch_lit")}}, 1)

elif bar == "B12":
    # Q-U3d (5.6): i and 0 AT FLOOR on every mask; fc not more biased than the control build; VIS_1 and x 1.03 must fire.
    scenes, occluded = bars.get("q_scenes", []), bars.get("e4_occluded_masks", {})
    if not occluded or any(not m for m in occluded.values()):
        job.append("no E4 occluded masks named in the bars file before data")
    got = {arm: [q_judged(arm, scene) for scene in scenes] for arm in ("i", "0")}
    metric = bars.get("bias_metric", "mean")
    for scene in scenes:
        (pf, fc), (pc, ctl) = q_rows("fc", scene), q_rows("control", scene)
        keys = [k for k in fc if k[0] == metric]
        missing = [f"control has no row {k}" for k in keys if k not in ctl] + ([f"no {metric} rows"] if not keys else [])
        worse = [f"{k[1]}: |fc - ref| {abs(fc[k]['b'] - fc[k]['a']):.4g} > |control - ref| {abs(ctl[k]['b'] - fc[k]['a']):.4g} + floor {fc[k]['floor']:.3g}"
                 for k in keys if k in ctl and abs(fc[k]["b"] - fc[k]["a"]) > abs(ctl[k]["b"] - fc[k]["a"]) + fc[k]["floor"]]
        v.judge(f"B12 fc {scene}", job + pf + pc + missing, worse, f"{len(keys)} masks not more biased than the control build")
    if all(w == "PASS" for w in got["i"]) and any(w == "FAIL" for w in got["0"]):
        v.add("FAIL", "B12 attribution", "i passes and 0 reads BIAS: merge block until the cause is named (identity shift, "
              "temporal-only / spatial-only runs; SDK approximations PT\\HybridShift.hlsli:218-221, PT\\SpatialResampling.hlsli:92-95)")
    q_control("MUTANT_BRIDGE_VIS_1", "mutant_bridge_vis_1", {s: set(m) for s, m in occluded.items()}, 1)
    for scene in [s for s in scenes if s.startswith("e4")]:  # gate power: E4's x 1.03 reads BIAS on every named mask (d_g6 9.3)
        q_control(f"E4 x 1.03 {scene}", "e4x103", {scene: set(occluded.get(scene, ()))}, max(1, len(occluded.get(scene, ()))))
    for scene in scenes:
        p, rows = q_rows("t", scene)
        v.info(f"B12 t {scene}", "; ".join(p) or f"{sum(r['verdict'] == 'BIAS' for r in rows.values())} of {len(rows)} rows BIAS (D3's bias alone, stated)")
else:
    v.add("INVALID", bar, "; ".join(job))
v.finish()
