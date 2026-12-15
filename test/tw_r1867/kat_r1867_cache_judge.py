"""R-1867 fix round 2 judge: the drawn grass's BLAS versions after the frozen judge's frames (review_r1867_fix_1215.md
SHOULD 3). The frozen kat_r1867_judge.py (3e9aa3c0) still judges frames 64..100 of the same runs; this file reads only
kat_fix_P1 / kat_fix_P2's drawn grass status word ("(drawn grass <word>; ...", the frozen judge's regex) of frames 95..123
of the extended harness (testbin\\scratch\\r1867g_, kat_r1867.hpp: G = 96; G + 6 A's strip back, G + 8 A's key 302 -> 312,
G + 10..13 and G + 16..25 no drawn grass, LAST = G + 27), run with RENODX_TW_TEST_DRAWN_GRASS_RELEASE=8.

Usage: python -I kat_r1867_cache_judge.py <fix helper sha8> <job folder>
Bars, per path P1 / P2 (frames):
  C1 returning layout: 101, 102, 103 refitted (the steady layout's version refits after 6 frames of another layout).
  C2 same counts, other key: 104 rebuilt, 105 refitted (A's key changes, every vertex count stays).
  C3 short gap kept: 106..109 none, 110 and 111 refitted (4 frames without drawn grass < 8: the version stays).
  C4 release: 112..121 none, 122 rebuilt, 123 refitted (10 frames without drawn grass > 8: the version went).
INVALID (every bar of that path): no run file, not "DONE <P> traced 124 of 124", a frame 64..123 without a status, the job's
fix pin not <sha8>, base and fix on other harnesses, no "release switch RENODX_TW_TEST_DRAWN_GRASS_RELEASE=8" line in
job.log; C1 also when the steady window's last rebuild is before frame 67 (its version's 30th refit would fall in 102..103).
Exit 0 = all PASS, 1 = a FAIL, 2 = INVALID only.
"""
import os
import re
import sys

G = 96
LAST = G + 27
RELEASE = 8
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
if len({h for _, h in pins.values()}) != 1:
    job_problems.append(f"harness pins {pins}")
if f"release switch RENODX_TW_TEST_DRAWN_GRASS_RELEASE={RELEASE}" not in log:
    job_problems.append(f"no release switch {RELEASE} line in job.log")
print(f"cache judge; job {os.path.basename(os.path.normpath(folder))}, pins {pins}")

verdicts = []
for path in ("P1", "P2"):
    run = os.path.join(folder, f"kat_fix_{path}.txt")
    status, done = {}, None
    for line in open(run, encoding="utf-8", errors="replace") if os.path.exists(run) else []:
        m = re.match(r"KAT1867 STATUS \w+ frame (\d+) traced \d+ \|.*\(drawn grass (\w+); ", line)
        if m:
            status[int(m[1])] = m[2]
        m = re.match(r"KAT1867 DONE \w+ traced (\d+) of (\d+)", line)
        if m:
            done = (int(m[1]), int(m[2]))
    problems = list(job_problems)
    if done != (LAST + 1, LAST + 1):
        problems.append(f"done {done} (want traced {LAST + 1} of {LAST + 1})")
    missing = [f for f in range(64, LAST + 1) if f not in status]
    if missing:
        problems.append(f"no status for frames {missing[:5]}{'...' if len(missing) > 5 else ''}")
    rebuilds = [f for f in range(64, G) if status.get(f) == "rebuilt"]
    words = " ".join(f"{f}:{status.get(f, '?')[:4]}" for f in range(95, LAST + 1))
    print(f"        {path} frames 95..{LAST}: {words}; steady rebuilds {rebuilds}")
    for name, want in BARS.items():
        own = problems + ([f"last steady rebuild {rebuilds[-1:] or 'none'} (want >= 67)"] if name.startswith("C1") and (not rebuilds or rebuilds[-1] < 67) else [])
        if own:
            verdict, detail = "INVALID", "; ".join(own)
        else:
            wrong = [f"{f}:{status[f]} (want {w})" for f, w in want.items() if status[f] != w]
            verdict, detail = ("FAIL", ", ".join(wrong)) if wrong else ("PASS", ", ".join(f"{f}:{w[:4]}" for f, w in want.items()))
        verdicts.append(verdict)
        print(f"{verdict:7} {name} {path}: {detail}")
print(f"SUMMARY {verdicts.count('FAIL')} FAIL, {verdicts.count('INVALID')} INVALID, {verdicts.count('PASS')} PASS")
sys.exit(1 if "FAIL" in verdicts else 2 if "INVALID" in verdicts else 0)
