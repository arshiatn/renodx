"""Self-test of u3d_judge_kq.py (B7, B9, B10, B12): a planted good job (every bar PASS, exit 0) and one planted edit per
case, each judged by all four bars as a subprocess; per-item verdicts and exit codes compared with the expected ones
(the good job's map with the case's changes; exit codes follow u3d_common: 1 FAIL, 2 INVALID, 3 UNJUDGED, 0 PASS).
Key-blind cases: k1h_n_short, depth_mutant_is_good, arm_u_is_arm_0, noisy_arm_no_power. Mutant cases: k1_ctl_no_fire,
replay_seed_no_break, vis1_no_fire, tstarve_vis1_no_fire, e4x103_no_power, b10_k1_ctl_no_fire.

Usage: python -I u3d_kq_selftest.py <empty temp folder>
"""
import copy
import hashlib
import json
import os
import subprocess
import sys

TEMP = sys.argv[1]
JUDGE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "u3d_judge_kq.py")
BARS = ("B7", "B9", "B10", "B12")
BUILDS = {"u3d": "11111111", "control": "22222222", "mutant_bridge_vis_1": "33333333", "u9_0": "44444444",
          "mutant_bridge_depth_m1": "55555555", "mutant_replay_seed": "66666666"}
Z = (-1.5, -1.0, -0.5, -0.2, 0.2, 0.5, 1.0, 1.5)  # mean 0: a run's mean is its closed value exactly
REGS = {"k1": ("3", "12", "28"), "k1h": ("3", "12", "28"), "k1h7": ("3", "12", "28"), "k1_ctl": ("3", "12", "28"),
        "k2loc": ("0", "7"), "k4": ("0", "7")}
CLOSED = {"k1": 1.0, "k1h": 0.9375, "k1h7": 0.9921875, "k1_ctl": 1.040816307, "k2loc": 0.2, "k4": 0.03}
DECLARED = {"k1h": ("3", "12", "28"), "k1h7": ("3", "12", "28"), "k2loc": ("0",)}
TABLE = {s: {"regions": {r: {"closed": CLOSED[s], "seeds": [CLOSED[s]] * 8, "declared_exact": r in DECLARED.get(s, ())} for r in rs}}
         for s, rs in REGS.items()}
GOOD_BARS = {"k1": {"E": 1.0, "a": 0.5, "scenes": {"k1": None, "k1h": 4, "k1h7": 7}}, "unit_rule_offset": 1,
             "stated": {"k2loc": {"value": 0.0, "declared_exact": ["0", "7"]}, "k4": "not a K scene for the module"},
             "pt_di_dumps": ["ptdi_reservoirs", "ptdi_shade"], "torch_mask": "torch_lit", "bias_metric": "mean",
             "error_metric": "relMSE", "q_scenes": ["e4_1", "e4_2", "lights500"],
             "e4_occluded_masks": {"e4_1": ["occ"], "e4_2": ["occ"]}}
BOUNCES = {"k1": 8, "k1h": 4, "k1h7": 7, "k1_ctl": 8, "k2loc": 3, "k4": 3}


def scene(name, value, sd=1e-4, shift=0, eps=0.0):
    return {"path_tracing_bounces": BOUNCES[name], "max_bounce_depth": BOUNCES[name] + 1,
            "regions": {r: [value * (1 + sd * Z[(k + shift) % 8]) + eps for k in range(8)] for r in REGS[name]}}


def krun(build, arm, scenes, shift=0):
    return {"build": build, "arm": arm, "row": "medium", "seeds": list(range(8)),
            "scenes": {s: scene(s, val, shift=shift, eps=shift * 1e-9) for s, val in scenes.items()}}


def qrun(words, b=None):
    """A gate result: words {(metric, mask): word}; arm mean b (default the reference 1.0 + 0.001)."""
    return {"verdict": "OK", "rows": [{"output": "helper", "metric": m, "mask": k, "a": 1.0, "b": (b or {}).get((m, k), 1.001),
                                       "floor": 0.002, "verdict": w} for (m, k), w in words.items()]}


QKEYS = [(m, k) for m in ("mean", "relMSE") for k in ("occ", "open")]
TKEYS = [("mean", "torch_lit"), ("relMSE", "torch_lit")]
AT = {k: "AT FLOOR" for k in QKEYS}


def good():
    files = {"k_u9_0.json": krun("u9_0", "-", {"k1": 1.0, "k1h": 0.9375, "k1h7": 0.9921875, "k1_ctl": 1.040816307, "k2loc": 0.0}),
             "k_mutant_bridge_depth_m1.json": krun("mutant_bridge_depth_m1", "-", {"k1h": 0.875}),
             "identity_u9_0.json": {"classes": {c: {"count": 500, "max_rel_target": 2e-7, "max_abs_jacobian_m1": 1e-7} for c in ("rc2", "rcgt2", "light")},
                                    "round_trip": {"paths": 500, "mismatches": 0}},
             "identity_mutant_replay_seed.json": {"classes": {"rc2": {"count": 500, "max_rel_target": 2e-7, "max_abs_jacobian_m1": 1e-7},
                                                              "rcgt2": {"count": 500, "max_rel_target": 0.3, "max_abs_jacobian_m1": 0.1},
                                                              "light": {"count": 500, "max_rel_target": 2e-7, "max_abs_jacobian_m1": 1e-7}},
                                                  "round_trip": {"paths": 500, "mismatches": 0}},
             "dumps_u3d.tsv": "ptdi_reservoirs\taa\nptdi_shade\tbb\ngi_out\tcc\n", "dumps_control.tsv": "ptdi_reservoirs\taa\nptdi_shade\tbb\ngi_out\tdd\n"}
    k1 = {"k1": 1.0, "k1h": 0.9375, "k1h7": 0.9921875}
    for i, name in enumerate(("u3d_i", "u3d_0", "u3d_u", "u3d_0_matched", "u3d_0_fast", "u3d_t", "u3d_s", "u3d_fc")):
        files[f"k_{name}.json"] = krun("u3d", name.split("_")[1], {**k1, **({"k1_ctl": 1.040816307} if name == "u3d_0" else {})}, shift=i + 1)
    for s in GOOD_BARS["q_scenes"]:
        files.update({f"q_{arm}_{s}.json": qrun(AT) for arm in ("i", "0", "fc", "t")})
        files[f"q_control_{s}.json"] = qrun(AT, {k: 1.0015 for k in QKEYS})
        files[f"q_mutant_bridge_vis_1_{s}.json"] = qrun({**AT, ("mean", "occ"): "BIAS"} if s.startswith("e4") else AT)
        if s.startswith("e4"):
            files[f"q_e4x103_{s}.json"] = qrun({k: "BIAS" for k in QKEYS})
    for s in ("t_starve_3", "t_starve_crowded"):
        files[f"q_tstarve_fc_{s}.json"] = files[f"q_tstarve_twin_{s}.json"] = qrun({k: "AT FLOOR" for k in TKEYS})
    files["q_tstarve_mutant_bridge_vis_1_t_starve_crowded.json"] = qrun({k: "BIAS" for k in TKEYS})
    return files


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
    bars.setdefault("k_table_sha8", hashlib.sha256(open(table, "rb").read()).hexdigest()[:8].upper())
    for name, body in files.items():
        if body is not None:
            open(os.path.join(folder, name), "w").write(body if isinstance(body, str) else json.dumps(body))
    log = "".join(f"06:00:00 pin {b} helper {h} harness 1D80247B dlssd B49435AE\n" for b, h in BUILDS.items())
    open(os.path.join(folder, "job.log"), "w").write(log_edit(log) if log_edit else log)
    open(os.path.join(folder, "pins.json"), "w").write(json.dumps({"builds": BUILDS, "harness": "1D80247B", "dlssd": "B49435AE"}))
    open(os.path.join(folder, "bars.json"), "w").write(json.dumps(bars))
    return folder


def set_scene(fname, sname, value, **kw):
    return lambda f: f[fname]["scenes"].__setitem__(sname, scene(sname, value, **kw))


def chain(*edits):
    return lambda f: [e(f) for e in edits]


def run(folder):
    """{item: verdict} and exit code per bar."""
    out = {}
    for bar in BARS:
        r = subprocess.run([sys.executable, "-I", JUDGE, bar, os.path.join(folder, "pins.json"), os.path.join(folder, "bars.json"), folder],
                           capture_output=True, text=True)
        items = {}
        for line in r.stdout.splitlines():
            word, _, rest = line.partition(" ")
            if word in ("PASS", "FAIL", "INVALID", "UNJUDGED"):
                items[rest.strip().split(": ", 1)[0]] = word
        out[bar] = (items, r.returncode, r.stderr.strip()[-300:])
    return out


def code(items):
    w = set(items.values())
    return 1 if "FAIL" in w else 2 if "INVALID" in w else 3 if "UNJUDGED" in w else 0


# case: (edit, bars_edit, log_edit, changes); changes {item: verdict | None (line absent)}, or {"*<bar>": verdict}: every
# line of that bar has that verdict.
CASES = {
    "k1h_n_short": (set_scene("k_u9_0.json", "k1h", 0.875), None, None, {"B9 u9_0 k1h": "FAIL"}),
    "depth_mutant_is_good": (set_scene("k_mutant_bridge_depth_m1.json", "k1h", 0.9375), None, None,
                             {"B9 control MUTANT_BRIDGE_DEPTH_M1 k1h": "UNJUDGED"}),
    "k1_ctl_no_fire": (set_scene("k_u9_0.json", "k1_ctl", 1.0), None, None, {"B9 control k1_ctl": "UNJUDGED"}),
    "replay_seed_no_break": (lambda f: f["identity_mutant_replay_seed.json"]["classes"]["rcgt2"].update(max_rel_target=1e-6, max_abs_jacobian_m1=1e-6),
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
    "fc_more_biased": (lambda f: f.__setitem__("q_fc_lights500.json", qrun(AT, {("mean", "open"): 1.01})), None, None, {"B12 fc lights500": "FAIL"}),
    "vis1_no_fire": (lambda f: [f.__setitem__(f"q_mutant_bridge_vis_1_{s}.json", qrun(AT)) for s in ("e4_1", "e4_2")], None, None,
                     {"B12 control MUTANT_BRIDGE_VIS_1": "UNJUDGED"}),
    "e4x103_no_power": (lambda f: f.__setitem__("q_e4x103_e4_2.json", qrun({**{k: "BIAS" for k in QKEYS}, ("mean", "occ"): "AT FLOOR", ("relMSE", "occ"): "AT FLOOR"})),
                        None, None, {"B12 control E4 x 1.03 e4_2": "UNJUDGED"}),
    "named_mask_absent": (None, lambda b: b["e4_occluded_masks"].update(e4_1=["occ", "nomask"]), None,
                          {"B12 control MUTANT_BRIDGE_VIS_1": "INVALID", "B12 control E4 x 1.03 e4_1": "INVALID"}),
    "e4x103_one_row_per_mask": (lambda f: f.__setitem__("q_e4x103_e4_1.json", qrun({**{k: "BIAS" for k in QKEYS}, ("relMSE", "occ"): "AT FLOOR"})),
                                None, None, {}),
    "zero_bias_i_pass": (lambda f: f.__setitem__("q_0_e4_1.json", qrun({**AT, ("mean", "occ"): "BIAS"})), None, None,
                         {"B12 0 e4_1": "FAIL", "B12 attribution": "FAIL"}),
    "q_missing_file": (lambda f: f.__setitem__("q_i_lights500.json", None), None, None, {"B12 i lights500": "INVALID"}),
    "q_gate_invalid": (lambda f: f["q_fc_e4_1.json"].update(verdict="INVALID"), None, None, {"B12 fc e4_1": "INVALID"}),
    "no_occluded_masks": (None, lambda b: b.update(e4_occluded_masks={}), None, {"*B12": "INVALID"}),
    "tstarve_fc_bias": (lambda f: f.__setitem__("q_tstarve_fc_t_starve_crowded.json", qrun({TKEYS[0]: "AT FLOOR", TKEYS[1]: "BIAS"})), None, None,
                        {"B7 tstarve_fc t_starve_crowded": "FAIL"}),
    "tstarve_vis1_no_fire": (lambda f: f.__setitem__("q_tstarve_mutant_bridge_vis_1_t_starve_crowded.json", qrun({k: "AT FLOOR" for k in TKEYS})),
                             None, None, {"B7 control MUTANT_BRIDGE_VIS_1 check 4": "UNJUDGED"}),
    "ptdi_dump_differs": (lambda f: f.__setitem__("dumps_control.tsv", "ptdi_reservoirs\taa\nptdi_shade\tbx\n"), None, None,
                          {"B7 checks 1-3 PT DI dumps": "FAIL"}),
    "ptdi_dumps_missing": (lambda f: f.__setitem__("dumps_control.tsv", None), None, None, {"B7 checks 1-3 PT DI dumps": "INVALID"}),
}

failed = 0
base = run(write("good"))
ok = all(code(items) == 0 and rc == 0 and items for items, rc, _ in base.values())
failed += not ok
print(f"{'ok' if ok else 'WRONG':5} good: " + ", ".join(f"{b} {len(i)} items exit {rc}" for b, (i, rc, err) in base.items()) +
      ("" if ok else f"; {[(b, {k: w for k, w in i.items() if w != 'PASS'}, err) for b, (i, rc, err) in base.items()]}"))
for case, (edit, bars_edit, log_edit, changes) in CASES.items():
    got = run(write(case, edit, bars_edit, log_edit))
    wrong = []
    for bar in BARS:
        items, rc, err = got[bar]
        if f"*{bar}" in changes:
            want_ok = items and all(w == changes[f"*{bar}"] for w in items.values())
            want = {k: changes[f"*{bar}"] for k in items}
        else:
            want = {k: w for k, w in {**base[bar][0], **{k: w for k, w in changes.items() if k.split()[0] == bar}}.items() if w is not None}
            want_ok = items == want
        if not want_ok or rc != code(want):
            wrong.append(f"{bar}: exit {rc} (want {code(want)}); differ {sorted(set(items.items()) ^ set(want.items()))[:6]} {err}")
    failed += bool(wrong)
    print(f"{'ok' if not wrong else 'WRONG':5} {case}" + ("" if not wrong else ": " + " | ".join(wrong)))
print(f"{len(CASES) + 1 - failed} of {len(CASES) + 1} cases as expected")
sys.exit(1 if failed else 0)
