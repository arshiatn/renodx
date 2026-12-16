"""U3d byte judge: B2 (H), W0, B3 (M6-U9-0), B4 (A0000.3, module form) of b_u3d_1215.md (5.1, 5.2; code plan 3.1 / 3.2).

Usage: python -I u3d_judge_bytes.py <pins.json> <bars.json> <job folder>
The bars file is pinned by sha before data (5.0) and printed with the pins file's sha8. Its "stage" picks the bars:
  u9_0: B2 H, W0 (control = MUTANT_BRIDGE_PATHRADIANCE, 5.1 "On the U9-0 build"), B3 M6-U9-0;
  u9n:  B2 H, W0 (control = CONTROL_RR_PROFILE_ANY_ROUTE), B4 A0000.3 (i)-(iv).
Exit codes and line form: u3d_common.py (0 PASS, 1 FAIL, 2 INVALID, 3 UNJUDGED).

bars.json (all names fixed before data):
  "stage": "u9_0" | "u9n"; "build": the build under test (a key of pins.json "builds"); "parent" is always "parent".
  "w0": {"dumps": [W0's names: unified NRD + no-denoiser routes and W0-a's 12 hybrid modes], "control": <build>}
  "h": {"classes": {<class>: [fnmatch patterns of repo paths]} (first match wins; every parent header needs one;
        judged classes "hybrid", "twin_nonrr", "ptdi"; others, e.g. "unjudged", are listed and not judged),
        "moved": {<repo path>: {"chain", "reason", "dump", "mutant"}} (target: none; four non-empty fields each),
        "new": [<repo path>, ...], "new_count": <int> (E 9: 6 kernels + 3 _omm twins, + the selection kernel),
        "comment_edits": [<repo path>, ...] (sha may change, the line count may not),
        "bridge": <repo path of rt_rtxdi_pt_bridge.hlsli>, "pt_define": <the define of the three PT bodies>,
        "ptdi_header": <repo path of rt_rtxdi_bridge.hlsli>}
  "m6" (u9_0): {"rr_dumps": [the unified RR route's dumps (the twin)],
        "mutants": {<build>: {"function": <name>, "differ": [dumps of routes that compile it]}}} (one build a function)
  "a3" (u9n): {"dumps": [...], "pieces": {"kernel"|"omm"|"buffer"|"format": <piece>}, "alloc_piece": <buffer piece>,
        "arms": [...], "rows": [...]}
Job folder:
  headers_<build>.tsv, headers_parent.tsv: "<repo path>\t<sha256>\t<line count>" a header of the built tree.
  bridge_<build>.hlsli: the built tree's copy of h.bridge (its sha256 must be the tsv's row).
  dumps_<run>.tsv (u3d_common.py): runs parent, parent_rerun (D-18: the parent run twice), <build>, the control and
    each mutant build (u9_0); ctl (the CONTROL_RR_PROFILE_OFF build, same seeds), full (the build, no switch),
    hide_<class> (RENODX_TW_TEST_NO_PT_MODULE=<piece>), partial (MUTANT_PROFILE_PARTIAL, smoothed-map pass hidden),
    allocfail (the forced module-buffer allocation failure) (u9n).
  <run>_helper.log for full, hide_<class>, allocfail, arm_<arm>, row_<row> (u9n).
"""
import fnmatch
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from u3d_common import Verdicts, dumps, kernel_lines, load_pins, pin_problems, sha256_file, text  # noqa: E402

# 3.1's bridge list; the three PT DI stubs the module calls (hab rt_rtxdi_bridge.hlsli:109, :115, :116) need real bodies.
RAB = ("RAB_PathTrace", "RAB_PathTracerUserData", "RAB_PathTracerUserDataSetPathType", "RAB_GetMISWeightForNEE",
       "RAB_GetConservativeVisibility", "RAB_GetDuplicationMapCount", "RAB_GetPTSampleTargetPdfForSurface",
       "RAB_LastBounceDenoiserCallback", "RAB_ReconnectionDenoiserCallback", "RAB_GetNeighborSelectionSurface")
STUBS = ("RAB_LightSampleSolidAnglePdf", "RAB_SurfaceEvaluateBrdfPdf", "RAB_SurfaceImportanceSampleBrdf")
JUDGED = ("hybrid", "twin_nonrr", "ptdi")
LITERAL = r"(?:\(\s*\w+\s*\)\s*)?(?:0x0+|0+(?:\.0*)?[fu]?|\.0+f?|false)"
TRIVIAL = re.compile(rf"(?:return(?:\s+{LITERAL})?|\w+\s*=\s*{LITERAL})")
OFF_LINE = re.compile(r"\[TW ray tracing\] RR profile off: (\S+)")

pins, pins_sha = load_pins(sys.argv[1])
bars_path, folder = sys.argv[2], sys.argv[3]
bars = json.loads(text(bars_path) or "{}")
stage, build = bars.get("stage"), bars.get("build", "?")
v = Verdicts(f"U3d byte judge; stage {stage}, build {build}, pins {pins_sha}, bars "
             f"{sha256_file(bars_path)[:8].upper() if os.path.exists(bars_path) else 'none'}, job {os.path.basename(os.path.normpath(folder))}")
if stage not in ("u9_0", "u9n"):
    v.add("INVALID", "bars", f"stage {stage} (want u9_0 or u9n)")
    v.finish()


def tsv(name):
    """{repo path: (sha256, line count)} of headers_<name>.tsv, or None when missing or empty."""
    rows = {}
    for line in text(os.path.join(folder, f"headers_{name}.tsv")).splitlines():
        cells = [c.strip() for c in line.split("\t")]
        if len(cells) >= 3 and cells[0]:
            rows[cells[0]] = (cells[1].lower(), cells[2])
    return rows or None


def changed(a, b, names):
    """Names whose sha differs between two dump tables."""
    return sorted(n for n in names if a[n] != b[n])


def load(runs, names):
    """{run: dumps} for runs, plus the problems (a missing file or a missing dump name)."""
    tables, problems = {r: dumps(folder, r) for r in runs}, []
    for r, t in tables.items():
        if t is None:
            problems.append(f"no dumps_{r}.tsv")
        elif [n for n in names if n not in t]:
            problems.append(f"dumps_{r}.tsv lacks {[n for n in names if n not in t][:3]}")
    return tables, problems


# ---- B2 H (5.1): headers, new headers, the bridge -------------------------------------------------------------------
h = bars.get("h", {})
parent_h, build_h = tsv("parent"), tsv(build)
pin_h = pin_problems(folder, pins, [build, "parent"])
base = pin_h + [f"no headers_{n}.tsv" for n, t in (("parent", parent_h), (build, build_h)) if t is None]
problems, failures = list(base), []
if not base:
    cls = {p: next((c for c, pats in h.get("classes", {}).items() if any(fnmatch.fnmatch(p, q) for q in pats)), None)
           for p in parent_h}
    problems += [f"unclassified header {p}" for p, c in cls.items() if c is None][:5]
    moved = h.get("moved", {})
    problems += [f"predicted {p} lacks {[f for f in ('chain', 'reason', 'dump', 'mutant') if not str(e.get(f, '')).strip()]}"
                 for p, e in moved.items() if not all(str(e.get(f, "")).strip() for f in ("chain", "reason", "dump", "mutant"))]
    for p, c in cls.items():
        if c not in JUDGED or build_h.get(p) == parent_h[p]:
            continue
        if p in h.get("comment_edits", []):
            failures += [] if p in build_h and build_h[p][1] == parent_h[p][1] else [f"comment edit {p} changed its line count"]
        elif c == "ptdi":
            failures.append(f"PT DI header {p} changed (PT DI's headers keep their bytes)")
        elif p not in moved:
            failures.append(f"unpredicted moved header {p} ({c}{', deleted' if p not in build_h else ''})")
    v.info("B2 H predicted", f"{len(moved)} moved predicted, moved as predicted: "
           f"{sorted(p for p in moved if build_h.get(p) != parent_h.get(p))}")
v.judge(f"B2 H headers {build}", problems, failures, f"{len(parent_h or {})} parent headers; judged classes equal or predicted")

problems = list(base) + ([] if len(h.get("new", [])) == h.get("new_count") else [f"prediction lists {len(h.get('new', []))} new headers, count {h.get('new_count')}"])
new = sorted(set(build_h or {}) - set(parent_h or {}))
v.judge(f"B2 H new headers {build}", problems,
        [] if set(new) == set(h.get("new", [])) else [f"new {new} (predicted {sorted(h.get('new', []))})"], f"{len(new)} new headers as predicted")

copy = os.path.join(folder, f"bridge_{build}.hlsli")
problems = pin_h + ([] if build_h and os.path.exists(copy) and build_h.get(h.get("bridge"), ("",))[0] == sha256_file(copy)
                    else [f"bridge_{build}.hlsli missing or not the built {h.get('bridge')}"])
failures = []
if not problems:
    source = re.sub(r"//[^\n]*|/\*.*?\*/", "", text(copy), flags=re.S)
    stack, frames = [], []  # the #if conditions open at each line start
    for line in source.splitlines(keepends=True):
        word = re.match(r"\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)", line)
        if word and word[1] in ("if", "ifdef", "ifndef"):
            stack.append(word[2])
        elif word and word[1] in ("elif", "else") and stack:
            stack[-1] += " " + word[2]
        elif word and word[1] == "endif" and stack:
            stack.pop()
        frames.append((line, list(stack)))
    defs = {}
    offset = 0
    for line, open_ifs in frames:
        for name in RAB + STUBS:
            if re.match(rf"\s*(?:struct\s+{name}\b|(?!(?:return|else|case)\b)(?:inline\s+)?[\w:<>]+(?:\s+[\w:<>]+)*\s+{name}\s*\()", line) and name not in defs:
                defs[name] = (offset + line.index(name), open_ifs)
        offset += len(line)
    failures += [f"{n} not defined" for n in RAB + STUBS if n not in defs]
    for name in STUBS:
        if name not in defs:
            continue
        start = source.index("{", defs[name][0])
        depth, end = 0, start
        for end in range(start, len(source)):
            depth += {"{": 1, "}": -1}.get(source[end], 0)
            if depth == 0:
                break
        if all(TRIVIAL.fullmatch(s.strip()) for s in source[start + 1:end].split(";") if s.strip()):
            failures.append(f"{name} keeps a stub body")
        if not any(re.search(rf"\b{h.get('pt_define')}\b", c) for c in defs[name][1]):
            failures.append(f"{name} not under #if {h.get('pt_define')}")
v.judge(f"B2 H bridge {build}", problems, failures, f"{len(RAB)} RAB_* defined; {len(STUBS)} PT bodies under {h.get('pt_define')}")

# ---- W0 (5.1, carried): parent vs build on W0's dumps; D-18 first; the control must differ ------------------------------
# N5: the control changes one route's dumps of the set (W0's power needs one; a changed dump anywhere reads it).
w0 = bars.get("w0", {})
control = w0.get("control", "?")
names = w0.get("dumps", [])
tables, problems = load(["parent", "parent_rerun", build, control], names)
problems += pin_problems(folder, pins, [build, "parent", control]) + ([] if names else ["bars: no W0 dumps"])
if problems:
    v.add("INVALID", f"W0 {build}", "; ".join(problems))
elif changed(tables["parent"], tables["parent_rerun"], names):
    v.add("UNJUDGED", f"W0 {build}", f"D-18: the parent run twice differs in {changed(tables['parent'], tables['parent_rerun'], names)[:4]}")
elif changed(tables["parent"], tables[build], names):
    v.add("FAIL", f"W0 {build}", f"differs from the parent in {changed(tables['parent'], tables[build], names)}")
elif not changed(tables["parent"], tables[control], names):
    v.add("UNJUDGED", f"W0 {build}", f"control {control} changed no dump")
else:
    v.add("PASS", f"W0 {build}", f"{len(names)} dumps equal; control {control} differs in {len(changed(tables['parent'], tables[control], names))}")

if stage == "u9_0":
    # ---- B3 M6-U9-0 (5.1): 0 changed outputs; MUTANT_BRIDGE_PATHRADIANCE in each touched function -----------------------
    m6 = bars.get("m6", {})
    names = w0.get("dumps", []) + m6.get("rr_dumps", [])
    mutants = m6.get("mutants", {})
    tables, problems = load(["parent", "parent_rerun", build] + list(mutants), names)
    problems += pin_problems(folder, pins, [build, "parent"] + list(mutants)) + ([] if mutants and m6.get("rr_dumps") else ["bars: no mutants or RR dumps"])
    problems += [f"mutant {b}: listed dumps {e.get('differ')} not all in the set" for b, e in mutants.items()
                 if not e.get("differ") or set(e.get("differ")) - set(names)]
    fired = {}
    for b, e in mutants.items():
        bar = f"B3 M6-U9-0 mutant {e.get('function', b)}"
        if problems or changed(tables["parent"], tables["parent_rerun"], names):
            fired[b] = v.add("INVALID" if problems else "UNJUDGED", bar, "; ".join(problems) or "D-18 broken")
            continue
        diff = changed(tables["parent"], tables[b], names)
        unlisted = sorted(set(diff) - set(e["differ"]))
        fired[b] = v.add("FAIL" if unlisted else "UNJUDGED" if not diff else "PASS", bar,
                         f"changed unlisted {unlisted}" if unlisted else "changed no dump" if not diff else f"changed {diff}")
    if problems:
        v.add("INVALID", "B3 M6-U9-0 outputs", "; ".join(problems))
    elif changed(tables["parent"], tables["parent_rerun"], names):
        v.add("UNJUDGED", "B3 M6-U9-0 outputs", f"D-18: the parent run twice differs in {changed(tables['parent'], tables['parent_rerun'], names)[:4]}")
    elif changed(tables["parent"], tables[build], names):
        v.add("FAIL", "B3 M6-U9-0 outputs", f"changed {changed(tables['parent'], tables[build], names)}")
    elif "UNJUDGED" in fired.values():
        v.add("UNJUDGED", "B3 M6-U9-0 outputs", f"0 changed; controls that changed nothing: {[b for b, w in fired.items() if w == 'UNJUDGED']}")
    else:
        v.add("PASS", "B3 M6-U9-0 outputs", f"0 of {len(names)} dumps changed; {len(mutants)} mutants fired")
else:
    # ---- B4 A0000.3, module form (5.2) -------------------------------------------------------------------------------
    a3 = bars.get("a3", {})
    names, pieces = a3.get("dumps", []), a3.get("pieces", {})
    runs = ["ctl", "full", "partial", "allocfail"] + [f"hide_{c}" for c in pieces]
    tables, problems = load(runs, names)
    logs = {r: text(os.path.join(folder, f"{r}_helper.log")) for r in ["full", "allocfail"] + [f"hide_{c}" for c in pieces]
            + [f"arm_{a}" for a in a3.get("arms", [])] + [f"row_{r}" for r in a3.get("rows", [])]}
    problems += pin_problems(folder, pins, [build, "ctl", "partial"]) + [f"no {r}_helper.log" for r, t in logs.items() if not t]
    problems += [] if set(pieces) == {"kernel", "omm", "buffer", "format"} and names and a3.get("alloc_piece") else \
        [f"bars: pieces {sorted(pieces)} (want kernel, omm, buffer, format), no dumps or no alloc_piece"]
    kl = {r: kernel_lines(t) for r, t in logs.items()}
    if problems:
        for bar in [f"B4 A0000.3 (i) {c}" for c in pieces] + ["B4 A0000.3 (i) no switch", "B4 A0000.3 (ii) partial", "B4 A0000.3 (iii) alloc fail"]:
            v.add("INVALID", bar, "; ".join(problems))
    else:
        full_diff = changed(tables["ctl"], tables["full"], names)
        full_fail = ([] if any(k["module"] and k["set"] == "rr" for k in kl["full"]) else ["no ' +pt_module set=rr' kernels line"]) + \
                    [f"'RR profile off' line {m}" for m in OFF_LINE.findall(logs["full"])]
        if full_fail or full_diff:
            v.judge("B4 A0000.3 (i) no switch", [], full_fail, f"+pt_module; dumps differ from ctl in {len(full_diff)}")
        else:
            v.add("UNJUDGED", "B4 A0000.3 (i) no switch", "the full profile's dumps equal ctl's: (i) cannot tell a hidden piece")
        for c, piece in list(pieces.items()) + [("alloc fail", a3.get("alloc_piece"))]:
            r = "allocfail" if c == "alloc fail" else f"hide_{c}"
            off = OFF_LINE.findall(logs[r])
            failures = ([] if off == [piece] else [f"'RR profile off' lines {off} (want exactly [{piece}])"]) + \
                       ([f"differs from ctl in {changed(tables['ctl'], tables[r], names)}"] if changed(tables["ctl"], tables[r], names) else []) + \
                       (["a ' +pt_module' kernels line"] if any(k["module"] for k in kl[r]) else []) + \
                       (["no ' +gi_twin' kernels line"] if c == "alloc fail" and not any(k["twin"] for k in kl[r]) else [])
            bar = "B4 A0000.3 (iii) alloc fail" if c == "alloc fail" else f"B4 A0000.3 (i) {c}"
            if failures or full_diff:
                v.judge(bar, [], failures, f"{piece}: dumps equal ctl's, one line, the twin runs")
            else:
                v.add("UNJUDGED", bar, f"{piece}: equal to ctl, but so is the full profile")
        partial = [f"equal to {n}" for n, t in (("ctl ((i)'s dumps)", "ctl"), ("the full profile", "full"))
                   if not changed(tables[t], tables["partial"], names)]
        v.judge("B4 A0000.3 (ii) partial", [], partial, "differs from (i)'s and from the full profile's")
    for kind, key in (("arm", "arm"), ("row", "row")):
        for name in a3.get(f"{kind}s", []):
            mod = [k for k in kl.get(f"{kind}_{name}", []) if k["module"]]
            bar = f"B4 A0000.3 (iv) {kind} {name}"
            if problems:
                v.add("INVALID", bar, "; ".join(problems))
            else:
                v.judge(bar, [], [] if mod and all(k[key] == name for k in mod) else
                        [f"kernels lines {kind} {sorted({k[key] for k in mod})} (want {name})"], f"{len(mod)} module lines name {name}")
v.finish()
