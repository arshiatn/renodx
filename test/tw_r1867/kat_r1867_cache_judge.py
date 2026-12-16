"""R-1867 fix round 2 judge, amended 12-15 (fable_r1867_cache_judge_1215.md 5.1): the drawn grass's BLAS versions after
the frozen judge's frames (review_r1867_fix_1215.md SHOULD 3). The frozen kat_r1867_judge.py (3e9aa3c0) still judges
frames 64..100 of the same runs; this file reads only kat_fix_P1 / kat_fix_P2 / kat_fix_P1_ptlas's traced drawn grass
status word ("(drawn grass <word>; ...", the frozen judge's regex; the PTLAS run prints P1) and each run's _helper.log.
It needs every frame 64..123 (64..95 the steady window), judges 101..123 and prints 95..123, of the extended harness
(testbin\\scratch\\r1867g_, kat_r1867.hpp: G = 96; G + 6 A's strip back, G + 8 A's key 302 -> 312, G + 10..13 and
G + 16..25 no drawn grass, LAST = G + 27), run with RENODX_TW_TEST_DRAWN_GRASS_RELEASE=8.

Usage: python -I kat_r1867_cache_judge.py <fix helper sha8> <job folder>
Bars, per path P1 / P2 / P1_ptlas (frames):
  C1 returning layout: 101, 102, 103 refitted (the steady layout's version refits after 6 frames of another layout).
  C2 same counts, other key: 104 rebuilt, 105 refitted (A's key changes, every vertex count stays).
  C3 short gap kept: 106..109 none, 110 and 111 refitted (4 frames without drawn grass < 8: the version stays).
  C4 release: 112..121 none, 122 rebuilt, 123 refitted (10 frames without drawn grass > 8: the version went).
INVALID (every bar of that path): no run file, lines of another path, a frame 64..123 without a traced status in a run
that says "DONE <P> traced 124 of 124", a run that ended at or before frame 100, the job's fix pin not <sha8>, a harness
other than 1D80247B, no "release switch RENODX_TW_TEST_DRAWN_GRASS_RELEASE=8" line in job.log, no "released after 8
unused frames" in the run's helper log; C1 also when the steady window's last rebuild is before frame 67 (its version's
30th refit would fall in 102..103); C2 also when it is frame 67 (a key-blind build would rebuild at 104 for its 30th
refit, not for the key); both when the steady window has no rebuild.
A run whose first frame without a traced status is in 101..123 (no full DONE): the bar holding that frame FAILs, the bars
before it are judged, the bars after it are INVALID.
Exit 0 = all PASS, 1 = a FAIL, 2 = INVALID only.
"""
import os
import re
import sys

G = 96
LAST = G + 27
RELEASE = 8
HARNESS = "1D80247B"
BARS = {
    "C1 returning layout": {101: "refitted", 102: "refitted", 103: "refitted"},
    "C2 same counts, other key": {104: "rebuilt", 105: "refitted"},
    "C3 short gap kept": {**{f: "none" for f in range(106, 110)}, 110: "refitted", 111: "refitted"},
    "C4 release": {**{f: "none" for f in range(112, 122)}, 122: "rebuilt", 123: "refitted"},
}

pin, folder = sys.argv[1].upper(), sys.argv[2]
log = open(os.path.join(folder, "job.log"), encoding="utf-8", errors="replace").read() if os.path.exists(os.path.join(folder, "job.log")) else ""
pins = {m[1]: (m[2].upper(), m[3].upper()) for m in re.finditer(r"pin (base|fix) helper (\w+) harness (\w+)", log)}
job_problems = [] if pins.get("fix", ("",))[0] == pin else [f"fix pin {pins.get('fix', ('none',))[0]} (want {pin})"]
if {h for _, h in pins.values()} != {HARNESS}:
    job_problems.append(f"harness pins {pins} (want {HARNESS})")
if not re.search(rf"release switch RENODX_TW_TEST_DRAWN_GRASS_RELEASE={RELEASE}\b", log):
    job_problems.append(f"no release switch {RELEASE} line in job.log")
print(f"cache judge; job {os.path.basename(os.path.normpath(folder))}, pins {pins}")

verdicts = []
for path in ("P1", "P2", "P1_ptlas"):
    run = os.path.join(folder, f"kat_fix_{path}.txt")
    label = path.split("_")[0]
    status, done = {}, None
    for line in open(run, encoding="utf-8", errors="replace") if os.path.exists(run) else []:
        m = re.match(rf"KAT1867 STATUS {label} frame (\d+) traced 1 \|.*\(drawn grass (\w+); ", line)
        if m:
            status[int(m[1])] = m[2]
        m = re.match(rf"KAT1867 DONE {label} traced (\d+) of (\d+)", line)
        if m:
            done = (int(m[1]), int(m[2]))
    problems = list(job_problems)
    helper_log = os.path.join(folder, f"kat_fix_{path}_helper.log")
    if f"released after {RELEASE} unused frames" not in (open(helper_log, encoding="utf-8", errors="replace").read() if os.path.exists(helper_log) else ""):
        problems.append(f"no 'released after {RELEASE} unused frames' in kat_fix_{path}_helper.log")
    missing = [f for f in range(64, LAST + 1) if f not in status]
    died = missing[0] if missing and missing[0] > G + 4 and done != (LAST + 1, LAST + 1) else None
    if died is None and done != (LAST + 1, LAST + 1):
        problems.append(f"done {done} (want traced {LAST + 1} of {LAST + 1})")
    if died is None and missing:
        problems.append(f"no status for frames {missing[:5]}{'...' if len(missing) > 5 else ''}")
    rebuilds = [f for f in range(64, G) if status.get(f) == "rebuilt"]
    words = " ".join(f"{f}:{status.get(f, '?')[:4]}" for f in range(95, LAST + 1))
    print(f"        {path} frames 95..{LAST}: {words}; steady rebuilds {rebuilds}")
    for name, want in BARS.items():
        own = list(problems)
        if name.startswith("C1") and (not rebuilds or rebuilds[-1] < 67):
            own.append(f"last steady rebuild {rebuilds[-1:] or 'none'} (want >= 67)")
        if name.startswith("C2") and (not rebuilds or rebuilds[-1] == 67):
            own.append(f"last steady rebuild {rebuilds[-1:] or 'none'} (want one, not 67)")
        if died is not None and died < min(want):
            own.append(f"no traced status from frame {died}")
        if own:
            verdict, detail = "INVALID", "; ".join(own)
        elif died is not None and died <= max(want):
            verdict, detail = "FAIL", f"no traced status from frame {died} (done {done})"
        else:
            wrong = [f"{f}:{status[f]} (want {w})" for f, w in want.items() if status[f] != w]
            verdict, detail = ("FAIL", ", ".join(wrong)) if wrong else ("PASS", ", ".join(f"{f}:{w[:4]}" for f, w in want.items()))
        verdicts.append(verdict)
        print(f"{verdict:7} {name} {path}: {detail}")
print(f"SUMMARY {verdicts.count('FAIL')} FAIL, {verdicts.count('INVALID')} INVALID, {verdicts.count('PASS')} PASS")
sys.exit(1 if "FAIL" in verdicts else 2 if "INVALID" in verdicts else 0)
