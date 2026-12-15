"""Self-test of kat_r1867_cache_judge.py: a planted good job (every bar PASS) and one planted edit per case.

Usage: python -I kat_r1867_cache_selftest.py <empty temp folder>
Exit 0 when every case gives its expected verdicts and exit code.
"""
import os
import subprocess
import sys

TEMP = sys.argv[1]
JUDGE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "kat_r1867_cache_judge.py")
PIN = "5814899C"
GOOD_LOG = (f"21:00:00 pin base helper 66682DF3 harness 1D80247B dlssd 00000000\n21:00:00 pin fix helper {PIN} harness 1D80247B dlssd 00000000\n"
            "21:00:00 release switch RENODX_TW_TEST_DRAWN_GRASS_RELEASE=8\n")


def good_words():
    words = {f: "refitted" for f in range(64, 124)}
    words.update({93: "rebuilt", 96: "rebuilt", 104: "rebuilt", 122: "rebuilt"})
    words.update({f: "none" for f in list(range(106, 110)) + list(range(112, 122))})
    return words


def write(case, log=GOOD_LOG, edits=None, done=(124, 124), drop=()):
    folder = os.path.join(TEMP, case)
    os.makedirs(folder)
    open(os.path.join(folder, "job.log"), "w").write(log)
    for path in ("P1", "P2"):
        words = good_words()
        words.update((edits or {}).get(path, {}))
        lines = [f"KAT1867 STATUS {path} frame {f} traced 1 | Ray tracing: x (drawn grass {w}; terrain 0.0, grass and leaves 0.0; y)\n"
                 for f, w in sorted(words.items()) if f not in drop]
        open(os.path.join(folder, f"kat_fix_{path}.txt"), "w").write("".join(lines) + f"KAT1867 DONE {path} traced {done[0]} of {done[1]} frames\n")
    return folder


# case: (folder, {(bar prefix, path): verdict} expected for the listed bars (the rest PASS), exit code)
CASES = {
    "good": (write("good"), {}, 0),
    "c1_fail": (write("c1_fail", edits={"P1": {102: "rebuilt"}}), {("C1", "P1"): "FAIL"}, 1),
    "c2_fail": (write("c2_fail", edits={"P2": {104: "refitted"}}), {("C2", "P2"): "FAIL"}, 1),
    "c3_fail": (write("c3_fail", edits={"P1": {110: "rebuilt"}}), {("C3", "P1"): "FAIL"}, 1),
    "c3_none": (write("c3_none", edits={"P2": {107: "refitted"}}), {("C3", "P2"): "FAIL"}, 1),
    "c4_fail": (write("c4_fail", edits={"P2": {122: "refitted"}}), {("C4", "P2"): "FAIL"}, 1),
    "c1_late_rebuild": (write("c1_late_rebuild", edits={"P1": {93: "refitted", 65: "rebuilt"}}), {("C1", "P1"): "INVALID"}, 2),
    "no_switch": (write("no_switch", log=GOOD_LOG.replace("=8", "=9")), {(c, p): "INVALID" for c in ("C1", "C2", "C3", "C4") for p in ("P1", "P2")}, 2),
    "wrong_pin": (write("wrong_pin", log=GOOD_LOG.replace(f"fix helper {PIN}", "fix helper 14DE7BE4")), {(c, p): "INVALID" for c in ("C1", "C2", "C3", "C4") for p in ("P1", "P2")}, 2),
    "two_harnesses": (write("two_harnesses", log=GOOD_LOG.replace("1D80247B dlssd 00000000\n21:00:00 pin fix", "C8C19891 dlssd 00000000\n21:00:00 pin fix")),
                      {(c, p): "INVALID" for c in ("C1", "C2", "C3", "C4") for p in ("P1", "P2")}, 2),
    "short_run": (write("short_run", done=(101, 101)), {(c, p): "INVALID" for c in ("C1", "C2", "C3", "C4") for p in ("P1", "P2")}, 2),
    "missing_frame": (write("missing_frame", drop=(115,)), {(c, p): "INVALID" for c in ("C1", "C2", "C3", "C4") for p in ("P1", "P2")}, 2),
}

failed = 0
for case, (folder, expected, code) in CASES.items():
    result = subprocess.run([sys.executable, "-I", JUDGE, PIN, folder], capture_output=True, text=True)
    got = {}
    for line in result.stdout.splitlines():
        parts = line.split()
        if parts and parts[0] in ("PASS", "FAIL", "INVALID") and len(parts) > 1 and parts[1].startswith("C"):
            got[(parts[1], line.split(":")[0].split()[-1])] = parts[0]
    want = {(c, p): expected.get((c, p), "PASS") for c in ("C1", "C2", "C3", "C4") for p in ("P1", "P2")}
    ok = got == want and result.returncode == code
    failed += not ok
    print(f"{'ok' if ok else 'WRONG':5} {case}: exit {result.returncode} (want {code})" + ("" if ok else f"; got {got}; want {want}"))
print(f"{len(CASES) - failed} of {len(CASES)} cases as expected")
sys.exit(1 if failed else 0)
