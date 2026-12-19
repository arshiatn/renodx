"""Self-test of kat_r1867_cache_judge.py: a planted good job (every bar PASS) and one planted edit per case
(fable_r1867_cache_judge_1215.md 5.2 for the cases after missing_frame).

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
            "21:00:00 release switch RENODX_TW_TEST_DRAWN_GRASS_RELEASE=8 (the KAT runs)\n")
READY = ("[TW ray tracing] First-hit probe: 28 rays. Drawn grass versions released after 8 unused frames"
         " (RENODX_TW_TEST_DRAWN_GRASS_RELEASE).\n")
PATHS = ("P1", "P2", "P1_ptlas")
BARS = ("C1", "C2", "C3", "C4")


def good_words():
    words = {f: "refitted" for f in range(64, 124)}
    words.update({93: "rebuilt", 96: "rebuilt", 104: "rebuilt", 122: "rebuilt"})
    words.update({f: "none" for f in list(range(106, 110)) + list(range(112, 122))})
    return words


def write(case, log=GOOD_LOG, **plants):
    """plants: "all" or a path -> {edits, done, drop, end, untraced, label, helper, tail, run}; a path's own plants win."""
    folder = os.path.join(TEMP, case)
    os.makedirs(folder)
    open(os.path.join(folder, "job.log"), "w").write(log)
    for path in PATHS:
        plant = {"edits": {}, "done": (124, 124), "drop": (), "end": 123, "untraced": (), "label": path.split("_")[0],
                 "helper": READY, "tail": "", "run": True, **plants.get("all", {}), **plants.get(path, {})}
        words = good_words()
        words.update(plant["edits"])
        lines = [f"KAT1867 STATUS {plant['label']} frame {f} traced {0 if f in plant['untraced'] else 1} | Ray tracing: x"
                 f" (drawn grass {words[f - 1] if f in plant['untraced'] else w}; terrain 0.0, grass and leaves 0.0; y)\n"
                 for f, w in sorted(words.items()) if f not in plant["drop"] and f <= plant["end"]]
        done = f"KAT1867 DONE {plant['label']} traced {plant['done'][0]} of {plant['done'][1]} frames\n" if plant["done"] else ""
        if plant["run"]:
            open(os.path.join(folder, f"kat_fix_{path}.txt"), "w").write("".join(lines) + plant["tail"] + done)
        open(os.path.join(folder, f"kat_fix_{path}_helper.log"), "w").write(plant["helper"])
    return folder


def every(paths, verdict="INVALID", bars=BARS):
    return {(c, p): verdict for c in bars for p in paths}


# case: (folder, {(bar prefix, path): verdict} expected for the listed bars (the rest PASS), exit code)
CASES = {
    "good": (write("good"), {}, 0),
    "c1_fail": (write("c1_fail", P1={"edits": {102: "rebuilt"}}), {("C1", "P1"): "FAIL"}, 1),
    "c2_fail": (write("c2_fail", P2={"edits": {104: "refitted"}}), {("C2", "P2"): "FAIL"}, 1),
    "c3_fail": (write("c3_fail", P1={"edits": {110: "rebuilt"}}), {("C3", "P1"): "FAIL"}, 1),
    "c3_none": (write("c3_none", P2={"edits": {107: "refitted"}}), {("C3", "P2"): "FAIL"}, 1),
    "c4_fail": (write("c4_fail", P2={"edits": {122: "refitted"}}), {("C4", "P2"): "FAIL"}, 1),
    "c1_late_rebuild": (write("c1_late_rebuild", P1={"edits": {93: "refitted", 65: "rebuilt"}}), {("C1", "P1"): "INVALID"}, 2),
    "no_switch": (write("no_switch", log=GOOD_LOG.replace("=8", "=9")), every(PATHS), 2),
    "wrong_pin": (write("wrong_pin", log=GOOD_LOG.replace(f"fix helper {PIN}", "fix helper 14DE7BE4")), every(PATHS), 2),
    "two_harnesses": (write("two_harnesses", log=GOOD_LOG.replace("1D80247B dlssd 00000000\n21:00:00 pin fix", "C8C19891 dlssd 00000000\n21:00:00 pin fix")),
                      every(PATHS), 2),
    "short_run": (write("short_run", all={"done": (101, 101)}), every(PATHS), 2),
    "missing_frame": (write("missing_frame", all={"drop": (115,)}), every(PATHS), 2),
    "c2_rebuild_67": (write("c2_rebuild_67", P1={"edits": {93: "refitted", 67: "rebuilt"}}), {("C2", "P1"): "INVALID"}, 2),
    "c1_rebuild_66": (write("c1_rebuild_66", P1={"edits": {93: "refitted", 66: "rebuilt"}}), {("C1", "P1"): "INVALID"}, 2),
    "no_steady_rebuild": (write("no_steady_rebuild", P1={"edits": {93: "refitted"}}), every(["P1"], bars=("C1", "C2")), 2),
    "fail_and_invalid": (write("fail_and_invalid", P1={"edits": {93: "refitted", 65: "rebuilt"}}, P2={"edits": {104: "refitted"}}),
                         {("C1", "P1"): "INVALID", ("C2", "P2"): "FAIL"}, 1),
    "no_run_file": (write("no_run_file", P2={"run": False}), every(["P2"]), 2),
    "other_path_lines": (write("other_path_lines", P2={"label": "P1"}), every(["P2"]), 2),
    "switch_80": (write("switch_80", log=GOOD_LOG.replace("=8 (the KAT runs)", "=80 (the KAT runs)")), every(PATHS), 2),
    "other_harness": (write("other_harness", log=GOOD_LOG.replace("1D80247B", "C8C19891")), every(PATHS), 2),
    "helper_ignored": (write("helper_ignored", P2={"helper": "[TW ray tracing] First-hit probe: 28 rays. RENODX_TW_TEST_DRAWN_GRASS_RELEASE 0 is not 1..3600: ignored.\n"}),
                       every(["P2"]), 2),
    "died_at_119": (write("died_at_119", P1={"end": 118, "tail": "KAT1867 frame 119: the helper's device changed\n", "done": None}),
                    {("C4", "P1"): "FAIL"}, 1),
    "died_at_104": (write("died_at_104", P2={"end": 103, "done": None}), {("C2", "P2"): "FAIL", ("C3", "P2"): "INVALID", ("C4", "P2"): "INVALID"}, 1),
    "died_at_98": (write("died_at_98", P1={"end": 97, "done": None}), every(["P1"]), 2),
    "untraced_120": (write("untraced_120", all={"done": (123, 124)}, P1_ptlas={"untraced": (120,)}),
                     {**every(["P1", "P2"]), ("C4", "P1_ptlas"): "FAIL"}, 1),
    "c2_second_frame": (write("c2_second_frame", P1={"edits": {105: "rebuilt"}}), {("C2", "P1"): "FAIL"}, 1),
}

failed = 0
for case, (folder, expected, code) in CASES.items():
    result = subprocess.run([sys.executable, "-I", JUDGE, PIN, folder], capture_output=True, text=True)
    got = {}
    for line in result.stdout.splitlines():
        parts = line.split()
        if parts and parts[0] in ("PASS", "FAIL", "INVALID") and len(parts) > 1 and parts[1].startswith("C"):
            got[(parts[1], line.split(":")[0].split()[-1])] = parts[0]
    want = {(c, p): expected.get((c, p), "PASS") for c in BARS for p in PATHS}
    ok = got == want and result.returncode == code
    failed += not ok
    print(f"{'ok' if ok else 'WRONG':5} {case}: exit {result.returncode} (want {code})" + ("" if ok else f"; got {got}; want {want}"))
print(f"{len(CASES) - failed} of {len(CASES)} cases as expected")
sys.exit(1 if failed else 0)
