"""The frozen R-1867 judge (kat_r1867_judge.py, sha8 3e9aa3c0) run for a fix helper build other than 0CECE050.

Usage: python -I judge_pinned.py <fix helper sha8> <job folder> [<job folder> ...]
The judge's bars are frozen; its HELPERS line names the fix helper the 12-15 rerun judged (0CECE050). A later fix build
(R-1867's fix round: the drawn grass's BLAS versions) is judged by the same file with that one pin set to the build under
test: the file's bytes are checked against the frozen sha8 and left unchanged on disk, only the HELPERS line is replaced in
memory, and the judge still prints its own sha8 (3e9aa3c0, from the file). Every bar text, threshold and validity clause is
the frozen judge's.
"""
import hashlib
import os
import sys

FROZEN = "3e9aa3c0"
FROZEN_PINS = b'HELPERS = {"base": "66682DF3", "fix": "0CECE050"}'

judge = os.path.join(os.path.dirname(os.path.abspath(__file__)), "kat_r1867_judge.py")
source = open(judge, "rb").read()
sha8 = hashlib.sha256(source).hexdigest()[:8]
if sha8 != FROZEN or source.count(FROZEN_PINS) != 1:
    sys.exit(f"judge {sha8} is not the frozen {FROZEN} (or its HELPERS line moved): stop")
pin = sys.argv[1].upper()
if len(pin) != 8 or any(c not in "0123456789ABCDEF" for c in pin):
    sys.exit(f"{pin} is not a sha8")
print(f"frozen judge {FROZEN}, its fix helper pin 0CECE050 -> {pin} (the build under test); no other byte changed")
sys.argv = [judge] + sys.argv[2:]
exec(compile(source.replace(FROZEN_PINS, f'HELPERS = {{"base": "66682DF3", "fix": "{pin}"}}'.encode()), judge, "exec"),
     {"__name__": "__main__", "__file__": judge})
