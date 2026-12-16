"""Self-test of u3d_judge_kq.py (B7, B9, B10, B12): a planted good job (every bar PASS, exit 0) and one planted edit per
case, each judged by all four bars as a subprocess; per-item verdicts and exit codes compared with the expected ones
(the good job's map with the case's changes; exit codes follow u3d_common: 1 FAIL, 2 INVALID, 3 UNJUDGED, 0 PASS).
Key-blind cases: k1h_n_short, depth_mutant_is_good, arm_u_is_arm_0, noisy_arm_no_power, json_other_arm,
twin_line_on_module. Mutant / control cases: k1_ctl_no_fire, replay_seed_no_break, vis1_no_fire, vis1_some_masks,
tstarve_vis1_no_fire, e4x103_no_power, x103_silent_open, b10_k1_ctl_no_fire. The fix round's holes (Fable M3-M8, S7,
S12-S14; Opus M7, A1): identity_nan, fc_mean_nan, round_trip_no_mismatches, two_outputs_one_bias, x103_silent_open,
vis1_some_masks, no_helper_log, json_other_arm, twin_line_on_module, exact_inside / exact_outside,
depth_mutant_true_depth, mean_inside / mean_outside, relmse_at_2floor, word_disagrees, floor_zero, duplicate_key,
unknown_metric, bars_without_e6, bars_drop_k1h7, ctl_other_reference, entry_differs, fail_with_rerun, no_judge_pin,
no_bars_pin. The AT FLOOR / BIAS rule and the log form are written here from Opus M7 and hab's rt_d3d12.hpp:6919, not
taken from the judge.

Usage: python -I -B u3d_kq_selftest.py <empty temp folder>
"""
import copy
import hashlib
import json
import os
import subprocess
import sys

TEMP = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))
JUDGE = os.path.join(HERE, "u3d_judge_kq.py")
BARS = ("B7", "B9", "B10", "B12")
BUILDS = {"u3d": "11111111", "ctl": "22222222", "mut_vis1": "33333333", "u9_0": "44444444", "mut_depth_m1": "55555555",
          "mut_replay_seed": "66666666"}
RUNTAB = {  # run: (build, arm, row, module); the judge's table, written again from 5.3 / 5.4 / 5.6
    "u9_0": ("u9_0", "-", "-", False), "u9_0_rerun": ("u9_0", "-", "-", False), "mut_depth_m1": ("mut_depth_m1", "-", "-", False),
    **{f"u3d_{a}": ("u3d", a, "medium", True) for a in ("i", "0", "u", "t", "s", "fc")},
    "u3d_0_matched": ("u3d", "0", "matched", True), "u3d_0_fast": ("u3d", "0", "lean", True),
    **{a: ("u3d", a, "medium", True) for a in ("i", "0", "fc", "t")}, "ctl": ("ctl", "-", "-", False),
    "mut_vis1": ("mut_vis1", "fc", "medium", True), "tstarve_fc": ("u3d", "fc", "medium", True),
    "tstarve_twin": ("ctl", "-", "-", False), "tstarve_mut_vis1": ("mut_vis1", "fc", "medium", True)}
Z = (-1.5, -1.0, -0.5, -0.2, 0.2, 0.5, 1.0, 1.5)  # mean 0: a run's mean is its closed value exactly
REGS = {"k1": ("3", "12", "28"), "k1h": ("3", "12", "28"), "k1h7": ("3", "12", "28"), "k1_ctl": ("3", "12", "28"),
        "k2loc": ("0", "7"), "k4": ("0", "7")}
CLOSED = {"k1": 1.0, "k1h": 0.9375, "k1h7": 0.9921875, "k1_ctl": 1.040816307, "k2loc": 0.2, "k4": 0.03}
DECLARED = {"k1h": ("3", "12", "28"), "k1h7": ("3", "12", "28"), "k2loc": ("0",)}
TABLE = {s: {"regions": {r: {"closed": CLOSED[s], "seeds": [CLOSED[s]] * 8, "declared_exact": r in DECLARED.get(s, ())} for r in rs}}
         for s, rs in REGS.items()}
Q_SCENES = ["e4_1", "e4_2", "e4_3", "e4_4", "lights500", "e6"]
E4 = [s for s in Q_SCENES if s.startswith("e4")]
GOOD_BARS = {"k1": {"E": 1.0, "a": 0.5, "scenes": {"k1": None, "k1h": 4, "k1h7": 7}}, "unit_offset": 1,
             "stated": {"k2loc": {"value": 0.0, "declared_exact": ["0", "7"]}, "k4": "not a K scene for the module"},
             "pt_di_dumps": ["ptdi_reservoirs", "ptdi_shade"], "output": "helper", "torch_mask": "torch_lit",
             "bias_metric": "mean", "error_metric": "relMSE", "q_scenes": list(Q_SCENES),
             "e4_occluded_masks": {s: ["occ"] for s in E4}}
BOUNCES = {"k1": 8, "k1h": 4, "k1h7": 7, "k1_ctl": 8, "k2loc": 3, "k4": 3}
FLOOR = 0.002


def mode_log(run, entry=5, extra=""):
    """A helper log in hab's form (rt_d3d12.hpp:6919-6920 at 639058461) with the U3d build's module tokens."""
    build, arm, row, module = RUNTAB[run]
    tail = f"rt_pt_initial rt_pt_temporal rt_pt_spatial rt_pt_final +pt_module set=rr row={row} arm={arm}" if module else \
        "rt_path_one_unified rt_reuse_boil_unified rt_reuse_unified"
    return (f"[TW ray tracing] Unified mode GI waits at frame 0: no primary.\n"
            f"[TW ray tracing] Unified mode GI enters at frame {entry}: {tail}.\n{extra}"
            f"[TW ray tracing] Unified mode GI leaves at frame 400: no primary.\n")


def scene(name, value, sd=1e-4, shift=0, eps=0.0):
    return {"path_tracing_bounces": BOUNCES[name], "max_bounce_depth": BOUNCES[name] + 1,
            "regions": {r: [value * (1 + sd * Z[(k + shift) % 8]) + eps for k in range(8)] for r in REGS[name]}}


def add_k(files, run, scenes, shift=0, seeds=None):
    build, arm, row, _ = RUNTAB[run]
    files[f"k_{run}.json"] = {"build": build, "arm": arm, "row": row, "seeds": seeds or list(range(8)),
                              "scenes": {s: scene(s, val, shift=shift, eps=shift * 1e-9) for s, val in scenes.items()}}
    files.update({f"k_{run}_{s}_helper.log": mode_log(run) for s in scenes})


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
        body.update(zip(("build", "arm", "row"), RUNTAB[run][:3]))
    return body


def add_q(files, run, scene_name, words, b=None):
    files[f"q_{run}_{scene_name}.json"] = qrun(run, words, b)
    if run in RUNTAB:
        files[f"q_{run}_{scene_name}_helper.log"] = mode_log(run)


QKEYS = [(m, k) for m in ("mean", "relMSE") for k in ("occ", "open")]
TKEYS = [("mean", "torch_lit"), ("relMSE", "torch_lit")]
AT = {k: "AT FLOOR" for k in QKEYS}


def good():
    files = {"identity_u9_0.json": {"classes": {c: {"count": 500, "max_rel_target": 2e-7, "max_abs_jacobian_m1": 1e-7} for c in ("rc2", "rcgt2", "light")},
                                    "round_trip": {"paths": 500, "mismatches": 0}},
             "identity_mut_replay_seed.json": {"classes": {"rc2": {"count": 500, "max_rel_target": 2e-7, "max_abs_jacobian_m1": 1e-7},
                                                           "rcgt2": {"count": 500, "max_rel_target": 0.3, "max_abs_jacobian_m1": 0.1},
                                                           "light": {"count": 500, "max_rel_target": 2e-7, "max_abs_jacobian_m1": 1e-7}},
                                               "round_trip": {"paths": 500, "mismatches": 0}},
             "dumps_u3d.tsv": "ptdi_reservoirs\taa\nptdi_shade\tbb\ngi_out\tcc\n", "dumps_ctl.tsv": "ptdi_reservoirs\taa\nptdi_shade\tbb\ngi_out\tdd\n"}
    add_k(files, "u9_0", {"k1": 1.0, "k1h": 0.9375, "k1h7": 0.9921875, "k1_ctl": 1.040816307, "k2loc": 0.0})
    add_k(files, "mut_depth_m1", {"k1h": 0.875})
    k1 = {"k1": 1.0, "k1h": 0.9375, "k1h7": 0.9921875}
    for i, name in enumerate(("u3d_i", "u3d_0", "u3d_u", "u3d_0_matched", "u3d_0_fast", "u3d_t", "u3d_s", "u3d_fc")):
        add_k(files, name, {**k1, **({"k1_ctl": 1.040816307} if name == "u3d_0" else {})}, shift=i + 1)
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
    return files


def sha8(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()[:8].upper()


def write(case, edit=None, bars_edit=None, log_edit=None):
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
    open(os.path.join(folder, "pins.json"), "w").write(json.dumps({"builds": BUILDS, "harness": "1D80247B", "dlssd": "B49435AE"}))
    open(os.path.join(folder, "bars.json"), "w").write(json.dumps(bars))
    log = "".join(f"06:00:00 pin judge {f} {sha8(os.path.join(HERE, f))}\n" for f in ("u3d_judge_kq.py", "u3d_common.py"))
    log += f"06:00:00 pin bars {sha8(os.path.join(folder, 'bars.json'))}\n06:00:00 pin pins {sha8(os.path.join(folder, 'pins.json'))}\n"
    log += "".join(f"06:00:00 pin {b} helper {h} harness 1D80247B dlssd B49435AE\n" for b, h in BUILDS.items())
    open(os.path.join(folder, "job.log"), "w").write(log_edit(log) if log_edit else log)
    return folder


def set_scene(fname, sname, value, **kw):
    return lambda f: f[fname]["scenes"].__setitem__(sname, scene(sname, value, **kw))


def set_row(fname, row_metric, row_mask, **kw):
    """Edit one row of a q file (by metric and mask, output helper)."""
    return lambda f: next(r for r in f[fname]["rows"] if (r["metric"], r["mask"]) == (row_metric, row_mask)).update(kw)


def chain(*edits):
    return lambda f: [e(f) for e in edits]


def run(folder):
    """{item: verdict}, exit code, stderr tail and stdout per bar."""
    out = {}
    for bar in BARS:
        r = subprocess.run([sys.executable, "-I", "-B", JUDGE, bar, os.path.join(folder, "pins.json"), os.path.join(folder, "bars.json"), folder],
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


ALL_INVALID = {f"*{b}": "INVALID" for b in BARS}
# case: (edit, bars_edit, log_edit, changes); changes {item: verdict | None (line absent)}, {"*<bar>": verdict}: every line
# of that bar has that verdict; {"!<bar>": text}: the bar's stdout holds the text.
CASES = {
    "k1h_n_short": (set_scene("k_u9_0.json", "k1h", 0.875), None, None, {"B9 u9_0 k1h": "FAIL"}),
    "depth_mutant_is_good": (set_scene("k_mut_depth_m1.json", "k1h", 0.9375), None, None,
                             {"B9 control MUTANT_BRIDGE_DEPTH_M1 k1h": "UNJUDGED"}),
    "k1_ctl_no_fire": (set_scene("k_u9_0.json", "k1_ctl", 1.0), None, None, {"B9 control k1_ctl": "UNJUDGED"}),
    "replay_seed_no_break": (lambda f: f["identity_mut_replay_seed.json"]["classes"]["rcgt2"].update(max_rel_target=1e-6, max_abs_jacobian_m1=1e-6),
                             None, None, {"B9 control MUTANT_REPLAY_SEED": "UNJUDGED"}),
    "identity_rcgt2_broken": (lambda f: f["identity_u9_0.json"]["classes"]["rcgt2"].update(max_rel_target=2e-5), None, None,
                              {"B9 identity rcgt2": "FAIL"}),
    "identity_light_dead": (lambda f: f["identity_u9_0.json"]["classes"]["light"].update(count=0), None, None, {"B9 identity light": None}),
    "round_trip_mismatch": (lambda f: f["identity_u9_0.json"]["round_trip"].update(mismatches=3), None, None, {"B9 identity round trip": "FAIL"}),
    "k_seeds_7": (lambda f: [f["k_u9_0.json"].update(seeds=list(range(7)))] + [x.__setitem__("regions", {r: v[:7] for r, v in x["regions"].items()})
                                                                             for x in f["k_u9_0.json"]["scenes"].values()],
                  None, None, {"B9 u9_0 k1": "INVALID", "B9 u9_0 k1h": "INVALID", "B9 u9_0 k1h7": "INVALID", "B9 u9_0 k2loc": "INVALID",
                               "B9 control k1_ctl": "INVALID"}),
    "unit_rule_off": (lambda f: f["k_u9_0.json"]["scenes"]["k1h"].update(max_bounce_depth=4), None, None, {"B9 u9_0 k1h": "INVALID"}),
    "unstated_scene_run": (lambda f: f["k_u9_0.json"]["scenes"].__setitem__("k4", scene("k4", 0.03)), None, None, {"B9 u9_0 k4": "INVALID"}),
    "stated_dict_incomplete": (None, lambda b: b["stated"]["k2loc"].update(value={"0": 0.0}), None, {"B9 u9_0 k2loc": "INVALID"}),
    "k_table_sha_wrong": (None, lambda b: b.update(k_table_sha8="DEADBEEF"), None, {"*B9": "INVALID", "*B10": "INVALID"}),
    "wrong_pins": (None, None, lambda log: log.replace("helper 11111111", "helper 99999999"),
                   {"*B7": "INVALID", "*B10": "INVALID", "*B12": "INVALID"}),
    "arm_u_is_arm_0": (lambda f: f["k_u3d_u.json"]["scenes"].update(copy.deepcopy({s: f["k_u3d_0.json"]["scenes"][s] for s in ("k1", "k1h", "k1h7")})),
                       None, None, {"B10 u3d_u": "INVALID"}),
    "noisy_arm_no_power": (chain(*[set_scene("k_u3d_u.json", s, c, sd=0.02, shift=3) for s, c in (("k1", 1.0), ("k1h", 0.9375), ("k1h7", 0.9921875))]),
                           None, None, {"B10 u3d_u k1": "UNJUDGED", "B10 u3d_u k1h": "UNJUDGED", "B10 u3d_u k1h7": "UNJUDGED"}),
    "b10_k1_ctl_no_fire": (set_scene("k_u3d_0.json", "k1_ctl", 1.0, shift=2), None, None, {"B10 control k1_ctl": "UNJUDGED"}),
    "b10_row_fast_bias": (set_scene("k_u3d_0_fast.json", "k1", 1.01, shift=5), None, None, {"B10 u3d_0_fast k1": "FAIL"}),
    "undeclared_se0": (lambda f: f["k_u3d_i.json"]["scenes"]["k1"]["regions"].__setitem__("3", [1.0] * 8), None, None, {"B10 u3d_i k1": "UNJUDGED"}),
    "missing_kfile": (lambda f: f.__setitem__("k_u3d_0_matched.json", None), None, None,
                      {"B10 u3d_0_matched k1": "INVALID", "B10 u3d_0_matched k1h": "INVALID", "B10 u3d_0_matched k1h7": "INVALID"}),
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
    "identity_nan": (lambda f: f["identity_u9_0.json"]["classes"]["rc2"].update(max_rel_target=float("nan")), None, None,
                     {"B9 identity rc2": "INVALID"}),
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
    "json_other_arm": (lambda f: f["k_u3d_i.json"].update(arm="fc"), None, None,
                       {"B10 u3d_i k1": "INVALID", "B10 u3d_i k1h": "INVALID", "B10 u3d_i k1h7": "INVALID"}),
    "twin_line_on_module": (lambda f: f.__setitem__("k_u3d_u_k1h_helper.log", mode_log(
        "u3d_u", extra="[TW ray tracing] Unified mode GI kernels at frame 9: rt_path_one_unified rt_reuse_unified +gi_twin=rt_path_one_unified.\n")),
        None, None, {"B10 u3d_u k1h": "INVALID"}),
    "exact_inside": (lambda f: f["k_u9_0.json"]["scenes"]["k1h"].update(regions={r: [0.9375 * (1 + 9e-5)] * 8 for r in REGS["k1h"]}),
                     None, None, {}),
    "exact_outside": (lambda f: f["k_u9_0.json"]["scenes"]["k1h"].update(regions={r: [0.9375 * (1 + 2e-4)] * 8 for r in REGS["k1h"]}),
                      None, None, {"B9 u9_0 k1h": "FAIL"}),
    "depth_mutant_true_depth": (lambda f: f["k_mut_depth_m1.json"]["scenes"]["k1h"].update(max_bounce_depth=4), None, None, {}),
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
}

failed = 0
base = run(write("good"))
ok = all(code(items) == 0 and rc == 0 and items for items, rc, _, _ in base.values())
failed += not ok
print(f"{'ok' if ok else 'WRONG':5} good: " + ", ".join(f"{b} {len(i)} items exit {rc}" for b, (i, rc, err, _) in base.items()) +
      ("" if ok else f"; {[(b, {k: w for k, w in i.items() if w != 'PASS'}, err) for b, (i, rc, err, _) in base.items()]}"))
for case, (edit, bars_edit, log_edit, changes) in CASES.items():
    got = run(write(case, edit, bars_edit, log_edit))
    wrong = []
    for bar in BARS:
        items, rc, err, out = got[bar]
        if f"*{bar}" in changes:
            want_ok = items and all(w == changes[f"*{bar}"] for w in items.values())
            want = {k: changes[f"*{bar}"] for k in items}
        else:
            want = {k: w for k, w in {**base[bar][0], **{k: w for k, w in changes.items() if k.split()[0] == bar}}.items() if w is not None}
            want_ok = items == want
        if f"!{bar}" in changes and changes[f"!{bar}"] not in out:
            want_ok = False
            err += f" (stdout lacks '{changes[f'!{bar}']}')"
        if not want_ok or rc != code(want):
            wrong.append(f"{bar}: exit {rc} (want {code(want)}); differ {sorted(set(items.items()) ^ set(want.items()))[:6]} {err}")
    failed += bool(wrong)
    print(f"{'ok' if not wrong else 'WRONG':5} {case}" + ("" if not wrong else ": " + " | ".join(wrong)))
print(f"{len(CASES) + 1 - failed} of {len(CASES) + 1} cases as expected")
sys.exit(1 if failed else 0)
