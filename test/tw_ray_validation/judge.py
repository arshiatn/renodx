"""judge.py <plays' folder> <recordings> [base]: run.ps1's bars.

Red: a play that did not finish; a play with the validation whose log does not say that it is on; a planted fault without an error of its own (a cluster's: said, not red, see UNCOVERED);
an error about our own builds, in any play, that KNOWN does not explain; a play without the switch that says anything, or gives other bytes than the code
before it. A warning is a find to read, not red.
"""
import collections
import pathlib
import re
import sys

# Errors of our own builds that are read and understood: (code, words its text or details must hold, the most times a play, the reason).
# Never a code alone: the next real fault with that code would be hidden.
KNOWN = []

# Planted faults that the driver may be silent about: said in the output, and nothing is claimed for such builds. The cluster's fault is a
# right one (12-30, read twice): vertex index 3 of 3 vertices, and geometry index 1 over the build's maxGeometryIndexValue 0 [NV: nvapi.h:21063],
# on the queue where the BLAS's fault is reported; each of the two alone was built as well (address and size read back) and driver 595.79 said nothing, against
# [NV: RTXMG DEBUGGING.md:41]. A driver that does report it is told too, and must then name it.
UNCOVERED = ("clas",)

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
        played = folder / name / "played.txt"
        self.finished = played.is_file() and "[TW player] Played:" in self.log
        driver = re.search(r" driver (\S+)\s*$", played.read_text(encoding="utf-8-sig")) if played.is_file() else None
        self.driver = driver[1] if driver else "unknown"
        self.unread = len(re.findall(r"Ray validation: (?:ERROR|WARNING)", self.log)) - len(MESSAGE.findall(self.log))
        self.counts = collections.Counter()
        self.details = {}
        for severity, code, text, count, details in MESSAGE.findall(self.log):
            self.counts[severity, code, text] += int(count)
            self.details.setdefault((severity, code, text), details.strip())

    def is_on(self):
        return STATE_ON in self.log and STATE_REFUSED not in self.log

    def unexplained(self):
        return [key for key, count in self.counts.items() if key[0] == "ERROR" and not any(
            code == key[1] and count <= most and re.search(words, f"{key[2]} {self.details[key]}") for code, words, most, _ in KNOWN)]


def planted(play, clean, fault, words):
    say(f"Planted ray tracing fault {fault} built." in play.log, f"{play.name}: the fault was planted")
    more = [key for key, count in play.counts.items() if key[0] == "ERROR" and count > clean.counts[key]]
    named = [key for key in more if re.search(words, " ".join((*key[1:], play.details[key])), re.IGNORECASE)]
    if fault in UNCOVERED and not more:
        print(f"NOT COVERED {play.name}: driver {play.driver}'s validation is silent about a wrong {fault} build; the plays' silence says nothing about ours")
    else:
        say(bool(named), f"{play.name}: the planted fault is reported ({len(more)} more errors than without it, {len(named)} name it)")
        if fault in UNCOVERED and named:
            print(f"COVERED {play.name}: driver {play.driver}'s validation names a wrong {fault} build: take {fault} out of UNCOVERED")
    others = [key for key in play.unexplained() if key not in named]
    say(not others, f"{play.name}: {len(others)} errors beside the planted one that nobody has explained")
    for key in dict.fromkeys(more + others):
        print(f"     [{key[1]}] {key[2]} | {play.details[key]}")


def files(name):
    return sorted(path.name for pattern in ("output_*.bin", "digest_*.txt") for path in (folder / name).glob(pattern))


# Without an output's head (rt_recording.h FileHeader, 96 bytes): its last field names the helper's build, which no other helper shares.
def content(name, file):
    return (folder / name / file).read_bytes()[96 if file.startswith("output_") else 0:]


def same(a, b):
    names = files(a)
    return bool(names) and names == files(b) and all(content(a, name) == content(b, name) != b"" for name in names)


on_rows = ["on"] + [f"on_{index}" for index in range(1, recordings)]
validated = ["layer_blas", "layer_clas", "blas", "clas", *on_rows]
plays = {name: Play(name) for name in [*validated, "blas_off", "late", "off", *(["base", "base2"] if has_base else [])]}
for play in plays.values():
    say(play.finished, f"{play.name}: played to its end")
    say(play.unread == 0, f"{play.name}: {play.unread} messages in a form this judge does not read")
for name in validated:
    say(plays[name].is_on(), f"{name}: the validation is on")
for name in ("layer_blas", "blas"):
    planted(plays[name], plays["on"], "blas", r"(?<![a-z])(index|indices)(?![a-z])")
for name in ("layer_clas", "clas"):
    planted(plays[name], plays["on"], "clas", r"(?<![a-z])(index|indices|arg|args|argument|arguments|cluster|clusters|clas)(?![a-z])")
for name in ("layer_blas", "layer_clas"):
    errors = re.findall(r"D3D12: (?:ERROR|CORRUPTION).*", plays[name].log)
    say(not errors, f"{name}: D3D12's debug layer has {len(errors)} errors" + "".join("\n     " + error[:300] for error in errors[:5]))
for name in on_rows:
    unexplained = plays[name].unexplained()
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
