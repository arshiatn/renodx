"""U3d byte judge: B2 (H), W0, B3 (M6-U9-0), B4 (A0000.3, module form) of b_u3d_1215.md (5.1, 5.2; code plan 3.1 / 3.2).

Usage: python -I u3d_judge_bytes.py <pins.json> <bars.json> <job folder>
Follow-ups F1 / F7 of opus_u3d_judge_fix_check_1216.md: B4's runs read with their mode-frame count ("run_frames"), one
entry frame and one first "leaves" frame for all; job scripts pinned in job.log (u3d_common).
The bars file is pinned by sha before data (5.0) and printed with the pins file's sha8; job.log pins the judge,
u3d_common, the bars and the pins file (S5, u3d_common). Its "stage" picks the bars:
  u9_0: B2 H, W0 (control = MUTANT_BRIDGE_PATHRADIANCE, 5.1 "On the U9-0 build"), B3 M6-U9-0;
  u9n:  B2 H, W0 (control = CONTROL_RR_PROFILE_ANY_ROUTE), B4 A0000.3 (i)-(iv).
Exit codes and line form: u3d_common.py (0 PASS, 1 FAIL, 2 INVALID, 3 UNJUDGED). Build keys: u3d_common.BUILDS (N1).

bars.json (all names fixed before data; the brief's minimums are in code, the bars may add, never drop: M3):
  "stage": "u9_0" | "u9n"; "build": the build under test ("u9_0" or "u3d"); "parent" is always "parent".
  "w0": {"dumps": [W0's names: unified NRD + no-denoiser routes and W0-a's 12 hybrid modes, >= 14], "count": <int, = the
        list's length: N6>, "control": <build: mut_pathradiance_<function> on u9_0, ctl_any_route on u9n>}
  "h": {"classes": {<class>: [fnmatch patterns of compiled header names]} (first match wins; every parent header needs
        one; judged classes "hybrid", "twin_nonrr", "ptdi"; others, e.g. "unjudged", are listed and not judged),
        "moved": {<header name>: {"chain", "reason", "dump", "mutant"}} (target: none; four non-empty fields each),
        "new": [<header name>, ...], "new_count": <int> (E 9: 6 kernels + 3 _omm twins, + the selection kernel),
        "comment_edits": [<repo path of a source file>, ...] (comment-only edits: the code, comments stripped, and the
        line count stay; a compiled header can never be one: S6 (d)),
        "bridge": <repo path of rt_rtxdi_pt_bridge.hlsli>, "pt_define": <the define of the three PT bodies>,
        "ptdi_header": <repo path of rt_rtxdi_bridge.hlsli> (its bytes stay the parent's: S6 (b))}
  "m6" (u9_0): {"rr_dumps": [the unified RR route's dumps (the twin)],
        "mutants": {<build mut_pathradiance_<function>>: {"function": <name>, "differ": [dumps of routes that compile it]}}}
  "a3" (u9n): {"dumps": [...], "pieces": {"kernel"|"omm"|"buffer"|"format": <piece>}, "alloc_piece": <buffer piece>,
        "arms": [...], "rows": [...]} (B4 (iv) minimum: arms fc, s, 0, u, t, i; rows matched, near, lean, raytraced, basic)
  "run_frames" (u9n): n | {"<run>": n}, the mode-frame count of B4's runs (5.13, F1; u3d_common.run_frames; none = INVALID)
Job folder:
  headers_<build>.tsv, headers_parent.tsv: "<compiled header name>\t<sha256>\t<line count>" for every Dxc -Fh output of
    build.ps1 in the built tree (the judged set of B2 H: S6 (a)).
  src_<build>/<repo path>, src_parent/<repo path>: copies of the source files the bars name (h.bridge in the build;
    h.ptdi_header and every h.comment_edits path in both trees).
  dumps_<run>.tsv (u3d_common.py): runs parent, parent_rerun (D-18: the parent run twice), <build>, the control and
    each mutant build (u9_0); ctl (the CONTROL_RR_PROFILE_OFF build, same seeds), full (the build, no switch),
    hide_<class> (RENODX_TW_TEST_NO_PT_MODULE=<piece>), partial (build mut_partial: MUTANT_PROFILE_PARTIAL,
    smoothed-map pass hidden), allocfail (the forced module-buffer allocation failure) (u9n).
  <run>_helper.log for full, hide_<class>, allocfail, arm_<arm>, row_<row> (u9n): u3d_common's run rule for the
    structure (one entry, no leaves before entry + run_frames, lines that parse; one entry frame and one first leaves
    frame for all; no "RR profile off" line in the
    arm / row runs), the content as the bar (FAIL): full every line +pt_module set=rr row=medium arm=fc and no "RR
    profile off" line; hide_* and allocfail every line +gi_twin=, no +pt_module, exactly one "RR profile off: <piece>";
    arm_* / row_* every line +pt_module naming the arm / row (iv).
B2 bridge rules: every RAB_* of 3.1's list defined in the bridge copy; the three PT bodies (stubs in PT DI's bridge)
  defined inside the new bridge file (S6 (e)), not a stub, and under the define's positive branch (#ifdef / #if
  defined(D) or the #else of #ifndef / #if !defined(D); #ifndef D and #else of #ifdef D are not: S6 (c)).
B4 (ii): MUTANT_PROFILE_PARTIAL equal to ctl or to the full profile is a mutant that did not fire: UNJUDGED (S15).
B4 (iii): "the hybrid runs only if the twin's own allocation fails" has no run (reading 9): u3d_common.ATN
  ["b4_iii_twin_clause"] prints it (INFO) or holds the merge (UNJUDGED).
"""
import fnmatch
import json
import os
import re
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import u3d_common as uc  # noqa: E402

# 3.1's bridge list; the three PT DI stubs the module calls (hab rt_rtxdi_bridge.hlsli:109, :115, :116) need real bodies.
RAB = ("RAB_PathTrace", "RAB_PathTracerUserData", "RAB_PathTracerUserDataSetPathType", "RAB_GetMISWeightForNEE",
       "RAB_GetConservativeVisibility", "RAB_GetDuplicationMapCount", "RAB_GetPTSampleTargetPdfForSurface",
       "RAB_LastBounceDenoiserCallback", "RAB_ReconnectionDenoiserCallback", "RAB_GetNeighborSelectionSurface")
STUBS = ("RAB_LightSampleSolidAnglePdf", "RAB_SurfaceEvaluateBrdfPdf", "RAB_SurfaceImportanceSampleBrdf")
JUDGED = ("hybrid", "twin_nonrr", "ptdi")
W0_MIN = 14  # the unified NRD and no-denoiser routes + W0-a's 12 hybrid modes (5.1)
REQUIRED_ARMS, REQUIRED_ROWS = ("fc", "s", "0", "u", "t", "i"), ("matched", "near", "lean", "raytraced", "basic")
LITERAL = r"(?:\(\s*\w+\s*\)\s*)?(?:0x0+|0+(?:\.0*)?[fu]?|\.0+f?|false)"
TRIVIAL = re.compile(rf"(?:return(?:\s+{LITERAL})?|\w+\s*=\s*{LITERAL})")
CODE = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|//[^\n]*|/\*.*?\*/', re.S)

pins_path, bars_path, folder = sys.argv[1], sys.argv[2], sys.argv[3]
pins, pins_sha = uc.load_pins(pins_path)
bars, bars_sha = uc.load_pins(bars_path)
stage, build = bars.get("stage"), bars.get("build", "?")
v = uc.Verdicts(f"U3d byte judge; stage {stage}, build {build}, pins {pins_sha}, bars {bars_sha}, job {os.path.basename(os.path.normpath(folder))}")
job = uc.file_pin_problems(folder, __file__, bars_path, pins_path)
if stage not in ("u9_0", "u9n"):
    v.add("INVALID", "bars", f"stage {stage} (want u9_0 or u9n)")
    v.finish()


def tsv(name):
    """{header name: (sha256, line count)} of headers_<name>.tsv, or None when missing or empty."""
    rows = {}
    for line in uc.text(os.path.join(folder, f"headers_{name}.tsv")).splitlines():
        cells = [c.strip() for c in line.split("\t")]
        if len(cells) >= 3 and cells[0]:
            rows[cells[0]] = (cells[1].lower(), cells[2])
    return rows or None


def source(tree, path):
    """The text of src_<tree>/<repo path>, or None when the job did not copy it."""
    full = os.path.join(folder, f"src_{tree}", *str(path).split("/"))
    return uc.text(full) if path and os.path.exists(full) else None


def code_only(body):
    """The source's lines with comments stripped (string and char literals kept) and line ends trimmed (S6 (d))."""
    return [line.rstrip() for line in CODE.sub(lambda m: m[0] if m[0][0] in "\"'" else "", body).splitlines()]


def changed(a, b, names):
    """Names whose sha differs between two dump tables."""
    return sorted(n for n in names if a[n] != b[n])


def load(runs, names):
    """{run: dumps} for runs, plus the problems (a missing file or a missing dump name)."""
    tables, problems = {r: uc.dumps(folder, r) for r in runs}, []
    for r, t in tables.items():
        if t is None:
            problems.append(f"no dumps_{r}.tsv")
        elif [n for n in names if n not in t]:
            problems.append(f"dumps_{r}.tsv lacks {[n for n in names if n not in t][:3]}")
    return tables, problems


def under(frames, define):
    """True when an open #if frame keeps the line only where `define` is defined (S6 (c): the polarity is tracked)."""
    for cond, positive in frames:
        neg = re.search(rf"!\s*(?:defined\s*\(?\s*)?{re.escape(define)}\b", cond)
        pos = re.search(rf"\b{re.escape(define)}\b", cond) and not neg
        if (pos and positive) or (neg and not positive):
            return True
    return False


# ---- B2 H (5.1): compiled headers, new headers, comment edits, the bridge ---------------------------------------------
h = bars.get("h", {})
parent_h, build_h = tsv("parent"), tsv(build)
pin_h = job + uc.pin_problems(folder, pins, [build, "parent"])
base = pin_h + [f"no headers_{n}.tsv" for n, t in (("parent", parent_h), (build, build_h)) if t is None]
problems, failures = list(base), []
moved = h.get("moved", {})
if not base:
    cls = {p: next((c for c, pats in h.get("classes", {}).items() if any(fnmatch.fnmatch(p, q) for q in pats)), None)
           for p in parent_h}
    problems += [f"unclassified header {p}" for p, c in cls.items() if c is None][:5]
    problems += [f"predicted {p} lacks {[f for f in ('chain', 'reason', 'dump', 'mutant') if not str(e.get(f, '')).strip()]}"
                 for p, e in moved.items() if not all(str(e.get(f, "")).strip() for f in ("chain", "reason", "dump", "mutant"))]
    problems += [f"comment edit {p} is a compiled header (a comment edit cannot move one)" for p in h.get("comment_edits", []) if p in parent_h]
    for p, c in cls.items():
        if c not in JUDGED or build_h.get(p) == parent_h[p]:
            continue
        if c == "ptdi":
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

# Sources: PT DI's bridge keeps its bytes (S6 (b)); a comment edit keeps the code and the line count (S6 (d)).
problems, failures = list(pin_h), []
ptdi = (source("parent", h.get("ptdi_header")), source(build, h.get("ptdi_header")))
problems += [] if None not in ptdi else [f"src_parent / src_{build} copy of ptdi_header {h.get('ptdi_header')} missing"]
failures += [] if None in ptdi or ptdi[0] == ptdi[1] else [f"PT DI's bridge {h.get('ptdi_header')} changed (the PT bodies belong in the new bridge file)"]
for p in h.get("comment_edits", []):
    old, mine = source("parent", p), source(build, p)
    if old is None or mine is None:
        problems.append(f"src copies of comment edit {p} missing")
    elif len(old.splitlines()) != len(mine.splitlines()):
        failures.append(f"comment edit {p} changed its line count")
    elif code_only(old) != code_only(mine):
        failures.append(f"comment edit {p} changed code, not only comments")
v.judge(f"B2 H sources {build}", problems, failures, f"PT DI's bridge unchanged; {len(h.get('comment_edits', []))} comment edits keep code and lines")

body = source(build, h.get("bridge"))
problems = list(pin_h) + ([] if body is not None else [f"src_{build} copy of the bridge {h.get('bridge')} missing"])
failures = []
if not problems:
    text_ = re.sub(r"//[^\n]*|/\*.*?\*/", "", body, flags=re.S)
    stack, frames = [], []  # the open #if frames (condition, positive branch) at each line start
    for line in text_.splitlines(keepends=True):
        word = re.match(r"\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)", line)
        if word and word[1] in ("if", "ifdef", "ifndef"):
            stack.append((word[2].strip(), word[1] != "ifndef"))
        elif word and word[1] == "elif" and stack:
            stack[-1] = (word[2].strip(), True)
        elif word and word[1] == "else" and stack:
            stack[-1] = (stack[-1][0], not stack[-1][1])
        elif word and word[1] == "endif" and stack:
            stack.pop()
        frames.append((line, list(stack)))
    defs, offset = {}, 0
    for line, open_ifs in frames:
        for name in RAB + STUBS:
            if re.match(rf"\s*(?:struct\s+{name}\b|(?!(?:return|else|case)\b)(?:inline\s+)?[\w:<>]+(?:\s+[\w:<>]+)*\s+{name}\s*\()", line) and name not in defs:
                defs[name] = (offset + line.index(name), open_ifs)
        offset += len(line)
    failures += [f"{n} not defined" for n in RAB + STUBS if n not in defs]
    for name in STUBS:
        if name not in defs:
            continue
        start = text_.index("{", defs[name][0])
        depth, end = 0, start
        for end in range(start, len(text_)):
            depth += {"{": 1, "}": -1}.get(text_[end], 0)
            if depth == 0:
                break
        if all(TRIVIAL.fullmatch(s.strip()) for s in text_[start + 1:end].split(";") if s.strip()):
            failures.append(f"{name} keeps a stub body")
        if not under(defs[name][1], h.get("pt_define") or "?"):
            failures.append(f"{name} not under the positive branch of {h.get('pt_define')}")
v.judge(f"B2 H bridge {build}", problems, failures, f"{len(RAB)} RAB_* defined; {len(STUBS)} PT bodies in the bridge under {h.get('pt_define')}")

# ---- W0 (5.1, carried): parent vs build on W0's dumps; D-18 first; the control must differ ------------------------------
# N5: the control changes one route's dumps of the set (W0's power needs one; a changed dump anywhere reads it).
w0 = bars.get("w0", {})
control = w0.get("control", "?")
names = w0.get("dumps", [])
tables, problems = load(["parent", "parent_rerun", build, control], names)
problems += job + uc.pin_problems(folder, pins, [build, "parent", control])
problems += [] if len(names) >= W0_MIN and len(set(names)) == len(names) == w0.get("count") else \
    [f"bars: {len(names)} W0 dumps, count {w0.get('count')} (want the count, distinct names, >= {W0_MIN}: M3 / N6)"]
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
    problems += job + uc.pin_problems(folder, pins, [build, "parent"] + list(mutants)) + \
        ([] if mutants and m6.get("rr_dumps") else ["bars: no mutants or RR dumps"])
    problems += [f"mutant {b}: listed dumps {e.get('differ')} not all in the set" for b, e in mutants.items()
                 if not e.get("differ") or set(e.get("differ")) - set(names)]
    fired = {}
    for b, e in mutants.items():
        item = f"B3 M6-U9-0 mutant {e.get('function', b)}"
        if problems or changed(tables["parent"], tables["parent_rerun"], names):
            fired[b] = v.add("INVALID" if problems else "UNJUDGED", item, "; ".join(problems) or "D-18 broken")
            continue
        diff = changed(tables["parent"], tables[b], names)
        unlisted = sorted(set(diff) - set(e["differ"]))
        fired[b] = v.add("FAIL" if unlisted else "UNJUDGED" if not diff else "PASS", item,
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
    arms = list(REQUIRED_ARMS) + [a for a in a3.get("arms", []) if a not in REQUIRED_ARMS]
    rows = list(REQUIRED_ROWS) + [r for r in a3.get("rows", []) if r not in REQUIRED_ROWS]
    runs = ["ctl", "full", "partial", "allocfail"] + [f"hide_{c}" for c in pieces]
    tables, problems = load(runs, names)
    logs = {r: uc.text(os.path.join(folder, f"{r}_helper.log")) for r in ["full", "allocfail"] + [f"hide_{c}" for c in pieces]
            + [f"arm_{a}" for a in arms] + [f"row_{r}" for r in rows]}
    problems += job + uc.pin_problems(folder, pins, [build, "ctl", "mut_partial"])
    problems += [] if set(pieces) == {"kernel", "omm", "buffer", "format"} and names and a3.get("alloc_piece") else \
        [f"bars: pieces {sorted(pieces)} (want kernel, omm, buffer, format), no dumps or no alloc_piece"]
    problems += [f"unknown arm {a} or row {r}" for a, r in [(a, "medium") for a in arms] + [("fc", r) for r in rows]
                 if a not in uc.ARMS or r not in uc.ROWS]
    entries = {}
    for r, body in logs.items():  # the one run rule's structure (S1 + A1); the lines' content is the bar, read below (FAIL)
        found, *entries[r] = uc.run_problems(body, r, module=uc.ANY, off_ok=not r.startswith(("arm_", "row_")), frames=uc.run_frames(bars, r))
        problems += found
    problems += uc.entry_problems(entries, "B4 runs")
    kl = {r: uc.kernel_lines(t) for r, t in logs.items()}
    if problems:
        for item in [f"B4 A0000.3 (i) {c}" for c in pieces] + ["B4 A0000.3 (i) no switch", "B4 A0000.3 (ii) partial", "B4 A0000.3 (iii) alloc fail"]:
            v.add("INVALID", item, "; ".join(problems))
    else:
        full_diff = changed(tables["ctl"], tables["full"], names)
        full_fail = ([] if all(k["module"] and (k["set"], k["row"], k["arm"]) == ("rr", "medium", "fc") for k in kl["full"]) else
                     ["a kernels line without ' +pt_module set=rr row=medium arm=fc'"]) + \
                    [f"'RR profile off' line {m}" for m in uc.OFF_LINE.findall(logs["full"])]
        if full_fail or full_diff:
            v.judge("B4 A0000.3 (i) no switch", [], full_fail, f"+pt_module; dumps differ from ctl in {len(full_diff)}")
        else:
            v.add("UNJUDGED", "B4 A0000.3 (i) no switch", "the full profile's dumps equal ctl's: (i) cannot tell a hidden piece")
        for c, piece in list(pieces.items()) + [("alloc fail", a3.get("alloc_piece"))]:
            r = "allocfail" if c == "alloc fail" else f"hide_{c}"
            off = uc.OFF_LINE.findall(logs[r])
            failures = ([] if off == [piece] else [f"'RR profile off' lines {off} (want exactly [{piece}])"]) + \
                       ([f"differs from ctl in {changed(tables['ctl'], tables[r], names)}"] if changed(tables["ctl"], tables[r], names) else []) + \
                       (["a ' +pt_module' kernels line"] if any("+pt_module" in k["tail"] for k in kl[r]) else []) + \
                       (["a kernels line names no twin (+gi_twin=)"] if not all(k["twin"] for k in kl[r]) else [])
            item = "B4 A0000.3 (iii) alloc fail" if c == "alloc fail" else f"B4 A0000.3 (i) {c}"
            if failures or full_diff:
                v.judge(item, [], failures, f"{piece}: dumps equal ctl's, one line, the twin runs")
            else:
                v.add("UNJUDGED", item, f"{piece}: equal to ctl, but so is the full profile")
        silent = [f"equal to {n}" for n, t in (("ctl ((i)'s dumps)", "ctl"), ("the full profile", "full"))
                  if not changed(tables[t], tables["partial"], names)]
        v.judge("B4 A0000.3 (ii) partial", [], [], "differs from (i)'s and from the full profile's",
                silent=[f"MUTANT_PROFILE_PARTIAL {'; '.join(silent)}: the mutant did not fire (S15)"] if silent else [])
    word = uc.ATN["b4_iii_twin_clause"]
    clause = "B4 (iii) twin allocation failure: 'the hybrid runs only if the twin's own allocation fails' not judged (no run forces it; ATN 7.6)"
    v.info("B4 A0000.3 (iii) twin clause", clause) if word == "INFO" else v.add("UNJUDGED", "B4 A0000.3 (iii) twin clause", clause)
    for kind, key, names_ in (("arm", "arm", arms), ("row", "row", rows)):
        for name in names_:
            mod = [k for k in kl.get(f"{kind}_{name}", []) if k["module"]]
            item = f"B4 A0000.3 (iv) {kind} {name}"
            if problems:
                v.add("INVALID", item, "; ".join(problems))
            else:
                lines = kl.get(f"{kind}_{name}", [])
                v.judge(item, [], [] if lines and len(mod) == len(lines) and all(k[key] == name for k in mod) else
                        [f"kernels lines {kind} {sorted({str(k[key]) for k in lines})} (want +pt_module {key}={name} in every line)"],
                        f"{len(mod)} module lines name {name}")
v.finish()
