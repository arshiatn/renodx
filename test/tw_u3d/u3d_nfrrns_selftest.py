"""Self-test of u3d_judge_nfrrns.py (B11 NF, B13 RR, B14 NS): a planted good job a bar (every line PASS) and one planted
edit a case, the judge run as a subprocess, every verdict line and the exit code compared (r1867 cache self-test form).
Key-blind cases: a positive control equal to the reference (no power), a tiled-coin mutant equal to arm u, judged runs
whose helper never ran the module, the module on the NRD route, a floor from the smaller A/A.

Usage: python -I u3d_nfrrns_selftest.py <empty temp folder>
Exit 0 when every case gives its expected verdicts and exit code.
"""
import copy
import json
import os
import subprocess
import sys

TEMP = sys.argv[1]
JUDGE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "u3d_judge_nfrrns.py")
SHA = {"u3d": "11111111", "ctl": "22222222", "mutant_pt_tile_rng": "55555555", "parent": "66666666"}
PINS = {"builds": SHA, "harness": "33333333", "dlssd": "44444444", "rr_control_scene": "cornell",
        "module_kernels": ["rt_pt_initial", "rt_pt_initial_omm", "rt_pt_temporal", "rt_pt_temporal_omm", "rt_pt_spatial",
                           "rt_pt_spatial_omm", "rt_pt_dup_count", "rt_pt_dup_smooth", "rt_pt_final"]}
LABELS = {"nf": [f"B11 {r} {w}" for r in ("NF-a", "NF-r", "NF-d") for w in ("still", "pan")] + ["B11 power"],
          "rr": ["B13 control"] + [f"B13 {c} {n}" for c in ("D1", "D3") for n in ("autocorrelation", "not worse")],
          "ns": ["B14 on perf", "B14 on dlaa", "B14 off nrd", "B14 off none", "B14 registers"]}
MODULE = "[K6] kernels: rt_pt_initial rt_pt_temporal rt_pt_spatial rt_pt_final +pt_module set=rr row={row} arm={arm}\n"
TWIN = "[K6] kernels: rt_path_one_unified rt_reuse_unified rt_reuse_boil_unified\n"
SCENES = ("cornell", "cornell_grey", "thin", "lights500", "fog", "open_plane", "glossy")


def job(case, files, pin_edit=None):
    folder = os.path.join(TEMP, case)
    os.makedirs(folder)
    lines = [f"pin {b} helper {s} harness 33333333 dlssd 44444444\n" for b, s in SHA.items()]
    open(os.path.join(folder, "job.log"), "w").write("".join(lines).replace(*pin_edit) if pin_edit else "".join(lines))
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


def nf_job(case, edit=lambda rows: None, logs=None, extra="", pin_edit=None):
    rows = nf_rows()
    edit(rows)
    want = {"judged": "fc", "arm0": "0", "armt": "t"}
    files = {f"{name}_helper.log": (logs or {}).get(name, MODULE.format(row="medium", arm=want[name.split("_")[0]])
                                                    if name.split("_")[0] in want else TWIN) for name in rows}
    files["nf_summary.jsonl"] = extra + "".join(json.dumps({"row": n, "entry": 2, "frames": len(f) + 1, "per_frame": f}) + "\n"
                                                for n, f in rows.items())
    return job(case, files, pin_edit)


def drop(*names):
    return lambda rows: [rows.pop(n) for n in names]


# ---- rr: rr_runs.jsonl ----------------------------------------------------------------------------------------------
BASE = {"noise_acorr_2": 0.15, "noise_acorr_4": 0.04, "noise_acorr_8": 0.02, "noise_acorr_16": 0.02,
        "flicker_0": 0.12, "flicker_1": 0.15, "flicker_2": 0.06, "patchy_pi_f": 1.4, "lag1_cov": 0.01}


def rr_job(case, plants=(), skip=(), logs=None, pin_edit=None):
    """plants: (build, arm, column, mode, scene, set, metric, add, seed spread); skip: run keys left out."""
    runs = []
    cells = [(b, a, c, m, sc) for b, a in (("u3d", "fc"), ("ctl", "ctl")) for c in ("D1", "D3") for m in ("dlaa", "quality") for sc in SCENES]
    cells += [("u3d", "u", "D1", "dlaa", "cornell"), ("mutant_pt_tile_rng", "u", "D1", "dlaa", "cornell")]
    for build, arm, column, mode, sc in cells:
        for s in ("AB" if arm != "u" else "A"):
            for seed in range(3):
                key = (build, arm, column, mode, sc, s, seed)
                if key in skip:
                    continue
                metrics = {k: x + (seed - 1) * 0.001 + (0.0005 if s == "B" else 0) for k, x in BASE.items()}
                for pb, pa, pc, pm, psc, ps, metric, add, spread in plants:
                    if (pb, pa, pc, pm, psc) == (build, arm, column, mode, sc) and ps in (s, "*"):
                        metrics[metric] += add + (seed - 1) * spread
                runs.append({"build": build, "arm": arm, "column": column, "mode": mode, "scene": sc, "set": s, "seed": seed,
                             "log": f"{build}_{arm}.log", "metrics": metrics})
    files = {"rr_runs.jsonl": "".join(json.dumps(r) + "\n" for r in runs),
             "u3d_fc.log": MODULE.format(row="medium", arm="fc"), "ctl_ctl.log": TWIN,
             "u3d_u.log": MODULE.format(row="medium", arm="u"), "mutant_pt_tile_rng_u.log": MODULE.format(row="medium", arm="u")}
    files.update(logs or {})
    return job(case, files, pin_edit)


WIN = ("u3d", "fc", "D1", "dlaa", "cornell", "*", "noise_acorr_2", -0.02, 0.0)  # the profile's one decorrelation win
TILE = ("mutant_pt_tile_rng", "u", "D1", "dlaa", "cornell", "A", "noise_acorr_2", 0.02, 0.0)  # the tiled coin, seen
GOOD_RR = (WIN, TILE, ("u3d", "u", "D1", "dlaa", "cornell", "A", "noise_acorr_2", -0.02, 0.0))


# ---- ns: ns_rows.tsv + ns_regs.tsv ----------------------------------------------------------------------------------
def ns_job(case, edit=None, regs_edit=None, logs=None, pin_edit=None):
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
             "ns_regs.tsv": "".join(f"{k}\t{64 + i}\t0\n" for i, k in enumerate(PINS["module_kernels"]))}
    if regs_edit:
        files["ns_regs.tsv"] = regs_edit(files["ns_regs.tsv"])
    for c, b, a, r, _ in rows:
        files.setdefault(f"ns_{c}_{b}_{a}_{r}.log", MODULE.format(row=r, arm=a) if b == "u3d" and c in ("perf", "dlaa") else TWIN)
    files.update({k: v for k, v in logs.items() if isinstance(k, str)})
    return job(case, files, pin_edit)


def every(bar, verdict="INVALID", labels=None):
    return {label: verdict for label in labels or LABELS[bar]}


def nf_set(view, s, **kw):
    return lambda rows: rows.__setitem__(f"judged_{view}_{s}", frames(**kw))


def pos_like_ref(rows):
    for k in [k for k in rows if k.startswith("pos_")]:
        rows[k] = copy.deepcopy(rows["ref" + k[3:]])


UNJ = lambda bar: every(bar, "UNJUDGED")  # noqa: E731
# case: (bar, folder, {label: verdict} for the lines that differ from PASS, exit code)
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
    "nf_power_by_nf_d": ("nf", nf_job("nf_power_by_nf_d", lambda rows: [pos_like_ref(rows)] +
                                      [rows.__setitem__(f"pos_pan_{s}", frames(drift=1.02)) for s in "ABCDEF"]), {}, 0),
    "nf_d_real_drift": ("nf", nf_job("nf_d_real_drift", lambda rows: [nf_set("still", "A", big_late=10.5, drift=1.02)(rows),
                                     nf_set("still", "B", big_late=9.9, drift=1.02)(rows)]), {"B11 NF-d still": "FAIL"}, 1),
    "nf_d_noise_guard": ("nf", nf_job("nf_d_noise_guard", nf_set("still", "A", big_late=10.5, drift=1.02)),
                         {"B11 NF-d still": "UNJUDGED"}, 3),
    "nf_short_row": ("nf", nf_job("nf_short_row", nf_set("pan", "A", big_late=10.5, count=100)),
                     {f"B11 {r} pan": "INVALID" for r in ("NF-a", "NF-r", "NF-d")}, 2),
    "nf_module_absent": ("nf", nf_job("nf_module_absent", logs={f"judged_{w}_{s}": TWIN for w in ("still", "pan") for s in "AB"}),
                         every("nf", labels=LABELS["nf"][:6]), 2),
    "nf_ref_ran_module": ("nf", nf_job("nf_ref_ran_module", logs={"ref_pan_C": MODULE.format(row="medium", arm="fc")}),
                          {f"B11 {r} pan": "INVALID" for r in ("NF-a", "NF-r", "NF-d")}, 2),
    "nf_rerun_last_line": ("nf", nf_job("nf_rerun_last_line", extra=json.dumps({"row": "judged_still_A", "entry": 2,
                                                                                "per_frame": frames(count=90)}) + "\n"), {}, 0),
    "nf_wrong_pin": ("nf", nf_job("nf_wrong_pin", pin_edit=("helper 22222222", "helper 2222222F")), every("nf"), 2),
    "nf_no_summary": ("nf", job("nf_no_summary", {}), every("nf"), 2),
    "rr_good": ("rr", rr_job("rr_good", GOOD_RR), {}, 0),
    "rr_tile_blind": ("rr", rr_job("rr_tile_blind", GOOD_RR[:1] + GOOD_RR[2:] + (("mutant_pt_tile_rng", "u", "D1", "dlaa", "cornell", "A", "noise_acorr_2", -0.02, 0.0),)),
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
    "rr_profile_no_module": ("rr", rr_job("rr_profile_no_module", GOOD_RR, logs={"u3d_fc.log": TWIN}),
                             {f"B13 {c} {n}": "INVALID" for c in ("D1", "D3") for n in ("autocorrelation", "not worse")}, 2),
    "rr_wrong_pin": ("rr", rr_job("rr_wrong_pin", GOOD_RR, pin_edit=("helper 55555555", "helper 55555550")), every("rr"), 2),
    "rr_no_file": ("rr", job("rr_no_file", {}), every("rr"), 2),
    "ns_good": ("ns", ns_job("ns_good"), {}, 0),
    "ns_over_dlaa": ("ns", ns_job("ns_over_dlaa", lambda r: [r[k].__setitem__("all", r[k]["all"] + 0.10) for k in r if k[:4] == ("dlaa", "u3d", "fc", "medium")]),
                     {"B14 on dlaa": "FAIL"}, 1),
    "ns_spill": ("ns", ns_job("ns_spill", regs_edit=lambda t: t.replace("rt_pt_spatial_omm\t69\t0", "rt_pt_spatial_omm\t69\t64")),
                 {"B14 registers": "FAIL"}, 1),
    "ns_off_slower": ("ns", ns_job("ns_off_slower", lambda r: [r[k].__setitem__("rt_path_one_unified", r[k]["rt_path_one_unified"] + 0.05)
                                                              for k in r if k[:2] == ("nrd", "u3d")]), {"B14 off nrd": "FAIL"}, 1),
    "ns_module_on_nrd": ("ns", ns_job("ns_module_on_nrd", lambda r: [r[k].__setitem__("rt_pt_spatial", 0.3) for k in r if k[:2] == ("nrd", "u3d")]),
                         {"B14 off nrd": "FAIL"}, 1),
    "ns_module_log_on_none": ("ns", ns_job("ns_module_log_on_none", logs={("none", "u3d", "-", "-"): "none_u3d_module.log",
                                                                          "none_u3d_module.log": MODULE.format(row="medium", arm="fc")}),
                              {"B14 off none": "INVALID"}, 2),
    "ns_two_traces": ("ns", ns_job("ns_two_traces", lambda r: r.pop(("perf", "ctl", "-", "-", 2))), {"B14 on perf": "INVALID"}, 2),
    "ns_arm_blind": ("ns", ns_job("ns_arm_blind", logs={("perf", "u3d", "s", "medium"): "perf_s.log",
                                                       "perf_s.log": MODULE.format(row="medium", arm="fc")}), {"B14 on perf": "INVALID"}, 2),
    "ns_missing_kernel": ("ns", ns_job("ns_missing_kernel", regs_edit=lambda t: t.replace("rt_pt_dup_smooth\t71\t0\n", "")),
                          {"B14 registers": "INVALID"}, 2),
    "ns_wrong_pin": ("ns", ns_job("ns_wrong_pin", pin_edit=("helper 66666666", "helper 66666660")), every("ns"), 2),
    "ns_no_rows": ("ns", job("ns_no_rows", {"ns_regs.tsv": "".join(f"{k}\t64\t0\n" for k in PINS["module_kernels"])}),
                   every("ns", labels=LABELS["ns"][:4]), 2),
}

pins_path = os.path.join(TEMP, "pins.json")
open(pins_path, "w").write(json.dumps(PINS))
failed = 0
for case, (bar, folder, expected, code) in CASES.items():
    result = subprocess.run([sys.executable, "-I", JUDGE, bar, pins_path, folder], capture_output=True, text=True)
    got = {line.split(":")[0][9:]: line.split()[0] for line in result.stdout.splitlines()
           if line.split()[:1] and line.split()[0] in ("PASS", "FAIL", "INVALID", "UNJUDGED") and ":" in line}
    want = {label: expected.get(label, "PASS") for label in LABELS[bar]}
    ok = got == want and result.returncode == code
    failed += not ok
    print(f"{'ok' if ok else 'WRONG':5} {case}: exit {result.returncode} (want {code})" +
          ("" if ok else f"\n      got {got}\n      want {want}\n{result.stdout[-1500:]}{result.stderr[-1500:]}"))
print(f"{len(CASES) - failed} of {len(CASES)} cases as expected")
sys.exit(1 if failed else 0)
