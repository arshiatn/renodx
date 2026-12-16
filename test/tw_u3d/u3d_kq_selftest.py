"""Self-test of u3d_judge_kq.py (B7, B9, B10, B12): a planted good job (every bar PASS, exit 0) and one planted edit per
case, each judged by all four bars as a subprocess; per-item verdicts and exit codes compared with the expected ones
(the good job's map with the case's changes; exit codes follow u3d_common: 1 FAIL, 2 INVALID, 3 UNJUDGED, 0 PASS).
Key-blind cases: k1h_n_short, depth_mutant_is_good, noisy_arm_no_power, json_other_arm, twin_line_on_module. Mutant /
control cases: k1h_ctl_no_fire, replay_seed_no_break, vis1_no_fire, vis1_some_masks, tstarve_vis1_no_fire,
e4x103_no_power, x103_silent_open, b10_k1h_ctl_no_fire. The fix round's holes (Fable M3-M8, S7, S12-S14; Opus M7, A1):
identity_nan, fc_mean_nan, round_trip_no_mismatches, two_outputs_one_bias, x103_silent_open, vis1_some_masks,
no_helper_log, json_other_arm, twin_line_on_module, exact_inside / exact_outside, depth_mutant_true_depth, mean_inside /
mean_outside, relmse_at_2floor, word_disagrees, floor_zero, duplicate_key, unknown_metric, bars_without_e6,
bars_drop_k1h7, ctl_other_reference, entry_differs, fail_with_rerun, no_judge_pin, no_bars_pin. The follow-ups of
opus_u3d_judge_fix_check_1216.md (section 4): the ATN switch-off paths (word_tool_*, chance_b_*, exact_floor_off: a judge
copy with one u3d_common.ATN line replaced, u3d_selftest_copy.py), F1 (mid_leave, mid_leave_cell_all, k_leave_differs,
k_no_frames), F3 (vis1_arm_fc_own_bias), F4 (x103_other_floor), F5 (identity_wrong_build), F6 (row_word_unknown), F7
(no_job_pin, job_pin_twice), F8 (chance_b_no_rerun), F10 (exact_floor_off). The step-2 ruling (fable_u3d_step2_ruling_1216.md
+ its Opus check): J-e (b9_no_lab_stem, b9_twin_stem); J-a (bounces_is_n, depth_bounces_plus_2: N = PathTracingBounces + 1,
unit_offset 3); J-b (k1h_ctl_*, b10_k1h_ctl_no_fire, k1_ctl_still_run, bars_k1_control_*, arm_u_is_arm_0_n5: Opus N4 /
N5); J-c (identity_rcgt2_*, identity_bars_*, identity_counts_differ, identity_nonfinite / _saturated / _no_saturated,
identity_missing_mut); J-d (eq_*: R7 with Opus N3 / N6 / N9 / N11; partial runs eq_twin_missing, eq_cell_missing,
eq_seeds_7, eq_tiles_short, eq_no_log read INVALID); J-f (rates_printed). The delta round (fable_u3d_judge_delta_1216.md +
opus_u3d_judge_delta_check_1216.md section 7): M2 / R7.4a (eq_*nonfinite*: the bridge's count FAIL, the twin's INVALID,
the order of 2.2; partial runs eq_bridge_nonfinite_twin_missing (FAIL stands), eq_bridge_nonfinite_wrong_stem / _no_log,
eq_bridge_missing, eq_twin_nonfinite_bridge_missing read INVALID), S1 (eq_bars_raise_texels), S2 (eq_one_side_se0*), S3
(eq_bars_env_*), S7 (eq_mask_sha8_*), S8 / X2 (bars_text_shift, eq_bars_placeholder_in_list), N4 (k_seeds_repeat).
MUTANTS: one judge edit a rule, each must turn >= 1 of its cases WRONG (killed); a kill through a judge crash counts only
for a mutant on CRASH_KILLS with its reason (Fable S5). The AT FLOOR / BIAS rule, the log form and the equivalence numbers
are written here from Opus M7, hab's rt_d3d12.hpp:6919 and the ruling's R7, not taken from the judge.

Usage: python -I -B u3d_kq_selftest.py <empty temp folder>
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
sys.path.insert(0, HERE)
import u3d_selftest_copy as sc  # noqa: E402
BARS = ("B7", "B9", "B10", "B12")
BUILDS = {"u3d": "11111111", "ctl": "22222222", "mut_vis1": "33333333", "u9_0": "44444444", "mut_depth_m1": "55555555",
          "mut_replay_seed": "66666666"}
RUNTAB = {  # run: (build, arm, row, module); the judge's table, written again from 5.3 / 5.4 / 5.6 and R7.1
    "u9_0": ("u9_0", "-", "-", False), "u9_0_rerun": ("u9_0", "-", "-", False), "mut_depth_m1": ("mut_depth_m1", "-", "-", False),
    **{f"u3d_{a}": ("u3d", a, "medium", True) for a in ("i", "0", "u", "t", "s", "fc")},
    "u3d_0_matched": ("u3d", "0", "matched", True), "u3d_0_fast": ("u3d", "0", "lean", True),
    **{a: ("u3d", a, "medium", True) for a in ("i", "0", "fc", "t")}, "ctl": ("ctl", "-", "-", False),
    "mut_vis1": ("mut_vis1", "0", "medium", True), "tstarve_fc": ("u3d", "fc", "medium", True),  # F3: Q's mutant on arm 0
    "tstarve_twin": ("ctl", "-", "-", False), "tstarve_mut_vis1": ("mut_vis1", "fc", "medium", True),
    **{s: ("u9_0", "-", "-", False) for s in ("bridge", "twin", "bridge_rerun", "twin_rerun")}}  # R7.1: one u9_0 probe build
RUNTAB |= {f"{r}_rerun": e for r, e in list(RUNTAB.items()) if r.startswith("u3d_")}
FRAMES = 300  # every K / Q / eq run's mode-frame count (F1); the planted logs enter at 5 and leave at 400
UNIT = 3  # step-2 ruling R1: maxBounceDepth = PathTracingBounces + 3
Z = (-1.5, -1.0, -0.5, -0.2, 0.2, 0.5, 1.0, 1.5)  # mean 0: a run's mean is its closed value exactly
REGS = {"k1": ("3", "12", "28"), "k1h": ("3", "12", "28"), "k1h7": ("3", "12", "28"), "k1_ctl": ("3", "12", "28"),
        "k1h_ctl": ("3", "12", "28"), "k2loc": ("0", "7"), "k4": ("0", "7")}
CLOSED = {"k1": 1.0, "k1h": 0.9375, "k1h7": 0.9921875, "k1_ctl": 1.040816307, "k1h_ctl": 0.97021484375, "k2loc": 0.2, "k4": 0.03}
DECLARED = {"k1h": ("3", "12", "28"), "k1h7": ("3", "12"), "k1h_ctl": ("3", "12", "28"), "k2loc": ("0",)}  # k1h7 28: undeclared (planted)
TABLE = {s: {"regions": {r: {"closed": CLOSED[s], "seeds": [CLOSED[s]] * 8, "declared_exact": r in DECLARED.get(s, ())} for r in rs}}
         for s, rs in REGS.items()}
Q_SCENES = ["e4_1", "e4_2", "e4_3", "e4_4", "lights500", "e6"]
E4 = [s for s in Q_SCENES if s.startswith("e4")]
STEM = {"bridge": "rt_pt_bridge_lab", "twin": "rt_path_probe_unified"}  # R7.1
EQ_CELLS = {"est": (8, 1), "ref": (10, 6)}  # cell: (probe kind, PATH_BOUNCES its paths read); R7.2 + Opus N3
TILES = [f"{x}_{y}" for y in range(4) for x in range(6)]  # R7.4: 6 x 4, x across, y down
EMPTY = ("5_3", "0_3")  # under 4096 texels: printed, not judged
GOOD_BARS = {"k1": {"E": 1.0, "a": 0.5, "scenes": {"k1h": 4, "k1h7": 7},
                    "control": {"scene": "k1h_ctl", "against": "k1h", "n": 4, "own_value": True}}, "unit_offset": UNIT,
             "stated": {"k2loc": {"value": 0.0, "declared_exact": ["0", "7"]}, "k4": "not a K scene for the module",
                        "k1": "not a K scene for the module", "k1_ctl": "not a K scene for the module"},
             "identity": {"scene": "cornell, HARNESS_K_SCENE=... (planted)", "argv": "16 4 1", "min_count": {"rcgt2": 1000},
                          "saturated": 6.5504, "fp16_step": "next value up (round toward zero)"},
             "eq": {"build": "u9_0", "streams": {"bridge": {"env": "RENODX_TW_PT_BRIDGE=1", "stem": STEM["bridge"]},
                                                 "twin": {"env": "", "stem": STEM["twin"]}},
                    "scene": {"name": "quality, sun on (planted)", "env": "HARNESS_REFERENCE=1 HARNESS_REF_LIGHTS=40"}, "seeds": 8,
                    "frames": 148, "tiles": [6, 4], "min_texels": 4096, "min_tiles": 12, "bound_se": 5.0, "power_scale": 1.02,
                    "_why": "x < y in a note is not a placeholder", "unguarded": ["CacheAdd: no probe adds (planted)"],
                    "cells": {"est": {"probe_kind": 8, "bounces": 1, "env": "RENODX_TW_PATH_PROBE=8,4 HARNESS_PATH_BOUNCES=1",
                                      "lights": "TORCH_REGIR on (planted)"},
                              "ref": {"probe_kind": 10, "bounces": 6, "env": "RENODX_TW_PATH_PROBE=10,4 HARNESS_REF_NO_AMBIENT=1",
                                      "lights": "TORCH_REGIR off (planted)"}}},
             "pt_di_dumps": ["ptdi_reservoirs", "ptdi_shade"], "output": "helper", "torch_mask": "torch_lit",
             "bias_metric": "mean", "error_metric": "relMSE", "q_scenes": list(Q_SCENES),
             "e4_occluded_masks": {s: ["occ"] for s in E4}}
BOUNCES = {"k1": 8, "k1h": 3, "k1h7": 6, "k1_ctl": 8, "k1h_ctl": 3, "k2loc": 3, "k4": 3}  # R1: PATH_BOUNCES = N - 1
FLOOR = 0.002


def mode_log(run, entry=5, extra="", leave=400):
    """A helper log in hab's form (rt_d3d12.hpp:6919-6920 at 639058461) with the U3d build's module tokens; the probe frame's
    stem on U9-0 runs (rt_d3d12.hpp:6613-6626 at 1fe17113f): the twin's on eq twin runs, the lab's on the others (J-e)."""
    build, arm, row, module = RUNTAB[run]
    lab = f" {STEM['twin']}" if run.startswith("twin") else f" {STEM['bridge']}" if build in ("u9_0", "mut_depth_m1") else ""
    tail = f"rt_pt_initial rt_pt_temporal rt_pt_spatial rt_pt_final +pt_module set=rr row={row} arm={arm}" if module else \
        f"rt_path_one_unified rt_reuse_boil_unified rt_reuse_unified{lab}"
    return (f"[TW ray tracing] Unified mode GI waits at frame 0: no primary.\n"
            f"[TW ray tracing] Unified mode GI enters at frame {entry}: {tail}.\n{extra}"
            f"[TW ray tracing] Unified mode GI leaves at frame {leave}: no primary.\n")


def scene(name, value, sd=1e-4, shift=0, eps=0.0):
    return {"path_tracing_bounces": BOUNCES[name], "max_bounce_depth": BOUNCES[name] + UNIT,
            "regions": {r: [value * (1 + sd * Z[(k + shift) % 8]) + eps for k in range(8)] for r in REGS[name]}}


def add_k(files, run, scenes, shift=0, seeds=None):
    build, arm, row, _ = RUNTAB[run]
    files[f"k_{run}.json"] = {"build": build, "arm": arm, "row": row, "seeds": seeds or list(range(8)), "frames": FRAMES,
                              "scenes": {s: scene(s, val, shift=shift, eps=shift * 1e-9) for s, val in scenes.items()}}
    files.update({f"k_{run}_{s}_helper.log": mode_log(run) for s in scenes})


def eq_body(stream, shift, seeds=None, sd=1e-3):
    """eq_<stream>.json in the judge's form: tile i's mean m = 0.5 + 0.01 i at spread sd (the mean is m exactly; the twin x
    1.02 lies ~8 bounds away, a 1.02 bridge ~8 bounds out); texels 86400 (a quarter-res 640 x 540 tile), 100 in EMPTY; no
    non-finite texel (R7.4a's count, 0 at every seed)."""
    seeds = seeds or list(range(8))
    cells = {c: {"probe_kind": k, "path_tracing_bounces": b, "mask_sha8": "ABCDEF01",
                 "tiles": {t: {"texels": 100 if t in EMPTY else 86400,
                               "values": [(0.5 + 0.01 * i) * (1 + sd * Z[(j + shift) % 8]) for j in range(len(seeds))],
                               "nonfinite": [0] * len(seeds)}
                           for i, t in enumerate(TILES)}} for c, (k, b) in EQ_CELLS.items()}
    return {"build": "u9_0", "stream": stream, "stem": STEM[stream], "seeds": seeds, "frames": FRAMES, "cells": cells}


def add_eq(files, run, seeds=None, **kw):
    """eq_<run>.json and its cells' logs (run bridge / twin / <stream>_rerun)."""
    stream = run.split("_")[0]
    files[f"eq_{run}.json"] = eq_body(stream, {"bridge": 1, "twin": 0}[stream], seeds, **kw)
    files.update({f"eq_{run}_{c}_helper.log": mode_log(run) for c in EQ_CELLS})


def tiles_of(f, stream, cell):
    return f[f"eq_{stream}.json"]["cells"][cell]["tiles"]


def word_of(metric, a, b):
    """Opus M7: error rows (relMSE) AT FLOOR iff b <= 2 floor; signed rows (mean) iff |b - a| <= 2 floor."""
    return ("AT FLOOR" if b <= 2 * FLOOR else "BIAS") if metric == "relMSE" else ("AT FLOOR" if abs(b - a) <= 2 * FLOOR else "BIAS")


def qrun(run, words, b=None):
    """A gate result of `run`: words {(metric, mask): intended word}; numbers that give that word; b overrides a row's b."""
    rows = []
    for (m, k), w in words.items():
        bb = (b or {}).get((m, k), (1.001 if w == "AT FLOOR" else 1.01) if m == "mean" else (0.003 if w == "AT FLOOR" else 0.01))
        rows.append({"output": "helper", "metric": m, "mask": k, "a": 1.0, "b": bb, "floor": FLOOR, "verdict": word_of(m, 1.0, bb)})
    body = {"verdict": "OK", "rows": rows}
    if run in RUNTAB:
        body.update(zip(("build", "arm", "row"), RUNTAB[run][:3]), frames=FRAMES)
    return body


def add_q(files, run, scene_name, words, b=None):
    files[f"q_{run}_{scene_name}.json"] = qrun(run, words, b)
    if run in RUNTAB:
        files[f"q_{run}_{scene_name}_helper.log"] = mode_log(run)


QKEYS = [(m, k) for m in ("mean", "relMSE") for k in ("occ", "open")]
TKEYS = [("mean", "torch_lit"), ("relMSE", "torch_lit")]
AT = {k: "AT FLOOR" for k in QKEYS}
CLASSES = ("rc2", "rcgt2", "light")


def identity(build, broken=()):
    """identity_<build>.json: 1500 paths a class (>= 1000: R4 (d)), the converter's saturated / nonfinite counts at 0."""
    return {"build": build, "classes": {c: {"count": 1500, "max_rel_target": 0.3 if c in broken else 2e-7,
                                            "max_abs_jacobian_m1": 0.1 if c in broken else 1e-7} for c in CLASSES},
            "round_trip": {"paths": 500, "mismatches": 0}, "saturated": {c: 0 for c in CLASSES}, "nonfinite": {c: 0 for c in CLASSES}}


def good():
    files = {"identity_u9_0.json": identity("u9_0"), "identity_mut_replay_seed.json": identity("mut_replay_seed", broken=("rcgt2",)),
             "dumps_u3d.tsv": "ptdi_reservoirs\taa\nptdi_shade\tbb\ngi_out\tcc\n", "dumps_ctl.tsv": "ptdi_reservoirs\taa\nptdi_shade\tbb\ngi_out\tdd\n"}
    add_k(files, "u9_0", {"k1h": 0.9375, "k1h7": 0.9921875, "k1h_ctl": 0.97021484375, "k2loc": 0.0})
    add_k(files, "mut_depth_m1", {"k1h": 0.875})
    k1 = {"k1h": 0.9375, "k1h7": 0.9921875}
    for i, name in enumerate(("u3d_i", "u3d_0", "u3d_u", "u3d_0_matched", "u3d_0_fast", "u3d_t", "u3d_s", "u3d_fc")):
        add_k(files, name, {**k1, **({"k1h_ctl": 0.97021484375} if name not in ("u3d_t", "u3d_s", "u3d_fc") else {})}, shift=i + 1)
    for s in Q_SCENES:
        for arm in ("i", "0", "fc", "t"):
            add_q(files, arm, s, AT)
        add_q(files, "ctl", s, AT, {("mean", "occ"): 1.0015, ("mean", "open"): 1.0015})
        add_q(files, "mut_vis1", s, {**AT, ("mean", "occ"): "BIAS"} if s.startswith("e4") else AT)
        if s.startswith("e4"):
            add_q(files, "e4x103", s, {k: "BIAS" for k in QKEYS})
    for s in ("t_starve_3", "t_starve_crowded"):
        add_q(files, "tstarve_fc", s, {k: "AT FLOOR" for k in TKEYS})
        add_q(files, "tstarve_twin", s, {k: "AT FLOOR" for k in TKEYS})
    add_q(files, "tstarve_mut_vis1", "t_starve_crowded", {k: "BIAS" for k in TKEYS})
    add_eq(files, "bridge")
    add_eq(files, "twin")
    return files


def sha8(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()[:8].upper()


def write(case, edit=None, bars_edit=None, log_edit=None, opts=None):
    """The case's job folder and the judge folder it runs (opts "judge": edits of a judge copy, "pins": a pins edit)."""
    opts = opts or {}
    folder = os.path.join(TEMP, case)
    os.makedirs(folder)
    files, bars = good(), copy.deepcopy(GOOD_BARS)
    if edit:
        edit(files)
    if bars_edit:
        bars_edit(bars)
    table = os.path.join(folder, "k_table.json")
    open(table, "w").write(json.dumps(TABLE))
    bars.setdefault("k_table", table)
    bars.setdefault("k_table_sha8", sha8(table))
    for name, body in files.items():
        if body is not None:
            open(os.path.join(folder, name), "w").write(body if isinstance(body, str) else json.dumps(body))
    pins = {"builds": BUILDS, "harness": "1D80247B", "dlssd": "B49435AE"}
    (opts.get("pins") or (lambda x: None))(pins)
    open(os.path.join(folder, "pins.json"), "w").write(json.dumps(pins))
    open(os.path.join(folder, "bars.json"), "w").write(json.dumps(bars))
    log = "".join(f"06:00:00 pin judge {f} {sha8(os.path.join(HERE, f))}\n" for f in ("u3d_judge_kq.py", "u3d_common.py"))
    log += f"06:00:00 pin bars {sha8(os.path.join(folder, 'bars.json'))}\n06:00:00 pin pins {sha8(os.path.join(folder, 'pins.json'))}\n"
    log += "".join(f"06:00:00 pin {b} helper {h} harness 1D80247B dlssd B49435AE\n" for b, h in BUILDS.items())
    log += "06:00:00 pin job kq_job.ps1 C0FFEE01\n"  # F7
    open(os.path.join(folder, "job.log"), "w").write(log_edit(log) if log_edit else log)
    return folder, sc.judge_copy(HERE, folder, opts["judge"]) if opts.get("judge") else HERE


def set_scene(fname, sname, value, **kw):
    return lambda f: f[fname]["scenes"].__setitem__(sname, scene(sname, value, **kw))


def set_row(fname, row_metric, row_mask, **kw):
    """Edit one row of a q file (by metric and mask, output helper)."""
    return lambda f: next(r for r in f[fname]["rows"] if (r["metric"], r["mask"]) == (row_metric, row_mask)).update(kw)


def chain(*edits):
    return lambda f: [e(f) for e in edits]


def run(folder, judge):
    """{item: verdict}, exit code, stderr tail and stdout per bar (judge: the folder of the judge files that run)."""
    out = {}
    for bar in BARS:
        r = subprocess.run([sys.executable, "-I", "-B", os.path.join(judge, "u3d_judge_kq.py"), bar, os.path.join(folder, "pins.json"),
                            os.path.join(folder, "bars.json"), folder],
                           capture_output=True, text=True)
        items = {}
        for line in r.stdout.splitlines():
            word, _, rest = line.partition(" ")
            if word in ("PASS", "FAIL", "INVALID", "UNJUDGED"):
                items[rest.strip().split(": ", 1)[0]] = word
        out[bar] = (items, r.returncode, r.stderr.strip()[-300:], r.stdout)
    return out


def code(items):
    w = set(items.values())
    return 1 if "FAIL" in w else 2 if "INVALID" in w else 3 if "UNJUDGED" in w else 0


def u3d_rerun(f):
    add_k(f, "u9_0_rerun", {"k1h": 0.9375}, shift=2, seeds=list(range(100, 108)))


def shift_region(fname, sname, region, by):
    """Shifts one region's per-seed values (a FAIL of ~6 SE at the planted spread when by = 2.2e-4)."""
    return lambda f: f[fname]["scenes"][sname]["regions"].__setitem__(region, [x + by for x in f[fname]["scenes"][sname]["regions"][region]])


def k0_rerun(by=0.0):
    """u3d_0's k1h re-run with fresh seeds (k_u3d_0_rerun.json); `by` shifts its region 3 too."""
    return chain(lambda f: add_k(f, "u3d_0_rerun", {"k1h": 0.9375}, shift=3, seeds=list(range(100, 108))),
                 shift_region("k_u3d_0_rerun.json", "k1h", "3", by))


def tool(f, sha="77777777"):
    """Q-J1's other form: every q json names the pinned bias tool."""
    for name, body in f.items():
        if name.startswith("q_") and name.endswith(".json") and body is not None:
            body["tool_sha8"] = sha


def logs(names, **kw):
    """Replaces the helper logs `names` ({file: run}) with mode_log(run, **kw)."""
    return lambda f: f.update({name: mode_log(r, **kw) for name, r in names.items()})


def classes_of(build, **kw):
    """Sets class fields on identity_<build>.json: kw {class: {field: value}}."""
    return lambda f: [f[f"identity_{build}.json"]["classes"][c].update(x) for c, x in kw.items()]


def scale_eq(stream, cell, by):
    """Scales every tile value of one stream's cell (a 1.02 bridge: R7.10's planted bias)."""
    return lambda f: [t.update(values=[by * x for x in t["values"]]) for t in tiles_of(f, stream, cell).values()]


def nonfinite(stream, cell, tile, index, n):
    """Sets one stream's non-finite count of one tile at the seed `index` to n (R7.4a)."""
    return lambda f: tiles_of(f, stream, cell)[tile]["nonfinite"].__setitem__(index, n)


ALL_INVALID = {f"*{b}": "INVALID" for b in BARS}
Q_TOOL = {"judge": [sc.atn("q_word_from_numbers", "True", "False")], "pins": lambda p: p.update(bias_tool="77777777")}
CHANCE_B = {"judge": [sc.atn("chance", '"a"', '"b"')]}
EXACT_OFF = {"judge": [sc.atn("k_exact_floor", "(1e-4, 1e-7)", "(0.0, 0.0)")]}
CELL12 = ("i", "0", "fc", "ctl", "mut_vis1")
K10 = ("u3d_i", "u3d_0", "u3d_u", "u3d_0_matched", "u3d_0_fast")
K1S = ("k1h", "k1h7", "k1h_ctl")  # B10's three items a judged run (R2, Opus N10)
IDENT = {**{f"B9 identity {c}": "INVALID" for c in CLASSES}, "B9 identity round trip": "INVALID", "B9 control MUTANT_REPLAY_SEED": "INVALID"}
EQ = {f"B9 eq {c}{p}": "INVALID" for c in EQ_CELLS for p in ("", " power")}
EQ_EST = {"B9 eq est": "INVALID", "B9 eq est power": "INVALID"}
EQ_REF = {"B9 eq ref": "INVALID", "B9 eq ref power": "INVALID"}
# case: (edit, bars_edit, log_edit, changes[, opts]); changes {item: verdict | None (line absent)}, {"*<bar>": verdict}:
# every line of that bar has that verdict; {"!<bar>": text or tuple of texts}: the bar's stdout holds each text; opts:
# write()'s ({"judge": edits of a judge copy (the ATN switches), "pins": a pins edit}).
CASES = {
    "k1h_n_short": (set_scene("k_u9_0.json", "k1h", 0.875), None, None, {"B9 u9_0 k1h": "FAIL"}),
    "depth_mutant_is_good": (set_scene("k_mut_depth_m1.json", "k1h", 0.9375), None, None,
                             {"B9 control MUTANT_BRIDGE_DEPTH_M1 k1h": "UNJUDGED"}),
    "replay_seed_no_break": (classes_of("mut_replay_seed", rcgt2={"max_rel_target": 1e-6, "max_abs_jacobian_m1": 1e-6}),
                             None, None, {"B9 control MUTANT_REPLAY_SEED": "UNJUDGED"}),
    "identity_rcgt2_broken": (classes_of("u9_0", rcgt2={"max_rel_target": 2e-5}), None, None, {"B9 identity rcgt2": "FAIL"}),
    "identity_light_dead": (chain(classes_of("u9_0", light={"count": 0}), classes_of("mut_replay_seed", light={"count": 0})), None, None,
                            {"B9 identity light": None}),
    "round_trip_mismatch": (lambda f: f["identity_u9_0.json"]["round_trip"].update(mismatches=3), None, None, {"B9 identity round trip": "FAIL"}),
    "k_seeds_7": (lambda f: [f["k_u9_0.json"].update(seeds=list(range(7)))] + [x.__setitem__("regions", {r: v[:7] for r, v in x["regions"].items()})
                                                                             for x in f["k_u9_0.json"]["scenes"].values()],
                  None, None, {"B9 u9_0 k1h": "INVALID", "B9 u9_0 k1h7": "INVALID", "B9 u9_0 k1h_ctl": "INVALID", "B9 u9_0 k2loc": "INVALID",
                               "B9 control k1h_ctl": "INVALID"}),
    "unit_rule_off": (lambda f: f["k_u9_0.json"]["scenes"]["k1h"].update(max_bounce_depth=4), None, None, {"B9 u9_0 k1h": "INVALID"}),
    "unstated_scene_run": (lambda f: f["k_u9_0.json"]["scenes"].__setitem__("k4", scene("k4", 0.03)), None, None, {"B9 u9_0 k4": "INVALID"}),
    "stated_dict_incomplete": (None, lambda b: b["stated"]["k2loc"].update(value={"0": 0.0}), None, {"B9 u9_0 k2loc": "INVALID"}),
    "k_table_sha_wrong": (None, lambda b: b.update(k_table_sha8="DEADBEEF"), None, {"*B9": "INVALID", "*B10": "INVALID"}),
    "wrong_pins": (None, None, lambda log: log.replace("helper 11111111", "helper 99999999"),
                   {"*B7": "INVALID", "*B10": "INVALID", "*B12": "INVALID"}),
    "noisy_arm_no_power": (chain(*[set_scene("k_u3d_u.json", s, CLOSED[s], sd=0.02, shift=3) for s in K1S]),
                           None, None, {f"B10 u3d_u {s}": "UNJUDGED" for s in K1S}),
    "b10_row_fast_bias": (set_scene("k_u3d_0_fast.json", "k1h", 0.9375 * 1.01, shift=5), None, None, {"B10 u3d_0_fast k1h": "FAIL"}),
    "undeclared_se0": (lambda f: f["k_u3d_i.json"]["scenes"]["k1h7"]["regions"].__setitem__("28", [0.9921875] * 8), None, None,
                       {"B10 u3d_i k1h7": "UNJUDGED"}),
    "missing_kfile": (lambda f: f.__setitem__("k_u3d_0_matched.json", None), None, None, {f"B10 u3d_0_matched {s}": "INVALID" for s in K1S}),
    "fc_more_biased": (set_row("q_fc_lights500.json", "mean", "open", b=1.01, verdict="BIAS"), None, None, {"B12 fc lights500": "FAIL"}),
    "vis1_no_fire": (lambda f: [add_q(f, "mut_vis1", s, AT) for s in E4], None, None, {"B12 control MUTANT_BRIDGE_VIS_1": "UNJUDGED"}),
    # M8 (b), changed by design: x 1.03 silent on judged rows -> the control and the i / 0 items of that scene UNJUDGED
    "e4x103_no_power": (lambda f: add_q(f, "e4x103", "e4_2", {**{k: "BIAS" for k in QKEYS}, ("mean", "occ"): "AT FLOOR", ("relMSE", "occ"): "AT FLOOR"}),
                        None, None, {"B12 control E4 x 1.03 e4_2": "UNJUDGED", "B12 i e4_2": "UNJUDGED", "B12 0 e4_2": "UNJUDGED"}),
    # M8: the named masks bind the mutant (INVALID: no row); x 1.03 is judged on the judged rows, which it covers (PASS)
    "named_mask_absent": (None, lambda b: b["e4_occluded_masks"].update(e4_1=["occ", "nomask"]), None,
                          {"B12 control MUTANT_BRIDGE_VIS_1": "INVALID"}),
    # M8 (b), changed by design (was all PASS): one judged row silent under x 1.03
    "e4x103_one_row_per_mask": (lambda f: add_q(f, "e4x103", "e4_1", {**{k: "BIAS" for k in QKEYS}, ("relMSE", "occ"): "AT FLOOR"}),
                                None, None, {"B12 control E4 x 1.03 e4_1": "UNJUDGED", "B12 i e4_1": "UNJUDGED", "B12 0 e4_1": "UNJUDGED"}),
    "zero_bias_i_pass": (set_row("q_0_e4_1.json", "mean", "occ", b=1.01, verdict="BIAS"), None, None,
                         {"B12 0 e4_1": "FAIL", "B12 attribution": "FAIL"}),
    "q_missing_file": (lambda f: f.__setitem__("q_i_lights500.json", None), None, None, {"B12 i lights500": "INVALID"}),
    "q_gate_invalid": (lambda f: f["q_fc_e4_1.json"].update(verdict="INVALID"), None, None, {"B12 fc e4_1": "INVALID"}),
    "no_occluded_masks": (None, lambda b: b.update(e4_occluded_masks={}), None, {"*B12": "INVALID"}),
    "tstarve_fc_bias": (set_row("q_tstarve_fc_t_starve_crowded.json", "relMSE", "torch_lit", b=0.01, verdict="BIAS"), None, None,
                        {"B7 tstarve_fc t_starve_crowded": "FAIL"}),
    "tstarve_vis1_no_fire": (lambda f: add_q(f, "tstarve_mut_vis1", "t_starve_crowded", {k: "AT FLOOR" for k in TKEYS}),
                             None, None, {"B7 control MUTANT_BRIDGE_VIS_1 check 4": "UNJUDGED"}),
    "ptdi_dump_differs": (lambda f: f.__setitem__("dumps_ctl.tsv", "ptdi_reservoirs\taa\nptdi_shade\tbx\n"), None, None,
                          {"B7 checks 1-3 PT DI dumps": "FAIL"}),
    "ptdi_dumps_missing": (lambda f: f.__setitem__("dumps_ctl.tsv", None), None, None, {"B7 checks 1-3 PT DI dumps": "INVALID"}),
    # ---- the fix round's holes ----
    "identity_nan": (classes_of("u9_0", rc2={"max_rel_target": float("nan")}), None, None, {"B9 identity rc2": "INVALID"}),
    "fc_mean_nan": (set_row("q_fc_lights500.json", "mean", "open", b=float("nan")), None, None, {"B12 fc lights500": "INVALID"}),
    "round_trip_no_mismatches": (lambda f: f["identity_u9_0.json"]["round_trip"].pop("mismatches"), None, None,
                                 {"B9 identity round trip": "INVALID"}),
    "two_outputs_one_bias": (lambda f: f["q_0_lights500.json"]["rows"].append({"output": "composite", "metric": "mean", "mask": "occ", "a": 1.0,
                                                                               "b": 1.01, "floor": FLOOR, "verdict": "BIAS"}),
                             None, None, {"B12 0 lights500": "FAIL", "B12 attribution": "FAIL"}),
    "x103_silent_open": (lambda f: add_q(f, "e4x103", "e4_3", {**{k: "BIAS" for k in QKEYS}, ("mean", "open"): "AT FLOOR"}), None, None,
                         {"B12 control E4 x 1.03 e4_3": "UNJUDGED", "B12 i e4_3": "UNJUDGED", "B12 0 e4_3": "UNJUDGED"}),
    "vis1_some_masks": (lambda f: add_q(f, "mut_vis1", "e4_1", AT), None, None, {"B12 control MUTANT_BRIDGE_VIS_1": "UNJUDGED"}),
    "no_helper_log": (lambda f: f.__setitem__("q_i_e4_2_helper.log", None), None, None, {"B12 i e4_2": "INVALID"}),
    "json_other_arm": (lambda f: f["k_u3d_i.json"].update(arm="fc"), None, None, {f"B10 u3d_i {s}": "INVALID" for s in K1S}),
    "twin_line_on_module": (lambda f: f.__setitem__("k_u3d_u_k1h_helper.log", mode_log(
        "u3d_u", extra="[TW ray tracing] Unified mode GI kernels at frame 9: rt_path_one_unified rt_reuse_unified +gi_twin=rt_path_one_unified.\n")),
        None, None, {"B10 u3d_u k1h": "INVALID"}),
    "exact_inside": (lambda f: f["k_u9_0.json"]["scenes"]["k1h"].update(regions={r: [0.9375 * (1 + 9e-5)] * 8 for r in REGS["k1h"]}),
                     None, None, {}),
    "exact_outside": (lambda f: f["k_u9_0.json"]["scenes"]["k1h"].update(regions={r: [0.9375 * (1 + 2e-4)] * 8 for r in REGS["k1h"]}),
                      None, None, {"B9 u9_0 k1h": "FAIL"}),
    "depth_mutant_true_depth": (lambda f: f["k_mut_depth_m1.json"]["scenes"]["k1h"].update(max_bounce_depth=5), None, None, {}),
    "mean_inside": (set_row("q_i_lights500.json", "mean", "open", b=1.0039, verdict="AT FLOOR"), None, None, {}),
    "mean_outside": (set_row("q_i_lights500.json", "mean", "open", b=1.0041, verdict="BIAS"), None, None, {"B12 i lights500": "FAIL"}),
    "relmse_at_2floor": (set_row("q_i_lights500.json", "relMSE", "open", b=2 * FLOOR, verdict="AT FLOOR"), None, None, {}),
    "word_disagrees": (set_row("q_i_lights500.json", "mean", "open", verdict="BIAS"), None, None, {"B12 i lights500": "INVALID"}),
    "floor_zero": (set_row("q_0_lights500.json", "mean", "occ", floor=0.0), None, None, {"B12 0 lights500": "INVALID"}),
    "duplicate_key": (lambda f: f["q_0_lights500.json"]["rows"].append(dict(f["q_0_lights500.json"]["rows"][0])), None, None,
                      {"B12 0 lights500": "INVALID"}),
    "unknown_metric": (set_row("q_0_lights500.json", "mean", "occ", metric="ssim"), None, None, {"B12 0 lights500": "INVALID"}),
    "bars_without_e6": (None, lambda b: b["q_scenes"].remove("e6"), None, {"*B12": "INVALID"}),
    "bars_drop_k1h7": (None, lambda b: b["k1"]["scenes"].pop("k1h7"), None, {"*B9": "INVALID", "*B10": "INVALID"}),
    "ctl_other_reference": (set_row("q_ctl_lights500.json", "mean", "open", a=1.0005), None, None, {"B12 fc lights500": "INVALID"}),
    "entry_differs": (lambda f: f.__setitem__("q_fc_e4_1_helper.log", mode_log("fc", entry=6)), None, None,
                      {"B12 i e4_1": "INVALID", "B12 0 e4_1": "INVALID", "B12 fc e4_1": "INVALID", "B12 control MUTANT_BRIDGE_VIS_1": "INVALID"}),
    "fail_with_rerun": (chain(set_scene("k_u9_0.json", "k1h", 0.875), u3d_rerun), None, None,
                        {"B9 u9_0 k1h": "FAIL", "!B9": "INFO     B9 u9_0 k1h re-run: PASS"}),
    "no_judge_pin": (None, None, lambda log: "".join(x for x in log.splitlines(True) if "pin judge u3d_judge_kq.py" not in x), ALL_INVALID),
    "no_bars_pin": (None, None, lambda log: "".join(x for x in log.splitlines(True) if "pin bars" not in x), ALL_INVALID),
    # ---- the fix check's follow-ups (opus_u3d_judge_fix_check_1216.md section 4) ----
    # ATN switch-off paths (one u3d_common.ATN line replaced in a judge copy)
    "word_tool_good": (tool, None, None, {}, Q_TOOL),
    "word_tool_wrong_sha": (chain(tool, lambda f: f["q_0_e4_1.json"].update(tool_sha8="88888888")), None, None, {"B12 0 e4_1": "INVALID"}, Q_TOOL),
    "word_tool_gate_word": (chain(tool, set_row("q_i_lights500.json", "mean", "open", verdict="NO CHANGE")), None, None,
                            {"B12 i lights500": "INVALID"}, Q_TOOL),
    "word_tool_decides": (chain(tool, set_row("q_0_e4_1.json", "mean", "occ", verdict="BIAS")), None, None,
                          {"B12 0 e4_1": "FAIL", "B12 attribution": "FAIL"}, Q_TOOL),
    "chance_b_rerun_pass": (chain(shift_region("k_u3d_0.json", "k1h", "3", 2.2e-4), k0_rerun()), None, None,
                            {"B10 u3d_0 k1h": "PASS", "!B10": ("only a second FAIL counts", "INFO     B10 u3d_0 k1h re-run: PASS")}, CHANCE_B),
    "chance_b_rerun_fail": (chain(shift_region("k_u3d_0.json", "k1h", "3", 2.2e-4), k0_rerun(2.2e-4)), None, None,
                            {"B10 u3d_0 k1h": "FAIL"}, CHANCE_B),
    "chance_b_no_rerun": (shift_region("k_u3d_0.json", "k1h", "3", 2.2e-4), None, None, {"B10 u3d_0 k1h": "INVALID"}, CHANCE_B),  # F8
    "exact_floor_off": (lambda f: f["k_u9_0.json"]["scenes"]["k1h"].update(regions={r: [0.9375 * (1 + 9e-5)] * 8 for r in REGS["k1h"]}),
                        None, None, {"B9 u9_0 k1h": "UNJUDGED", "B9 u9_0 k2loc": "UNJUDGED"}, EXACT_OFF),  # F10 (k2loc: exact 0, SE 0)
    # F1: the mode-frame count and the first leaves frame in K / Q
    "mid_leave": (logs({"q_i_lights500_helper.log": "i"}, leave=20), None, None, {f"B12 {a} lights500": "INVALID" for a in ("i", "0", "fc")}),
    "mid_leave_cell_all": (logs({f"q_{r}_lights500_helper.log": r for r in CELL12}, leave=20), None, None,
                           {f"B12 {a} lights500": "INVALID" for a in ("i", "0", "fc")}),
    "k_leave_differs": (logs({"k_u3d_u_k1h_helper.log": "u3d_u"}, leave=410), None, None, {f"B10 {r} k1h": "INVALID" for r in K10}),
    "k_no_frames": (lambda f: f["k_u3d_i.json"].pop("frames"), None, None, {f"B10 u3d_i {s}": "INVALID" for s in K1S}),
    # F3: Q's VIS_1 on arm 0; a mutant json of arm fc (fc's own bias on occ) cannot make the control PASS
    "vis1_arm_fc_own_bias": (lambda f: [f.update({f"q_mut_vis1_{s_}.json": {**f[f"q_mut_vis1_{s_}.json"], "arm": "fc"},
                                                  f"q_mut_vis1_{s_}_helper.log": mode_log("mut_vis1").replace("arm=0", "arm=fc")}) for s_ in E4],
                             None, None, {"B12 control MUTANT_BRIDGE_VIS_1": "INVALID"}),
    # F4: x 1.03 on arms i / 0's floor
    "x103_other_floor": (lambda f: [r.update(floor=0.004) for r in f["q_e4x103_e4_1.json"]["rows"]], None, None,
                         {"B12 control E4 x 1.03 e4_1": "INVALID", "B12 i e4_1": "UNJUDGED", "B12 0 e4_1": "UNJUDGED"}),
    # F5, F6, F7
    "identity_wrong_build": (lambda f: f["identity_u9_0.json"].update(build="mut_replay_seed"), None, None,
                             {**{f"B9 identity {c}": "INVALID" for c in CLASSES}, "B9 identity round trip": "INVALID"}),
    "row_word_unknown": (set_row("q_i_lights500.json", "mean", "open", verdict="MAYBE"), None, None, {"B12 i lights500": "INVALID"}),
    "no_job_pin": (None, None, lambda log: log.replace("06:00:00 pin job kq_job.ps1 C0FFEE01\n", ""), ALL_INVALID),
    "job_pin_twice": (None, None, lambda log: log + "06:00:01 pin job kq_job.ps1 C0FFEE02\n", ALL_INVALID),
    # J-e (step-2 ruling F4; its Opus check: MUST): B9's K runs name the lab kernel's stem, never the twin's fall-back
    "b9_no_lab_stem": (lambda f: f.__setitem__("k_u9_0_k1h_helper.log", mode_log("u9_0").replace(" rt_pt_bridge_lab", "")), None, None,
                       {"B9 u9_0 k1h": "INVALID"}),
    "b9_twin_stem": (lambda f: f.__setitem__("k_mut_depth_m1_k1h_helper.log", mode_log(
        "mut_depth_m1", extra="[TW ray tracing] Unified mode GI kernels at frame 9: rt_path_one_unified rt_reuse_unified rt_path_probe_unified.\n")),
        None, None, {"B9 control MUTANT_BRIDGE_DEPTH_M1 k1h": "INVALID"}),
    # ---- step-2 judge round (fable_u3d_step2_ruling_1216.md 3.3 + opus_u3d_step2_ruling_check_1216.md) ----
    # J-a (R1): N = PathTracingBounces + 1; a json that writes N into the field, or depth = bounces + 2, reads INVALID
    "bounces_is_n": (lambda f: f["k_u9_0.json"]["scenes"]["k1h"].update(path_tracing_bounces=4, max_bounce_depth=4 + UNIT), None, None,
                     {"B9 u9_0 k1h": "INVALID"}),
    "depth_bounces_plus_2": (lambda f: f["k_u9_0.json"]["scenes"]["k1h"].update(max_bounce_depth=3 + 2), None, None, {"B9 u9_0 k1h": "INVALID"}),
    # J-b (R2, Opus N4 / N5): k1h_ctl must FAIL against k1h; its own value is c6's FP16 entry, not the real a = 0.51 form
    "k1h_ctl_no_fire": (set_scene("k_u9_0.json", "k1h_ctl", 0.9375), None, None, {"B9 control k1h_ctl": "UNJUDGED", "B9 u9_0 k1h_ctl": "FAIL"}),
    "k1h_ctl_real_form": (set_scene("k_u9_0.json", "k1h_ctl", 0.51 * (1 - 0.51 ** 4) / 0.49), None, None, {"B9 u9_0 k1h_ctl": "FAIL"}),
    "b10_k1h_ctl_no_fire": (set_scene("k_u3d_0.json", "k1h_ctl", 0.9375, shift=2), None, None,
                            {"B10 control k1h_ctl": "UNJUDGED", "B10 u3d_0 k1h_ctl": "FAIL"}),
    "k1_ctl_still_run": (lambda f: f["k_u9_0.json"]["scenes"].__setitem__("k1_ctl", scene("k1_ctl", 1.040816307)), None, None,
                         {"B9 u9_0 k1_ctl": "INVALID"}),
    "bars_k1_control_other": (None, lambda b: b["k1"]["control"].update(against="k1h7"), None, {"*B9": "INVALID", "*B10": "INVALID"}),
    "bars_k1_control_missing": (None, lambda b: b["k1"].pop("control"), None, {"*B9": "INVALID", "*B10": "INVALID"}),
    "arm_u_is_arm_0_n5": (lambda f: f["k_u3d_u.json"]["scenes"].update(copy.deepcopy({s: f["k_u3d_0.json"]["scenes"][s] for s in K1S})),
                          None, None, {"!B10": "no key-blind check on the furnace (Opus N5)"}),
    # J-c (R4 (d), Opus N8): the "> 2" class's floor, one class count on both builds, saturated / non-finite reads
    "identity_rcgt2_999": (chain(classes_of("u9_0", rcgt2={"count": 999}), classes_of("mut_replay_seed", rcgt2={"count": 999})), None, None,
                           {"B9 identity rcgt2": "UNJUDGED", "B9 control MUTANT_REPLAY_SEED": "UNJUDGED"}),
    "identity_rcgt2_short_broken": (chain(classes_of("u9_0", rcgt2={"count": 999, "max_rel_target": 2e-5}),
                                          classes_of("mut_replay_seed", rcgt2={"count": 999})), None, None,
                                    {"B9 identity rcgt2": "FAIL", "B9 control MUTANT_REPLAY_SEED": "UNJUDGED"}),
    "identity_bars_raise": (None, lambda b: b["identity"]["min_count"].update(rcgt2=2000), None,
                            {"B9 identity rcgt2": "UNJUDGED", "B9 control MUTANT_REPLAY_SEED": "UNJUDGED"}),
    "identity_bars_lower": (chain(classes_of("u9_0", rcgt2={"count": 999}), classes_of("mut_replay_seed", rcgt2={"count": 999})),
                            lambda b: b["identity"]["min_count"].update(rcgt2=500), None, IDENT),
    "identity_bars_missing": (None, lambda b: b.pop("identity"), None, IDENT),
    "identity_bars_placeholder": (None, lambda b: b["identity"].update(scene="<harness scene + full env, written before the pin>"), None, IDENT),
    "identity_counts_differ": (classes_of("mut_replay_seed", rcgt2={"count": 1600}), None, None, IDENT),
    "identity_nonfinite": (lambda f: f["identity_u9_0.json"]["nonfinite"].update(rc2=1), None, None, {"B9 identity rc2": "FAIL"}),
    "identity_saturated": (lambda f: f["identity_u9_0.json"]["saturated"].update(light=2), None, None, {"B9 identity light": "FAIL"}),
    "identity_no_saturated": (lambda f: f["identity_u9_0.json"].pop("saturated"), None, None,
                              {**{f"B9 identity {c}": "INVALID" for c in CLASSES}, "B9 identity round trip": "INVALID"}),
    "identity_missing_mut": (lambda f: f.__setitem__("identity_mut_replay_seed.json", None), None, None, {"B9 control MUTANT_REPLAY_SEED": "INVALID"}),
    # J-d (R7, Opus N3 / N6 / N9 / N11): the equivalence cells; a 1.02 bridge FAILs though its power control is silent (N6)
    "eq_bridge_x102": (scale_eq("bridge", "est", 1.02), None, None, {"B9 eq est": "FAIL", "B9 eq est power": "UNJUDGED"}),
    "eq_fail_rerun": (chain(scale_eq("bridge", "est", 1.02), lambda f: [add_eq(f, s, seeds=list(range(8, 16))) for s in ("bridge_rerun", "twin_rerun")]),
                      None, None, {"B9 eq est": "FAIL", "B9 eq est power": "UNJUDGED", "!B9": "INFO     B9 eq est re-run: PASS"}),
    "eq_bit_equal": (lambda f: [t.update(values=list(tiles_of(f, "twin", "est")[n]["values"])) for n, t in tiles_of(f, "bridge", "est").items()],
                     None, None, EQ_EST),
    "eq_bridge_no_lab": (lambda f: f.__setitem__("eq_bridge_est_helper.log", mode_log("twin")), None, None, EQ_EST),
    "eq_twin_names_lab": (lambda f: f.__setitem__("eq_twin_ref_helper.log", mode_log(
        "twin", extra="[TW ray tracing] Unified mode GI kernels at frame 9: rt_path_one_unified rt_pt_bridge_lab.\n")), None, None, EQ_REF),
    "eq_power_silent_tile": (lambda f: [tiles_of(f, s, "est")["2_1"].update(values=[0.58 * (1 + 0.02 * Z[(j + k) % 8]) for j in range(8)])
                                        for s, k in (("bridge", 1), ("twin", 0))], None, None, {"B9 eq est": "UNJUDGED", "B9 eq est power": "UNJUDGED"}),
    "eq_se0_tile": (lambda f: [tiles_of(f, s, "est")["3_2"].update(values=[0.65 * k] * 8) for s, k in (("bridge", 1.0001), ("twin", 1.0))],
                    None, None, {"B9 eq est": "UNJUDGED"}),
    "eq_11_tiles": (lambda f: [tiles_of(f, s, "est")[t].update(texels=100) for s in STEM for t in TILES[:11]], None, None,
                    {"B9 eq est": "UNJUDGED", "B9 eq est power": "UNJUDGED"}),
    "eq_twin_missing": (lambda f: f.__setitem__("eq_twin.json", None), None, None, EQ),
    "eq_cell_missing": (lambda f: f["eq_bridge.json"]["cells"].pop("ref"), None, None, EQ_REF),
    "eq_seeds_7": (lambda f: [add_eq(f, s, seeds=list(range(7))) for s in STEM], None, None, EQ),
    "eq_seeds_differ": (lambda f: f["eq_twin.json"].update(seeds=list(range(1, 9))), None, None, EQ),
    "eq_tiles_short": (lambda f: [tiles_of(f, "twin", "est").pop(t) for t in TILES[20:]], None, None, EQ_EST),
    "eq_tiles_extra": (lambda f: tiles_of(f, "twin", "est").__setitem__("6_0", dict(tiles_of(f, "twin", "est")["5_0"])), None, None, EQ_EST),
    "eq_texels_differ": (lambda f: tiles_of(f, "twin", "est")["1_1"].update(texels=86000), None, None, EQ_EST),
    "eq_mask_differs": (lambda f: f["eq_twin.json"]["cells"]["ref"].update(mask_sha8="ABCDEF02"), None, None, EQ_REF),
    "eq_value_nan": (lambda f: tiles_of(f, "bridge", "est")["0_0"]["values"].__setitem__(3, float("nan")), None, None, EQ_EST),
    "eq_no_log": (lambda f: f.__setitem__("eq_bridge_est_helper.log", None), None, None, EQ_EST),
    "eq_entry_differs": (lambda f: f.__setitem__("eq_twin_est_helper.log", mode_log("twin", entry=6)), None, None, EQ_EST),
    "eq_stream_wrong": (lambda f: f["eq_bridge.json"].update(stream="twin"), None, None, EQ),
    "eq_kind_wrong": (lambda f: f["eq_bridge.json"]["cells"]["ref"].update(probe_kind=9), None, None, EQ_REF),
    "eq_bounces_wrong": (lambda f: f["eq_twin.json"]["cells"]["est"].update(path_tracing_bounces=2), None, None, EQ_EST),
    "eq_rgb_info": (lambda f: [t.update(rgb=[[x, x, x] for x in t["values"]]) for s in STEM for c in EQ_CELLS for t in tiles_of(f, s, c).values()],
                    None, None, {"!B9": "largest |b - t| / bound a channel (no word)"}),
    "eq_bars_kind9": (lambda f: [f[f"eq_{s}.json"]["cells"]["ref"].update(probe_kind=9) for s in STEM],
                      lambda b: b["eq"]["cells"]["ref"].update(probe_kind=9, env="RENODX_TW_PATH_PROBE=9,4 HARNESS_REF_NO_AMBIENT=1"), None, EQ),
    "eq_bars_loosen": (None, lambda b: b["eq"].update(bound_se=6.0), None, EQ),
    "eq_bars_lower_texels": (None, lambda b: b["eq"].update(min_texels=100), None, EQ),
    "eq_bars_seeds_raise": (None, lambda b: b["eq"].update(seeds=10), None, EQ),
    "eq_bars_placeholder": (None, lambda b: b["eq"].update(scene="<lit harness scene + full env, written before the pin>"), None, EQ),
    "eq_bars_stem_wrong": (None, lambda b: b["eq"]["streams"]["twin"].update(stem="rt_path_one_unified"), None, EQ),
    "eq_bars_missing": (None, lambda b: b.pop("eq"), None, {**{k: None for k in EQ}, "B9 eq": "INVALID"}),
    # J-f: the family rates printed with the ruling's numbers (R2, R7.8, Opus N10)
    "rates_printed": (None, None, None, {"!B9": ("36 regions", "7.5 % (union bound over 48 tiles", "R / G / B not in both jsons"),
                                         "!B10": "24.6 % (180 regions"}),
    # ---- delta round (fable_u3d_judge_delta_1216.md + opus_u3d_judge_delta_check_1216.md section 7) ----
    # M2 / R7.4a: the bridge's non-finite count FAILs with its count, tiles and seeds (empty tiles too); the twin's reads INVALID
    "eq_bridge_nonfinite": (nonfinite("bridge", "est", "2_1", 2, 3), None, None,
                            {"B9 eq est": "FAIL", "!B9": "3 non-finite texels in the bridge stream (tiles ['2_1'], seeds [2])"}),
    "eq_twin_nonfinite": (nonfinite("twin", "est", "2_1", 2, 3), None, None, {**EQ_EST, "!B9": "3 non-finite texels in the twin stream"}),
    "eq_both_nonfinite": (chain(nonfinite("bridge", "est", "2_1", 2, 3), nonfinite("twin", "est", "4_2", 5, 1)), None, None,
                          {"B9 eq est": "FAIL", "B9 eq est power": "INVALID"}),
    "eq_nonfinite_empty_tile": (nonfinite("bridge", "est", "5_3", 0, 1), None, None, {"B9 eq est": "FAIL"}),
    "eq_no_nonfinite": (lambda f: tiles_of(f, "bridge", "est")["1_2"].pop("nonfinite"), None, None, EQ_EST),
    "eq_nonfinite_negative": (nonfinite("bridge", "est", "1_2", 4, -1), None, None, EQ_EST),
    "eq_nonfinite_float": (nonfinite("bridge", "est", "1_2", 4, 0.5), None, None, EQ_EST),
    "eq_nonfinite_bool": (nonfinite("bridge", "est", "1_2", 4, True), None, None, EQ_EST),
    "eq_nonfinite_short": (lambda f: tiles_of(f, "bridge", "est")["1_2"].update(nonfinite=[0] * 7), None, None, EQ_EST),
    "eq_twin_nonfinite_short": (lambda f: tiles_of(f, "twin", "ref")["0_0"].update(nonfinite=[0] * 7), None, None, EQ_REF),
    # partial runs (2.2): a bridge count stands without the twin; without a valid bridge json / log no word but INVALID
    "eq_bridge_nonfinite_twin_missing": (chain(nonfinite("bridge", "est", "2_1", 2, 3), lambda f: f.__setitem__("eq_twin.json", None)), None, None,
                                         {**EQ_REF, "B9 eq est": "FAIL", "B9 eq est power": "INVALID"}),
    "eq_bridge_nonfinite_wrong_stem": (chain(nonfinite("bridge", "est", "2_1", 2, 3), lambda f: f["eq_bridge.json"].update(stem=STEM["twin"])),
                                       None, None, EQ),
    "eq_bridge_nonfinite_no_log": (chain(nonfinite("bridge", "est", "2_1", 2, 3), lambda f: f.__setitem__("eq_bridge_est_helper.log", None)),
                                   None, None, EQ_EST),
    "eq_bridge_missing": (lambda f: f.__setitem__("eq_bridge.json", None), None, None, EQ),
    "eq_twin_nonfinite_bridge_missing": (chain(nonfinite("twin", "est", "2_1", 2, 3), lambda f: f.__setitem__("eq_bridge.json", None)),
                                         None, None, EQ),
    # S1: min_texels exactly 4096 (raising it drops judged tiles); the other minimums may still rise, never fall
    "eq_bars_raise_texels": (None, lambda b: b["eq"].update(min_texels=6000), None, EQ),
    "eq_bars_lower_tiles": (None, lambda b: b["eq"].update(min_tiles=11), None, EQ),
    # S2: one stream with SE 0 in a judged tile cannot PASS (one sample); a FAIL stands
    "eq_one_side_se0": (lambda f: tiles_of(f, "bridge", "est")["3_2"].update(values=[0.65] * 8), None, None, {"B9 eq est": "UNJUDGED"}),
    "eq_one_side_se0_far": (lambda f: tiles_of(f, "bridge", "est")["3_2"].update(values=[0.65 * 1.01] * 8), None, None, {"B9 eq est": "FAIL"}),
    # S3: exactly one RENODX_TW_PATH_PROBE=<probe_kind>,<rays 1-94> token a cell across the scene, cell and stream envs
    "eq_bars_env_kind": (None, lambda b: b["eq"]["cells"]["est"].update(env="RENODX_TW_PATH_PROBE=9,4 HARNESS_PATH_BOUNCES=1"), None, EQ),
    "eq_bars_env_no_probe": (None, lambda b: b["eq"]["cells"]["ref"].update(env="HARNESS_REF_NO_AMBIENT=1"), None, EQ),
    "eq_bars_env_two_probes": (None, lambda b: b["eq"]["cells"]["est"].update(env="RENODX_TW_PATH_PROBE=8,4 HARNESS_PATH_BOUNCES=1 RENODX_TW_PATH_PROBE=9,4"),
                               None, EQ),
    "eq_bars_env_rays": (None, lambda b: b["eq"]["cells"]["est"].update(env="RENODX_TW_PATH_PROBE=8,95 HARNESS_PATH_BOUNCES=1"), None, EQ),
    # S7: the cell's mask_sha8 is 8 upper-case hex digits in both jsons, and equal
    "eq_mask_sha8_empty": (lambda f: [f[f"eq_{s}.json"]["cells"]["est"].update(mask_sha8="") for s in STEM], None, None, EQ_EST),
    "eq_mask_sha8_not_hex": (lambda f: [f[f"eq_{s}.json"]["cells"]["est"].update(mask_sha8="abcdef01") for s in STEM], None, None, EQ_EST),
    # S8 / X2: "1 << 27 ... ->" is text, not a placeholder; a placeholder inside a list is one
    "bars_text_shift": (None, lambda b: b["eq"]["cells"]["est"].update(lights="RT_PATH_TORCH_LIGHT 1 << 27 in the flags: torch_light -> LIGHTS_IN_PATHS"),
                        None, {}),
    "eq_bars_placeholder_in_list": (None, lambda b: b["eq"].update(unguarded=["CacheAdd: stated", "<the pass-through line, written before the pin>"]),
                                    None, EQ),
    # N4: K seeds distinct (as the eq's)
    "k_seeds_repeat": (lambda f: f["k_u9_0.json"].update(seeds=[0] * 8), None, None,
                       {"B9 u9_0 k1h": "INVALID", "B9 u9_0 k1h7": "INVALID", "B9 u9_0 k1h_ctl": "INVALID", "B9 u9_0 k2loc": "INVALID",
                        "B9 control k1h_ctl": "INVALID"}),
}
# mutant: (judge edits, the cases that must kill it); one a rule (F11: "a mutant per fix that the new cases kill")
KQ = "u3d_judge_kq.py"
MUTANTS = {
    "F1_frames_ignored": ([(KQ, '''frames = (load({"k": f"k_{run}.json", "eq": f"eq_{run}.json"}.get(prefix, f"q_{run}_{scene}.json")) or {}).get("frames")''',
                            "frames = 1")], ("mid_leave_cell_all", "k_no_frames")),
    "F1_leaves_not_compared": ([("u3d_common.py", '''for i, what in ((0, "entry frames"), (1, "first 'leaves' frames (mode-frame counts)"))''',
                                 '''for i, what in ((0, "entry frames"),)''')], ("k_leave_differs",)),
    "F1_count_optional": ([("u3d_common.py", '''    problems += [] if counted else [''', '''    problems += [] if True else [''')], ("k_no_frames",)),
    "F3_vis1_on_fc": ([(KQ, '''"mut_vis1": ("q", "mut_vis1", "0", "medium", MODULE)''', '''"mut_vis1": ("q", "mut_vis1", "fc", "medium", MODULE)''')],
                      ("vis1_arm_fc_own_bias",)),
    "F4_x103_floor_free": ([(KQ, '''for k in missing] + other + ([]''', '''for k in missing] + ([]''')], ("x103_other_floor",)),
    "F5_identity_build_unread": ([(KQ, '''if ident is not None and ident.get("build") != build else []''',
                                   '''if ident is not None and False else []''')], ("identity_wrong_build",)),
    "F6_any_word": ([(KQ, '''elif r.get("verdict") is not None and r["verdict"] not in ROW_WORDS:''', '''elif False:''')],
                    ("row_word_unknown",)),
    "F7_job_pin_optional": ([("u3d_common.py", '''problems += [] if jobs else [''', '''problems += [] if True else [''')], ("no_job_pin",)),
    "F8_no_rerun_fails": ([(KQ, '''return ("INVALID", " (no re-run: the fixed repeat of ATN 7.4 (b) is not in the job)", None) if fixed else ("FAIL", " (no re-run)", None)''',
                            '''return ("FAIL", " (no re-run)", None)''')], ("chance_b_no_rerun",)),
    "F10_bit_equality": ([(KQ, '''word = "UNJUDGED" if se == 0 and not floor > 0 else''', '''word = "UNJUDGED" if se == 0 and not declared else''')],
                         ("exact_floor_off",)),
    "Je_stem_unread": ([(KQ, '''        if run in STEMS and log:''', '''        if False:''')],
                       ("b9_no_lab_stem", "b9_twin_stem", "eq_bridge_no_lab", "eq_twin_names_lab")),
    "Je_twin_unread": ([(KQ, '''for frame, names in stems if never in names)''', '''for frame, names in stems if False)''')],
                       ("b9_twin_stem", "eq_twin_names_lab")),
    # J-a
    "Ja_old_n": ([(KQ, '''and bounces + 1 != n:''', '''and bounces != n:''')], ("bounces_is_n",)),
    "Ja_unit_unread": ([(KQ, '''elif unit and depth != bounces + bars.get("unit_offset", math.inf):''', '''elif False:''')],
                       ("depth_bounces_plus_2", "unit_rule_off")),
    # J-b
    "Jb_ctl_excluded_k1": ([(KQ, '''present - set(K1) - {K1_CTL["scene"]} -''', '''present - set(K1) - {"k1_ctl"} -''')], ("k1_ctl_still_run",)),
    "Jb_own_vs_k1h": ([(KQ, '''k_item("u9_0", K1_CTL["scene"], ref_of(K1_CTL["scene"]), K1_CTL["n"], cell=cell)''',
                        '''k_item("u9_0", K1_CTL["scene"], refs["k1h"], K1_CTL["n"], cell=cell)''')], ("k1h_ctl_no_fire",)),
    "Jb_control_vs_own": ([(KQ, '''k_control(K1_CTL["scene"], "u9_0", K1_CTL["scene"], refs.get(K1_CTL["against"], {}),''',
                            '''k_control(K1_CTL["scene"], "u9_0", K1_CTL["scene"], ref_of(K1_CTL["scene"]),''')], ("k1h_ctl_no_fire",)),
    "Jb_bars_control_unread": ([(KQ, '''if isinstance(k1_ctl, dict) and all(k1_ctl.get(k) == x for k, x in K1_CTL.items()) else''', '''if True else''')],
                               ("bars_k1_control_other", "bars_k1_control_missing")),
    "Jb_b10_own_dropped": ([(KQ, '''        k_item(name, K1_CTL["scene"], ref_of(K1_CTL["scene"]), K1_CTL["n"], power=True, cell=runs)''', '''        pass''')],
                           ("b10_k1h_ctl_no_fire",)),
    # J-c
    "Jc_floor_unread": ([(KQ, '''short = {b: not (uc.finite(n[1]) and n[1] >= floor) for b, n in counts.items()}''', '''short = {b: False for b in counts}''')],
                        ("identity_rcgt2_999", "identity_bars_raise")),
    "Jc_bars_floor_lowered": ([(KQ, '''isinstance(floor, int) and not isinstance(floor, bool) and floor >= IDENTITY_MIN else''', '''isinstance(floor, int) else''')],
                              ("identity_bars_lower",)),
    "Jc_bars_raise_ignored": ([(KQ, '''and n[1] >= floor) for b, n in counts.items()}''', '''and n[1] >= IDENTITY_MIN) for b, n in counts.items()}''')],
                              ("identity_bars_raise",)),
    "Jc_pair_unread": ([(KQ, '''or counts["u9_0"] == counts["mut_replay_seed"] else''', '''or True else''')], ("identity_counts_differ",)),
    "Jc_marks_unread": ([(KQ, ''' and not (marks["saturated"] or {}).get(c) and not (marks["nonfinite"] or {}).get(c))}''', ''')}''')],
                        ("identity_nonfinite", "identity_saturated")),
    "Jc_marks_optional": ([(KQ, '''for k, m in marks.items() if ident is not None''', '''for k, m in marks.items() if False''')], ("identity_no_saturated",)),
    "Jc_placeholder_unread": ([(KQ, '''elif not key.startswith("_") and any(''', '''elif False and any(''')],
                              ("identity_bars_placeholder", "eq_bars_placeholder")),
    # J-d
    "Jd_power_unread": ([(KQ, '''else "PASS" if fires else "UNJUDGED"  # N6''', '''else "PASS"  # N6''')], ("eq_power_silent_tile",)),
    "Jd_n6_reversed": ([(KQ, '''word = "UNJUDGED" if e_b == e_t == 0 else "FAIL" if diff > lim else''',
                         '''word = "UNJUDGED" if e_b == e_t == 0 or not fires else "FAIL" if diff > lim else''')], ("eq_bridge_x102",)),
    "Jd_se0_bit_equality": ([(KQ, '''word = "UNJUDGED" if e_b == e_t == 0 else "FAIL" if diff > lim''', '''word = "FAIL" if diff > lim''')],
                            ("eq_se0_tile",)),
    "Jd_bit_equal_unread": ([(KQ, '''" R7.1)"] if any(x == y for x, y in zip(vb, vt)) else []''', '''" R7.1)"] if False else []''')], ("eq_bit_equal",)),
    "Jd_min_tiles_off": ([(KQ, '''word = "UNJUDGED" if word == "PASS" and len(rows) < rules["min_tiles"] else word''', '''word = word''')],
                         ("eq_11_tiles",)),
    "Jd_min_texels_off": ([(KQ, '''if tb[t]["texels"] < rules["min_texels"]:''', '''if False:''')], ("eq_11_tiles",)),
    "Jd_texels_unread": ([(KQ, '''differ = [t for t in EQ_TILES if tb[t]["texels"] != tt[t]["texels"]]''', '''differ = []''')], ("eq_texels_differ",)),
    "Jd_mask_unread": ([(KQ, '''re.fullmatch("[0-9A-F]{8}", mb) and mb == mt else''', '''re.fullmatch("[0-9A-F]{8}", mb) else''')], ("eq_mask_differs",)),
    "Jd_seeds_min_off": ([(KQ, '''len(seeds) >= rules["seeds"] and''', '''len(seeds) >= 2 and''')], ("eq_seeds_7", "eq_bars_seeds_raise")),
    "Jd_seeds_same_unread": ([(KQ, '''other += [] if sb == st else''', '''other += [] if True else''')], ("eq_seeds_differ",)),
    "Jd_skip_absent_cells": ([(KQ, '''    for name, spec in sorted(cells.items()):''',
                               '''    for name, spec in sorted(x for x in cells.items() if all(x[0] in ((load(f"eq_{s}.json") or {}).get("cells") or {}) for s in EQ_STEMS)):''')],
                             ("eq_cell_missing", "eq_twin_missing")),
    "Jd_no_cells_silent": ([(KQ, '''    if not cells:''', '''    if False:''')], ("eq_bars_missing",)),
    "Jd_ids_unread": ([(KQ, '''(("build", "u9_0"), ("stream", stream), ("stem", stem)) if body.get(k) != w]''',
                        '''(("build", "u9_0"), ("stream", stream), ("stem", stem)) if False]''')], ("eq_stream_wrong",)),
    "Jd_kind_unread": ([(KQ, '''(("probe_kind", "probe_kind"), ("path_tracing_bounces", "bounces")) if c.get(k) != spec.get(b)]''',
                         '''(("probe_kind", "probe_kind"), ("path_tracing_bounces", "bounces")) if False]''')], ("eq_kind_wrong", "eq_bounces_wrong")),
    "Jd_tiles_extra_unread": ([(KQ, '''elif set(tiles) - set(EQ_TILES):''', '''elif False:''')], ("eq_tiles_extra",)),
    "Jd_value_finite_unread": ([(KQ, '''and uc.finite(*tiles[t]["values"])''', '''and True''')], ("eq_value_nan",)),
    "Jd_logs_unread": ([(KQ, '''        mine += log_check(stream + again, cell)[0]''', '''        mine += []''')], ("eq_no_log", "eq_bridge_no_lab")),
    "Jd_cell_rule_unread": ([(KQ, '''    other += cell_problems(cell, [f"{s}{again}" for s in EQ_STEMS])''', '''    other += []''')], ("eq_entry_differs",)),
    "Jd_rerun_unread": ([(KQ, '''        if any(load(f"eq_{s}_rerun.json") is not None for s in EQ_STEMS):''', '''        if False:''')], ("eq_fail_rerun",)),
    "Jd_bars_kinds_unread": ([(KQ, '''for k in EQ_KINDS if k not in kinds]''', '''for k in EQ_KINDS if False]''')], ("eq_bars_kind9",)),
    "Jd_bars_max_unread": ([(KQ, '''if not (uc.finite(rules[k]) and (1.0 if k == "power_scale" else 0.0) < rules[k] <= d)]''', '''if not uc.finite(rules[k])]''')],
                           ("eq_bars_loosen",)),
    "Jd_bars_min_unread": ([(KQ, '''if not (isinstance(rules[k], int) and not isinstance(rules[k], bool) and rules[k] >= d)]''', '''if not isinstance(rules[k], int)]''')],
                           ("eq_bars_lower_tiles",)),
    "Jd_bars_stem_unread": ([(KQ, '''if not isinstance(streams.get(s), dict) or streams[s].get("stem") != stem]''', '''if False]''')], ("eq_bars_stem_wrong",)),
    # delta round (opus_u3d_judge_delta_check_1216.md section 7, item 15, + one a further rule of the round)
    "Jd_nonfinite_unread": ([(KQ, '''for i, n in enumerate(tiles[t]["nonfinite"]) if n]''', '''for i, n in enumerate(tiles[t]["nonfinite"]) if False]''')],
                            ("eq_bridge_nonfinite", "eq_twin_nonfinite")),
    "Jd_twin_nonfinite_fails": ([(KQ, '''    if "bridge" in seen:''', '''    if seen:''')], ("eq_twin_nonfinite",)),
    "Jd_nonfinite_judged_tiles_only": ([(KQ, '''for t in EQ_TILES for i, n in enumerate(tiles[t]["nonfinite"]) if n]''',
                                         '''for t in EQ_TILES if tiles[t]["texels"] >= rules["min_texels"] for i, n in enumerate(tiles[t]["nonfinite"]) if n]''')],
                                       ("eq_nonfinite_empty_tile",)),
    "Jd_bridge_nonfinite_needs_twin": ([(KQ, '''    if "bridge" in seen:''', '''    if "bridge" in seen and not other:''')], ("eq_bridge_nonfinite_twin_missing",)),
    "Jd_nonfinite_before_own": ([(KQ, '''    if own:''', '''    if own and not counts.get("bridge"):''')], ("eq_bridge_nonfinite_wrong_stem", "eq_bridge_nonfinite_no_log")),
    "Jd_nonfinite_form_unread": ([(KQ, '''and all(isinstance(n, int) and not isinstance(n, bool) and n >= 0 for n in tiles[t]["nonfinite"])''', '''and True''')],
                                 ("eq_nonfinite_negative", "eq_nonfinite_float", "eq_nonfinite_bool")),
    "Jd_nonfinite_length_unread": ([(KQ, '''len(tiles[t]["nonfinite"]) == len(seeds)''', '''True''')], ("eq_nonfinite_short", "eq_twin_nonfinite_short")),
    "Jd_min_texels_raise_ok": ([(KQ, '''rules["min_texels"] == EQ_TEXELS''', '''rules["min_texels"] >= EQ_TEXELS''')], ("eq_bars_raise_texels",)),
    "Jd_one_side_se0_pass": ([(KQ, '''else "UNJUDGED" if 0 in (e_b, e_t) else''', '''else''')], ("eq_one_side_se0",)),
    "Jd_env_kind_unread": ([(KQ, '''int(form[1]) == x.get("probe_kind") and ''', '''''')], ("eq_bars_env_kind",)),
    "Jd_env_probe_count_unread": ([(KQ, '''if len(probes) == 1 else None''', '''if probes else None''')], ("eq_bars_env_two_probes",)),
    "Jd_env_rays_unread": ([(KQ, ''' and 1 <= int(form[2]) <= EQ_RAYS''', '''''')], ("eq_bars_env_rays",)),
    "Jd_mask_format_unread": ([(KQ, '''isinstance(mb, str) and re.fullmatch("[0-9A-F]{8}", mb) and mb == mt''', '''mb == mt''')],
                              ("eq_mask_sha8_empty", "eq_mask_sha8_not_hex")),
    "Jc_placeholder_any_lt": ([(KQ, '''re.search(r"<[A-Za-z][^<>]*>", s)''', '''"<" in s''')], ("bars_text_shift",)),
    "Jc_placeholder_lists_unread": ([(KQ, '''for s in (x if isinstance(x, list) else [x])''', '''for s in [x]''')], ("eq_bars_placeholder_in_list",)),
    "K_seeds_distinct_unread": ([(KQ, '''len(seeds) >= 8 and len(set(map(str, seeds))) == len(seeds) else''', '''len(seeds) >= 8 else''')], ("k_seeds_repeat",)),
}
# Fable S5: a mutant whose edit makes the judge crash reads INVALID (exit 2), which differs from a case's map, so it would
# look killed; a crash counts as a kill only for a mutant named here with its reason.
CRASH_KILLS = {"Jd_value_finite_unread": "a NaN tile value reaches statistics.stdev, which raises: the judge's crash reads INVALID, exit 2"
                                         " (u3d_common N3), never PASS"}


def wrong_of(changes, got):
    """The bars whose verdicts, exit code or printed texts differ from the good job's map with the case's changes."""
    wrong = []
    for bar in BARS:
        items, rc, err, out = got[bar]
        if f"*{bar}" in changes:
            want_ok = items and all(w == changes[f"*{bar}"] for w in items.values())
            want = {k: changes[f"*{bar}"] for k in items}
        else:
            want = {k: w for k, w in {**base[bar][0], **{k: w for k, w in changes.items() if k.split()[0] == bar}}.items() if w is not None}
            want_ok = items == want
        texts = changes.get(f"!{bar}", ())
        lacking = [t for t in ((texts,) if isinstance(texts, str) else texts) if t not in out]
        if lacking:
            want_ok = False
            err += f" (stdout lacks {lacking})"
        if not want_ok or rc != code(want):
            wrong.append(f"{bar}: exit {rc} (want {code(want)}); differ {sorted(set(items.items()) ^ set(want.items()))[:6]} {err}")
    return wrong


failed = 0
base = run(*write("good"))
ok = all(code(items) == 0 and rc == 0 and items for items, rc, _, _ in base.values())
failed += not ok
print(f"{'ok' if ok else 'WRONG':5} good: " + ", ".join(f"{b} {len(i)} items exit {rc}" for b, (i, rc, err, _) in base.items()) +
      ("" if ok else f"; {[(b, {k: w for k, w in i.items() if w != 'PASS'}, err) for b, (i, rc, err, _) in base.items()]}"))
folders = {}
for case, (edit, bars_edit, log_edit, changes, *opts) in CASES.items():
    folders[case] = write(case, edit, bars_edit, log_edit, *opts)
    wrong = wrong_of(changes, run(*folders[case]))
    failed += bool(wrong)
    print(f"{'ok' if not wrong else 'WRONG':5} {case}" + ("" if not wrong else ": " + " | ".join(wrong)))
survived = 0
for mutant, (edits, cases) in MUTANTS.items():
    killed, crashed = [], []
    for case in cases:
        folder = sc.mutant_folder(folders[case][0], mutant)
        got = run(folder, sc.judge_copy(HERE, folder, (CASES[case][4:] or [{}])[0].get("judge", []) + edits))
        if wrong_of(CASES[case][3], got):
            (crashed if any("judge: crash" in out for *_, out in got.values()) else killed).append(case)
    ok = bool(killed) or bool(crashed) and mutant in CRASH_KILLS
    survived += not ok
    print(f"{'ok' if ok else 'WRONG':5} mutant {mutant}: " + (f"killed by {killed}" if killed else f"killed by crash {crashed} (named: {CRASH_KILLS[mutant]})"
                                                              if ok else f"killed by crash {crashed} only, not named in CRASH_KILLS" if crashed else f"SURVIVED {list(cases)}"))
print(f"{len(CASES) + 1 - failed} of {len(CASES) + 1} cases as expected; {len(MUTANTS) - survived} of {len(MUTANTS)} mutants killed")
sys.exit(1 if failed or survived else 0)
