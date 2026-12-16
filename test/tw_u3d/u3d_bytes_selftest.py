"""Self-test of u3d_judge_bytes.py: a planted good job per stage (u9_0, u9n: every bar PASS) and one planted edit per case,
including key-blind builds (a hidden-piece switch or an arm switch the build ignores) and mutants that must fire.
Fix-round cases (Fable S6, S15, N6, N7, M3; Opus A1, M2): the judged set is the compiled kernel headers (Dxc -Fh), the
three PT bodies' #if polarity, comment edits judged on the comment-stripped code, PT DI's bridge source, W0's count and
minimum, the silent partial mutant, hab's mode lines and the one run rule, the file pins. The fix check's follow-ups
(opus_u3d_judge_fix_check_1216.md section 4): the ATN switch-off path b4_iii_unjudged (a judge copy with one
u3d_common.ATN line replaced, u3d_selftest_copy.py), F1 (b4_all_leave_early, b4_leave_differs, b4_no_run_frames), F7
(no_job_pin); MUTANTS: one judge edit a fix, each must turn >= 1 of its cases WRONG (killed).

Usage: python -I -B u3d_bytes_selftest.py <empty temp folder>
Exit 0 when every case gives its expected verdict per bar line and its exit code and every mutant is killed.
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
DIR = "src/games/twattila/dlaa_helper/"
BRIDGE = DIR + "rt_rtxdi_pt_bridge.hlsli"
PTDI = DIR + "rt_rtxdi_bridge.hlsli"
PATH_SRC = DIR + "rt_path.hlsli"
W0 = ["unified_nrd", "unified_none"] + [f"hyb_{i:02}" for i in range(1, 13)]
RR = ["unified_rr_a", "unified_rr_b"]
A3 = ["rr_view_a", "rr_view_b", "rr_view_c"]
PIECES = {"kernel": "rt_pt_spatial", "omm": "rt_pt_initial_omm", "buffer": "pt_smoothed_map_1", "format": "typed_load_format"}
ARMS, ROWS = ["fc", "s", "0", "u", "t", "i"], ["medium", "matched", "near", "lean", "raytraced", "basic"]
NEW9N = [f"rt_pt_{k}.h" for k in ("initial", "temporal", "spatial", "dupcount", "smooth", "final", "initial_omm", "temporal_omm",
                                   "spatial_omm", "select")]
REAL = {"RAB_LightSampleSolidAnglePdf": "float RAB_LightSampleSolidAnglePdf(RAB_LightSample s) {\n  return s.solid_angle_pdf;\n}\n",
        "RAB_SurfaceEvaluateBrdfPdf": "float RAB_SurfaceEvaluateBrdfPdf(RAB_Surface s, float3 d) {\n  return saturate(dot(s.normal, d)) / 3.14159265f;\n}\n",
        "RAB_SurfaceImportanceSampleBrdf": "bool RAB_SurfaceImportanceSampleBrdf(RAB_Surface s, inout RTXDI_RandomSamplerState rng, out float3 d) {\n"
                                           "  d = SampleCosine(s.normal, RTXDI_GetNextRandom(rng));  // cosine lobe\n  return true;\n}\n"}
OTHER = ("RAB_PathTrace", "RAB_GetMISWeightForNEE", "RAB_GetConservativeVisibility", "RAB_GetDuplicationMapCount",
         "RAB_GetPTSampleTargetPdfForSurface", "RAB_LastBounceDenoiserCallback", "RAB_ReconnectionDenoiserCallback",
         "RAB_GetNeighborSelectionSurface", "RAB_PathTracerUserDataSetPathType")
PATH_PARENT = "float3 PathRadiance(RAB_Surface s) {  // the GI stream\n  return Trace(s);\n}\n/* bounce rule */\nstatic const uint N = 4;\n"
PATH_COMMENT = "float3 PathRadiance(RAB_Surface s) {  // the GI stream (R-1865: the module's bridge calls it)\n  return Trace(s);\n}\n/* bounce */\nstatic const uint N = 4;\n"


def sha(*parts):
    return hashlib.sha256("|".join(map(str, parts)).encode()).hexdigest()


def sha8(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()[:8].upper()


def bridge(skip=(), stub=None, open_="#ifdef RTXDI_PT_BRIDGE\n", close="#endif\n"):
    """A planted bridge: OTHER as one-line functions, the struct, and the three PT bodies inside open_ ... close."""
    body = "struct RAB_PathTracerUserData {\n  uint path_type;\n};\n" if "RAB_PathTracerUserData" not in skip else ""
    body += "".join(f"float {n}(RAB_Surface s) {{\n  return PathRadiance(s).x;\n}}\n" for n in OTHER if n not in skip)
    body += "float caller(RAB_Surface s) {\n  return RAB_GetDuplicationMapCount(s);\n}\n"  # a call is no definition
    real = "".join(f"float {n}(RAB_Surface s) {{ return 0.f; }}\n" if n == stub else REAL[n] for n in REAL if n not in skip)
    return f"// PT bridge\n{body}{open_}{real}{close}"


def mode(tail, frame=12, word="enters"):
    """hab's mode line (rt_d3d12.hpp:6919-6920 at 639058461)."""
    return f"[TW ray tracing] Unified mode GI {word} at frame {frame}: {tail}.\n"


TWIN = mode("rt_path_one_unified rt_reuse_unified +gi_twin=rt_path_one_unified")
MODULE = lambda row="medium", arm="fc", frame=12: mode(f"rt_pt_initial rt_pt_temporal rt_pt_spatial +pt_module set=rr row={row} arm={arm}", frame)  # noqa: E731


def good(stage):
    build = "u9_0" if stage == "u9_0" else "u3d"
    parent_h = {"rt_path.h": (sha("path"), "4000"), "rt_reuse.h": (sha("reuse"), "2600"), "rt_reuse_boil.h": (sha("gi"), "900"),
                "rt_path_unified.h": (sha("unified"), "40"), "rt_path_rr_twin.h": (sha("rr twin"), "40"), "rt_rtxdi_di.h": (sha("ptdi"), "300")}
    build_h = dict(parent_h)
    h = {"classes": {"ptdi": ["rt_rtxdi_*"], "hybrid": ["rt_path.h", "rt_reuse.h", "rt_reuse_boil.h"],
                     "twin_nonrr": ["rt_path_unified*"], "unjudged": ["rt_path_rr*"]},
         "moved": {}, "comment_edits": [], "bridge": BRIDGE, "pt_define": "RTXDI_PT_BRIDGE", "ptdi_header": PTDI, "new": [], "new_count": 0}
    if stage == "u9_0":
        build_h["rt_path.h"] = (sha("path moved"), "4010")
        h["moved"] = {"rt_path.h": {"chain": "rt_path.cs_6_5.hlsl > rt_path.hlsli", "reason": "PathRadiance entry under a define",
                                    "dump": "unified_nrd", "mutant": "MUTANT_BRIDGE_PATHRADIANCE changes unified_nrd"}}
    else:
        h.update(comment_edits=[PATH_SRC], new=NEW9N, new_count=10)
    build_h.update({n: (sha("new", n), "200") for n in h["new"]})
    builds = ["parent", build] + (["mut_pathradiance_pathradiance", "mut_pathradiance_tracesurface"] if stage == "u9_0" else
                                  ["ctl_any_route", "ctl", "mut_partial"])
    state = {"stage": stage, "build": build,
             "src": {("parent", PTDI): "// PT DI's bridge\nfloat RAB_LightSampleSolidAnglePdf(RAB_LightSample s) { return 0.f; }\n",
                     ("parent", PATH_SRC): PATH_PARENT, (build, BRIDGE): bridge(), (build, PATH_SRC): PATH_COMMENT if stage == "u9n" else PATH_PARENT},
             "pins": {"builds": {b: sha("pin", b)[:8].upper() for b in builds}, "harness": "1D80247B", "dlssd": "B49435AE", "no_rr": []},
             "bars": {"stage": stage, "build": build, "w0": {"dumps": W0, "count": len(W0),
                                                             "control": "mut_pathradiance_pathradiance" if stage == "u9_0" else "ctl_any_route"}, "h": h},
             "headers": {"parent": parent_h, build: build_h}, "logs": {}, "file_pins": None}
    state["src"][(build, PTDI)] = state["src"][("parent", PTDI)]
    state["joblog"] = "".join(f"21:00:00 pin {b} helper {state['pins']['builds'][b]} harness 1D80247B dlssd B49435AE\n" for b in builds) + \
        "21:00:00 pin job bytes_job.ps1 C0FFEE01\n"  # F7
    base = {n: sha("dump", n) for n in W0 + RR + A3}
    d = {r: dict(base) for r in ("parent", "parent_rerun", build)}
    if stage == "u9_0":
        state["bars"]["m6"] = {"rr_dumps": RR, "mutants": {
            "mut_pathradiance_pathradiance": {"function": "PathRadiance", "differ": ["unified_nrd", "unified_none", "unified_rr_a", "unified_rr_b"]},
            "mut_pathradiance_tracesurface": {"function": "TraceSurface", "differ": ["unified_nrd", "unified_rr_a", "hyb_01"]}}}
        d["mut_pathradiance_pathradiance"] = base | {"unified_nrd": sha("m1"), "unified_rr_a": sha("m2")}
        d["mut_pathradiance_tracesurface"] = base | {"hyb_01": sha("m3")}
    else:
        state["bars"]["a3"] = {"dumps": A3, "pieces": PIECES, "alloc_piece": "pt_reservoirs", "arms": ARMS, "rows": ROWS}
        state["bars"]["run_frames"] = 100  # F1: B4's runs' mode-frame count
        d["ctl_any_route"] = base | {"unified_nrd": sha("any")}
        d["ctl"] = dict(base)
        d["full"] = base | {"rr_view_a": sha("full a"), "rr_view_b": sha("full b")}
        d["partial"] = base | {"rr_view_a": sha("partial a")}
        for c, piece in PIECES.items():
            d[f"hide_{c}"] = dict(base)
            state["logs"][f"hide_{c}"] = f"[TW ray tracing] RR profile off: {piece}\n" + TWIN
        d["allocfail"] = dict(base)
        state["logs"]["allocfail"] = "[TW ray tracing] RR profile off: pt_reservoirs\n" + TWIN
        state["logs"]["full"] = "[TW ray tracing] Unified mode GI waits at frame 0: no primary.\n" + MODULE()
        state["logs"].update({f"arm_{a}": MODULE(arm=a) for a in ARMS})
        state["logs"].update({f"row_{r}": MODULE(row=r) for r in ROWS})
    state["dumps"] = d
    return state


def write(case, state):
    folder = os.path.join(TEMP, case)
    os.makedirs(folder)
    put = lambda name, body: open(os.path.join(folder, name), "w", encoding="utf-8", newline="\n").write(body)  # noqa: E731
    put("pins.json", json.dumps(state["pins"]))
    put("bars.json", json.dumps(state["bars"]))
    for (tree, path), body in state["src"].items():
        if body is not None:
            os.makedirs(os.path.join(folder, f"src_{tree}", *path.split("/")[:-1]), exist_ok=True)
            put(os.path.join(f"src_{tree}", *path.split("/")), body)
    for b, rows in state["headers"].items():
        put(f"headers_{b}.tsv", "".join(f"{p}\t{s}\t{n}\n" for p, (s, n) in rows.items()))
    for r, rows in state["dumps"].items():
        put(f"dumps_{r}.tsv", "".join(f"{n}\t{s}\n" for n, s in rows.items()))
    for r, body in state["logs"].items():
        put(f"{r}_helper.log", body)
    pins = "".join(f"21:00:00 pin judge {f} {sha8(os.path.join(HERE, f))}\n" for f in ("u3d_judge_bytes.py", "u3d_common.py"))
    pins += "".join(f"21:00:00 pin {k} {sha8(os.path.join(folder, f'{k}.json'))}\n" for k in ("bars", "pins"))
    put("job.log", (state["file_pins"](pins) if state["file_pins"] else pins) + state["joblog"])
    return folder


def case(stage, edit=lambda s: None):
    state = copy.deepcopy(GOOD[stage])
    edit(state)
    return state


GOOD = {"u9_0": good("u9_0"), "u9n": good("u9n")}
M0 = ["B3 M6-U9-0 mutant PathRadiance", "B3 M6-U9-0 mutant TraceSurface", "B3 M6-U9-0 outputs"]
H0 = ["B2 H headers u9_0", "B2 H new headers u9_0", "B2 H bridge u9_0", "B2 H sources u9_0"]
HN = ["B2 H headers u3d", "B2 H new headers u3d", "B2 H bridge u3d", "B2 H sources u3d"]
I9 = [f"B4 A0000.3 (i) {c}" for c in PIECES] + ["B4 A0000.3 (iii) alloc fail"]
IV = [f"B4 A0000.3 (iv) arm {a}" for a in ARMS] + [f"B4 A0000.3 (iv) row {r}" for r in ["matched", "near", "lean", "raytraced", "basic", "medium"]]
ALL9 = ["B4 A0000.3 (i) no switch", "B4 A0000.3 (ii) partial"] + I9 + IV
EVERY = {"u9_0": H0 + ["W0 u9_0"] + M0, "u9n": HN + ["W0 u3d"] + ALL9}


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


def all_(stage, word="INVALID", skip=()):
    return {b: word for b in EVERY[stage] if b not in skip}


# case: (stage, edit, {bar: verdict} for the bars that are not PASS, exit code[, text the output must hold])
CASES = {
    "good_u9_0": ("u9_0", None, {}, 0),
    "good_u9n": ("u9n", None, {}, 0, "INFO     B4 A0000.3 (iii) twin clause"),  # N7 / reading 9: printed, ATN 7.6
    "unpredicted_moved": ("u9_0", set_(["headers", "u9_0", "rt_reuse.h"], (sha("reuse moved"), "2600")), {H0[0]: "FAIL"}, 1),
    "deleted_header": ("u9_0", lambda s: s["headers"]["u9_0"].pop("rt_reuse_boil.h"), {H0[0]: "FAIL"}, 1),
    "predicted_missing_field": ("u9_0", set_(["bars", "h", "moved", "rt_path.h", "mutant"], ""), {H0[0]: "INVALID"}, 2),
    "unclassified_header": ("u9_0", both(set_(["headers", "parent", "rt_new_thing.h"], (sha("x"), "9")),
                                         set_(["headers", "u9_0", "rt_new_thing.h"], (sha("x"), "9"))), {H0[0]: "INVALID"}, 2),
    "ptdi_changed": ("u9_0", set_(["headers", "u9_0", "rt_rtxdi_di.h"], (sha("ptdi edited"), "300")), {H0[0]: "FAIL"}, 1),
    "ptdi_changed_predicted": ("u9_0", both(set_(["headers", "u9_0", "rt_rtxdi_di.h"], (sha("ptdi edited"), "300")),
                                            set_(["bars", "h", "moved", "rt_rtxdi_di.h"], {"chain": "a", "reason": "b", "dump": "c", "mutant": "d"})), {H0[0]: "FAIL"}, 1),
    "new_unpredicted": ("u9_0", set_(["headers", "u9_0", "rt_extra.h"], (sha("extra"), "10")), {H0[1]: "FAIL"}, 1),
    "new_count_mismatch": ("u9n", set_(["bars", "h", "new_count"], 9), {HN[1]: "INVALID"}, 2),
    "missing_rab": ("u9_0", set_(["src", ("u9_0", BRIDGE)], bridge(skip=("RAB_GetDuplicationMapCount",))), {H0[2]: "FAIL"}, 1),
    "missing_struct": ("u9_0", set_(["src", ("u9_0", BRIDGE)], bridge(skip=("RAB_PathTracerUserData",))), {H0[2]: "FAIL"}, 1),
    "stub_body_kept": ("u9_0", set_(["src", ("u9_0", BRIDGE)], bridge(stub="RAB_SurfaceEvaluateBrdfPdf")), {H0[2]: "FAIL"}, 1),
    "stub_not_under_define": ("u9_0", set_(["src", ("u9_0", BRIDGE)], bridge(open_="#ifdef SOMETHING_ELSE\n")), {H0[2]: "FAIL"}, 1),
    "bridge_copy_missing": ("u9_0", set_(["src", ("u9_0", BRIDGE)], None), {H0[2]: "INVALID"}, 2),
    "determinism_broken": ("u9_0", set_(["dumps", "parent_rerun", "hyb_03"], sha("nd")),
                           {"W0 u9_0": "UNJUDGED", **{b: "UNJUDGED" for b in M0}}, 3),
    "w0_differs": ("u9_0", set_(["dumps", "u9_0", "hyb_05"], sha("bad")), {"W0 u9_0": "FAIL", M0[2]: "FAIL"}, 1),
    "m6_rr_differs": ("u9_0", set_(["dumps", "u9_0", "unified_rr_b"], sha("bad")), {M0[2]: "FAIL"}, 1),
    "mutant_changes_nothing": ("u9_0", set_(["dumps", "mut_pathradiance_tracesurface", "hyb_01"], sha("dump", "hyb_01")),
                               {M0[1]: "UNJUDGED", M0[2]: "UNJUDGED"}, 3),
    "mutant_unlisted_hybrid": ("u9_0", set_(["dumps", "mut_pathradiance_tracesurface", "hyb_07"], sha("leak")), {M0[1]: "FAIL"}, 1),
    "w0_control_silent": ("u9_0", set_(["dumps", "mut_pathradiance_pathradiance"], {n: sha("dump", n) for n in W0 + RR + A3}),
                          {"W0 u9_0": "UNJUDGED", M0[0]: "UNJUDGED", M0[2]: "UNJUDGED"}, 3),
    "wrong_pin": ("u9_0", lambda s: s.update(joblog=s["joblog"].replace(s["pins"]["builds"]["u9_0"], "14DE7BE4")),
                  {**{b: "INVALID" for b in H0 + M0}, "W0 u9_0": "INVALID"}, 2),
    "wrong_harness": ("u9n", lambda s: s.update(joblog=s["joblog"].replace("harness 1D80247B", "harness C8C19891", 1)),
                      {**{b: "INVALID" for b in HN}, "W0 u3d": "INVALID"}, 2),
    "missing_headers": ("u9_0", lambda s: s["headers"].pop("u9_0"), {H0[0]: "INVALID", H0[1]: "INVALID"}, 2),
    "missing_dumps": ("u9_0", lambda s: s["dumps"].pop("parent_rerun"), {**{b: "INVALID" for b in M0}, "W0 u9_0": "INVALID"}, 2),
    "any_route_silent": ("u9n", set_(["dumps", "ctl_any_route"], {n: sha("dump", n) for n in W0 + RR + A3}), {"W0 u3d": "UNJUDGED"}, 3),
    "switch_ignored": ("u9n", both(set_(["logs", "hide_kernel"], GOOD["u9n"]["logs"]["full"]),
                                   set_(["dumps", "hide_kernel"], dict(GOOD["u9n"]["dumps"]["full"]))), {I9[0]: "FAIL"}, 1),
    "null_pso_hide": ("u9n", set_(["dumps", "hide_buffer", "rr_view_c"], sha("null pso")), {I9[2]: "FAIL"}, 1),
    "two_off_lines": ("u9n", set_(["logs", "hide_omm"], "[TW ray tracing] RR profile off: rt_pt_initial_omm\n" * 2 + TWIN), {I9[1]: "FAIL"}, 1),
    "off_line_wrong_piece": ("u9n", set_(["logs", "hide_format"], "[TW ray tracing] RR profile off: rt_pt_spatial\n" + TWIN), {I9[3]: "FAIL"}, 1),
    "arm_switch_ignored": ("u9n", lambda s: s["logs"].update({f"arm_{a}": s["logs"]["arm_fc"] for a in ARMS}),
                           {f"B4 A0000.3 (iv) arm {a}": "FAIL" for a in ARMS if a != "fc"}, 1),
    "row_not_logged": ("u9n", set_(["logs", "row_near"], MODULE()), {"B4 A0000.3 (iv) row near": "FAIL"}, 1),
    # S15: a mutant equal to ctl or to the full profile did not fire (was FAIL before the fix round)
    "partial_equals_full": ("u9n", set_(["dumps", "partial"], dict(GOOD["u9n"]["dumps"]["full"])), {"B4 A0000.3 (ii) partial": "UNJUDGED"}, 3),
    "partial_equals_ctl": ("u9n", set_(["dumps", "partial"], dict(GOOD["u9n"]["dumps"]["ctl"])), {"B4 A0000.3 (ii) partial": "UNJUDGED"}, 3),
    "full_vacuous": ("u9n", set_(["dumps", "full"], dict(GOOD["u9n"]["dumps"]["ctl"])),
                     {"B4 A0000.3 (i) no switch": "UNJUDGED", **{b: "UNJUDGED" for b in I9}}, 3),
    "full_no_module": ("u9n", set_(["logs", "full"], TWIN), {"B4 A0000.3 (i) no switch": "FAIL"}, 1),
    "alloc_runs_module": ("u9n", set_(["logs", "allocfail"], "[TW ray tracing] RR profile off: pt_reservoirs\n" + MODULE()), {I9[4]: "FAIL"}, 1),
    "missing_row_log": ("u9n", lambda s: s["logs"].pop("row_lean"), {b: "INVALID" for b in ALL9}, 2),
    # fix round: H on compiled headers, polarity, comment edits, PT DI's source (S6 (a)-(e))
    "comment_edit_lines": ("u9n", set_(["src", ("u3d", PATH_SRC)], PATH_COMMENT + "// one more line\n"), {HN[3]: "FAIL"}, 1),
    "comment_edit_code": ("u9n", set_(["src", ("u3d", PATH_SRC)], PATH_COMMENT.replace("N = 4", "N = 5")), {HN[3]: "FAIL"}, 1),  # S6 (d)
    "comment_edit_string": ("u9n", set_(["src", ("u3d", PATH_SRC)], PATH_COMMENT.replace("Trace(s);", 'Trace(s, "//x");')), {HN[3]: "FAIL"}, 1),
    "comment_edit_compiled": ("u9n", set_(["bars", "h", "comment_edits"], [PATH_SRC, "rt_path.h"]), {HN[0]: "INVALID", HN[3]: "INVALID"}, 2),
    "comment_edit_copy_missing": ("u9n", set_(["src", ("parent", PATH_SRC)], None), {HN[3]: "INVALID"}, 2),
    "ptdi_source_changed": ("u9_0", set_(["src", ("u9_0", PTDI)], "// PT DI's bridge\nfloat RAB_LightSampleSolidAnglePdf(RAB_LightSample s) { return s.pdf; }\n"),
                            {H0[3]: "FAIL"}, 1),  # S6 (b) / (e)
    "ptdi_source_missing": ("u9_0", set_(["src", ("u9_0", PTDI)], None), {H0[3]: "INVALID"}, 2),
    "stub_under_ifndef": ("u9_0", set_(["src", ("u9_0", BRIDGE)], bridge(open_="#ifndef RTXDI_PT_BRIDGE\n")), {H0[2]: "FAIL"}, 1),  # S6 (c)
    "stub_in_else_of_ifdef": ("u9_0", set_(["src", ("u9_0", BRIDGE)], bridge(open_="#ifdef RTXDI_PT_BRIDGE\n#else\n")), {H0[2]: "FAIL"}, 1),
    "stub_if_not_defined": ("u9_0", set_(["src", ("u9_0", BRIDGE)], bridge(open_="#if !defined(RTXDI_PT_BRIDGE)\n")), {H0[2]: "FAIL"}, 1),
    "stub_in_else_of_ifndef": ("u9_0", set_(["src", ("u9_0", BRIDGE)], bridge(open_="#ifndef RTXDI_PT_BRIDGE\n#else\n")), {}, 0),
    "stub_if_defined": ("u9_0", set_(["src", ("u9_0", BRIDGE)], bridge(open_="#if defined(RTXDI_PT_BRIDGE) && RTXDI_PT\n")), {}, 0),
    # fix round: W0's count and minimum (N6, M3)
    "w0_count_mismatch": ("u9_0", set_(["bars", "w0", "count"], 15), {"W0 u9_0": "INVALID"}, 2),
    "w0_too_few": ("u9_0", both(set_(["bars", "w0", "dumps"], W0[:13]), set_(["bars", "w0", "count"], 13)), {"W0 u9_0": "INVALID"}, 2),
    # fix round: B4 logs (M2, S1, A1, M3)
    "bars_drop_basic": ("u9n", both(set_(["bars", "a3", "rows"], ROWS[:-1]), lambda s: s["logs"].pop("row_basic")), {b: "INVALID" for b in ALL9}, 2),
    "hide_twin_unnamed": ("u9n", set_(["logs", "hide_omm"], "[TW ray tracing] RR profile off: rt_pt_initial_omm\n" + mode("rt_path_one_unified")),
                          {I9[1]: "FAIL"}, 1),
    "full_reentry": ("u9n", set_(["logs", "full"], MODULE() + mode("no primary", 30, "leaves") + MODULE(frame=31)), {b: "INVALID" for b in ALL9}, 2),
    "entry_differs": ("u9n", set_(["logs", "hide_buffer"], "[TW ray tracing] RR profile off: pt_smoothed_map_1\n" + TWIN.replace("frame 12", "frame 13")),
                      {b: "INVALID" for b in ALL9}, 2),
    "arm_line_no_arm": ("u9n", set_(["logs", "arm_s"], MODULE(arm="s").replace(" arm=s", "")), {b: "INVALID" for b in ALL9}, 2),
    "arm_extra_token": ("u9n", set_(["logs", "arm_u"], MODULE(arm="u").replace("arm=u.", "arm=u +paired.")), {}, 0),
    "arm_later_off_line": ("u9n", set_(["logs", "arm_t"], MODULE(arm="t") + "[TW ray tracing] RR profile off: pt_reservoirs\n"),
                           {b: "INVALID" for b in ALL9}, 2),
    "old_k6_logs": ("u9n", set_(["logs", "full"], "[K6] kernels: rt_pt_initial +pt_module set=rr row=medium arm=fc\n"), {b: "INVALID" for b in ALL9}, 2),
    # fix round: file pins (S5), build keys (N1), crash (N3)
    "no_judge_pin": ("u9n", set_(["file_pins"], lambda p: "".join(x for x in p.splitlines(True) if "u3d_judge_bytes" not in x)), all_("u9n"), 2),
    "bars_pin_wrong": ("u9_0", set_(["file_pins"], lambda p: p.replace("pin bars ", "pin bars 0BADC0DE x")), all_("u9_0"), 2),
    "old_build_key": ("u9n", lambda s: s["pins"]["builds"].update(partial=s["pins"]["builds"].pop("mut_partial")) or
                      s.update(joblog=s["joblog"].replace("pin mut_partial ", "pin partial ")), {b: "INVALID" for b in ALL9}, 2),
    "crash_bad_bars": ("u9_0", set_(["bars", "w0", "dumps"], 5), {}, 2, "INVALID  judge: crash"),
    # ---- the fix check's follow-ups (opus_u3d_judge_fix_check_1216.md section 4) ----
    "b4_iii_unjudged": ("u9n", None, {"B4 A0000.3 (iii) twin clause": "UNJUDGED"}, 3),  # ATN Q-J6 off (JUDGE_EDITS)
    "b4_all_leave_early": ("u9n", lambda s: s["logs"].update({r: b + mode("no primary", 30, "leaves") for r, b in s["logs"].items()}),
                           {b: "INVALID" for b in ALL9}, 2),  # F1: every run leaves at 30, inside its 100 mode frames
    "b4_leave_differs": ("u9n", lambda s: s["logs"].update(full=s["logs"]["full"] + mode("no primary", 200, "leaves")),
                         {b: "INVALID" for b in ALL9}, 2),  # F1: one first leaves frame a cell
    "b4_no_run_frames": ("u9n", lambda s: s["bars"].pop("run_frames"), {b: "INVALID" for b in ALL9}, 2),  # F1
    "no_job_pin": ("u9_0", lambda s: s.update(joblog=s["joblog"].replace("21:00:00 pin job bytes_job.ps1 C0FFEE01\n", "")), all_("u9_0"), 2),  # F7
}
JUDGE_EDITS = {"b4_iii_unjudged": [sc.atn("b4_iii_twin_clause", '"INFO"', '"UNJUDGED"')]}  # case: edits of its judge copy
# mutant: (judge edits, the cases that must kill it); one a follow-up fix (F11: "a mutant per fix that the new cases kill")
MUTANTS = {
    "F1_side_frames_ignored": ([("u3d_common.py", "return counts.get(run) if isinstance(counts, dict) else counts", "return 1")], ("b4_all_leave_early",)),
    "F1_leaves_not_compared": ([("u3d_common.py", '''for i, what in ((0, "entry frames"), (1, "first 'leaves' frames (mode-frame counts)"))''',
                                 '''for i, what in ((0, "entry frames"),)''')], ("b4_leave_differs",)),
    "F1_count_optional": ([("u3d_common.py", "    problems += [] if counted else [", "    problems += [] if True else [")], ("b4_no_run_frames",)),
    "F7_job_pin_optional": ([("u3d_common.py", "problems += [] if jobs else [", "problems += [] if True else [")], ("no_job_pin",)),
}



def check(name, folder, judge):
    """(as expected, detail) of one case's job folder judged by the judge files in `judge`."""
    stage, _, expected, code, *must = CASES[name]
    result = subprocess.run([sys.executable, "-I", "-B", os.path.join(judge, "u3d_judge_bytes.py"), os.path.join(folder, "pins.json"),
                             os.path.join(folder, "bars.json"), folder], capture_output=True, text=True)
    got = {}
    for line in result.stdout.splitlines():
        word, _, rest = line.partition(" ")
        if word in ("PASS", "FAIL", "INVALID", "UNJUDGED"):
            got[rest.strip().split(": ", 1)[0]] = word
    want = {bar: "PASS" for bar in EVERY[stage]} | expected if not name.startswith("crash") else {b: "PASS" for b in got} | {"judge": "INVALID"}
    ok = got == want and result.returncode == code and all(m in result.stdout for m in must)
    return ok, f"exit {result.returncode} (want {code})" + (
        "" if ok else f"; differs {[(b, got.get(b), want.get(b)) for b in sorted(set(got) | set(want)) if got.get(b) != want.get(b)]}\n"
                      f"{result.stdout}{result.stderr[-800:]}")


failed, folders = 0, {}
for name, (stage, edit, *_) in CASES.items():
    folders[name] = write(name, case(stage, edit or (lambda s: None)))
    ok, detail = check(name, folders[name], sc.judge_copy(HERE, folders[name], JUDGE_EDITS[name]) if name in JUDGE_EDITS else HERE)
    failed += not ok
    print(f"{'ok' if ok else 'WRONG':5} {name}: {detail}")
survived = 0
for mutant, (edits, cases) in MUTANTS.items():
    killed = []
    for name in cases:
        folder = sc.mutant_folder(folders[name], mutant)
        killed += [] if check(name, folder, sc.judge_copy(HERE, folder, JUDGE_EDITS.get(name, []) + edits))[0] else [name]
    survived += not killed
    print(f"{'ok' if killed else 'WRONG':5} mutant {mutant}: " + (f"killed by {killed}" if killed else f"SURVIVED {list(cases)}"))
print(f"{len(CASES) - failed} of {len(CASES)} cases as expected; {len(MUTANTS) - survived} of {len(MUTANTS)} mutants killed")
sys.exit(1 if failed or survived else 0)
