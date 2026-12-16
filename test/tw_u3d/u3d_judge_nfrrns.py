"""U3d judge for B11 (NF-U3d), B13 (RR-U3d) and B14 (NS-U3d): b_u3d_1215.md 5.5, 5.7, 5.8 and 5.9 (R-1865).

Usage: python -I u3d_judge_nfrrns.py <nf|rr|ns> <pins.json> <job folder>
Lines, pins and exit codes: u3d_common.py (0 PASS, 1 FAIL, 2 INVALID, 3 UNJUDGED). 5.9: a failed RR or NS bar goes to
ATN with the numbers ("(to ATN)" on its line); a failed NF bar blocks the merge.
Helper logs: every run names its <run>_helper.log; a module run's kernels line carries " +pt_module set=rr row=<row>
arm=<arm>" (u3d_common.KERNELS; the default row, all reuse rows off = F Medium, is "medium"); a control-build, parent or
off-route run has a kernels line and no " +pt_module" (5.0 non-vacuity). A run off that = INVALID for its bars.

nf (B11; 5.5 + its notes). Builds u3d and ctl (CONTROL_RR_PROFILE_OFF of the same commit).
  nf_summary.jsonl: nf_fx12b.ps1's summarise output, one JSON a row (a row named twice: the last line, its re-run), with
  "entry" (the helper log's entry frame) and "per_frame" extended to [frame, mean luminance of the finite texels,
  largest finite value, non-finite texels, InvalidPixelGuard hits], one entry a mode frame in order (mode frame k =
  entry k). Rows "<arm>_<view>_<set>": arm judged (the profile: u3d, fc), arm0 / armt (u3d, arms 0 / t), ref (ctl) and
  pos (ctl + RENODX_TW_UNIFIED_OURS=1, R-1812's arm); view still / pan; set A-F. <row>_helper.log beside it.
  Per run (5.5): R = max(largest, mode frames 91-120) / max(largest, 61-90), +inf when a mode frame 61-120 has a
  non-finite texel or a guard hit; D = mean(111-120) / mean(61-70). Printed: R, D, mean(120) / mean(9) and
  mean(91-120) / mean(31-60).
  Per view: NF-a 0 non-finite texels and 0 guard hits in every mode frame of every judged run (the guard replaces what
  NF-a would count, 5.5 notes), else FAIL. NF-r FAIL iff R(judged) > R(reference) in all six seed sets; PASS at the
  first set with R(judged) <= R(reference) (the trim stops a view there from B on); fewer than six sets and none <=:
  INVALID (the trim did not reach its stop). NF-d every judged run D(judged) / D(reference, same set) in 0.991-1.009,
  else FAIL; guard: the judged arm's own D(A) / D(B) outside 0.991-1.009 = NF-d UNJUDGED for noise.
  Validity: every row 120 mode frames and the view's one entry frame; ref and pos rows A-F; judged rows A and B
  (>= 2 a view).
  Power: the positive control under the same rules against the reference must FAIL NF-a, NF-r or NF-d in >= 1 view
  (its NF-d counts only with its own D(A) / D(B) inside the band: a noise read is no power); else every NF PASS reads
  UNJUDGED (no power, the merge waits), and judged runs never made (5.5: "no power -> stop") are UNJUDGED, not INVALID.
  Information: arm0 (the plain chain) and armt on seed set A, both views, R and D against the reference.

rr (B13; 5.7 with d_g6 9.5's rules). Builds u3d, ctl, mutant_pt_tile_rng.
  rr_runs.jsonl: one JSON a run: {"build", "arm", "column": D1 / D3, "mode": dlaa / quality, "scene" (c5's 7),
  "set": A / B, "seed": 0-2, "log": "<helper log>", "metrics": {<the run's metrics.json, c5's form>}}. The profile
  (u3d, fc) and the control (ctl, arm "ctl") run every column x mode x scene x set x seed; arm u (u3d, u) and the
  mutant (mutant_pt_tile_rng, u) run D1, dlaa, pins "rr_control_scene" (default cornell), set A, seeds 0-2.
  Per row (column, mode, scene, metric), set A means compared; floor = max(|A - B| of the control, |A - B| of the
  profile) (5.7: the larger A/A, both in the same job); a 95 % t interval a mean (3 seeds, t 4.303).
  Rule 1 (2-16 px autocorrelation, noise_acorr_2 / 4 / 8 / 16): lower beyond the floor with intervals apart in >= 1 scene
  of the D1 column (rule 4: an overlapping interval is no win, the win is in D1), higher beyond the floor in none.
  Rules 2-3 (flicker_*, swim*, disocc*, lag_*, relmse*, flip*: every one the runs carry): not higher beyond the floor.
  D1 judged first, then D3. Control (5.7): the mutant's autocorrelation higher than arm u's beyond the row's floor with
  intervals apart at >= 1 lag, else B13 UNJUDGED (never PASS). Information: patchy_pi_f / patchy_pi6 (R-1856's
  patchy-noise statistic), lag1_cov (lag-1 temporal covariance), when the runs carry them.

ns (B14; 5.8). Builds u3d, ctl, parent.
  ns_rows.tsv: "cell<TAB>build<TAB>arm<TAB>row<TAB>run<TAB>pass<TAB>ms<TAB>helper log" a line, one a trace and pass;
  cell perf (4K Performance) / dlaa (4K DLAA) on the RR route, nrd / none off it; arm and row "-" for ctl, parent
  and off-route runs; pass "all" = the frame's GPU time. ns_regs.tsv: "kernel<TAB>registers<TAB>spill bytes", every
  module kernel and _omm twin (pins "module_kernels" lists them before data).
  On (perf / dlaa): median(all) of (u3d, fc, medium) - median(all) of ctl <= 0.15 / 0.45 ms, else FAIL (to ATN).
  Off (nrd / none): per pass median(u3d) - median(parent) <= the parent's spread (max - min, the job's A/A band), the
  same pass list, else FAIL (to ATN) (ns_u3_table.py's form; faster beyond the band is printed).
  Registers: spill 0 in every kernel, else FAIL; register counts printed (to ATN before merge). A group with fewer than
  3 traces = INVALID. Information: every arm and row per pass against ctl (5.8: per pass, per arm, per row).
"""
import json
import math
import os
import re
import statistics
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from u3d_common import Verdicts, kernel_lines, load_pins, pin_problems, text  # noqa: E402

T95 = 4.303  # two-sided 95 % t at 2 dof (3 seeds)
BAND = (0.991, 1.009)  # 5.5 NF-d
SETS = "ABCDEF"
VIEWS = ("still", "pan")
ACORR = tuple(f"noise_acorr_{lag}" for lag in (2, 4, 8, 16))
NOT_WORSE = re.compile(r"^(flicker_\d+|swim.*|disocc.*|lag_.*|relmse.*|flip.*)$")
BUDGET = {"perf": 0.15, "dlaa": 0.45}  # 5.8: kept, never loosened

bar, pins_path, folder = sys.argv[1], sys.argv[2], sys.argv[3]
pins, pins_sha = load_pins(pins_path)
BUILDS = {"nf": ("u3d", "ctl"), "rr": ("u3d", "ctl", "mutant_pt_tile_rng"), "ns": ("u3d", "ctl", "parent")}[bar]
v = Verdicts(f"u3d judge {bar}; job {os.path.basename(os.path.normpath(folder))}, pins {pins_sha}")
pinned = pin_problems(folder, pins, BUILDS)


def log_problem(log, want):
    """None when the helper log fits `want`: None = no module line (and a kernels line), else (set, row, arm) with None
    for "any"."""
    lines = kernel_lines(text(os.path.join(folder, log or "")))
    module = [k for k in lines if k["module"]]
    if not lines:
        return f"{log}: no kernels line"
    if want is None:
        return f"{log}: +pt_module on a run that must not run the module" if module else None
    if not any(all(w is None or k[f] == w for f, w in zip(("set", "row", "arm"), want)) for k in module):
        return f"{log}: no kernels line ' +pt_module set={want[0]} row={want[1] or '*'} arm={want[2] or '*'}'"
    return None


def ci(values):
    return T95 * statistics.stdev(values) / math.sqrt(len(values))


if bar == "nf":
    rows = {}
    for line in text(os.path.join(folder, "nf_summary.jsonl")).splitlines():
        if line.strip():
            row = json.loads(line)
            rows[row["row"]] = row  # a row named twice: its re-run (the last line) is judged
    want_log = {"judged": ("rr", "medium", "fc"), "arm0": ("rr", "medium", "0"), "armt": ("rr", "medium", "t"),
                "ref": None, "pos": None}
    side = {"judged": "judged", "arm0": "judged", "armt": "judged", "ref": "control", "pos": "control"}
    stats = {}
    problems = {(view, s): list(pinned) + ([] if rows else ["no nf_summary.jsonl rows"]) for view in VIEWS for s in ("judged", "control")}
    for name, row in rows.items():
        arm, view, seed_set = name.split("_")
        pf = row["per_frame"]
        problem = f"{name}: {len(pf)} mode frames (want 120)" if len(pf) != 120 else log_problem(f"{name}_helper.log", want_log[arm])
        if problem:
            problems[view, side[arm]].append(problem)
            continue
        big = [max(f[2] for f in pf[a - 1:b]) for a, b in ((61, 90), (91, 120))]
        mean = {k: statistics.fmean(f[1] for f in pf[a - 1:b]) for k, (a, b) in
                {"61": (61, 70), "111": (111, 120), "9": (9, 9), "120": (120, 120), "31": (31, 60), "91": (91, 120)}.items()}
        stats[arm, view, seed_set] = s = {
            "entry": row.get("entry"), "bad": [f[0] for f in pf if f[3] + f[4]],
            # 5.5: a non-finite value makes R = +inf (a guard hit is one the guard hid)
            "R": math.inf if any(f[3] + f[4] for f in pf[60:120]) or big[0] <= 0 else big[1] / big[0],
            "D": mean["111"] / mean["61"] if mean["61"] > 0 else math.inf}
        print(f"         {name}: R {s['R']:.4f}, D {s['D']:.5f}, mean(120) / mean(9) {mean['120'] / mean['9']:.5f}, "
              f"mean(91-120) / mean(31-60) {mean['91'] / mean['31']:.5f}, non-finite or guard frames {s['bad'][:5]}")
    for view in VIEWS:
        entries = {s["entry"] for (_, w, _), s in stats.items() if w == view}
        if len(entries) > 1:  # 5.0: an entry frame that differs from its cell's others = INVALID (one re-run, else UNJUDGED)
            problems[view, "judged"].append(f"entry frames {sorted(entries, key=str)} differ")
            problems[view, "control"].append(f"entry frames {sorted(entries, key=str)} differ")
        problems[view, "control"] += [f"no {arm}_{view}_{s} row" for arm in ("ref", "pos") for s in SETS if (arm, view, s) not in stats]

    def rules(arm, view):
        """NF-a failures, NF-r word, the sets judged, NF-d failures and the guard D(A) / D(B) (None without A and B) of
        `arm` against the reference in `view`."""
        sets = [s for s in SETS if (arm, view, s) in stats]
        over = [s for s in sets if stats[arm, view, s]["R"] > stats["ref", view, s]["R"]]
        ratio = {s: stats[arm, view, s]["D"] / stats["ref", view, s]["D"] for s in sets}
        return ([f"{s} frames {stats[arm, view, s]['bad'][:3]}" for s in sets if stats[arm, view, s]["bad"]],
                "PASS" if len(over) < len(sets) else "FAIL" if len(sets) == 6 else "INVALID", sets,
                {s: round(r, 5) for s, r in ratio.items() if not BAND[0] <= r <= BAND[1]},
                stats[arm, view, "A"]["D"] / stats[arm, view, "B"]["D"] if {"A", "B"} <= set(sets) else None)

    power = []
    for view in VIEWS:
        if not problems[view, "control"]:
            a_fail, r_word, _, d_fail, guard = rules("pos", view)
            power += [f"{view}: " + ", ".join(w for w, hit in (("NF-a", a_fail), ("NF-r", r_word == "FAIL"),
                      ("NF-d", d_fail and guard is not None and BAND[0] <= guard <= BAND[1])) if hit)] \
                if a_fail or r_word == "FAIL" or (d_fail and guard is not None and BAND[0] <= guard <= BAND[1]) else []
    power_word = "PASS" if power else "INVALID" if any(problems[view, "control"] for view in VIEWS) else "UNJUDGED"
    v.add(power_word, "B11 power", f"the positive control fails {power}" if power else
          "; ".join(p for view in VIEWS for p in problems[view, "control"]) if power_word == "INVALID" else
          "the positive control fails no NF rule in any view (no power: numbers to ATN, the merge waits)")
    for view in VIEWS:
        own = problems[view, "control"] + problems[view, "judged"] + \
            [f"no judged_{view}_{s} row" for s in "AB" if ("judged", view, s) not in stats]
        a_fail, r_word, sets, d_fail, guard = rules("judged", view) if not own else ([], "INVALID", [], {}, None)
        first = next((s for s in sets if stats["judged", view, s]["R"] <= stats["ref", view, s]["R"]), None)
        results = {
            "NF-a": ("FAIL", f"non-finite texels or guard hits: {a_fail}") if a_fail else ("PASS", f"0 in every mode frame of sets {sets}"),
            "NF-r": ("PASS", f"R(judged) <= R(reference) at set {first}") if r_word == "PASS" else
                    ("FAIL", "R(judged) > R(reference) in all six seed sets") if r_word == "FAIL" else
                    ("INVALID", f"sets {sets}: R(judged) > R(reference) in each, fewer than six (the trim stop not reached)"),
            "NF-d": ("UNJUDGED", f"guard D(A) / D(B) {guard:.5f} outside {BAND}: noise, numbers to ATN; out of band {d_fail}")
                    if guard is not None and not BAND[0] <= guard <= BAND[1] else
                    ("FAIL", f"D(judged) / D(reference) out of {BAND}: {d_fail}") if d_fail else
                    ("PASS", f"sets {sets} in {BAND}, guard {guard:.5f}" if guard is not None else f"sets {sets} in {BAND}"),
        }
        for rule, (word, detail) in results.items():
            if own:
                word, detail = "INVALID", "; ".join(own)
            if power_word != "PASS" and word in ("PASS", "INVALID"):  # no power: judged runs may never be made (5.5 trim)
                word, detail = power_word if word == "PASS" or power_word == "INVALID" else "UNJUDGED", f"{detail} (power {power_word})"
            v.add(word, f"B11 {rule} {view}", detail)
        for arm in ("arm0", "armt"):
            if (arm, view, "A") in stats and ("ref", view, "A") in stats:
                v.info(f"B11 {arm} {view} A", f"R {stats[arm, view, 'A']['R']:.4f} vs reference {stats['ref', view, 'A']['R']:.4f}, "
                                             f"D ratio {stats[arm, view, 'A']['D'] / stats['ref', view, 'A']['D']:.5f}")

elif bar == "rr":
    runs = [json.loads(line) for line in text(os.path.join(folder, "rr_runs.jsonl")).splitlines() if line.strip()]
    scene = pins.get("rr_control_scene", "cornell")
    want_log = {("u3d", "fc"): ("rr", None, "fc"), ("ctl", "ctl"): None, ("u3d", "u"): ("rr", None, "u"),
                ("mutant_pt_tile_rng", "u"): ("rr", None, "u")}
    groups = {}
    problems = {c: list(pinned) + ([] if runs else ["no rr_runs.jsonl rows"]) for c in ("D1", "D3", "control")}
    for r in runs:
        key = (r["build"], r["arm"])
        problem = log_problem(r.get("log"), want_log[key]) if key in want_log else f"unknown arm {key}"
        if problem and problem not in problems["control" if r["arm"] == "u" else r["column"]]:
            problems["control" if r["arm"] == "u" else r["column"]].append(problem)
        groups.setdefault((key, r["column"], r["mode"], r["scene"], r["set"]), {})[r["seed"]] = r["metrics"]

    def values(key, column, mode, sc, seed_set, metric):
        """The 3 seeds' values, or None when a seed or the metric is missing."""
        g = groups.get((key, column, mode, sc, seed_set), {})
        return [g[k][metric] for k in range(3)] if all(k in g and metric in g[k] for k in range(3)) else None

    PROFILE, CONTROL = ("u3d", "fc"), ("ctl", "ctl")
    rows = {}  # (column, mode, scene, metric) -> (delta, floor, intervals apart)
    for column in ("D1", "D3"):  # 5.7: D1 first, then D3; dlaa then quality
        for mode in ("dlaa", "quality"):
            for sc in ("cornell", "cornell_grey", "thin", "lights500", "fog", "open_plane", "glossy"):
                carried = {m for k in (PROFILE, CONTROL) for s in "AB" for g in groups.get((k, column, mode, sc, s), {}).values() for m in g}
                for metric in ACORR + tuple(sorted(m for m in carried if NOT_WORSE.match(m))):
                    p, pb, c, cb = (values(k, column, mode, sc, s, metric) for k in (PROFILE, CONTROL) for s in "AB")
                    if None in (p, pb, c, cb):
                        problems[column].append(f"{column} {mode} {sc} {metric}: a seed or set missing")
                        continue
                    delta = statistics.fmean(p) - statistics.fmean(c)
                    rows[column, mode, sc, metric] = (  # floor: the larger A/A of the two arms (5.7, Fable S7)
                        delta, max(abs(statistics.fmean(c) - statistics.fmean(cb)), abs(statistics.fmean(p) - statistics.fmean(pb))),
                        abs(delta) > ci(p) + ci(c))
                info = [f"{m} {statistics.fmean(x):.4g} vs control {statistics.fmean(y):.4g}" for m in ("patchy_pi_f", "patchy_pi6", "lag1_cov")
                        if (x := values(PROFILE, column, mode, sc, "A", m)) and (y := values(CONTROL, column, mode, sc, "A", m))]
                if info:
                    v.info(f"B13 {column} {mode} {sc}", ", ".join(info))
    fired = []
    for metric in ACORR:
        u, m = (values(k, "D1", "dlaa", scene, "A", metric) for k in (("u3d", "u"), ("mutant_pt_tile_rng", "u")))
        if None in (u, m) or ("D1", "dlaa", scene, metric) not in rows:
            problems["control"].append(f"{scene} {metric}: arm u, the mutant or the row's floor missing")
        elif statistics.fmean(m) - statistics.fmean(u) > max(rows["D1", "dlaa", scene, metric][1], ci(m) + ci(u)):
            fired.append(f"{metric} {statistics.fmean(m):.4g} vs u {statistics.fmean(u):.4g} (floor {rows['D1', 'dlaa', scene, metric][1]:.3g})")
    control = v.judge("B13 control", problems["control"], [], f"MUTANT_PT_TILE_RNG worse than arm u ({scene}, D1, DLAA): {fired}") \
        if fired or problems["control"] else \
        v.add("UNJUDGED", "B13 control", f"MUTANT_PT_TILE_RNG not worse than arm u beyond the floor ({scene}): numbers to ATN")
    for column in ("D1", "D3"):
        mine = {k: r for k, r in rows.items() if k[0] == column}
        wins = [f"{' '.join(k[1:])} {r[0]:+.4g} (floor {r[1]:.3g})" for k, r in mine.items() if k[3] in ACORR and r[0] < -r[1] and r[2]]
        for name in ("autocorrelation", "not worse"):
            failures = [f"{' '.join(k[1:])} {r[0]:+.4g} > floor {r[1]:.3g}" for k, r in mine.items()
                        if (k[3] in ACORR) == (name == "autocorrelation") and r[0] > r[1]]
            if name == "autocorrelation" and column == "D1" and not wins:  # rules 1 and 4: a win, in the D1 column
                failures.append("no 2-16 px autocorrelation win beyond the floor with intervals apart")
            v.add("INVALID" if problems[column] else "FAIL" if failures else "PASS" if control == "PASS" else control,
                  f"B13 {column} {name}", "; ".join(problems[column]) if problems[column] else "; ".join(failures) + " (to ATN)"
                  if failures else (f"wins {wins}; " if wins and name == "autocorrelation" else "") +
                  f"none higher beyond the floor ({len(mine)} rows)" + ("" if control == "PASS" else f" (control {control})"))

else:
    times, logs, problems = {}, {}, {c: list(pinned) for c in ("perf", "dlaa", "nrd", "none", "registers")}
    lines = [line.split("\t") for line in text(os.path.join(folder, "ns_rows.tsv")).splitlines() if line.strip() and not line.startswith("#")]
    if not lines:
        for c in ("perf", "dlaa", "nrd", "none"):
            problems[c].append("no ns_rows.tsv rows")
    for cell, build, arm, row, run, pass_name, ms, log in lines:
        times.setdefault((cell, build, arm, row), {}).setdefault(pass_name, {})[run] = float(ms)
        logs[cell, build, arm, row, run] = log
    for (cell, build, arm, row, run), log in logs.items():
        problem = log_problem(log, ("rr", row, arm) if build == "u3d" and cell in BUDGET else None)
        if problem and problem not in problems.get(cell, []):
            problems.setdefault(cell, []).append(problem)
    for group, passes in times.items():
        if min(len(r) for r in passes.values()) < 3:
            problems.setdefault(group[0], []).append(f"{' '.join(group)}: fewer than 3 traces")
    med = {g: {p: statistics.median(r.values()) for p, r in passes.items()} for g, passes in times.items()}
    for cell, budget in BUDGET.items():
        base, profile = med.get((cell, "ctl", "-", "-"), {}), med.get((cell, "u3d", "fc", "medium"), {})
        if "all" not in base or "all" not in profile:
            problems[cell].append(f"{cell}: no 'all' for ctl or (u3d, fc, medium)")
        extra = profile.get("all", 0) - base.get("all", 0)
        v.judge(f"B14 on {cell}", problems[cell], [f"extra {extra:+.3f} ms > {budget} ms (to ATN; E +1 to +4 ms at 4K DLAA)"] if extra > budget else [],
                f"extra {extra:+.3f} ms <= {budget} ms")
        for (c, build, arm, row), passes in med.items():
            if c == cell and build == "u3d":
                v.info(f"B14 {cell} {arm} {row}", ", ".join(f"{p} {ms - base.get(p, 0):+.3f}" + ("" if p in base else " (new)") for p, ms in sorted(passes.items())))
    for cell in ("nrd", "none"):
        base, mine = times.get((cell, "parent", "-", "-"), {}), med.get((cell, "u3d", "-", "-"), {})
        if not base or not mine:
            problems[cell].append(f"{cell}: no parent or u3d traces")
        failures = [f"pass {p} only in {'u3d' if p in mine else 'parent'}" for p in sorted(set(base) ^ set(mine))]
        for p in sorted(set(base) & set(mine)):
            spread, delta = max(base[p].values()) - min(base[p].values()), mine[p] - statistics.median(base[p].values())
            if delta > spread:
                failures.append(f"{p} {delta:+.3f} ms > spread {spread:.3f}")
            elif -delta > spread:
                v.info(f"B14 off {cell} {p}", f"faster {delta:+.3f} ms beyond the spread {spread:.3f}")
        v.judge(f"B14 off {cell}", problems[cell], failures + ["(to ATN)"] if failures else [], f"every pass inside the parent's A/A band ({len(mine)} passes)")
    regs = {k: (int(r), int(s)) for k, r, s in (line.split("\t") for line in text(os.path.join(folder, "ns_regs.tsv")).splitlines() if line.strip())}
    problems["registers"] += [f"no register row for {k}" for k in pins.get("module_kernels", [])] if not regs else \
        [f"no register row for {k}" for k in pins.get("module_kernels", []) if k not in regs]
    v.judge("B14 registers", problems["registers"], [f"{k} spills {s} B" for k, (_, s) in sorted(regs.items()) if s],
            "no spill; registers " + ", ".join(f"{k} {r}" for k, (r, _) in sorted(regs.items())) + " (to ATN before merge)")
v.finish()
