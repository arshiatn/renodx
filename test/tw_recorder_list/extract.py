"""extract.py <rt_d3d12.hpp> <out.inc>: tw_recorder_list's first half. Writes the helper's own RecorderList, UnsubmittedList and
SubmitRecorderList for tests.cpp, and holds every method that takes a recorder list against the rule: a `return` between the list and
its submit, other than for no list at all, needs an UnsubmittedList in the method."""
import re
import sys

text = open(sys.argv[1], encoding="utf-8").read()


def method(head):
    start = text.index(head)
    return text[start:re.compile(r"^  \};?\n", re.M).search(text, start).end()]


with open(sys.argv[2], "w", encoding="utf-8") as out:
    for head in ("  ID3D12GraphicsCommandList4* RecorderList() {", "  struct UnsubmittedList {", "  HRESULT SubmitRecorderList("):
        out.write(method(head))

sites = bare = 0
ends = [match.end() for match in re.finditer(r"^  \}\n", text, re.M)]
for site in re.finditer(r"list = (?:\(done && more\) \? |fits \? )?RecorderList\(\)", text):
    begin = max((end for end in ends if end < site.start()), default=0)
    end = min(end for end in ends if end > site.start())
    submit = re.compile(r"(?:Run|Submit)RecorderList\(list\)|QueueRecordingJob\(").search(text, site.end(), end)
    # the lambda that takes the next list of a loop submits it on its next call: its method as a whole
    between = text[site.end():submit.start() if submit else end]
    between = re.sub(r"if \(list == nullptr\) (?:\{[^}]*\}|return[^;]*;)", "", between)
    sites += 1
    if re.search(r"\breturn\b", between) and "const UnsubmittedList " not in text[begin:end]:
        bare += 1
        print(f"FAIL line {text.count(chr(10), 0, site.start()) + 1}: a return leaves the recorder's list open")
print(f"{'FAIL' if bare or sites < 10 else 'PASS'}: {sites} places take a recorder list, {bare} can leave it open")
sys.exit(1 if bare or sites < 10 else 0)
