"""Shared by the five U3d self-tests (no bar lives here): a copy of the six judge files with planted text edits, for the
ATN switch-off cases (one u3d_common.ATN line replaced by exact text) and for the mutants the follow-up cases must kill
(opus_u3d_judge_fix_check_1216.md section 4's mechanism; F11). The copy's job.log pins are its own bytes, so a copy reads
its job as the committed judge reads a planted one (a pin mismatch would make every mutant look killed).
"""
import hashlib
import os
import re
import shutil

FILES = ("u3d_common.py", "u3d_judge_bytes.py", "u3d_judge_units.py", "u3d_judge_liveness.py", "u3d_judge_kq.py", "u3d_judge_nfrrns.py")
JUDGE_PIN = re.compile(r"(\bpin judge (\S+) )([0-9A-Fa-f]{8})")


def sha8(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()[:8].upper()


def atn(key, committed, value):
    """The edit that flips one u3d_common.ATN key: its committed line (exact text) to `value` (Python source)."""
    return ("u3d_common.py", f'    "{key}": {committed},', f'    "{key}": {value},')


def judge_copy(here, folder, edits):
    """Copies the six judge files into <folder>/judge, applies `edits` [(file, old text, new text)] (each old text found
    exactly once, else the self-test stops), re-pins <folder>/job.log's "pin judge" lines to the copy; returns the copy."""
    out = os.path.join(folder, "judge")
    os.makedirs(out)
    for name in FILES:
        shutil.copyfile(os.path.join(here, name), os.path.join(out, name))
    for name, old, new in edits:
        path = os.path.join(out, name)
        body = open(path, encoding="utf-8", newline="").read()
        if body.count(old) != 1:
            raise SystemExit(f"judge edit in {name}: {old[:80]!r} found {body.count(old)} times (want exactly 1)")
        open(path, "w", encoding="utf-8", newline="").write(body.replace(old, new))
    log = os.path.join(folder, "job.log")
    if os.path.exists(log):
        body = open(log, encoding="utf-8", newline="").read()
        body = JUDGE_PIN.sub(lambda m: m[1] + sha8(os.path.join(out, m[2])) if m[2] in FILES else m[0], body)
        open(log, "w", encoding="utf-8", newline="").write(body)
    return out


def mutant_folder(folder, mutant):
    """A copy of a case's job folder for one mutant's run (the case's own judge copy left out)."""
    out = f"{folder}__{mutant}"
    shutil.copytree(folder, out, ignore=shutil.ignore_patterns("judge"))
    return out
