"""Self-test of u3d_judge_bytes.py: a planted good job per stage (u9_0, u9n: every bar PASS) and one planted edit per case,
including key-blind builds (a hidden-piece switch or an arm switch the build ignores) and mutants that must fire.

Usage: python -I u3d_bytes_selftest.py <empty temp folder>
Exit 0 when every case gives its expected verdict per bar line and its exit code.
"""
import copy
import hashlib
import json
import os
import subprocess
import sys

TEMP = sys.argv[1]
JUDGE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "u3d_judge_bytes.py")
DIR = "src/games/twattila/dlaa_helper/"
BRIDGE = DIR + "rt_rtxdi_pt_bridge.hlsli"
PTDI = DIR + "rt_rtxdi_bridge.hlsli"
W0 = ["unified_nrd", "unified_none"] + [f"hyb_{i:02}" for i in range(1, 13)]
RR = ["unified_rr_a", "unified_rr_b"]
A3 = ["rr_view_a", "rr_view_b", "rr_view_c"]
PIECES = {"kernel": "rt_pt_spatial", "omm": "rt_pt_initial_omm", "buffer": "pt_smoothed_map_1", "format": "typed_load_format"}
ARMS, ROWS = ["fc", "s", "0", "u", "t", "i"], ["medium", "matched", "near", "lean", "balanced_raytraced"]
NEW9N = [DIR + f"rt_pt_{k}.cs_6_5.hlsl" for k in ("initial", "temporal", "spatial", "dupcount", "smooth", "final",
                                                    "initial_omm", "temporal_omm", "spatial_omm", "select")]
REAL = {"RAB_LightSampleSolidAnglePdf": "float RAB_LightSampleSolidAnglePdf(RAB_LightSample s) {\n  return s.solid_angle_pdf;\n}\n",
        "RAB_SurfaceEvaluateBrdfPdf": "float RAB_SurfaceEvaluateBrdfPdf(RAB_Surface s, float3 d) {\n  return saturate(dot(s.normal, d)) / 3.14159265f;\n}\n",
        "RAB_SurfaceImportanceSampleBrdf": "bool RAB_SurfaceImportanceSampleBrdf(RAB_Surface s, inout RTXDI_RandomSamplerState rng, out float3 d) {\n"
                                           "  d = SampleCosine(s.normal, RTXDI_GetNextRandom(rng));  // cosine lobe\n  return true;\n}\n"}
OTHER = ("RAB_PathTrace", "RAB_GetMISWeightForNEE", "RAB_GetConservativeVisibility", "RAB_GetDuplicationMapCount",
         "RAB_GetPTSampleTargetPdfForSurface", "RAB_LastBounceDenoiserCallback", "RAB_ReconnectionDenoiserCallback",
         "RAB_GetNeighborSelectionSurface", "RAB_PathTracerUserDataSetPathType")


def sha(*parts):
    return hashlib.sha256("|".join(map(str, parts)).encode()).hexdigest()


def bridge(skip=(), stub=None, define="RTXDI_PT_BRIDGE"):
    """A planted bridge: OTHER as one-line functions, the struct, and the three PT bodies under #ifdef <define>."""
    body = "struct RAB_PathTracerUserData {\n  uint path_type;\n};\n" if "RAB_PathTracerUserData" not in skip else ""
    body += "".join(f"float {n}(RAB_Surface s) {{\n  return PathRadiance(s).x;\n}}\n" for n in OTHER if n not in skip)
    body += "float caller(RAB_Surface s) {\n  return RAB_GetDuplicationMapCount(s);\n}\n"  # a call is no definition
    real = "".join(f"float {n}(RAB_Surface s) {{ return 0.f; }}\n" if n == stub else REAL[n] for n in REAL if n not in skip)
    return f"// PT bridge\n{body}#ifdef {define}\n{real}#endif\n"


def good(stage):
    build = "u9_0" if stage == "u9_0" else "u9n"
    parent_h = {DIR + "rt_path.hlsli": (sha("path"), "4000"), DIR + "rt_reuse.hlsli": (sha("reuse"), "2600"),
                DIR + "rt_hybrid_gi.hlsli": (sha("gi"), "900"), DIR + "rt_path_unified.cs_6_5.hlsl": (sha("unified"), "40"),
                DIR + "rt_path_rr.cs_6_5.hlsl": (sha("rr twin"), "40"), PTDI: (sha("ptdi"), "300")}
    if stage == "u9n":
        parent_h[BRIDGE] = (sha("old bridge"), "500")
    build_h = dict(parent_h)
    build_h[DIR + "rt_path.hlsli"] = (sha("path moved"), "4010" if stage == "u9_0" else "4000")
    h = {"classes": {"ptdi": [PTDI], "hybrid": [DIR + "rt_path.hlsli", DIR + "rt_reuse.hlsli", DIR + "rt_hybrid_gi.hlsli"],
                     "twin_nonrr": [DIR + "rt_path_unified*"], "unjudged": [DIR + "rt_path_rr*", BRIDGE]},
         "moved": {}, "comment_edits": [], "bridge": BRIDGE, "pt_define": "RTXDI_PT_BRIDGE", "ptdi_header": PTDI}
    if stage == "u9_0":
        h["moved"] = {DIR + "rt_path.hlsli": {"chain": "rt_path.cs_6_5.hlsl > rt_path.hlsli", "reason": "PathRadiance entry under a define",
                                              "dump": "unified_nrd", "mutant": "MUTANT_BRIDGE_PATHRADIANCE changes unified_nrd"}}
        h.update(new=[BRIDGE], new_count=1)
    else:
        h.update(comment_edits=[DIR + "rt_path.hlsli"], new=NEW9N, new_count=10)
    build_h.update({n: (sha("new", n), "200") for n in h["new"] if n != BRIDGE})
    builds = ["parent", build] + (["mut_pathradiance", "mut_tracesurface"] if stage == "u9_0" else ["any_route", "ctl", "partial"])
    state = {"stage": stage, "build": build, "bridge": bridge(), "bridge_tsv": None,
             "pins": {"builds": {b: sha("pin", b)[:8].upper() for b in builds}, "harness": "1D80247B", "dlssd": "B49435AE", "no_rr": []},
             "bars": {"stage": stage, "build": build, "w0": {"dumps": W0, "control": "mut_pathradiance" if stage == "u9_0" else "any_route"}, "h": h},
             "headers": {"parent": parent_h, build: build_h}, "logs": {}}
    state["joblog"] = "".join(f"21:00:00 pin {b} helper {state['pins']['builds'][b]} harness 1D80247B dlssd B49435AE\n" for b in builds)
    base = {n: sha("dump", n) for n in W0 + RR + A3}
    d = {r: dict(base) for r in ("parent", "parent_rerun", build)}
    if stage == "u9_0":
        state["bars"]["m6"] = {"rr_dumps": RR, "mutants": {
            "mut_pathradiance": {"function": "PathRadiance", "differ": ["unified_nrd", "unified_none", "unified_rr_a", "unified_rr_b"]},
            "mut_tracesurface": {"function": "TraceSurface", "differ": ["unified_nrd", "unified_rr_a", "hyb_01"]}}}
        d["mut_pathradiance"] = base | {"unified_nrd": sha("m1"), "unified_rr_a": sha("m2")}
        d["mut_tracesurface"] = base | {"hyb_01": sha("m3")}
    else:
        state["bars"]["a3"] = {"dumps": A3, "pieces": PIECES, "alloc_piece": "pt_reservoirs", "arms": ARMS, "rows": ROWS}
        d["any_route"] = base | {"unified_nrd": sha("any")}
        d["ctl"] = dict(base)
        d["full"] = base | {"rr_view_a": sha("full a"), "rr_view_b": sha("full b")}
        d["partial"] = base | {"rr_view_a": sha("partial a")}
        for c, piece in PIECES.items():
            d[f"hide_{c}"] = dict(base)
            state["logs"][f"hide_{c}"] = f"[TW ray tracing] RR profile off: {piece}\n[K6] kernels: rt_path_unified +gi_twin=rt_path_unified\n"
        d["allocfail"] = dict(base)
        state["logs"]["allocfail"] = "[TW ray tracing] RR profile off: pt_reservoirs\n[K6] kernels: rt_path_unified +gi_twin=rt_path_unified\n"
        state["logs"]["full"] = "[K6] kernels: rt_pt_initial rt_pt_temporal rt_pt_spatial +pt_module set=rr row=medium arm=fc\n"
        state["logs"].update({f"arm_{a}": f"[K6] kernels: rt_pt_initial +pt_module set=rr row=medium arm={a}\n" for a in ARMS})
        state["logs"].update({f"row_{r}": f"[K6] kernels: rt_pt_initial +pt_module set=rr row={r} arm=fc\n" for r in ROWS})
    state["dumps"] = d
    return state


def write(case, state):
    folder = os.path.join(TEMP, case)
    os.makedirs(folder)
    put = lambda name, body: open(os.path.join(folder, name), "w", encoding="utf-8", newline="\n").write(body)
    put("pins.json", json.dumps(state["pins"]))
    put("bars.json", json.dumps(state["bars"]))
    put("job.log", state["joblog"])
    put(f"bridge_{state['build']}.hlsli", state["bridge"])
    bridge_sha = state["bridge_tsv"] or hashlib.sha256(state["bridge"].encode()).hexdigest()
    for b, rows in state["headers"].items():
        rows = rows | ({BRIDGE: (bridge_sha, "500")} if b == state["build"] else {})
        put(f"headers_{b}.tsv", "".join(f"{p}\t{s}\t{n}\n" for p, (s, n) in rows.items()))
    for r, rows in state["dumps"].items():
        put(f"dumps_{r}.tsv", "".join(f"{n}\t{s}\n" for n, s in rows.items()))
    for r, body in state["logs"].items():
        put(f"{r}_helper.log", body)
    return folder


def case(stage, edit=lambda s: None):
    state = copy.deepcopy(GOOD[stage])
    edit(state)
    return state


GOOD = {"u9_0": good("u9_0"), "u9n": good("u9n")}
M0 = ["B3 M6-U9-0 mutant PathRadiance", "B3 M6-U9-0 mutant TraceSurface", "B3 M6-U9-0 outputs"]
H0 = ["B2 H headers u9_0", "B2 H new headers u9_0", "B2 H bridge u9_0"]
I9 = [f"B4 A0000.3 (i) {c}" for c in PIECES] + ["B4 A0000.3 (iii) alloc fail"]
ALL9 = ["B4 A0000.3 (i) no switch", "B4 A0000.3 (ii) partial"] + I9 + [f"B4 A0000.3 (iv) arm {a}" for a in ARMS] + [f"B4 A0000.3 (iv) row {r}" for r in ROWS]


def set_(path, value):
    """An edit that sets state[path[0]][path[1]]... to value."""
    def edit(s):
        node = s
        for key in path[:-1]:
            node = node[key]
        node[path[-1]] = value
    return edit


def both(*edits):
    return lambda s: [e(s) for e in edits]


# case: (stage, edit, {bar: verdict} for the bars that are not PASS, exit code)
CASES = {
    "good_u9_0": ("u9_0", None, {}, 0),
    "good_u9n": ("u9n", None, {}, 0),
    "unpredicted_moved": ("u9_0", set_(["headers", "u9_0", DIR + "rt_reuse.hlsli"], (sha("reuse moved"), "2600")), {H0[0]: "FAIL"}, 1),
    "deleted_header": ("u9_0", lambda s: s["headers"]["u9_0"].pop(DIR + "rt_hybrid_gi.hlsli"), {H0[0]: "FAIL"}, 1),
    "predicted_missing_field": ("u9_0", set_(["bars", "h", "moved", DIR + "rt_path.hlsli", "mutant"], ""), {H0[0]: "INVALID"}, 2),
    "unclassified_header": ("u9_0", both(set_(["headers", "parent", DIR + "rt_new_thing.hlsli"], (sha("x"), "9")),
                                         set_(["headers", "u9_0", DIR + "rt_new_thing.hlsli"], (sha("x"), "9"))), {H0[0]: "INVALID"}, 2),
    "ptdi_changed": ("u9_0", set_(["headers", "u9_0", PTDI], (sha("ptdi edited"), "300")), {H0[0]: "FAIL"}, 1),
    "ptdi_changed_predicted": ("u9_0", both(set_(["headers", "u9_0", PTDI], (sha("ptdi edited"), "300")),
                                            set_(["bars", "h", "moved", PTDI], {"chain": "a", "reason": "b", "dump": "c", "mutant": "d"})), {H0[0]: "FAIL"}, 1),
    "new_unpredicted": ("u9_0", set_(["headers", "u9_0", DIR + "rt_extra.hlsli"], (sha("extra"), "10")), {H0[1]: "FAIL"}, 1),
    "new_count_mismatch": ("u9n", set_(["bars", "h", "new_count"], 9), {"B2 H new headers u9n": "INVALID"}, 2),
    "missing_rab": ("u9_0", set_(["bridge"], bridge(skip=("RAB_GetDuplicationMapCount",))), {H0[2]: "FAIL"}, 1),
    "missing_struct": ("u9_0", set_(["bridge"], bridge(skip=("RAB_PathTracerUserData",))), {H0[2]: "FAIL"}, 1),
    "stub_body_kept": ("u9_0", set_(["bridge"], bridge(stub="RAB_SurfaceEvaluateBrdfPdf")), {H0[2]: "FAIL"}, 1),
    "stub_not_under_define": ("u9_0", set_(["bridge"], bridge(define="SOMETHING_ELSE")), {H0[2]: "FAIL"}, 1),
    "bridge_copy_stale": ("u9_0", set_(["bridge_tsv"], sha("older bridge")), {H0[2]: "INVALID"}, 2),
    "determinism_broken": ("u9_0", set_(["dumps", "parent_rerun", "hyb_03"], sha("nd")),
                           {"W0 u9_0": "UNJUDGED", **{b: "UNJUDGED" for b in M0}}, 3),
    "w0_differs": ("u9_0", set_(["dumps", "u9_0", "hyb_05"], sha("bad")), {"W0 u9_0": "FAIL", M0[2]: "FAIL"}, 1),
    "m6_rr_differs": ("u9_0", set_(["dumps", "u9_0", "unified_rr_b"], sha("bad")), {M0[2]: "FAIL"}, 1),
    "mutant_changes_nothing": ("u9_0", set_(["dumps", "mut_tracesurface", "hyb_01"], sha("dump", "hyb_01")),
                               {M0[1]: "UNJUDGED", M0[2]: "UNJUDGED"}, 3),
    "mutant_unlisted_hybrid": ("u9_0", set_(["dumps", "mut_tracesurface", "hyb_07"], sha("leak")), {M0[1]: "FAIL"}, 1),
    "w0_control_silent": ("u9_0", set_(["dumps", "mut_pathradiance"], {n: sha("dump", n) for n in W0 + RR + A3}),
                          {"W0 u9_0": "UNJUDGED", M0[0]: "UNJUDGED", M0[2]: "UNJUDGED"}, 3),
    "wrong_pin": ("u9_0", lambda s: s.update(joblog=s["joblog"].replace(s["pins"]["builds"]["u9_0"], "14DE7BE4")),
                  {**{b: "INVALID" for b in H0 + M0}, "W0 u9_0": "INVALID"}, 2),
    "wrong_harness": ("u9n", lambda s: s.update(joblog=s["joblog"].replace("harness 1D80247B", "harness C8C19891", 1)),
                      {**{b: "INVALID" for b in ["B2 H headers u9n", "B2 H new headers u9n", "B2 H bridge u9n", "W0 u9n"]}}, 2),
    "missing_headers": ("u9_0", lambda s: s["headers"].pop("u9_0"), {b: "INVALID" for b in H0}, 2),
    "missing_dumps": ("u9_0", lambda s: s["dumps"].pop("parent_rerun"), {**{b: "INVALID" for b in M0}, "W0 u9_0": "INVALID"}, 2),
    "comment_edit_lines": ("u9n", set_(["headers", "u9n", DIR + "rt_path.hlsli"], (sha("path moved"), "4002")), {"B2 H headers u9n": "FAIL"}, 1),
    "any_route_silent": ("u9n", set_(["dumps", "any_route"], {n: sha("dump", n) for n in W0 + RR + A3}), {"W0 u9n": "UNJUDGED"}, 3),
    "switch_ignored": ("u9n", both(set_(["logs", "hide_kernel"], GOOD["u9n"]["logs"]["full"]),
                                   set_(["dumps", "hide_kernel"], dict(GOOD["u9n"]["dumps"]["full"]))), {I9[0]: "FAIL"}, 1),
    "null_pso_hide": ("u9n", set_(["dumps", "hide_buffer", "rr_view_c"], sha("null pso")), {I9[2]: "FAIL"}, 1),
    "two_off_lines": ("u9n", set_(["logs", "hide_omm"], "[TW ray tracing] RR profile off: rt_pt_initial_omm\n" * 2
                                  + "[K6] kernels: rt_path_unified +gi_twin=rt_path_unified\n"), {I9[1]: "FAIL"}, 1),
    "off_line_wrong_piece": ("u9n", set_(["logs", "hide_format"], "[TW ray tracing] RR profile off: rt_pt_spatial\n"), {I9[3]: "FAIL"}, 1),
    "arm_switch_ignored": ("u9n", lambda s: s["logs"].update({f"arm_{a}": s["logs"]["arm_fc"] for a in ARMS}),
                           {f"B4 A0000.3 (iv) arm {a}": "FAIL" for a in ARMS if a != "fc"}, 1),
    "row_not_logged": ("u9n", set_(["logs", "row_near"], "[K6] kernels: rt_pt_initial +pt_module set=rr row=medium arm=fc\n"),
                       {"B4 A0000.3 (iv) row near": "FAIL"}, 1),
    "partial_equals_full": ("u9n", set_(["dumps", "partial"], dict(GOOD["u9n"]["dumps"]["full"])), {"B4 A0000.3 (ii) partial": "FAIL"}, 1),
    "partial_equals_ctl": ("u9n", set_(["dumps", "partial"], dict(GOOD["u9n"]["dumps"]["ctl"])), {"B4 A0000.3 (ii) partial": "FAIL"}, 1),
    "full_vacuous": ("u9n", set_(["dumps", "full"], dict(GOOD["u9n"]["dumps"]["ctl"])),
                     {"B4 A0000.3 (i) no switch": "UNJUDGED", **{b: "UNJUDGED" for b in I9}}, 3),
    "full_no_module": ("u9n", set_(["logs", "full"], "[K6] kernels: rt_path_unified +gi_twin=rt_path_unified\n"),
                       {"B4 A0000.3 (i) no switch": "FAIL"}, 1),
    "alloc_runs_module": ("u9n", set_(["logs", "allocfail"], "[TW ray tracing] RR profile off: pt_reservoirs\n"
                                      "[K6] kernels: rt_pt_initial +pt_module set=rr row=medium arm=fc\n"), {I9[4]: "FAIL"}, 1),
    "missing_row_log": ("u9n", lambda s: s["logs"].pop("row_lean"), {b: "INVALID" for b in ALL9}, 2),
}

failed = 0
for name, (stage, edit, expected, code) in CASES.items():
    folder = write(name, case(stage, edit or (lambda s: None)))
    result = subprocess.run([sys.executable, "-I", JUDGE, os.path.join(folder, "pins.json"), os.path.join(folder, "bars.json"), folder],
                            capture_output=True, text=True)
    got = {}
    for line in result.stdout.splitlines():
        word, _, rest = line.partition(" ")
        if word in ("PASS", "FAIL", "INVALID", "UNJUDGED"):
            got[rest.strip().split(": ", 1)[0]] = word
    want = {bar: expected.get(bar, "PASS") for bar in got} | expected
    ok = got == want and result.returncode == code and len(got) >= 7
    failed += not ok
    print(f"{'ok' if ok else 'WRONG':5} {name}: exit {result.returncode} (want {code})"
          + ("" if ok else f"; got {got}; want {want}\n{result.stdout}{result.stderr}"))
print(f"{len(CASES) - failed} of {len(CASES)} cases as expected")
sys.exit(1 if failed else 0)
