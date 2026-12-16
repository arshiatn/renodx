"""Shared parts of the U3d judges (b_u3d_1215.md 5.0-5.10, bars B1-B15; R-1865).

Conventions (as test/tw_r1867/kat_r1867_cache_judge.py): run with `python -I`; one verdict line a bar and item,
"<VERDICT> <bar> <item>: <detail>"; a SUMMARY line; exit 0 = every bar PASS, 1 = a FAIL, 2 = INVALID (no FAIL),
3 = UNJUDGED (no FAIL, no INVALID: a control did not fire, numbers to ATN, the merge waits). INFO lines are prints of
stated / information rows and never change the exit code.

Job folder contract (written by the job scripts, read here):
- job.log: one line a build, "pin <build> helper <sha8> harness <sha8> dlssd <sha8>" (r1867's form; dlssd 00000000 for
  rows without RR). The pins file (JSON, sha-pinned before data) names the expected sha8 a build:
  {"builds": {"<build>": "<helper sha8>", ...}, "harness": "<sha8>", "dlssd": "<sha8>", "no_rr": ["<build>", ...]}
  (builds in "no_rr" may pin dlssd 00000000).
- <run>_helper.log: the helper's log of one run. The kernels line (3.2 "Logs"), one a mode change:
  "[K6] kernels: <names> +pt_module set=<rr|nonrr> row=<row> arm=<arm>" on the module route; the look-key / twin rows
  log "[K6] kernels: <names> +gi_twin=<twin name>" and no " +pt_module".
- dumps_<build>.tsv: "<dump name>\t<sha256>" a line (W0, M6-U9-0, A0000.3, T-starve checks 1-3).
"""
import hashlib
import json
import os
import re
import sys

ORDER = ("FAIL", "INVALID", "UNJUDGED", "PASS")
KERNELS = re.compile(r"\[K6\] kernels: (?P<names>.*?)(?: \+pt_module set=(?P<set>rr|nonrr) row=(?P<row>\S+) arm=(?P<arm>\S+))?"
                     r"(?: \+gi_twin=(?P<twin>\S+))?\s*$")
PIN = re.compile(r"pin (\S+) helper (\w{8}) harness (\w{8}) dlssd (\w{8})")


class Verdicts:
    """Collects the verdict lines of one judge run; finish() prints the summary and exits."""

    def __init__(self, title):
        self.rows = []
        print(title)

    def add(self, verdict, bar, detail):
        assert verdict in ORDER, verdict
        self.rows.append((verdict, bar))
        print(f"{verdict:8} {bar}: {detail}")
        return verdict

    def info(self, bar, detail):
        print(f"INFO     {bar}: {detail}")

    def judge(self, bar, problems, failures, passed):
        """INVALID if `problems`, else FAIL if `failures`, else PASS with `passed` as the detail."""
        if problems:
            return self.add("INVALID", bar, "; ".join(problems))
        if failures:
            return self.add("FAIL", bar, "; ".join(failures))
        return self.add("PASS", bar, passed)

    def finish(self):
        words = [v for v, _ in self.rows]
        print("SUMMARY " + ", ".join(f"{words.count(v)} {v}" for v in ORDER))
        sys.exit(1 if "FAIL" in words else 2 if "INVALID" in words else 3 if "UNJUDGED" in words else 0)


def text(path):
    """The file's text, or "" when it does not exist."""
    return open(path, encoding="utf-8", errors="replace").read() if os.path.exists(path) else ""


def sha256_file(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def load_pins(path):
    """The pins file and its sha8 (printed by every judge so the verdict names what it judged against)."""
    return json.loads(text(path) or "{}"), sha256_file(path)[:8].upper() if os.path.exists(path) else "none"


def pin_problems(folder, pins, builds):
    """Problems with job.log's pin lines for `builds` against the pins file (empty list: all pinned as expected)."""
    found = {m[1]: (m[2].upper(), m[3].upper(), m[4].upper()) for m in PIN.finditer(text(os.path.join(folder, "job.log")))}
    problems = []
    for build in builds:
        want = (pins.get("builds", {}).get(build, "?").upper(), pins.get("harness", "?").upper())
        got = found.get(build)
        if got is None:
            problems.append(f"no pin line for build {build}")
        elif got[:2] != want:
            problems.append(f"build {build} pinned helper {got[0]} harness {got[1]} (want {want[0]} / {want[1]})")
        elif got[2] != pins.get("dlssd", "?").upper() and not (got[2] == "00000000" and build in pins.get("no_rr", [])):
            problems.append(f"build {build} dlssd {got[2]} (want {pins.get('dlssd')})")
    return problems


def dumps(folder, build):
    """{dump name: sha256} of dumps_<build>.tsv, or None when the file is missing or empty."""
    rows = {}
    for line in text(os.path.join(folder, f"dumps_{build}.tsv")).splitlines():
        name, _, sha = line.partition("\t")
        if name.strip() and sha.strip():
            rows[name.strip()] = sha.strip().lower()
    return rows or None


def kernel_lines(log):
    """Every kernels line of a helper log as a dict: names, set, row, arm (None off the module route), twin."""
    out = []
    for line in log.splitlines():
        m = KERNELS.search(line)
        if m:
            out.append({k: m[k] for k in ("names", "set", "row", "arm", "twin")} | {"module": m["set"] is not None})
    return out
