"""judge.py <plays' folder> <recordings> [base]: run.ps1's bars.

Red: a play that did not finish; a play with the validation whose log does not say that it is on; a planted fault without an error of its own;
an error about our own builds that KNOWN does not explain; a play without the switch that says anything, or gives other bytes than the code
before it. A warning is a find to read, not red.
"""
import collections
import filecmp
import pathlib
import re
import sys

# Errors of our own builds that are read and understood: the message's code -> the reason.
KNOWN = {}

MESSAGE = re.compile(r"\[TW ray tracing\] Ray validation: (ERROR|WARNING) \[(.*?)\] (.*) \((\d+) times\) (.*)")
STATE_ON = "Ray tracing validation on."
STATE_REFUSED = "Ray tracing validation refused"

folder = pathlib.Path(sys.argv[1])
recordings = int(sys.argv[2])
has_base = "base" in sys.argv[3:]
red = 0


def say(good, text):
    global red
    red += not good
    print(("PASS " if good else "FAIL ") + text)


class Play:
    def __init__(self, name):
        self.name = name
        log = folder / name / "renodx-tw-play.log"
        self.log = log.read_text(encoding="utf-8", errors="replace") if log.is_file() else ""
        self.finished = (folder / name / "complete.txt").is_file() and "[TW player] Played:" in self.log
        self.counts = collections.Counter()
        self.details = {}
        for severity, code, text, count, details in MESSAGE.findall(self.log):
            self.counts[severity, code, text] += int(count)
            self.details.setdefault((severity, code, text), details.strip())

    def is_on(self):
        return STATE_ON in self.log and STATE_REFUSED not in self.log


def planted(play, clean, fault, words):
    say(f"Planted ray tracing fault {fault} built." in play.log, f"{play.name}: the fault was planted")
    more = [key for key, count in play.counts.items() if key[0] == "ERROR" and count > clean.counts[key]]
    named = [key for key in more if re.search(words, " ".join((*key[1:], play.details[key])), re.IGNORECASE)]
    say(bool(named), f"{play.name}: the planted fault is reported ({len(more)} more errors than without it, {len(named)} name it)")
    for key in more:
        print(f"     [{key[1]}] {key[2]} | {play.details[key]}")


def files(name):
    return sorted(path.name for pattern in ("output_*.bin", "digest_*.txt") for path in (folder / name).glob(pattern))


def same(a, b):
    names = files(a)
    return bool(names) and names == files(b) and all(filecmp.cmp(folder / a / name, folder / b / name, shallow=False) for name in names)


on_rows = ["on"] + [f"on_{index}" for index in range(1, recordings)]
validated = ["layer_blas", "layer_clas", "blas", "clas", *on_rows]
plays = {name: Play(name) for name in [*validated, "blas_off", "late", "off", *(["base", "base2"] if has_base else [])]}
for play in plays.values():
    say(play.finished, f"{play.name}: played to its end")
for name in validated:
    say(plays[name].is_on(), f"{name}: the validation is on")
for name in ("layer_blas", "blas"):
    planted(plays[name], plays["on"], "blas", r"\b(index|indices)\b")
for name in ("layer_clas", "clas"):
    planted(plays[name], plays["on"], "clas", r"\b(index|indices|arg\w*|cluster\w*|clas)\b")
for name in ("layer_blas", "layer_clas"):
    errors = re.findall(r"D3D12: (?:ERROR|CORRUPTION).*", plays[name].log)
    say(not errors, f"{name}: D3D12's debug layer has {len(errors)} errors" + "".join("\n     " + error[:300] for error in errors[:5]))
for name in on_rows:
    unexplained = [key for key in plays[name].counts if key[0] == "ERROR" and key[1] not in KNOWN]
    say(not unexplained, f"{name}: {len(unexplained)} errors of our own builds that nobody has explained")
    for key, count in plays[name].counts.items():
        print(f"     {key[0]} [{key[1]}] {key[2]} ({count} times) | {plays[name].details[key]}")
late = plays["late"]
say(not late.is_on() and STATE_REFUSED in late.log, "late: asked for behind the first ray tracing call, it is refused and the log says so")
for line in re.findall(rf"{STATE_REFUSED}[^\n]*?\.", late.log):
    print("     " + line)
say("Planted ray tracing fault blas built." in plays["blas_off"].log and not plays["blas_off"].counts and STATE_ON not in plays["blas_off"].log,
    "blas_off: without the switch the planted fault says nothing")
say("Ray tracing validation" not in plays["off"].log and not plays["off"].counts, "off: no word of it")
if has_base:
    say(same("base", "base2"), "base: two plays of the code before give the same bytes")
    say(same("off", "base"), "off: the bytes of the code before")
print("REPORT pictures with the validation on: " + ("the same bytes as without" if same("on", "off") else "NOT the same bytes as without"))
print("FAIL" if red else "PASS")
sys.exit(red != 0)
