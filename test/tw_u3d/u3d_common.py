"""Shared parts of the U3d judges (b_u3d_1215.md 5.0-5.13, bars B1-B15; R-1865; fix round of fable_u3d_judge_1216.md and
opus_u3d_judge_check_1216.md, section 6; follow-ups F1-F12 of opus_u3d_judge_fix_check_1216.md).

Conventions (as test/tw_r1867/kat_r1867_cache_judge.py): run with `python -I`; one verdict line a bar and item,
"<VERDICT> <bar> <item>: <detail>"; a SUMMARY line; exit 0 = every bar PASS, 1 = a FAIL, 2 = INVALID (no FAIL),
3 = UNJUDGED (no FAIL, no INVALID: a control did not fire, numbers to ATN, the merge waits). INFO lines are prints of
stated / information rows and never change the exit code. A judge that writes no verdict line reads INVALID (M3); a
crash reads INVALID, exit 2 (N3), never FAIL's code.

Job folder contract (written by the job scripts, read here):
- job.log, before the first run (S5, "pinned before data" made mechanical):
  "pin judge <file name> <sha8>" for the judge that runs and for u3d_common.py (sha8 of the committed bytes: the folder
  checks out with eol=lf, test/tw_u3d/.gitattributes, so the working-tree bytes are `git show`'s);
  "pin bars <sha8>" (judges that read a bars file) and "pin pins <sha8>" (the pins file);
  one line a build, "pin <build> helper <sha8> harness <sha8> dlssd <sha8>" (r1867's form; dlssd 00000000 for rows
  without RR); >= 1 "pin job <script> <sha8>" line, one a job script (5.0: job scripts pinned by sha before data; the
  judge cannot hash a script it does not know: it requires the lines and prints them, the coordinator checks the bytes;
  F7). Two pin lines of one name that differ = INVALID (S4). Build keys: BUILDS below, one table (N1).
  The pins file (JSON): {"builds": {"<build>": "<helper sha8>", ...}, "harness": "<sha8>", "dlssd": "<sha8>",
  "no_rr": ["<build>", ...]} (builds in "no_rr" may pin dlssd 00000000).
- <run>_helper.log: the helper's log of one run with Log Details on (A2: hab writes the mode lines only under
  details_, rt_d3d12.hpp:6918 at 639058461; every job script sets Log Details on, NS included). The mode lines are hab's
  own (M2; rt_d3d12.hpp:6919-6920 and :5971-5972 at 639058461):
    "[TW ray tracing] Unified mode GI enters at frame <n>: <stems and arms>."   (the entry, A1)
    "[TW ray tracing] Unified mode GI kernels at frame <n>: <stems and arms>."  (a change of kernels or arms)
    "[TW ray tracing] Unified mode GI leaves at frame <n>: <reasons>."           (the frame after a mode frame)
    "[TW ray tracing] Unified mode GI waits at frame <n>: <reasons>."            (asked, not entered)
  The U3d build appends inside its kernels text (3.2 "Logs"): on the module route the tokens
  " +pt_module set=<rr|nonrr> row=<row> arm=<arm>"; on a twin row (the look key, a missing piece) " +gi_twin=<stem>".
  A missing piece also logs "[TW ray tracing] RR profile off: <piece>" (A0000.3).
- dumps_<build>.tsv: "<dump name>\t<sha256>" a line (W0, M6-U9-0, A0000.3, T-starve checks 1-3).

The one run rule (5.0 non-vacuity; Fable S1 + Opus A1, M4's use): run_problems() below. Every judge reads its runs'
logs through it, with the run's mode-frame count (F1: the job writes it, 5.13; a missing count = INVALID). Reading for
the checks (A1's form): hab writes "leaves" on the first non-mode frame after a mode frame (e.g. "leaves at frame 398:
no primary" after the measured window), so a "leaves" / "waits" line after the entry is a problem when it comes before
the run's last judged mode frame (entry + the run's frame count); a second "enters" line (the GI left and came back, or
a frame gap: hab rt_d3d12.hpp:5953) is always a problem. The runs of one cell share their entry frame and their first
"leaves" / "waits" frame after it (5.0's mode-frame count; entry_problems()).
"""
import hashlib
import json
import math
import numbers
import os
import re
import sys
import traceback

ORDER = ("FAIL", "INVALID", "UNJUDGED", "PASS")
MODE = re.compile(r"\[TW ray tracing\] Unified mode GI (?P<word>enters|kernels|leaves|waits) at frame (?P<frame>\d+):(?P<tail>.*)$")
OFF_LINE = re.compile(r"\[TW ray tracing\] RR profile off: (\S+)")
PIN = re.compile(r"\bpin (\S+) helper (\w{8}) harness (\w{8}) dlssd (\w{8})")
FILE_PIN = re.compile(r"\bpin (judge (?P<file>\S+)|bars|pins) (?P<sha>[0-9A-Fa-f]{8})\s*$", re.M)
JOB_PIN = re.compile(r"\bpin job (\S+) ([0-9A-Fa-f]{8})\s*$", re.M)
SETS = ("rr", "nonrr")
ANY = "any"  # run_problems(module=ANY): the run's structure only (entry, leaves, parse, off lines); the judge reads the content

# N1: one build-key table (the pins file's "builds" keys) -> what the build is (3.2 "Lab defines"; harness switches such
# as the arms, RENODX_TW_PT_LIVENESS and RENODX_TW_TEST_NO_PT_MODULE are runs of a build, not builds).
BUILDS = {
    "parent": "the parent (hab at the pinned base)",
    "u9_0": "U9-0, the bridge (3.1)",
    "u3d": "U9n, merge 1 (3.2): the profile, its arms, rows, lab readback and hide switches",
    "ctl": "CONTROL_RR_PROFILE_OFF (never pt_module: NF / RR / NS reference, A0000.3's equality, Q / T-starve control)",
    "ctl_nonrr": "CONTROL_PT_PARAMS_NONRR (the (false) set under RR: P-U3d's and L-U3d's control)",
    "ctl_any_route": "CONTROL_RR_PROFILE_ANY_ROUTE (pt_module on the NRD route too: W0's control in merge 1)",
    "ctl_keep_history": "CONTROL_KEEP_PT_HISTORY (B6's control: no zeroing on a cut)",
    "mut_partial": "MUTANT_PROFILE_PARTIAL (A0000.3 (ii): the refusal compiled out, smoothed-map pass hidden)",
    "mut_vis1": "MUTANT_BRIDGE_VIS_1 (RAB_GetConservativeVisibility returns 1: B7 / B12 control)",
    "mut_depth_m1": "MUTANT_BRIDGE_DEPTH_M1 (the bridge maps the depth one short: B9 control)",
    "mut_replay_seed": "MUTANT_REPLAY_SEED (the replay takes seed + 1: B9 control)",
    "mut_tile_rng": "MUTANT_PT_TILE_RNG (arm u, pixelPosition = the 8 x 8 tile's corner: B13 control)",
    "mut_dup0": "MUTANT_DUP_COUNT_0 (RAB_GetDuplicationMapCount returns 0: L2's mutant)",
    "mut_smooth": "MUTANT_SMOOTH_PREV_OFF (prevValid false: L8's mutant)",
    "mut_nodefine": "MUTANT_NO_FIREFLY_DEFINE (the define left out of the spatial kernel: L9's mutant)",
}
BUILD_PREFIXES = {"mut_pathradiance_": "MUTANT_BRIDGE_PATHRADIANCE in one touched function (B3 / W0 control on U9-0)"}

# Arm and row names (N2: one spelling; 3.2 "Harness", section 0's Q10 (c) table). "medium" = all reuse rows off (F Medium).
ARMS = ("fc", "s", "0", "u", "t", "i", "n")
ROWS = ("medium", "matched", "near", "lean", "raytraced", "basic")

# ---- ATN picks (opus_u3d_judge_check_1216.md section 7 = the brief's Q-J1..Q-J6). Answered by ATN 12-16 09:3x
# (coord_1216\atn_answers_1216_0930.md, step-2 ruling F6): Q-J1 yes, Q-J2 yes, Q-J3 (a), Q-J4 (a), Q-J5 accept, Q-J6
# accept: the values below are his answers. Each ATN-dependent rule flips here and only here; the judges read these keys.
# The picks below never loosen a bar beyond what the picks say.
ATN = {
    # 7.1 Quality bar word: the judge decides AT FLOOR / BIAS from each row's numbers (Opus M7: error rows AT FLOOR iff
    # b <= 2 x floor; signed rows iff |b - a| <= 2 x floor; else BIAS). False: the row's own word, made by one named
    # tool whose sha8 is pins["bias_tool"] (Fable M7's other form).
    "q_word_from_numbers": True,
    # 7.2 L11 (do the arms differ): True = by the swap probability p (the four formulas) and the maps absent in runs u, 0,
    # ctl (Opus M1); False = the frame-40 buffer digest on the pairs that must differ in buffers (every pair but u / 0).
    "l11_by_p": True,
    # 7.3 RR noise families: "a" = noise_acorr, flicker, relmse, flip, swim judged; disocclusion and light lag stay
    # unjudged (loosens d_g6 9.5's rule: c5 has no such events); "b" = all five judged (new event scenes).
    "rr_families": "a",
    # 7.4 Chance failures of a correct build (K up to ~9-25 %, NF-d 9-22 % over two views, NS off route 8.7 % a pass):
    # "a" = keep the bars; a FAIL item's one information re-run (fresh seeds) is printed beside it, the word stays;
    # "b" = a fixed repeat where only a second FAIL counts (loosens).
    "chance": "a",
    # 7.5 reading 5: declared-exact K regions get c6's EXACT floor 1e-4 |c| + 1e-7 under the 5.00 SE bound (loosens
    # 5.4's literal 5.00 SE where SE = 0, which 5.4 itself forbids as bit equality); (0.0, 0.0) = no floor.
    "k_exact_floor": (1e-4, 1e-7),
    # 7.5 reading 7: NS off routes one-sided (loosens 5.8's "inside the job's A/A band" on the faster side: faster is
    # printed); True = two-sided (faster beyond the spread also FAIL; false alarm 17.3 % a pass).
    "ns_off_two_sided": False,
    # 7.6 reading 9: B4 (iii)'s clause "the hybrid runs only if the twin's own allocation fails" has no run that forces
    # it: "INFO" = printed as untested; "UNJUDGED" = the untested clause holds the merge.
    "b4_iii_twin_clause": "INFO",
}

_active = None


class Verdicts:
    """Collects the verdict lines of one judge run; finish() prints the summary and exits."""

    def __init__(self, title):
        global _active
        self.rows = []
        _active = self
        print(title)

    def add(self, verdict, bar, detail):
        assert verdict in ORDER, verdict
        self.rows.append((verdict, bar))
        print(f"{verdict:8} {bar}: {detail}")
        return verdict

    def info(self, bar, detail):
        print(f"INFO     {bar}: {detail}")

    def judge(self, bar, problems, failures, passed, silent=()):
        """INVALID if `problems`, else FAIL if `failures`, else UNJUDGED if `silent` (a control or mutant that did not
        fire, 5.0), else PASS with `passed` as the detail."""
        if problems:
            return self.add("INVALID", bar, "; ".join(problems))
        if failures:
            return self.add("FAIL", bar, "; ".join(failures))
        if silent:
            return self.add("UNJUDGED", bar, "; ".join(silent))
        return self.add("PASS", bar, passed)

    def finish(self):
        if not self.rows:  # M3: a judge that judged nothing is not a PASS
            self.add("INVALID", "judge", "no verdict line (empty lists or no runs: nothing was judged)")
        words = [v for v, _ in self.rows]
        print("SUMMARY " + ", ".join(f"{words.count(v)} {v}" for v in ORDER))
        sys.stdout.flush()
        sys.exit(1 if "FAIL" in words else 2 if "INVALID" in words else 3 if "UNJUDGED" in words else 0)


def _crash(kind, value, tb):
    """N3: an uncaught error is INVALID (exit 2; 1 only if a FAIL line came before it), never FAIL's code."""
    traceback.print_exception(kind, value, tb)
    if _active is None:
        print(f"INVALID  judge: crash {kind.__name__}: {value}\nSUMMARY 0 FAIL, 1 INVALID, 0 UNJUDGED, 0 PASS")
        sys.stdout.flush()
        os._exit(2)
    _active.add("INVALID", "judge", f"crash {kind.__name__}: {value}")
    try:
        _active.finish()
    except SystemExit as done:
        sys.stdout.flush()
        sys.stderr.flush()
        os._exit(done.code)


sys.excepthook = _crash


def finite(*values):
    """True when every value is a real, finite number (bool and None are not: M5)."""
    return all(isinstance(x, numbers.Real) and not isinstance(x, bool) and math.isfinite(x) for x in values)


def not_finite(named):
    """The names of `named` ({name: value}) whose value is missing or not a finite number (M5)."""
    return [k for k, x in named.items() if not finite(x)]


def text(path):
    """The file's text, or "" when it does not exist."""
    return open(path, encoding="utf-8", errors="replace").read() if path and os.path.exists(path) else ""


def sha256_file(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def sha8(path):
    return sha256_file(path)[:8].upper() if path and os.path.exists(path) else "none"


def load_pins(path):
    """The pins (or bars) file and its sha8 (printed by every judge so the verdict names what it judged against)."""
    return json.loads(text(path) or "{}"), sha8(path)


def _pins_named(folder):
    """{name: set of pinned values} of job.log's pin lines (build lines and file lines)."""
    log, out = text(os.path.join(folder, "job.log")), {}
    for m in PIN.finditer(log):
        out.setdefault(m[1], set()).add((m[2].upper(), m[3].upper(), m[4].upper()))
    for m in FILE_PIN.finditer(log):
        out.setdefault(("judge", m["file"]) if m["file"] else m[1], set()).add(m["sha"].upper())
    for m in JOB_PIN.finditer(log):
        out.setdefault(("job", m[1]), set()).add(m[2].upper())
    return out


def pin_problems(folder, pins, builds):
    """Problems with job.log's pin lines for `builds` against the pins file (empty list: all pinned as expected)."""
    found, problems = _pins_named(folder), []
    for build in builds:
        if build not in BUILDS and not any(build.startswith(p) for p in BUILD_PREFIXES):
            problems.append(f"build key {build} is not in u3d_common.BUILDS (N1)")
        want = (pins.get("builds", {}).get(build, "?").upper(), pins.get("harness", "?").upper())
        got = found.get(build, set())
        if not got:
            problems.append(f"no pin line for build {build}")
        elif len(got) > 1:  # S4
            problems.append(f"build {build} pinned {len(got)} ways in job.log: {sorted(got)}")
        else:
            got = next(iter(got))
            if got[:2] != want:
                problems.append(f"build {build} pinned helper {got[0]} harness {got[1]} (want {want[0]} / {want[1]})")
            elif got[2] != pins.get("dlssd", "?").upper() and not (got[2] == "00000000" and build in pins.get("no_rr", [])):
                problems.append(f"build {build} dlssd {got[2]} (want {pins.get('dlssd')})")
    return problems


def file_pin_problems(folder, judge, bars_path=None, pins_path=None):
    """S5: the job pinned this judge, u3d_common.py, the bars file and the pins file before data (job.log's file lines);
    F7: >= 1 job script pinned ("pin job <script> <sha8>"), each one way, printed for the coordinator's byte check."""
    found, problems = _pins_named(folder), []
    jobs = {k[1]: sorted(s) for k, s in found.items() if isinstance(k, tuple) and k[0] == "job"}
    print("INFO     job scripts pinned: " + (", ".join(f"{f} {' / '.join(s)}" for f, s in sorted(jobs.items())) or "none"))
    problems += [] if jobs else ["no 'pin job <script> <sha8>' line in job.log (5.0: job scripts pinned by sha before data; F7)"]
    problems += [f"job script {f} pinned {len(s)} ways in job.log: {s}" for f, s in sorted(jobs.items()) if len(s) > 1]
    files = [(("judge", os.path.basename(p)), p) for p in (judge, os.path.abspath(__file__))]
    files += [(k, p) for k, p in (("bars", bars_path), ("pins", pins_path)) if p is not None]
    for key, path in files:
        name = key[1] if isinstance(key, tuple) else key
        got, have = found.get(key, set()), sha8(path)
        if not got:
            problems.append(f"no 'pin {' '.join(key) if isinstance(key, tuple) else key} <sha8>' line in job.log (5.0)")
        elif len(got) > 1:
            problems.append(f"{name} pinned {len(got)} ways in job.log: {sorted(got)}")
        elif have != next(iter(got)):
            problems.append(f"{name} is {have}, job.log pinned {next(iter(got))} before data")
    return problems


def dumps(folder, build):
    """{dump name: sha256} of dumps_<build>.tsv, or None when the file is missing or empty."""
    rows = {}
    for line in text(os.path.join(folder, f"dumps_{build}.tsv")).splitlines():
        name, _, sha = line.partition("\t")
        if name.strip() and sha.strip():
            rows[name.strip()] = sha.strip().lower()
    return rows or None


def mode_lines(log):
    """Every mode line of a helper log, in order, as a dict: word (enters / kernels / leaves / waits), frame, tail (the
    text after the colon, final period stripped); for enters / kernels lines also names (stems), arms (+tokens), set,
    row, arm, twin, module (the token +pt_module present) and problem (a module line without set, row and arm, or an
    unknown set: M2)."""
    out = []
    for line in log.splitlines():
        m = MODE.search(line)
        if not m:
            continue
        tail = m["tail"].strip()
        tail = tail[:-1].rstrip() if tail.endswith(".") else tail
        row = {"word": m["word"], "frame": int(m["frame"]), "tail": tail}
        if m["word"] in ("enters", "kernels"):
            tokens = tail.split()
            kv = {}
            for t in tokens:
                key, eq, value = t.lstrip("+").partition("=")
                if eq and key in ("set", "row", "arm", "gi_twin"):
                    kv.setdefault(key, []).append(value)
            module = "+pt_module" in tokens
            problem = None
            if module and (any(len(kv.get(k, [])) != 1 for k in ("set", "row", "arm")) or kv["set"][0] not in SETS):
                problem = f"module line without one set= (rr / nonrr), row= and arm=: '{tail}'"
            elif not module and any(k in kv for k in ("set", "row", "arm")):
                problem = f"set= / row= / arm= without +pt_module: '{tail}'"
            row |= {"names": [t for t in tokens if not t.startswith("+") and "=" not in t],
                    "arms": [t for t in tokens if t.startswith("+") and "=" not in t],
                    "module": module, "problem": problem, "twin": (kv.get("gi_twin") or [None])[0],
                    **{k: (kv.get(k) or [None])[0] if module else None for k in ("set", "row", "arm")}}
        out.append(row)
    return out


def kernel_lines(log):
    """The enters / kernels lines of a helper log (mode_lines' dicts)."""
    return [k for k in mode_lines(log) if k["word"] in ("enters", "kernels")]


def run_frames(bars, run):
    """A side run's mode-frame count from the bars file (5.13, F1: "run_frames": n for every run of the bar, or
    {"<run>": n}); None when the bars file names none (run_problems reads that INVALID)."""
    counts = bars.get("run_frames")
    return counts.get(run) if isinstance(counts, dict) else counts


def run_problems(log, name, module=None, twin=False, off_ok=False, *, frames):
    """The one strict run rule (5.0 non-vacuity; S1 + A1 + M2; F1). Returns (problems, entry frame or None, the first
    "leaves" / "waits" frame after the entry or None): the last two are the run's mark, which entry_problems() compares
    within a cell.
    module = (set, row, arm), a field None = any: every enters / kernels line is a module line of that set, row and arm.
    module = None: a kernels line and no "+pt_module" in any (twin=True: each names its twin by +gi_twin=).
    module = ANY: no check of the lines' content (B1 / B6 / B4 judge it as their bar, FAIL not INVALID).
    Both: exactly one "enters" line; no "leaves" / "waits" line before the run's last judged mode frame (entry +
    `frames`: the run's mode-frame count, a positive integer the job writes (5.13), else a problem: F1); no "RR profile
    off" line unless `off_ok` (A0000.3's hide runs)."""
    if not log:
        return [f"{name}: no helper log"], None, None
    lines = mode_lines(log)
    kern = [k for k in lines if k["word"] in ("enters", "kernels")]
    enters = [k["frame"] for k in lines if k["word"] == "enters"]
    problems = [] if kern else [f"{name}: no kernels line (Log Details on? A2)"]
    counted = isinstance(frames, int) and not isinstance(frames, bool) and frames > 0
    problems += [] if counted else [f"{name}: mode-frame count {frames!r} is not a positive integer (the job writes it: 5.13, F1)"]
    if kern and len(enters) != 1:
        problems.append(f"{name}: {len(enters)} 'enters' lines at frames {enters} (want one entry a run, 5.0 / A1)")
    problems += [f"{name}: {k['problem']}" for k in kern if k["problem"]]
    for k in kern if module != ANY else ():
        if module is not None:
            got = (k["set"], k["row"], k["arm"])
            if not k["module"] or any(w is not None and g != w for g, w in zip(got, module)):
                problems.append(f"{name}: kernels line at frame {k['frame']} '{k['tail']}' (want +pt_module set={module[0] or '*'}"
                                f" row={module[1] or '*'} arm={module[2] or '*'} in every line, S1)")
        elif "+pt_module" in k["tail"]:
            problems.append(f"{name}: +pt_module at frame {k['frame']} on a run that must not run the module")
        elif twin and not k["twin"]:
            problems.append(f"{name}: kernels line at frame {k['frame']} names no twin (+gi_twin=)")
    entry = enters[0] if len(enters) == 1 else None
    leave = None
    if entry is not None:
        leave = next((k["frame"] for k in lines if k["word"] in ("leaves", "waits") and k["frame"] > entry), None)
        problems += [f"{name}: '{k['word']}' at frame {k['frame']} inside the run's mode frames (entry {entry}, needs {frames}, A1)"
                     for k in lines if counted and k["word"] in ("leaves", "waits") and entry < k["frame"] < entry + frames]
    if not off_ok and OFF_LINE.search(log):
        problems.append(f"{name}: 'RR profile off: {OFF_LINE.search(log)[1]}' (a piece missing: the twin ran, S1)")
    return problems, entry, leave


def entry_problems(marks, cell):
    """5.0: the runs of one cell share one entry frame and one first "leaves" / "waits" frame after it (the mode-frame
    count; F1). `marks` = {run: (entry, leave)} from run_problems; runs without an entry are already problems."""
    marks = {r: m for r, m in marks.items() if m[0] is not None}
    return [f"{cell}: {what} {dict(sorted((r, m[i]) for r, m in marks.items()))} differ (5.0: one re-run after a warm-up, else UNJUDGED)"
            for i, what in ((0, "entry frames"), (1, "first 'leaves' frames (mode-frame counts)")) if len({m[i] for m in marks.values()}) > 1]
