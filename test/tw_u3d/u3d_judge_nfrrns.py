"""U3d judge for B11 (NF-U3d), B13 (RR-U3d) and B14 (NS-U3d): b_u3d_1215.md 5.5, 5.7, 5.8 and 5.9 (R-1865); fix round of
fable_u3d_judge_1216.md / opus_u3d_judge_check_1216.md (M2, M3, M5 / A3, M9, S1, S10, S11, A1, A4, N3); follow-ups F1, F7,
F9 of opus_u3d_judge_fix_check_1216.md.

Usage: python -I u3d_judge_nfrrns.py <nf|rr|ns> <pins.json> <job folder>
Lines, pins, logs and exit codes: u3d_common.py (0 PASS, 1 FAIL, 2 INVALID, 3 UNJUDGED; a crash or no verdict line =
INVALID). job.log pins this judge, u3d_common.py and the pins file by sha8 before data (S5). 5.9: a failed RR or NS bar
goes to ATN with the numbers ("(to ATN)" on its line); a failed NF bar blocks the merge. ATN-dependent picks are read
from u3d_common.ATN only: "rr_families" (7.3), "chance" (7.4), "ns_off_two_sided" (7.5, reading 7).
Helper logs: every run names its helper log; each is read by u3d_common.run_problems (the one run rule, S1 + A1 + M2):
a module run logs hab's mode line with " +pt_module set=rr row=<row> arm=<arm>" in every enters / kernels line (the
default row, all reuse rows off = F Medium, is "medium"); a control-build, parent or off-route run has a kernels line
and no "+pt_module" (the parent: hab's own line). One "enters" line a run, no "leaves" / "waits" before entry + the
run's mode-frame count (F1: NF 120; RR the row's "frames"; NS from the capture window), no "RR profile off" line; the runs
of one cell share their entry frame and their first "leaves" frame (5.0). A run off that = INVALID for its bars. Every
judged number must be finite (M5).

nf (B11; 5.5 + its notes). Builds u3d and ctl (CONTROL_RR_PROFILE_OFF of the same commit).
  nf_summary.jsonl: nf_fx12b.ps1's summarise output, one JSON a row (a row named twice: the last line, its re-run, is
  judged; the first try stays in the file and must show an "entry" that differs from its cell's, else INVALID; a row
  named three times = INVALID: 5.0's one re-run is for an entry mismatch only, F9), with
  "entry" (the helper log's entry frame: it must equal the log's "enters" frame) and "per_frame" extended to [frame,
  mean luminance of the finite texels, largest finite value, non-finite texels, InvalidPixelGuard hits], one entry a
  mode frame in order (mode frame k = entry k), every value finite (else INVALID). Rows "<arm>_<view>_<set>": arm
  judged (the profile: u3d, fc), arm0 / armt (u3d, arms 0 / t), ref (ctl) and pos (ctl + RENODX_TW_UNIFIED_OURS=1,
  R-1812's arm), set A-F; rerun (u3d, fc) / rerunref (ctl), set G-L: the NF-d information re-run with fresh seeds (ATN
  7.4); view still / pan. <row>_helper.log beside it; a "leaves" / "waits" line inside the row's 120 mode frames = INVALID.
  Per run (5.5): R = max(largest, mode frames 91-120) / max(largest, 61-90), +inf when a mode frame 61-120 has a
  non-finite texel or a guard hit; D = mean(111-120) / mean(61-70) (a largest or mean <= 0 there = INVALID). Printed:
  R, D, mean(120) / mean(9) and mean(91-120) / mean(31-60).
  Per view: NF-a 0 non-finite texels and 0 guard hits in every mode frame of every judged run (the guard replaces what
  NF-a would count, 5.5 notes), else FAIL. NF-r FAIL iff R(judged) > R(reference) in all six seed sets; PASS at the
  first set with R(judged) <= R(reference) (the trim stops a view there from B on). S10 (a): a set whose reference has
  a non-finite or guard frame never counts as R(judged) <= R(reference); the trim goes on to the next set; all six made,
  none <=: FAIL when >= 1 set was usable, INVALID when none was; fewer than six and none <=: INVALID (the trim did not
  reach its stop). NF-d every judged run D(judged) / D(reference, same set) in 0.991-1.009, else FAIL; guard: the judged
  arm's own D(A) / D(B) outside 0.991-1.009 = NF-d UNJUDGED for noise. A4: NF-d's expected false FAIL for a correct
  build is 4.6-11.6 % a view, 9-22 % over two views (printed; 5.5's Rates line states NF-r's 1.6 % only). ATN 7.4:
  (a) an NF-d FAIL keeps its word and the information re-run (rerun / rerunref rows) is printed beside it; (b) only a
  second FAIL counts (no re-run in the job = INVALID).
  Validity: every row 120 mode frames and the view's one entry frame; ref and pos rows A-F; judged rows A and B
  (>= 2 a view). A malformed row name or line = INVALID (N3).
  Power: the positive control under the same rules against the reference must FAIL NF-a or NF-r, or NF-d in the [OURS]
  form below, in >= 1 view; else every NF PASS reads UNJUDGED (no power, the merge waits), and judged runs never made
  (5.5: "no power -> stop") are UNJUDGED, not INVALID. [OURS] S10 (b): the control's NF-d counts only when >= 4 of its
  6 sets are out of band on one side, and only with its own D(A) / D(B) inside the band (reading 8). Reason: a single
  out-of-band set is noise 15-38 % a view (Fable F7); >= 4 of 6 on one side has a null rate <= 6e-5 a view under 5.5's
  own per-run model, so a power read is a real effect (tightens).
  Information: arm0 (the plain chain) and armt on seed set A, both views, R and D against the reference.

rr (B13; 5.7 with d_g6 9.5's rules). Builds u3d, ctl, mut_tile_rng (MUTANT_PT_TILE_RNG).
  rr_runs.jsonl: one JSON a run: {"build", "arm", "column": D1 / D3, "mode": dlaa / quality, "scene" (c5's 7),
  "set": A / B, "seed": 0-2, "frames": the run's mode-frame count (F1), "log": "<helper log>", "metrics": {<the run's
  metrics.json, c5's form + the families>}}.
  The profile (u3d, fc, row medium) and the control (ctl, arm "ctl") run every column x mode x scene x set x seed; arm u
  (u3d, u) and the mutant (mut_tile_rng, u) run D1, dlaa, pins "rr_control_scene" (default cornell), set A, seeds 0-2.
  A run named twice, a malformed line or an unknown arm = INVALID.
  Families (M9; ATN 7.3, u3d_common.ATN["rr_families"]): every (column, mode, scene) cell must carry noise_acorr_2 /
  4 / 8 / 16 and >= 1 metric each of flicker_*, relmse*, flip*, swim* (option a; disocclusion and light lag stay
  unjudged: a loosening of d_g6 9.5's rule, named to ATN); option b adds disocc*, lag_*. A family missing = INVALID.
  A metric value None in a row = that row UNJUDGED (no number); NaN / not a number = INVALID.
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
  cell perf (4K Performance) / dlaa (4K DLAA) on the RR route, nrd / none off it, nrd_rerun / none_rerun = the off
  route's 3 more traces an arm (ATN 7.4); arm and row "-" for ctl, parent and off-route runs; pass "all" = the frame's
  GPU time; ms a finite number (else INVALID). job.log: one "pin ns_capture <first traced helper frame> <count>" line
  (5.13's entry proof; F1): every trace's log needs entry <= first - 60 and no "leaves" / "waits" / second "enters" line
  at or before first + count (its mode-frame count: first + count + 1 - entry). ns_regs.tsv: "kernel<TAB>registers<TAB>spill bytes", every module
  kernel and _omm twin: pins "module_kernels" names >= 10 before data (6 kernels + 3 _omm twins + the selection kernel,
  3.2; M3), each with a row; an empty ns_regs.tsv = INVALID.
  On (perf / dlaa): median(all) of (u3d, fc, medium) - median(all) of ctl <= 0.15 / 0.45 ms, else FAIL (to ATN).
  Off (nrd / none): per pass median(u3d) - median(parent) <= the parent's spread (max - min, the job's A/A band), the
  same pass list, else FAIL (to ATN; ns_u3_table.py's form). Reading 7 (ATN 7.5, u3d_common.ATN["ns_off_two_sided"]):
  one-sided, faster beyond the band printed (loosens 5.8's "inside the band" on the faster side); two-sided when ATN
  says so. S11: the word stays FAIL (B14 never blocks, 5.9) and its line prints the expected false alarm 8.7 % a pass
  (3 against 3 traces, equal arms); ATN 7.4 (a): the *_rerun traces are printed beside as information, (b): only a
  second FAIL counts (no re-run = INVALID).
  Registers: spill 0 in every kernel, else FAIL; register counts printed (to ATN before merge). A group with fewer than
  3 traces = INVALID. Information: every arm and row per pass against ctl (5.8: per pass, per arm, per row).
"""
import json
import math
import os
import re
import statistics
import sys

sys.dont_write_bytecode = True  # no __pycache__ beside the judges
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import u3d_common as uc  # noqa: E402

T95 = 4.303  # two-sided 95 % t at 2 dof (3 seeds)
BAND = (0.991, 1.009)  # 5.5 NF-d
SETS, RERUN_SETS = tuple("ABCDEF"), tuple("GHIJKL")
VIEWS = ("still", "pan")
NF_FRAMES = 120
SCENES = ("cornell", "cornell_grey", "thin", "lights500", "fog", "open_plane", "glossy")
ACORR = tuple(f"noise_acorr_{lag}" for lag in (2, 4, 8, 16))
FAMILIES = {"flicker": re.compile(r"^flicker_\d+$"), "relmse": re.compile(r"^relmse"), "flip": re.compile(r"^flip"),
            "swim": re.compile(r"^swim"), "disocc": re.compile(r"^disocc"), "lag": re.compile(r"^lag_")}
REQUIRED = {"a": ("noise_acorr", "flicker", "relmse", "flip", "swim"),
            "b": ("noise_acorr", "flicker", "relmse", "flip", "swim", "disocc", "lag")}[uc.ATN["rr_families"]]
NOT_WORSE = re.compile(r"^(flicker_\d+|swim.*|disocc.*|lag_.*|relmse.*|flip.*)$")
BUDGET = {"perf": 0.15, "dlaa": 0.45}  # 5.8: kept, never loosened
OFF = ("nrd", "none")
MIN_KERNELS, MIN_OMM = 10, 3  # 3.2: 6 kernels + 3 _omm twins + the selection kernel (Matched)
RATE_NF_D = "4.6-11.6 % a view, 9-22 % over two views"  # A4 (Opus check section 1)
RATE_NS_OFF = "8.7 % a pass"  # S11 (3 against 3 traces, equal arms)
CHANCE = uc.ATN["chance"]

bar, pins_path, folder = sys.argv[1], sys.argv[2], sys.argv[3]
pins, pins_sha = uc.load_pins(pins_path)
BUILDS = {"nf": ("u3d", "ctl"), "rr": ("u3d", "ctl", "mut_tile_rng"), "ns": ("u3d", "ctl", "parent")}[bar]
v = uc.Verdicts(f"u3d judge {bar}; job {os.path.basename(os.path.normpath(folder))}, pins {pins_sha}")
pinned = uc.pin_problems(folder, pins, BUILDS) + uc.file_pin_problems(folder, __file__, None, pins_path)
_logs = {}


def log_check(log, want, frames):
    """(problems, entry frame, first leaves frame) of one helper log by u3d_common's one run rule; want = (set, row, arm)
    or None; frames = the run's mode-frame count (F1)."""
    key = (log, want, frames)
    if key not in _logs:
        body = uc.text(os.path.join(folder, log)) if isinstance(log, str) and log else ""
        _logs[key] = uc.run_problems(body, log or "(no log named)", module=want, frames=frames)
    return _logs[key]


def add_once(target, items):
    target += [p for p in items if p not in target]


def ci(values):
    return T95 * statistics.stdev(values) / math.sqrt(len(values))


def ratio(a, b):
    return a / b if b else math.nan


if bar == "nf":
    NF_ARMS = {"judged": ("judged", ("rr", "medium", "fc")), "arm0": ("judged", ("rr", "medium", "0")),
               "armt": ("judged", ("rr", "medium", "t")), "ref": ("control", None), "pos": ("control", None),
               "rerun": ("rerun", ("rr", "medium", "fc")), "rerunref": ("rerun", None)}
    rows, tries, targets, malformed = {}, {}, {}, []
    for i, line in enumerate(uc.text(os.path.join(folder, "nf_summary.jsonl")).splitlines(), 1):
        if line.strip():
            try:
                row = json.loads(line)
                rows[str(row["row"])] = row  # a row named twice: its re-run (the last line) is judged (F9 below)
                tries.setdefault(str(row["row"]), []).append(row)
            except (ValueError, KeyError, TypeError):
                malformed.append(f"nf_summary.jsonl line {i} is not a JSON row with 'row' (N3)")
    problems = {(view, s): list(pinned) + malformed + ([] if rows else ["no nf_summary.jsonl rows"])
                for view in VIEWS for s in ("judged", "control")}
    rerun_problems = {view: [] for view in VIEWS}
    stats, entries = {}, {view: {} for view in VIEWS}
    for name, row in rows.items():
        parts = name.split("_")
        arm, view, seed_set = parts if len(parts) == 3 else (None, None, None)
        if arm not in NF_ARMS or view not in VIEWS or seed_set not in (RERUN_SETS if NF_ARMS[arm][0] == "rerun" else SETS):
            for key in problems:
                problems[key].append(f"row name {name!r} is not <arm>_<view>_<set> (N3)")
            continue
        side, want = NF_ARMS[arm]
        target = targets[name] = rerun_problems[view] if side == "rerun" else problems[view, side]
        pf = row.get("per_frame") if isinstance(row, dict) else None
        logged, entry, leave = log_check(f"{name}_helper.log", want, NF_FRAMES)
        own = list(logged)
        entries[view][name] = (entry, leave)
        if not isinstance(pf, list) or len(pf) != NF_FRAMES:
            own.insert(0, f"{name}: {len(pf) if isinstance(pf, list) else 'no'} mode frames (want {NF_FRAMES})")
        elif not all(isinstance(f, list) and len(f) == 5 and uc.finite(*f) and f[3] >= 0 and f[4] >= 0 for f in pf):
            own.append(f"{name}: a per-frame value missing, negative or not finite (M5)")
        if entry is not None and row.get("entry") != entry:
            own.append(f"{name}: summary entry {row.get('entry')} is not the helper log's entry frame {entry}")
        if not own:
            big = [max(f[2] for f in pf[a - 1:b]) for a, b in ((61, 90), (91, 120))]
            mean = {k: statistics.fmean(f[1] for f in pf[a - 1:b]) for k, (a, b) in
                    {"61": (61, 70), "111": (111, 120), "9": (9, 9), "120": (120, 120), "31": (31, 60), "91": (91, 120)}.items()}
            if big[0] <= 0 or mean["61"] <= 0:
                own.append(f"{name}: largest {big[0]} or mean {mean['61']:.4g} <= 0 in mode frames 61-90 (R / D undefined)")
        if own:
            add_once(target, own)
            continue
        bad = [f[0] for f in pf if f[3] + f[4]]
        stats[arm, view, seed_set] = s = {
            "bad": bad,
            # 5.5: a non-finite value makes R = +inf (a guard hit is one the guard hid)
            "R": math.inf if any(f[3] + f[4] for f in pf[60:120]) else big[1] / big[0], "D": mean["111"] / mean["61"]}
        print(f"         {name}: R {s['R']:.4f}, D {s['D']:.5f}, mean(120) / mean(9) {ratio(mean['120'], mean['9']):.5f}, "
              f"mean(91-120) / mean(31-60) {ratio(mean['91'], mean['31']):.5f}, non-finite or guard frames {bad[:5]}")
    for name, lines in tries.items():  # F9: one re-run a row, and only for an entry mismatch (5.0, 5.13)
        cell = {m[0] for m in entries[name.split("_")[1]].values() if m[0] is not None} if name in targets else set()
        first = lines[0].get("entry") if isinstance(lines[0], dict) else None
        if name in targets and len(lines) > 1 and (len(lines) > 2 or not uc.finite(first) or first in cell):
            add_once(targets[name], [f"{name}: {len(lines)} lines, first try's entry {first!r} (cell {sorted(cell)}): 5.0's one re-run"
                                     " is for an entry mismatch only (F9)"])
    for view in VIEWS:
        differ = uc.entry_problems(entries[view], f"NF {view}")  # 5.0: one entry frame a cell (one re-run, else UNJUDGED)
        for side in ("judged", "control"):
            add_once(problems[view, side], differ)
        problems[view, "control"] += [f"no {arm}_{view}_{s} row" for arm in ("ref", "pos") for s in SETS if (arm, view, s) not in stats]
        unpaired = [s for s in RERUN_SETS if (("rerun", view, s) in stats) != (("rerunref", view, s) in stats)]
        rerun_problems[view] += [f"re-run set {s} without its pair" for s in unpaired]

    def rules(arm, view, ref="ref", allowed=SETS):
        """NF-a failures, NF-r word, its first passing set, the sets made, the usable sets (S10 (a)), NF-d's out-of-band
        sets and the guard D(A) / D(B) (None without A and B) of `arm` against `ref` in `view`."""
        sets = [s for s in allowed if (arm, view, s) in stats and (ref, view, s) in stats]
        usable = [s for s in sets if not stats[ref, view, s]["bad"]]  # S10 (a): a reference with a bad frame never counts
        first = next((s for s in usable if stats[arm, view, s]["R"] <= stats[ref, view, s]["R"]), None)
        word = "PASS" if first else "INVALID" if len(sets) < len(allowed) or not usable else "FAIL"
        out = {s: round(stats[arm, view, s]["D"] / stats[ref, view, s]["D"], 5) for s in sets}
        out = {s: r for s, r in out.items() if not BAND[0] <= r <= BAND[1]}
        guard = stats[arm, view, "A"]["D"] / stats[arm, view, "B"]["D"] if {"A", "B"} <= set(sets) else None
        return ([f"{s} frames {stats[arm, view, s]['bad'][:3]}" for s in sets if stats[arm, view, s]["bad"]],
                word, first, sets, usable, out, guard)

    power = []
    for view in VIEWS:
        if not problems[view, "control"]:
            a_fail, r_word, _, _, _, out, guard = rules("pos", view)
            one_side = max(sum(r > BAND[1] for r in out.values()), sum(r < BAND[0] for r in out.values()))
            d_power = one_side >= 4 and guard is not None and BAND[0] <= guard <= BAND[1]  # [OURS] S10 (b) + reading 8
            hits = [w for w, hit in (("NF-a", a_fail), ("NF-r", r_word == "FAIL"), (f"NF-d ({one_side} of 6 sets on one side)", d_power)) if hit]
            power += [f"{view}: " + ", ".join(hits)] if hits else []
    power_word = "PASS" if power else "INVALID" if any(problems[view, "control"] for view in VIEWS) else "UNJUDGED"
    v.add(power_word, "B11 power", f"the positive control fails {power}" if power else
          "; ".join(p for view in VIEWS for p in problems[view, "control"]) if power_word == "INVALID" else
          "the positive control fails no NF rule in any view (no power: numbers to ATN, the merge waits)")
    v.info("B11 NF-d rate", f"expected false FAIL of a correct build {RATE_NF_D} (A4); NF-r's 1.6 % a view (5.5 Rates)")

    def rerun_d(view):
        """The NF-d information re-run (ATN 7.4): (word, detail), or None when the job holds none."""
        _, _, _, sets, _, out, _ = rules("rerun", view, "rerunref", RERUN_SETS)
        if not sets and not rerun_problems[view]:
            return None
        if rerun_problems[view] or not sets:
            return "INVALID", "; ".join(rerun_problems[view]) or "no paired re-run set"
        return ("FAIL", f"re-run sets {sets}: out of band {out}") if out else ("PASS", f"re-run sets {sets} in {BAND}")

    for view in VIEWS:
        own = problems[view, "control"] + problems[view, "judged"] + \
            [f"no judged_{view}_{s} row" for s in "AB" if ("judged", view, s) not in stats]
        a_fail, r_word, first, sets, usable, d_fail, guard = rules("judged", view) if not own else ([], "INVALID", None, [], [], {}, None)
        skipped = [s for s in sets if s not in usable]
        skip_note = f"; sets {skipped} not counted: the reference has a non-finite or guard frame (S10 (a))" if skipped else ""
        if guard is not None and not BAND[0] <= guard <= BAND[1]:
            nf_d = ("UNJUDGED", f"guard D(A) / D(B) {guard:.5f} outside {BAND}: noise, numbers to ATN; out of band {d_fail}")
        elif d_fail:
            nf_d = ("FAIL", f"D(judged) / D(reference) out of {BAND}: {d_fail} (expected false FAIL {RATE_NF_D}; to ATN with both numbers)")
            again = rerun_d(view)
            if CHANCE == "a":
                v.info(f"B11 NF-d {view} re-run", f"information re-run (fresh seeds, ATN 7.4 (a)), the word stays: {again[0]} {again[1]}"
                       if again else "no information re-run in the job")
            elif again is None or again[0] == "INVALID":
                nf_d = ("INVALID", f"{nf_d[1]}; the fixed repeat (ATN 7.4 (b)) {'not in the job' if again is None else again[1]}")
            else:
                nf_d = (again[0], f"{nf_d[1]}; the fixed repeat (ATN 7.4 (b)): {again[1]}")
        else:
            nf_d = ("PASS", f"sets {sets} in {BAND}" + (f", guard {guard:.5f}" if guard is not None else ""))
        results = {
            "NF-a": ("FAIL", f"non-finite texels or guard hits: {a_fail}") if a_fail else ("PASS", f"0 in every mode frame of sets {sets}"),
            "NF-r": ("PASS", f"R(judged) <= R(reference) at set {first}{skip_note}") if r_word == "PASS" else
                    ("FAIL", f"R(judged) > R(reference) in every counted set of six{skip_note}") if r_word == "FAIL" else
                    ("INVALID", f"sets {sets}: no set with R(judged) <= R(reference); fewer than six made or none counted{skip_note}"),
            "NF-d": nf_d,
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
    PROFILE, CONTROL, ARM_U, MUTANT = ("u3d", "fc"), ("ctl", "ctl"), ("u3d", "u"), ("mut_tile_rng", "u")
    want_log = {PROFILE: ("rr", "medium", "fc"), CONTROL: None, ARM_U: ("rr", "medium", "u"), MUTANT: ("rr", "medium", "u")}
    scene = pins.get("rr_control_scene", "cornell")
    problems = {c: list(pinned) for c in ("D1", "D3", "control")}
    runs = []
    for i, line in enumerate(uc.text(os.path.join(folder, "rr_runs.jsonl")).splitlines(), 1):
        if not line.strip():
            continue
        try:
            r = json.loads(line)
            ok = (r["build"], r["arm"]) in want_log and r["column"] in ("D1", "D3") and r["mode"] in ("dlaa", "quality") \
                and r["scene"] in SCENES and r["set"] in ("A", "B") and r["seed"] in (0, 1, 2) and isinstance(r["metrics"], dict)
        except (ValueError, KeyError, TypeError):
            ok = False
        if ok:
            runs.append(r)
        else:
            for c in problems:
                problems[c].append(f"rr_runs.jsonl line {i}: malformed or an unknown arm (N3)")
    if not runs:
        for c in problems:
            problems[c].append("no rr_runs.jsonl rows")
    groups, entries = {}, {}
    for r in runs:
        key, where = (r["build"], r["arm"]), "control" if r["arm"] == "u" else r["column"]
        own, *mark = log_check(r.get("log"), want_log[key], r.get("frames"))
        add_once(problems[where], own)
        entries.setdefault((r["column"], r["mode"], r["scene"]), {})[str(r.get("log"))] = tuple(mark)
        g = groups.setdefault((key, r["column"], r["mode"], r["scene"], r["set"]), {})
        if r["seed"] in g:
            problems[where].append(f"{' '.join(key)} {r['column']} {r['mode']} {r['scene']} set {r['set']} seed {r['seed']} twice")
        g[r["seed"]] = r["metrics"]
    for cell, e in entries.items():  # 5.0: the runs of a cell share their entry frame
        differ = uc.entry_problems(e, f"RR {' '.join(cell)}")
        add_once(problems[cell[0]], differ)
        if cell == ("D1", "dlaa", scene):
            add_once(problems["control"], differ)

    def values(key, column, mode, sc, seed_set, metric):
        """(the 3 seeds' values, "ok") or (None, "missing" / "none" (a None value) / "nan" (not a finite number))."""
        g = groups.get((key, column, mode, sc, seed_set), {})
        if not all(k in g and metric in g[k] for k in range(3)):
            return None, "missing"
        x = [g[k][metric] for k in range(3)]
        return (None, "none") if any(y is None for y in x) else (x, "ok") if uc.finite(*x) else (None, "nan")

    def carried_family(family, carried):
        return all(a in carried for a in ACORR) if family == "noise_acorr" else any(FAMILIES[family].match(m) for m in carried)

    rows, none_rows = {}, set()  # rows: (column, mode, scene, metric) -> (delta, floor, intervals apart)
    for column in ("D1", "D3"):  # 5.7: D1 first, then D3; dlaa then quality
        for mode in ("dlaa", "quality"):
            for sc in SCENES:
                carried = {m for k in (PROFILE, CONTROL) for s in "AB" for g in groups.get((k, column, mode, sc, s), {}).values() for m in g}
                problems[column] += [f"{column} {mode} {sc}: no {f} metric (M9; ATN 7.3 option {uc.ATN['rr_families']})"
                                     for f in REQUIRED if not carried_family(f, carried)]
                for metric in ACORR + tuple(sorted(m for m in carried if NOT_WORSE.match(m))):
                    got = [values(k, column, mode, sc, s, metric) for k in (PROFILE, CONTROL) for s in "AB"]
                    states = {state for _, state in got}
                    if "missing" in states or "nan" in states:
                        problems[column].append(f"{column} {mode} {sc} {metric}: " + ("a seed or set missing" if "missing" in states
                                                                                    else "a value not a finite number (M5)"))
                        continue
                    if "none" in states:
                        none_rows.add((column, mode, sc, metric))
                        continue
                    p, pb, c, cb = (x for x, _ in got)
                    delta = statistics.fmean(p) - statistics.fmean(c)
                    rows[column, mode, sc, metric] = (  # floor: the larger A/A of the two arms (5.7, Fable S7)
                        delta, max(abs(statistics.fmean(c) - statistics.fmean(cb)), abs(statistics.fmean(p) - statistics.fmean(pb))),
                        abs(delta) > ci(p) + ci(c))
                info = [f"{m} {statistics.fmean(x):.4g} vs control {statistics.fmean(y):.4g}" for m in ("patchy_pi_f", "patchy_pi6", "lag1_cov")
                        if (x := values(PROFILE, column, mode, sc, "A", m)[0]) and (y := values(CONTROL, column, mode, sc, "A", m)[0])]
                if info:
                    v.info(f"B13 {column} {mode} {sc}", ", ".join(info))
    fired = []
    for metric in ACORR:
        (u, su), (m, sm) = (values(k, "D1", "dlaa", scene, "A", metric) for k in (ARM_U, MUTANT))
        row = rows.get(("D1", "dlaa", scene, metric))
        if "nan" in (su, sm):
            problems["control"].append(f"{scene} {metric}: a value not a finite number (M5)")
        elif "none" in (su, sm) or ("D1", "dlaa", scene, metric) in none_rows:
            continue  # no number: this lag cannot fire (UNJUDGED when none fires)
        elif "missing" in (su, sm) or row is None:
            problems["control"].append(f"{scene} {metric}: arm u, the mutant or the row's floor missing")
        elif statistics.fmean(m) - statistics.fmean(u) > max(row[1], ci(m) + ci(u)):
            fired.append(f"{metric} {statistics.fmean(m):.4g} vs u {statistics.fmean(u):.4g} (floor {row[1]:.3g})")
    control = v.judge("B13 control", problems["control"], [], f"MUTANT_PT_TILE_RNG worse than arm u ({scene}, D1, DLAA): {fired}") \
        if fired or problems["control"] else \
        v.add("UNJUDGED", "B13 control", f"MUTANT_PT_TILE_RNG not worse than arm u beyond the floor ({scene}): numbers to ATN")
    for column in ("D1", "D3"):
        mine = {k: r for k, r in rows.items() if k[0] == column}
        wins = [f"{' '.join(k[1:])} {r[0]:+.4g} (floor {r[1]:.3g})" for k, r in mine.items() if k[3] in ACORR and r[0] < -r[1] and r[2]]
        for name in ("autocorrelation", "not worse"):
            failures = [f"{' '.join(k[1:])} {r[0]:+.4g} > floor {r[1]:.3g}" for k, r in mine.items()
                        if (k[3] in ACORR) == (name == "autocorrelation") and r[0] > r[1]]
            silent = [f"{' '.join(k[1:])}: a None value (the row has no number, M9)" for k in sorted(none_rows)
                      if k[0] == column and (k[3] in ACORR) == (name == "autocorrelation")]
            no_win = name == "autocorrelation" and column == "D1" and not wins  # rules 1 and 4: a win, in the D1 column
            if no_win and not failures and silent:  # the win may sit in a row without a number: not a FAIL
                silent.append("no 2-16 px autocorrelation win among the rows with numbers")
            elif no_win:
                failures.append("no 2-16 px autocorrelation win beyond the floor with intervals apart")
            label = f"B13 {column} {name}"
            if problems[column]:
                v.add("INVALID", label, "; ".join(problems[column]))
            elif failures:
                v.add("FAIL", label, "; ".join(failures) + " (to ATN)")
            elif silent:
                v.add("UNJUDGED", label, "; ".join(silent))
            else:
                v.add("PASS" if control == "PASS" else control, label, (f"wins {wins}; " if wins and name == "autocorrelation" else "") +
                      f"none higher beyond the floor ({len(mine)} rows)" + ("" if control == "PASS" else f" (control {control})"))

else:
    CELLS = tuple(BUDGET) + OFF
    times, logs = {}, {}
    problems = {c: list(pinned) for c in CELLS + ("registers",)}
    rerun_problems = {c: [] for c in OFF}
    lines = [line for line in uc.text(os.path.join(folder, "ns_rows.tsv")).splitlines() if line.strip() and not line.startswith("#")]
    if not lines:
        for c in CELLS:
            problems[c].append("no ns_rows.tsv rows")
    capture = set(re.findall(r"\bpin ns_capture (\d+) (\d+)\s*$", uc.text(os.path.join(folder, "job.log")), re.M))
    first, count = map(int, next(iter(capture))) if len(capture) == 1 else (None, None)
    if first is None:
        for c in CELLS:
            problems[c].append(f"job.log holds {len(capture)} distinct 'pin ns_capture <first> <count>' lines (want one: 5.13, F1)")

    def home(cell):
        """The problem list a cell's rows report to (a *_rerun cell: its off route's re-run list)."""
        return rerun_problems[cell[:-6]] if cell.endswith("_rerun") else problems[cell]

    for i, line in enumerate(lines, 1):
        cells = line.split("\t")
        if len(cells) != 8 or cells[0] not in CELLS + tuple(f"{c}_rerun" for c in OFF) or cells[1] not in BUILDS:
            for c in CELLS:
                problems[c].append(f"ns_rows.tsv row {i}: {len(cells)} cells, cell or build unknown (N3)")
            continue
        cell, build, arm, row, run, pass_name, ms, log = cells
        try:
            ms = float(ms)
        except ValueError:
            pass
        if not uc.finite(ms):
            home(cell).append(f"{cell} {build} {arm} {row} run {run} {pass_name}: ms {cells[6]!r} not a finite number (M5)")
            continue
        slot = times.setdefault((cell, build, arm, row), {}).setdefault(pass_name, {})
        if run in slot:
            home(cell).append(f"{cell} {build} {arm} {row} run {run} {pass_name} traced twice")
        slot[run] = ms
        logs[cell, build, arm, row, run] = log
    entries = {}
    for (cell, build, arm, row, run), log in logs.items():  # 5.13's entry proof: entry <= first - 60, mode through first + count
        enters = [k["frame"] for k in uc.mode_lines(uc.text(os.path.join(folder, log)) if log else "") if k["word"] == "enters"]
        frames = first + count + 1 - enters[0] if first is not None and len(enters) == 1 else None
        own, *mark = log_check(log, ("rr", row, arm) if build == "u3d" and cell in BUDGET else None, frames)
        late = [f"{log}: entry {enters[0]} after the capture's first frame {first} - 60 (5.13)"] if frames is not None and enters[0] > first - 60 else []
        add_once(home(cell), own + late)
        entries.setdefault(cell, {})[log] = tuple(mark)
    for cell, e in entries.items():  # 5.0: the runs of a cell share their entry frame
        add_once(home(cell), uc.entry_problems(e, f"NS {cell}"))
    for group, passes in times.items():
        if min(len(r) for r in passes.values()) < 3:
            home(group[0]).append(f"{' '.join(group)}: fewer than 3 traces")
    med = {g: {p: statistics.median(r.values()) for p, r in passes.items()} for g, passes in times.items()}
    for cell, budget in BUDGET.items():
        base, profile = med.get((cell, "ctl", "-", "-"), {}), med.get((cell, "u3d", "fc", "medium"), {})
        if "all" not in base or "all" not in profile:
            problems[cell].append(f"{cell}: no 'all' for ctl or (u3d, fc, medium)")
        extra = profile.get("all", math.nan) - base.get("all", math.nan)
        v.judge(f"B14 on {cell}", problems[cell], [f"extra {extra:+.3f} ms > {budget} ms (to ATN; E +1 to +4 ms at 4K DLAA)"]
                if extra > budget else [], f"extra {extra:+.3f} ms <= {budget} ms")
        for (c, build, arm, row), passes in med.items():
            if c == cell and build == "u3d":
                v.info(f"B14 {cell} {arm} {row}", ", ".join(f"{p} {ms - base.get(p, 0):+.3f}" + ("" if p in base else " (new)") for p, ms in sorted(passes.items())))

    def off_rule(cell):
        """(parent traces, u3d medians, failures, faster prints) of one off-route cell (ns_u3_table.py's form)."""
        base, mine = times.get((cell, "parent", "-", "-"), {}), med.get((cell, "u3d", "-", "-"), {})
        failures, faster = [f"pass {p} only in {'u3d' if p in mine else 'parent'}" for p in sorted(set(base) ^ set(mine))], []
        for p in sorted(set(base) & set(mine)):
            spread, delta = max(base[p].values()) - min(base[p].values()), mine[p] - statistics.median(base[p].values())
            if delta > spread:
                failures.append(f"{p} {delta:+.3f} ms > spread {spread:.3f}")
            elif -delta > spread:  # reading 7 (ATN 7.5): one-sided unless ATN asks for two
                (failures if uc.ATN["ns_off_two_sided"] else faster).append(f"{p} faster {delta:+.3f} ms beyond the spread {spread:.3f}")
        return base, mine, failures, faster

    for cell in OFF:
        base, mine, failures, faster = off_rule(cell)
        if not base or not mine:
            problems[cell].append(f"{cell}: no parent or u3d traces")
        for f in faster:
            v.info(f"B14 off {cell}", f)
        if failures and not problems[cell]:
            rbase, rmine, rfail, _ = off_rule(f"{cell}_rerun")
            made = bool(rbase and rmine) and not rerun_problems[cell]
            again = ("; ".join(rfail) or "every pass inside the spread") if made else \
                "; ".join(rerun_problems[cell]) or ("no re-run traces in the job" if not (rbase or rmine) else "re-run traces of one build only")
            if CHANCE == "a":  # S11 + ATN 7.4 (a): the word stays FAIL, the 3 more traces an arm are information
                v.info(f"B14 off {cell} re-run", f"information re-run (3 more traces an arm), the word stays: {again}")
            elif not made:
                problems[cell].append(f"the fixed repeat (ATN 7.4 (b)): {again}")
            elif not rfail:
                v.info(f"B14 off {cell} re-run", f"the fixed repeat (ATN 7.4 (b)) reads inside: {again}")
                failures = []
        v.judge(f"B14 off {cell}", problems[cell], failures + [f"expected false alarm {RATE_NS_OFF} (3 against 3 traces, equal arms); to ATN"]
                if failures else [], f"every pass inside the parent's A/A band ({len(mine)} passes)")
    kernels = pins.get("module_kernels", [])
    kernels = kernels if isinstance(kernels, list) else []
    if len(kernels) < MIN_KERNELS or sum(str(k).endswith("_omm") for k in kernels) < MIN_OMM:
        problems["registers"].append(f"pins name {len(kernels)} module kernels, {sum(str(k).endswith('_omm') for k in kernels)} _omm"
                                     f" (want >= {MIN_KERNELS}, >= {MIN_OMM} _omm: 6 kernels + 3 _omm twins + the selection kernel, 3.2; M3)")
    regs = {}
    for i, line in enumerate((x for x in uc.text(os.path.join(folder, "ns_regs.tsv")).splitlines() if x.strip()), 1):
        try:
            k, r, s = line.split("\t")
            regs[k] = (int(r), int(s))
        except ValueError:
            problems["registers"].append(f"ns_regs.tsv row {i} is not kernel / registers / spill (N3)")
    problems["registers"] += ([] if regs else ["ns_regs.tsv empty or missing (M3)"]) + [f"no register row for {k}" for k in kernels if k not in regs]
    v.judge("B14 registers", problems["registers"], [f"{k} spills {s} B" for k, (_, s) in sorted(regs.items()) if s],
            "no spill; registers " + ", ".join(f"{k} {r}" for k, (r, _) in sorted(regs.items())) + " (to ATN before merge)")
v.finish()
