"""Self-test of u3d_judge_nfrrns.py (B11 NF, B13 RR, B14 NS): a planted good job a bar (every line PASS) and one planted
edit a case, the judge run as a subprocess, every verdict line and the exit code compared (r1867 cache self-test form).
Key-blind cases: a positive control equal to the reference (no power), a tiled-coin mutant equal to arm u, judged runs
whose helper never ran the module, the module on the NRD route, a floor from the smaller A/A. Fix-round cases (Fable /
Opus checks of 12-16): hab's real mode line (M2), the one run rule (S1 + A1), non-finite numbers (M5), missing metric
families and None metrics (M9), empty lists (M3), the reference with a guard frame (S10 (a)), the [OURS] NF-d power rule
(S10 (b)), the information re-runs (ATN 7.4 (a)), the judge pins (S5). The fix check's follow-ups
(opus_u3d_judge_fix_check_1216.md section 4): the ATN switch-off paths (nf_chance_b_*, ns_off_faster_default /
ns_two_sided_faster, ns_chance_b_*, rr_families_b_*: a judge copy with one u3d_common.ATN line replaced,
u3d_selftest_copy.py), F1 (rr_mid_leave, rr_leave_differs, rr_no_frames, ns_leaves_*, ns_entry_late, ns_no_capture_pin,
nf_leave_differs), F7 (nf_no_job_pin), F9 (nf_rerun_same_entry, nf_row_three_times); MUTANTS: one judge edit a fix, each
must turn >= 1 of its cases WRONG (killed).

Usage: python -I -B u3d_nfrrns_selftest.py <empty temp folder>
Exit 0 when every case gives its expected verdicts, exit code and printed lines and every mutant is killed.
"""
import copy
import hashlib
import json
import os
import subprocess
import sys

sys.dont_write_bytecode = True
TEMP = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))
JUDGE = os.path.join(HERE, "u3d_judge_nfrrns.py")
sys.path.insert(0, HERE)
import u3d_selftest_copy as sc  # noqa: E402
SHA = {"u3d": "11111111", "ctl": "22222222", "mut_tile_rng": "55555555", "parent": "66666666"}
KERNELS = ["rt_pt_initial", "rt_pt_initial_omm", "rt_pt_temporal", "rt_pt_temporal_omm", "rt_pt_spatial", "rt_pt_spatial_omm",
           "rt_pt_dup_count", "rt_pt_dup_smooth", "rt_pt_final", "rt_pt_select"]
PINS = {"builds": SHA, "harness": "33333333", "dlssd": "44444444", "rr_control_scene": "cornell", "module_kernels": KERNELS}
LABELS = {"nf": [f"B11 {r} {w}" for r in ("NF-a", "NF-r", "NF-d") for w in ("still", "pan")] + ["B11 power"],
          "rr": ["B13 control"] + [f"B13 {c} {n}" for c in ("D1", "D3") for n in ("autocorrelation", "not worse")],
          "ns": ["B14 on perf", "B14 on dlaa", "B14 off nrd", "B14 off none", "B14 registers"]}
SCENES = ("cornell", "cornell_grey", "thin", "lights500", "fog", "open_plane", "glossy")


def sha8(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()[:8].upper()


def pins_file(name, pins):
    path = os.path.join(TEMP, name)
    open(path, "w").write(json.dumps(pins))
    return path, sha8(path)


PINS_PATH, PINS_SHA = pins_file("pins.json", PINS)
PINS9_PATH, PINS9_SHA = pins_file("pins9.json", {**PINS, "module_kernels": KERNELS[:-1]})
FILE_PINS = (f"pin judge u3d_judge_nfrrns.py {sha8(JUDGE)}\n"
             f"pin judge u3d_common.py {sha8(os.path.join(HERE, 'u3d_common.py'))}\npin job nfrrns_job.ps1 C0FFEE01\n")  # F7
END = object()  # leave=END: the replay's end, 130 frames after the entry (NF / RR rows); None: no leaves line (NS traces)


def leaves(frame, leave):
    return "" if leave is None else f"[TW ray tracing] Unified mode GI leaves at frame {frame + 130 if leave is END else leave}: no primary.\n"


def module(row="medium", arm="fc", frame=2, extra="", inside="", leave=END):
    """hab's mode lines (rt_d3d12.hpp:6919-6920 at 639058461) with the U3d build's module tokens; `inside` sits between the
    entry and the leaves line."""
    return ("[TW ray tracing] Unified mode GI waits at frame 0: no primary.\n"
            f"[TW ray tracing] Unified mode GI enters at frame {frame}: rt_pt_initial rt_pt_temporal rt_pt_spatial rt_pt_final"
            f" +pt_module set=rr row={row} arm={arm}{extra}.\n{inside}" + leaves(frame, leave))


def twin(frame=2, leave=END):
    return ("[TW ray tracing] Unified mode GI waits at frame 0: no primary.\n"
            f"[TW ray tracing] Unified mode GI enters at frame {frame}: rt_path_one_unified rt_reuse_boil_unified rt_reuse_unified.\n"
            + leaves(frame, leave))


# hab's real block, copied from a helper log (nspt_pt_1212_1427_m17_a1_helper.log lines 22, 32-33)
HAB_REAL = ("[TW ray tracing] Unified mode GI waits at frame 0: no primary.\n"
            "[TW ray tracing] Unified mode events at frame 186: mode.\n"
            "[TW ray tracing] Unified mode GI enters at frame 186: rt_path_one_unified rt_reuse_boil_unified rt_reuse_unified.\n")


def job(case, files, pin_edit=None, pins_sha=PINS_SHA, extra_log=""):
    folder = os.path.join(TEMP, case)
    os.makedirs(folder)
    log = FILE_PINS + f"pin pins {pins_sha}\n" + "".join(f"pin {b} helper {s} harness 33333333 dlssd 44444444\n" for b, s in SHA.items()) + extra_log
    open(os.path.join(folder, "job.log"), "w").write(log.replace(*pin_edit) if pin_edit else log)
    for name, body in files.items():
        open(os.path.join(folder, name), "w").write(body)
    return folder


# ---- nf: rows "<arm>_<view>_<set>" ----------------------------------------------------------------------------------
def frames(big_late=10.0, drift=1.0, bad=None, count=120):
    """120 mode frames: mean 1.0 (x drift from mode frame 111), largest 10 to frame 90 then big_late; bad = (frame, kind)
    plants one non-finite texel (kind 3) or guard hit (kind 4)."""
    out = [[k + 1, 1.0 * (drift if k + 1 >= 111 else 1.0), 10.0 if k + 1 <= 90 else big_late, 0, 0] for k in range(count)]
    if bad:
        out[bad[0] - 1][bad[1]] = 1
    return out


def nf_rows():
    rows = {}
    for view in ("still", "pan"):
        for s in "ABCDEF":
            rows[f"ref_{view}_{s}"] = frames()
            rows[f"pos_{view}_{s}"] = frames(12.0 if view == "still" else 10.0)  # power from the still view's NF-r
        rows[f"judged_{view}_A"], rows[f"judged_{view}_B"] = frames(10.5), frames(9.9)  # the trim stops at B
        rows[f"arm0_{view}_A"], rows[f"armt_{view}_A"] = frames(10.2), frames(10.1)
    return rows


def nf_job(case, edit=lambda rows: None, logs=None, extra="", pin_edit=None, entries=None, summary_entries=None):
    rows = nf_rows()
    edit(rows)
    want = {"judged": "fc", "arm0": "0", "armt": "t", "rerun": "fc"}
    entries, summary_entries = entries or {}, summary_entries or {}
    files = {f"{name}_helper.log": (logs or {}).get(name, module(arm=want[name.split("_")[0]], frame=entries.get(name, 2))
                                                    if name.split("_")[0] in want else twin(entries.get(name, 2))) for name in rows}
    files["nf_summary.jsonl"] = extra + "".join(json.dumps({"row": n, "entry": summary_entries.get(n, entries.get(n, 2)),
                                                            "frames": len(f) + 1, "per_frame": f}) + "\n" for n, f in rows.items())
    return job(case, files, pin_edit)


def drop(*names):
    return lambda rows: [rows.pop(n) for n in names]


# ---- rr: rr_runs.jsonl ----------------------------------------------------------------------------------------------
BASE = {"noise_acorr_2": 0.15, "noise_acorr_4": 0.04, "noise_acorr_8": 0.02, "noise_acorr_16": 0.02,
        "flicker_0": 0.12, "flicker_1": 0.15, "flicker_2": 0.06, "relmse": 0.05, "flip": 0.08, "swim": 0.02,
        "patchy_pi_f": 1.4, "lag1_cov": 0.01}
C5_ONLY = {k: x for k, x in BASE.items() if k.startswith(("noise_acorr", "flicker"))}  # c5's metrics.json families today


def rr_job(case, plants=(), skip=(), logs=None, pin_edit=None, base=BASE, post=None):
    """plants: (build, arm, column, mode, scene, set, metric, add, seed spread); skip: run keys left out; post(run)."""
    runs = []
    cells = [(b, a, c, m, sc) for b, a in (("u3d", "fc"), ("ctl", "ctl")) for c in ("D1", "D3") for m in ("dlaa", "quality") for sc in SCENES]
    cells += [("u3d", "u", "D1", "dlaa", "cornell"), ("mut_tile_rng", "u", "D1", "dlaa", "cornell")]
    for build, arm, column, mode, sc in cells:
        for s in ("AB" if arm != "u" else "A"):
            for seed in range(3):
                key = (build, arm, column, mode, sc, s, seed)
                if key in skip:
                    continue
                metrics = {k: x + (seed - 1) * 0.001 + (0.0005 if s == "B" else 0) for k, x in base.items()}
                for pb, pa, pc, pm, psc, ps, metric, add, spread in plants:
                    if (pb, pa, pc, pm, psc) == (build, arm, column, mode, sc) and ps in (s, "*"):
                        metrics[metric] += add + (seed - 1) * spread
                run = {"build": build, "arm": arm, "column": column, "mode": mode, "scene": sc, "set": s, "seed": seed,
                       "frames": 120, "log": f"{build}_{arm}.log", "metrics": metrics}
                if post:
                    post(run)
                runs.append(run)
    files = {"rr_runs.jsonl": "".join(json.dumps(r) + "\n" for r in runs),
             "u3d_fc.log": module(arm="fc"), "ctl_ctl.log": twin(),
             "u3d_u.log": module(arm="u"), "mut_tile_rng_u.log": module(arm="u")}
    files.update(logs or {})
    return job(case, files, pin_edit)


def at(where, metric, value):
    """post: set `metric` to `value` in the run at (build, arm, column, mode, scene, set, seed)."""
    return lambda r: r["metrics"].__setitem__(metric, value) if tuple(r[k] for k in ("build", "arm", "column", "mode", "scene", "set", "seed")) == where else None


WIN = ("u3d", "fc", "D1", "dlaa", "cornell", "*", "noise_acorr_2", -0.02, 0.0)  # the profile's one decorrelation win
TILE = ("mut_tile_rng", "u", "D1", "dlaa", "cornell", "A", "noise_acorr_2", 0.02, 0.0)  # the tiled coin, seen
GOOD_RR = (WIN, TILE, ("u3d", "u", "D1", "dlaa", "cornell", "A", "noise_acorr_2", -0.02, 0.0))


# ---- ns: ns_rows.tsv + ns_regs.tsv ----------------------------------------------------------------------------------
CAPTURE = "pin ns_capture 601 4\n"  # 5.13: the traced helper frames 601-604 (F1)


def ns_job(case, edit=None, regs_edit=None, logs=None, pin_edit=None, frame=2, parent_log=None, pins_sha=PINS_SHA, capture=CAPTURE):
    rows = {}  # (cell, build, arm, row, run) -> {pass: ms}
    for cell, extra in (("perf", 0.10), ("dlaa", 0.40)):
        for run in range(3):
            rows[cell, "ctl", "-", "-", run] = {"all": 10.0 + 0.01 * run, "rt_path_one_unified": 1.0 + 0.01 * run}
            rows[cell, "u3d", "fc", "medium", run] = {"all": 10.0 + extra + 0.01 * run, "rt_pt_initial": 0.5, "rt_pt_spatial": 0.3}
            rows[cell, "u3d", "fc", "lean", run] = {"all": 10.0 + extra / 2 + 0.01 * run, "rt_pt_initial": 0.5}
            rows[cell, "u3d", "s", "medium", run] = {"all": 10.0 + extra + 0.01 * run, "rt_pt_initial": 0.5, "rt_pt_spatial": 0.3}
    for cell in ("nrd", "none"):
        for run in range(3):
            for build in ("parent", "u3d"):
                rows[cell, build, "-", "-", run] = {"all": 8.0 + 0.02 * run, "rt_path_one_unified": 1.0 + 0.01 * run, "nrd": 0.4}
    (edit or (lambda r: None))(rows)
    logs = logs or {}
    lines = [f"{c}\t{b}\t{a}\t{r}\t{run}\t{p}\t{ms}\t{logs.get((c, b, a, r), f'ns_{c}_{b}_{a}_{r}.log')}\n"
             for (c, b, a, r, run), passes in rows.items() for p, ms in passes.items()]
    files = {"ns_rows.tsv": "".join(lines),
             "ns_regs.tsv": "".join(f"{k}\t{64 + i}\t0\n" for i, k in enumerate(KERNELS))}
    if regs_edit:
        files["ns_regs.tsv"] = regs_edit(files["ns_regs.tsv"])
    for c, b, a, r, _ in rows:
        files.setdefault(f"ns_{c}_{b}_{a}_{r}.log", module(row=r, arm=a, frame=frame, leave=None) if b == "u3d" and c in ("perf", "dlaa") else
                         parent_log if b == "parent" and parent_log else twin(frame, leave=None))
    files.update({k: v for k, v in logs.items() if isinstance(k, str)})
    return job(case, files, pin_edit, pins_sha, capture)


def slower_rerun(r):
    """ns_off_slower's pass, then 3 more traces an arm on the NRD route (nrd_rerun), slower again."""
    for k in [k for k in r if k[:2] == ("nrd", "u3d")]:
        r[k]["rt_path_one_unified"] += 0.05
    for run in range(3):
        for build in ("parent", "u3d"):
            r["nrd_rerun", build, "-", "-", run] = {"all": 8.0 + 0.02 * run, "rt_path_one_unified": 1.0 + 0.01 * run + (0.05 if build == "u3d" else 0), "nrd": 0.4}


def rerun_inside(r):
    """ns_off_slower's pass, then 3 more traces an arm on the NRD route (nrd_rerun) inside the parent's spread."""
    slower_rerun(r)
    for run in range(3):
        r["nrd_rerun", "u3d", "-", "-", run]["rt_path_one_unified"] -= 0.05


def nrd_logs(leave):
    """Every NRD-route trace (parent and u3d) logs one file that leaves at `leave`."""
    return {("nrd", "parent", "-", "-"): "nrd_leave.log", ("nrd", "u3d", "-", "-"): "nrd_leave.log", "nrd_leave.log": twin(leave=leave)}


def every(bar, verdict="INVALID", labels=None):
    return {label: verdict for label in labels or LABELS[bar]}


def nf_set(view, s, **kw):
    return lambda rows: rows.__setitem__(f"judged_{view}_{s}", frames(**kw))


def pos_like_ref(rows):
    for k in [k for k in rows if k.startswith("pos_")]:
        rows[k] = copy.deepcopy(rows["ref" + k[3:]])


def pos_drift(view, sets):
    return lambda rows: [pos_like_ref(rows)] + [rows.__setitem__(f"pos_{view}_{s}", frames(drift=1.02)) for s in sets]


UNJ = lambda bar: every(bar, "UNJUDGED")  # noqa: E731
NF3 = lambda view, word="INVALID": {f"B11 {r} {view}": word for r in ("NF-a", "NF-r", "NF-d")}  # noqa: E731
TWIN_LATER = "[TW ray tracing] Unified mode GI kernels at frame 50: rt_path_one_unified rt_reuse_unified +gi_twin=rt_path_one_unified.\n"
CHANCE_B = [sc.atn("chance", '"a"', '"b"')]
DRIFT = lambda rows: [nf_set("still", "A", big_late=10.5, drift=1.02)(rows), nf_set("still", "B", big_late=9.9, drift=1.02)(rows)]  # noqa: E731
RERUN_GH = lambda drift=1.0: lambda rows: [rows.__setitem__(f"{a}_still_{s}", frames(drift=drift if a == "rerun" else 1.0))  # noqa: E731
                                           for a in ("rerun", "rerunref") for s in "GH"]
FIRST_TRY = lambda entry: json.dumps({"row": "judged_still_A", "entry": entry, "per_frame": frames(count=90)}) + "\n"  # noqa: E731
FASTER = lambda r: [r[k].__setitem__("rt_path_one_unified", r[k]["rt_path_one_unified"] - 0.05) for k in r if k[:2] == ("nrd", "u3d")]  # noqa: E731
SLOWER = lambda r: [r[k].__setitem__("rt_path_one_unified", r[k]["rt_path_one_unified"] + 0.05) for k in r if k[:2] == ("nrd", "u3d")]  # noqa: E731
RR4 = {f"B13 {c} {n}": "INVALID" for c in ("D1", "D3") for n in ("autocorrelation", "not worse")}
# case: (bar, folder, {label: verdict} for the lines that differ from PASS, exit code[, {"pins": path, "stdout": [text]}])
CASES = {
    "nf_good": ("nf", nf_job("nf_good"), {}, 0),
    "nf_nan_frame": ("nf", nf_job("nf_nan_frame", nf_set("still", "A", big_late=10.5, bad=(50, 3))), {"B11 NF-a still": "FAIL"}, 1),
    "nf_guard_hit_inf": ("nf", nf_job("nf_guard_hit_inf", nf_set("pan", "B", big_late=9.9, bad=(100, 4))),
                         {"B11 NF-a pan": "FAIL", "B11 NF-r pan": "INVALID"}, 1),
    "nf_r_all_six": ("nf", nf_job("nf_r_all_six", lambda rows: [rows.__setitem__(f"judged_still_{s}", frames(10.5)) for s in "ABCDEF"]),
                     {"B11 NF-r still": "FAIL"}, 1),
    "nf_trim_stop_c": ("nf", nf_job("nf_trim_stop_c", lambda rows: [rows.__setitem__("judged_still_B", frames(10.5)),
                                                                    rows.__setitem__("judged_still_C", frames(9.0))]), {}, 0),
    "nf_trim_short": ("nf", nf_job("nf_trim_short", nf_set("still", "B", big_late=10.5)), {"B11 NF-r still": "INVALID"}, 2),
    "nf_no_power": ("nf", nf_job("nf_no_power", pos_like_ref), UNJ("nf"), 3),
    "nf_power_noise_only": ("nf", nf_job("nf_power_noise_only", lambda rows: [pos_like_ref(rows),
                                         rows.__setitem__("pos_still_A", frames(drift=1.02))]), UNJ("nf"), 3),
    "nf_power_by_nf_d": ("nf", nf_job("nf_power_by_nf_d", pos_drift("pan", "ABCDEF")), {}, 0),
    "nf_d_real_drift": ("nf", nf_job("nf_d_real_drift", lambda rows: [nf_set("still", "A", big_late=10.5, drift=1.02)(rows),
                                     nf_set("still", "B", big_late=9.9, drift=1.02)(rows)]), {"B11 NF-d still": "FAIL"}, 1,
                        {"stdout": ["INFO     B11 NF-d still re-run: no information re-run in the job"]}),
    "nf_d_noise_guard": ("nf", nf_job("nf_d_noise_guard", nf_set("still", "A", big_late=10.5, drift=1.02)),
                         {"B11 NF-d still": "UNJUDGED"}, 3),
    "nf_short_row": ("nf", nf_job("nf_short_row", nf_set("pan", "A", big_late=10.5, count=100)), NF3("pan"), 2),
    "nf_module_absent": ("nf", nf_job("nf_module_absent", logs={f"judged_{w}_{s}": twin() for w in ("still", "pan") for s in "AB"}),
                         every("nf", labels=LABELS["nf"][:6]), 2),
    "nf_ref_ran_module": ("nf", nf_job("nf_ref_ran_module", logs={"ref_pan_C": module(arm="fc")}), NF3("pan"), 2),
    # F9: the first try (entry 3, its cell's 2: the one re-run for an entry mismatch) stays in the file; the last line is judged
    "nf_rerun_last_line": ("nf", nf_job("nf_rerun_last_line", extra=FIRST_TRY(3)), {}, 0),
    "nf_wrong_pin": ("nf", nf_job("nf_wrong_pin", pin_edit=("helper 22222222", "helper 2222222F")), every("nf"), 2),
    "nf_no_summary": ("nf", job("nf_no_summary", {}), every("nf"), 2),
    # fix round
    "nf_no_judge_pin": ("nf", nf_job("nf_no_judge_pin", pin_edit=(f"pin judge u3d_judge_nfrrns.py {sha8(JUDGE)}\n", "")), every("nf"), 2),
    "nf_judged_later_twin": ("nf", nf_job("nf_judged_later_twin", logs={"judged_still_A": module(inside=TWIN_LATER)}), NF3("still"), 2),
    "nf_judged_rr_off": ("nf", nf_job("nf_judged_rr_off", logs={"judged_pan_B": module(inside="[TW ray tracing] RR profile off: pt_reservoirs\n")}),
                         NF3("pan"), 2),
    "nf_leaves_inside": ("nf", nf_job("nf_leaves_inside", logs={"judged_still_B": twin(leave=None).replace("rt_path_one_unified rt_reuse_boil_unified rt_reuse_unified",
                                                                "rt_pt_initial +pt_module set=rr row=medium arm=fc")
                                                                + "[TW ray tracing] Unified mode GI leaves at frame 60: no primary.\n"}),
                         every("nf"), 2),  # changed by design (F1): the still cell's first leaves frames differ, so its control side too
    "nf_reentry": ("nf", nf_job("nf_reentry", logs={"judged_pan_A": module() + module(frame=140)}), NF3("pan"), 2),
    "nf_entry_differs": ("nf", nf_job("nf_entry_differs", entries={"judged_pan_A": 3}), NF3("pan"), 2),
    "nf_summary_entry_mismatch": ("nf", nf_job("nf_summary_entry_mismatch", summary_entries={"judged_pan_A": 5}), NF3("pan"), 2),
    "nf_module_extra_token": ("nf", nf_job("nf_module_extra_token", logs={"judged_still_A": module(extra=" +paired")}), {}, 0),
    "nf_module_line_no_arm": ("nf", nf_job("nf_module_line_no_arm", logs={"judged_still_A": module().replace(" arm=fc", "")}), NF3("still"), 2),
    "nf_ref_guard_b_trim_on": ("nf", nf_job("nf_ref_guard_b_trim_on", lambda rows: [rows.__setitem__("ref_still_B", frames(bad=(100, 4))),
                                            rows.__setitem__("judged_still_C", frames(9.0))]), {}, 0),
    "nf_ref_guard_b_no_c": ("nf", nf_job("nf_ref_guard_b_no_c", lambda rows: rows.__setitem__("ref_still_B", frames(bad=(100, 4)))),
                            {"B11 NF-r still": "INVALID"}, 2),
    "nf_nan_mean": ("nf", nf_job("nf_nan_mean", lambda rows: rows["judged_pan_B"][70].__setitem__(1, float("nan"))), NF3("pan"), 2),
    "nf_power_3_sets": ("nf", nf_job("nf_power_3_sets", pos_drift("pan", "ABC")), UNJ("nf"), 3),
    "nf_power_4_sets": ("nf", nf_job("nf_power_4_sets", pos_drift("pan", "ABCD")), {}, 0),
    "nf_d_drift_rerun_info": ("nf", nf_job("nf_d_drift_rerun_info", lambda rows: [
        nf_set("still", "A", big_late=10.5, drift=1.02)(rows), nf_set("still", "B", big_late=9.9, drift=1.02)(rows),
        rows.__setitem__("rerun_still_G", frames()), rows.__setitem__("rerunref_still_G", frames())]), {"B11 NF-d still": "FAIL"}, 1,
        {"stdout": ["INFO     B11 NF-d still re-run: information re-run (fresh seeds, ATN 7.4 (a)), the word stays: PASS"]}),
    "nf_bad_row_name": ("nf", nf_job("nf_bad_row_name", lambda rows: rows.__setitem__("judged_still", frames())), every("nf"), 2),
    "rr_good": ("rr", rr_job("rr_good", GOOD_RR), {}, 0),
    "rr_tile_blind": ("rr", rr_job("rr_tile_blind", GOOD_RR[:1] + GOOD_RR[2:] + (("mut_tile_rng", "u", "D1", "dlaa", "cornell", "A", "noise_acorr_2", -0.02, 0.0),)),
                      UNJ("rr"), 3),
    "rr_no_win": ("rr", rr_job("rr_no_win", GOOD_RR[1:]), {"B13 D1 autocorrelation": "FAIL"}, 1),
    "rr_win_only_d3": ("rr", rr_job("rr_win_only_d3", (("u3d", "fc", "D3", "dlaa", "cornell", "*", "noise_acorr_2", -0.02, 0.0),) + GOOD_RR[1:]),
                       {"B13 D1 autocorrelation": "FAIL"}, 1),
    "rr_overlap_no_win": ("rr", rr_job("rr_overlap_no_win", (("u3d", "fc", "D1", "dlaa", "cornell", "*", "noise_acorr_2", -0.004, 0.003),) + GOOD_RR[1:]),
                          {"B13 D1 autocorrelation": "FAIL"}, 1),
    "rr_d3_flicker_worse": ("rr", rr_job("rr_d3_flicker_worse", GOOD_RR + (("u3d", "fc", "D3", "quality", "fog", "*", "flicker_1", 0.01, 0.0),)),
                            {"B13 D3 not worse": "FAIL"}, 1),
    "rr_d1_acorr_higher": ("rr", rr_job("rr_d1_acorr_higher", GOOD_RR + (("u3d", "fc", "D1", "quality", "thin", "*", "noise_acorr_8", 0.01, 0.0),)),
                           {"B13 D1 autocorrelation": "FAIL"}, 1),
    # the larger A/A: the profile's own A/A (0.006) is the floor, so +0.003 is not worse; the control's (0.0005) would FAIL it
    "rr_larger_floor_keeps": ("rr", rr_job("rr_larger_floor_keeps", GOOD_RR + (("u3d", "fc", "D1", "quality", "thin", "A", "flicker_0", 0.003, 0.0),
                                                                              ("u3d", "fc", "D1", "quality", "thin", "B", "flicker_0", 0.009, 0.0))), {}, 0),
    # ... and the same rule takes the win: the profile's A/A 0.03 on the win row is above the -0.02 delta
    "rr_larger_floor_no_win": ("rr", rr_job("rr_larger_floor_no_win", GOOD_RR + (("u3d", "fc", "D1", "dlaa", "cornell", "B", "noise_acorr_2", 0.03, 0.0),)),
                               {"B13 D1 autocorrelation": "FAIL"}, 1),
    "rr_missing_seed": ("rr", rr_job("rr_missing_seed", GOOD_RR, skip={("ctl", "ctl", "D3", "dlaa", "glossy", "B", 2)}),
                        {"B13 D3 autocorrelation": "INVALID", "B13 D3 not worse": "INVALID"}, 2),
    "rr_profile_no_module": ("rr", rr_job("rr_profile_no_module", GOOD_RR, logs={"u3d_fc.log": twin()}),
                             {f"B13 {c} {n}": "INVALID" for c in ("D1", "D3") for n in ("autocorrelation", "not worse")}, 2),
    "rr_wrong_pin": ("rr", rr_job("rr_wrong_pin", GOOD_RR, pin_edit=("helper 55555555", "helper 55555550")), every("rr"), 2),
    "rr_no_file": ("rr", job("rr_no_file", {}), every("rr"), 2),
    # fix round
    "rr_c5_families_only": ("rr", rr_job("rr_c5_families_only", GOOD_RR, base=C5_ONLY),
                            {f"B13 {c} {n}": "INVALID" for c in ("D1", "D3") for n in ("autocorrelation", "not worse")}, 2),
    "rr_none_metric": ("rr", rr_job("rr_none_metric", GOOD_RR, post=at(("u3d", "fc", "D3", "quality", "fog", "A", 1), "flicker_0", None)),
                       {"B13 D3 not worse": "UNJUDGED"}, 3),
    "rr_nan_metric": ("rr", rr_job("rr_nan_metric", GOOD_RR, post=at(("u3d", "fc", "D1", "quality", "thin", "A", 0), "noise_acorr_8", float("nan"))),
                      {"B13 D1 autocorrelation": "INVALID", "B13 D1 not worse": "INVALID"}, 2),
    "rr_profile_row_lean": ("rr", rr_job("rr_profile_row_lean", GOOD_RR, logs={"u3d_fc.log": module(row="lean", arm="fc")}),
                            {f"B13 {c} {n}": "INVALID" for c in ("D1", "D3") for n in ("autocorrelation", "not worse")}, 2),
    "ns_good": ("ns", ns_job("ns_good"), {}, 0),
    "ns_over_dlaa": ("ns", ns_job("ns_over_dlaa", lambda r: [r[k].__setitem__("all", r[k]["all"] + 0.10) for k in r if k[:4] == ("dlaa", "u3d", "fc", "medium")]),
                     {"B14 on dlaa": "FAIL"}, 1),
    "ns_spill": ("ns", ns_job("ns_spill", regs_edit=lambda t: t.replace("rt_pt_spatial_omm\t69\t0", "rt_pt_spatial_omm\t69\t64")),
                 {"B14 registers": "FAIL"}, 1),
    "ns_off_slower": ("ns", ns_job("ns_off_slower", lambda r: [r[k].__setitem__("rt_path_one_unified", r[k]["rt_path_one_unified"] + 0.05)
                                                              for k in r if k[:2] == ("nrd", "u3d")]), {"B14 off nrd": "FAIL"}, 1,
                      {"stdout": ["expected false alarm 8.7 % a pass", "INFO     B14 off nrd re-run: information re-run (3 more traces an arm),"
                                                                          " the word stays: no re-run traces in the job"]}),
    "ns_module_on_nrd": ("ns", ns_job("ns_module_on_nrd", lambda r: [r[k].__setitem__("rt_pt_spatial", 0.3) for k in r if k[:2] == ("nrd", "u3d")]),
                         {"B14 off nrd": "FAIL"}, 1),
    "ns_module_log_on_none": ("ns", ns_job("ns_module_log_on_none", logs={("none", "u3d", "-", "-"): "none_u3d_module.log",
                                                                          "none_u3d_module.log": module(arm="fc", leave=None)}),
                              {"B14 off none": "INVALID"}, 2),
    "ns_two_traces": ("ns", ns_job("ns_two_traces", lambda r: r.pop(("perf", "ctl", "-", "-", 2))), {"B14 on perf": "INVALID"}, 2),
    "ns_arm_blind": ("ns", ns_job("ns_arm_blind", logs={("perf", "u3d", "s", "medium"): "perf_s.log",
                                                       "perf_s.log": module(arm="fc", leave=None)}), {"B14 on perf": "INVALID"}, 2),
    "ns_missing_kernel": ("ns", ns_job("ns_missing_kernel", regs_edit=lambda t: t.replace("rt_pt_dup_smooth\t71\t0\n", "")),
                          {"B14 registers": "INVALID"}, 2),
    "ns_wrong_pin": ("ns", ns_job("ns_wrong_pin", pin_edit=("helper 66666666", "helper 66666660")), every("ns"), 2),
    "ns_no_rows": ("ns", job("ns_no_rows", {"ns_regs.tsv": "".join(f"{k}\t64\t0\n" for k in KERNELS)}),
                   every("ns", labels=LABELS["ns"][:4]), 2),
    # fix round
    "ns_ms_nan": ("ns", ns_job("ns_ms_nan", lambda r: r["dlaa", "u3d", "fc", "medium", 0].__setitem__("all", float("nan"))), {"B14 on dlaa": "INVALID"}, 2),
    "ns_regs_empty": ("ns", ns_job("ns_regs_empty", regs_edit=lambda t: ""), {"B14 registers": "INVALID"}, 2),
    "ns_pins_9_kernels": ("ns", ns_job("ns_pins_9_kernels", pins_sha=PINS9_SHA), {"B14 registers": "INVALID"}, 2, {"pins": PINS9_PATH}),
    "ns_pins_file_changed": ("ns", ns_job("ns_pins_file_changed", pins_sha=PINS9_SHA), every("ns"), 2),
    "ns_hab_real_line": ("ns", ns_job("ns_hab_real_line", frame=186, parent_log=HAB_REAL), {}, 0),
    "ns_parent_entry_differs": ("ns", ns_job("ns_parent_entry_differs", parent_log=HAB_REAL), {"B14 off nrd": "INVALID", "B14 off none": "INVALID"}, 2),
    "ns_off_fail_rerun": ("ns", ns_job("ns_off_fail_rerun", slower_rerun), {"B14 off nrd": "FAIL"}, 1,
                          {"stdout": ["INFO     B14 off nrd re-run: information re-run (3 more traces an arm), the word stays: "
                                      "rt_path_one_unified +0.050 ms > spread 0.020"]}),
    "ns_bad_row": ("ns", ns_job("ns_bad_row", edit=lambda r: r.__setitem__(("perf", "ctl", "-", "-", 3), {"all": "ten"})),
                   {"B14 on perf": "INVALID"}, 2),
    # ---- the fix check's follow-ups (opus_u3d_judge_fix_check_1216.md section 4) ----
    # ATN switch-off paths (one u3d_common.ATN line replaced in a judge copy)
    "nf_chance_b_rerun_pass": ("nf", nf_job("nf_chance_b_rerun_pass", lambda rows: [DRIFT(rows), RERUN_GH()(rows)]), {}, 0,
                               {"judge": CHANCE_B, "stdout": ["the fixed repeat (ATN 7.4 (b)): re-run sets"]}),
    "nf_chance_b_no_rerun": ("nf", nf_job("nf_chance_b_no_rerun", DRIFT), {"B11 NF-d still": "INVALID"}, 2, {"judge": CHANCE_B}),
    "nf_chance_b_rerun_fail": ("nf", nf_job("nf_chance_b_rerun_fail", lambda rows: [DRIFT(rows), RERUN_GH(1.02)(rows)]),
                               {"B11 NF-d still": "FAIL"}, 1, {"judge": CHANCE_B}),
    "ns_off_faster_default": ("ns", ns_job("ns_off_faster_default", FASTER), {}, 0,
                              {"stdout": ["INFO     B14 off nrd: rt_path_one_unified faster -0.050 ms beyond the spread 0.020"]}),
    "ns_two_sided_faster": ("ns", ns_job("ns_two_sided_faster", FASTER), {"B14 off nrd": "FAIL"}, 1,
                            {"judge": [sc.atn("ns_off_two_sided", "False", "True")]}),
    "ns_chance_b_rerun_inside": ("ns", ns_job("ns_chance_b_rerun_inside", rerun_inside), {}, 0,
                                 {"judge": CHANCE_B, "stdout": ["the fixed repeat (ATN 7.4 (b)) reads inside"]}),
    "ns_chance_b_no_rerun": ("ns", ns_job("ns_chance_b_no_rerun", SLOWER), {"B14 off nrd": "INVALID"}, 2, {"judge": CHANCE_B}),
    "rr_families_b_missing": ("rr", rr_job("rr_families_b_missing", GOOD_RR), RR4, 2, {"judge": [sc.atn("rr_families", '"a"', '"b"')]}),
    "rr_families_b_good": ("rr", rr_job("rr_families_b_good", GOOD_RR, base=BASE | {"disocc_0": 0.03, "lag_0": 0.05}), {}, 0,
                           {"judge": [sc.atn("rr_families", '"a"', '"b"')]}),
    # F1: RR's "frames", NS's capture window, NF's first leaves frame
    "rr_mid_leave": ("rr", rr_job("rr_mid_leave", GOOD_RR, logs={"u3d_fc.log": module(arm="fc", leave=20), "ctl_ctl.log": twin(leave=20),
                                                                 "u3d_u.log": module(arm="u", leave=20), "mut_tile_rng_u.log": module(arm="u", leave=20)}),
                     every("rr"), 2),
    "rr_leave_differs": ("rr", rr_job("rr_leave_differs", GOOD_RR, logs={"u3d_fc.log": module(arm="fc", leave=140)}), every("rr"), 2),
    "rr_no_frames": ("rr", rr_job("rr_no_frames", GOOD_RR, post=lambda r: r.pop("frames") if (r["build"], r["column"], r["mode"], r["scene"],
                                                                                         r["set"], r["seed"]) == ("u3d", "D3", "quality", "fog", "A", 1) else None),
                     {"B13 D3 autocorrelation": "INVALID", "B13 D3 not worse": "INVALID"}, 2),
    "ns_leaves_in_capture": ("ns", ns_job("ns_leaves_in_capture", logs={("nrd", "u3d", "-", "-"): "nrd_u3d_leave.log",
                                                                        "nrd_u3d_leave.log": twin(leave=602)}), {"B14 off nrd": "INVALID"}, 2),
    "ns_leaves_in_capture_all": ("ns", ns_job("ns_leaves_in_capture_all", logs=nrd_logs(602)), {"B14 off nrd": "INVALID"}, 2),
    "ns_leaves_at_capture_end": ("ns", ns_job("ns_leaves_at_capture_end", logs=nrd_logs(605)), {"B14 off nrd": "INVALID"}, 2),  # 5.13: "at or before"
    "ns_leaves_after_capture": ("ns", ns_job("ns_leaves_after_capture", logs=nrd_logs(606)), {}, 0),
    "ns_entry_late": ("ns", ns_job("ns_entry_late", frame=545), every("ns", labels=LABELS["ns"][:4]), 2),  # 5.13: entry <= first - 60
    "ns_no_capture_pin": ("ns", ns_job("ns_no_capture_pin", capture=""), every("ns", labels=LABELS["ns"][:4]), 2),
    "nf_leave_differs": ("nf", nf_job("nf_leave_differs", logs={"judged_pan_A": module(leave=140)}), NF3("pan"), 2),
    # F7, F9
    "nf_no_job_pin": ("nf", nf_job("nf_no_job_pin", pin_edit=("pin job nfrrns_job.ps1 C0FFEE01\n", "")), every("nf"), 2),
    "nf_rerun_same_entry": ("nf", nf_job("nf_rerun_same_entry", extra=FIRST_TRY(2)), NF3("still"), 2),
    "nf_row_three_times": ("nf", nf_job("nf_row_three_times", extra=FIRST_TRY(3) * 2), NF3("still"), 2),
}
# mutant: (judge edits, the cases that must kill it); one a follow-up fix (F11: "a mutant per fix that the new cases kill")
MUTANTS = {
    "F1_rr_frames_ignored": ([("u3d_judge_nfrrns.py", 'log_check(r.get("log"), want_log[key], r.get("frames"))', 'log_check(r.get("log"), want_log[key], 1)')],
                             ("rr_mid_leave", "rr_no_frames")),
    "F1_ns_capture_ignored": ([("u3d_judge_nfrrns.py", "frames = first + count + 1 - enters[0] if", "frames = 1 if")], ("ns_leaves_in_capture_all",)),
    "F1_ns_capture_end_exclusive": ([("u3d_judge_nfrrns.py", "frames = first + count + 1 - enters[0] if", "frames = first + count - enters[0] if")],
                                    ("ns_leaves_at_capture_end",)),
    "F1_ns_entry_unchecked": ([("u3d_judge_nfrrns.py", "if frames is not None and enters[0] > first - 60 else []", "if False else []")], ("ns_entry_late",)),
    "F1_leaves_not_compared": ([("u3d_common.py", '''for i, what in ((0, "entry frames"), (1, "first 'leaves' frames (mode-frame counts)"))''',
                                 '''for i, what in ((0, "entry frames"),)''')], ("rr_leave_differs", "nf_leave_differs")),
    "F7_job_pin_optional": ([("u3d_common.py", "problems += [] if jobs else [", "problems += [] if True else [")], ("nf_no_job_pin",)),
    "F9_last_line_wins": ([("u3d_judge_nfrrns.py", "if name in targets and len(lines) > 1 and (len(lines) > 2 or not uc.finite(first) or first in cell):",
                            "if False:")], ("nf_rerun_same_entry", "nf_row_three_times")),
}

def check(case, folder, judge):
    """(as expected, detail) of one case's job folder judged by the judge files in `judge`."""
    bar, _, expected, code, *more = CASES[case]
    extras = more[0] if more else {}
    result = subprocess.run([sys.executable, "-I", "-B", os.path.join(judge, "u3d_judge_nfrrns.py"), bar, extras.get("pins", PINS_PATH), folder],
                            capture_output=True, text=True)
    got = {line.split(":")[0][9:]: line.split()[0] for line in result.stdout.splitlines()
           if line.split()[:1] and line.split()[0] in ("PASS", "FAIL", "INVALID", "UNJUDGED") and ":" in line}
    want = {label: expected.get(label, "PASS") for label in LABELS[bar]}
    missing = [t for t in extras.get("stdout", []) if t not in result.stdout]
    ok = got == want and result.returncode == code and not missing
    return ok, f"exit {result.returncode} (want {code})" + ("" if ok else f"\n      got {got}\n      want {want}\n      missing text {missing}\n"
                                                                     f"{result.stdout[-2500:]}{result.stderr[-1500:]}")


failed = 0
for case, (bar, folder, expected, code, *more) in CASES.items():
    judge = sc.judge_copy(HERE, folder, more[0]["judge"]) if more and more[0].get("judge") else HERE
    ok, detail = check(case, folder, judge)
    failed += not ok
    print(f"{'ok' if ok else 'WRONG':5} {case}: {detail}")
survived = 0
for mutant, (edits, cases) in MUTANTS.items():
    killed = []
    for case in cases:
        folder = sc.mutant_folder(CASES[case][1], mutant)
        more = CASES[case][4:]
        killed += [case] if not check(case, folder, sc.judge_copy(HERE, folder, (more[0].get("judge", []) if more else []) + edits))[0] else []
    survived += not killed
    print(f"{'ok' if killed else 'WRONG':5} mutant {mutant}: " + (f"killed by {killed}" if killed else f"SURVIVED {list(cases)}"))
print(f"{len(CASES) - failed} of {len(CASES)} cases as expected; {len(MUTANTS) - survived} of {len(MUTANTS)} mutants killed")
sys.exit(1 if failed or survived else 0)
