"""R-1867 judge: the final bar texts of opus_r1867_amend_check_1215.md section 4 (20293ea3), on top of the unchanged bars
of opus_r1867_check_1215.md section 3 (K2, K2b, K3, K4, K5, K6).

Usage: python kat_r1867_judge.py <job folder> [<job folder> ...]
One folder = one job (its job.log: "pin <arm> helper <sha8> harness <sha8> ..." and "<hh:mm:ss> <run> exit <n> in <s> s").
Prints one line per bar: PASS / FAIL / INVALID / SKIP (no runs of that bar given) + numbers, then NEED lines for the
extra runs the texts allow (B2a (iii): 3 more base runs at a time up to 12; B2b (2): 1 more fix default run at a time up
to 3). A bar with a NEED is INVALID until those runs exist. Exit 0 = no FAIL / INVALID, 1 = a FAIL, 2 = INVALID only.

Run names: kat_<arm>_<P>[_ptlas]; B2a b2a_<arm>_<P>_<k> (legacy b2ng_ / b2ngaa_<arm>_<P>); B2b b2b_<arm>_<P>_<k>
(legacy b2_<arm>_<P>).
"""
import hashlib
import os
import re
import sys

MAX = 524288
G = 96
HELPERS = {"base": "66682DF3", "fix": "0CECE050"}
OUTPUTS = ("ambient", "bounce", "fog", "fog_lights", "light_mask", "occlusion", "reflection", "visibility")
SIX = ("ambient", "bounce", "reflection", "occlusion", "light_mask", "fog_lights")
B2A_BASE_CAP = 12
B2B_FIX_CAP = 3
MASKS = (0x08, 0x10, 0x20, 0xC7)
UNITS = ("U1", "U2", "L", "X")

results = []
needs = []


def bar(name, verdict, detail):
    results.append((name, verdict))
    print(f"{verdict:7} {name}: {detail}")


def overall(verdicts):
    return "FAIL" if "FAIL" in verdicts else "INVALID" if "INVALID" in verdicts else "PASS"


def read(path):
    return open(path, encoding="utf-8", errors="replace").read() if os.path.exists(path) else None


# ---------------------------------------------------------------------------------------------------------------- jobs
class Job:
    def __init__(self, folder):
        self.folder = folder
        self.name = os.path.basename(os.path.normpath(folder))
        text = read(os.path.join(folder, "job.log")) or ""
        self.pins = {m[1]: (m[2].upper(), m[3].upper()) for m in re.finditer(r"pin (base|fix) helper (\w+) harness (\w+)", text)}
        self.order = [m[1] for m in re.finditer(r"(?m)^\d\d:\d\d:\d\d (\S+) exit -?\d+ in ", text)]

    def pin_problems(self):
        problems = [f"no pin for {arm}" for arm in HELPERS if arm not in self.pins]
        problems += [f"{arm} helper {self.pins[arm][0]} (want {want})" for arm, want in HELPERS.items() if arm in self.pins and self.pins[arm][0] != want]
        if len({h for _, h in self.pins.values()}) > 1:
            problems.append("harness " + " / ".join(f"{a} {h}" for a, (_, h) in sorted(self.pins.items())))
        return problems

    def position(self, run):
        return self.order.index(run) if run in self.order else None


def one_job(runs, what):
    """The runs' one job, or the problems that make the bar INVALID."""
    jobs = {r["job"].name: r["job"] for r in runs}
    if len(jobs) != 1:
        harness = sorted({h for j in jobs.values() for _, h in j.pins.values()})
        return None, [f"{what} from {len(jobs)} jobs {sorted(jobs)} (harness {', '.join(harness) or '?'})"]
    job = next(iter(jobs.values()))
    return job, job.pin_problems()


# ---------------------------------------------------------------------------------------------------------------- KAT runs
def load_kat(job, run):
    roi, hits, tags, status, done = {}, {}, [], {}, None
    for line in open(os.path.join(job.folder, f"{run}.txt"), encoding="utf-8", errors="replace"):
        m = re.match(r"KAT1867 ROI \w+ frame (\d+) (\w+) sun ([\d.]+)(?: ambient ([\d.]+) light ([\d.]+))?", line)
        if m:
            roi[(int(m[1]), m[2])] = {"sun": float(m[3]), "ambient": float(m[4]) if m[4] else None, "light": float(m[5]) if m[5] else None}
            continue
        m = re.match(r"KAT1867 HIT \w+ frame \d+ (\S+) (\w+)/m(\w\w) (hit|miss) id (\d+) index (\d+) place (\d+) t ([-\d.]+) geometry (\d+) primitive (\d+) front (\d+)", line)
        if m:
            tags.append(m[1])
            hits[(m[2], int(m[3], 16))] = {"hit": m[4] == "hit", "id": int(m[5]), "index": int(m[6]), "place": int(m[7]), "t": m[8],
                                            "geometry": int(m[9]), "primitive": int(m[10]), "front": int(m[11])}
            continue
        m = re.match(r"KAT1867 STATUS \w+ frame (\d+) traced \d+ \|.*\(drawn grass (\w+); terrain [\d.]+, grass and leaves [\d.]+; ([^)]*)\)", line)
        if m:
            status[int(m[1])] = (m[2], m[3])
            continue
        m = re.match(r"KAT1867 DONE \w+ traced (\d+) of (\d+)", line)
        if m:
            done = (int(m[1]), int(m[2]))
    helper = read(os.path.join(job.folder, f"{run}_helper.log"))
    return {"name": run, "job": job, "roi": roi, "hits": hits, "tags": tags, "status": status, "done": done, "helper": helper,
            "ok": done is not None and done[0] == done[1] and done[1] > 0 and len(hits) == 28 and len(tags) == 28}


def ratio(run, name, signal, frame=64):
    return run["roi"][(frame, name)][signal] / run["roi"][(frame, "control")][signal]


def only(run, obj, mask):
    return all(run["hits"][(obj, m)]["hit"] == (m == mask) for m in MASKS)


def answers(run, obj):
    return " ".join(f"m{m:02X}:{'hit@MAX+' + str(run['hits'][(obj, m)]['place'] - MAX) if run['hits'][(obj, m)]['hit'] else '-'}" for m in MASKS)


# ---------------------------------------------------------------------------------------------------------------- B2 runs
FIRST = re.compile(r"FIRST HIT frame (\d+) (\S+) (\S+) (hit|miss) id (\d+) index (\d+) place (\d+) t ([-\d.]+) geometry (\d+) primitive (\d+) front (\d+)")


def load_b2(job, run):
    text = read(os.path.join(job.folder, f"{run}.txt")) or ""
    digests = {}
    for o in OUTPUTS:
        m = re.search(r"(?m)^sha256 (\w+)", read(os.path.join(job.folder, f"{run}_{o}.bin.dig")) or "")
        digests[o] = m[1] if m else None
    first = {}
    for m in FIRST.finditer(text):
        first[m[3]] = {"frame": m[1], "tag": m[2], "hit": m[4], "id": int(m[5]), "index": int(m[6]), "place": int(m[7]), "t": m[8],
                       "geometry": int(m[9]), "primitive": int(m[10]), "front": int(m[11])}
    lines = len(FIRST.findall(text))
    alpha = re.search(r"grass alpha test: solid quarter (\d+) / 255", text)
    problems = []
    missing = [o for o in OUTPUTS if digests[o] is None]
    if missing:
        problems.append(f"{run} lacks {len(missing)} digests {missing}")
    if lines != 20 or len(first) != 20:
        problems.append(f"{run} has {lines} FIRST HIT lines ({len(first)} rays), want 20")
    if "RR evaluated 8 frames" not in text:
        problems.append(f"{run} lacks 'RR evaluated 8 frames'")
    return {"name": run, "job": job, "digests": digests, "first": first, "alpha": int(alpha[1]) if alpha else None, "problems": problems}


def b2_names(folder):
    found = []
    for f in sorted(os.listdir(folder)):
        if not f.endswith(".txt"):
            continue
        run = f[:-4]
        m = re.fullmatch(r"b2a_(base|fix)_(P[12])_(\d+)", run) or re.fullmatch(r"b2ng(?:aa)?_(base|fix)_(P[12])", run)
        if m:
            found.append(("B2a", m[1], m[2], run))
            continue
        m = re.fullmatch(r"b2b_(base|fix)_(P[12])_(\d+)", run) or re.fullmatch(r"b2_(base|fix)_(P[12])", run)
        if m:
            found.append(("B2b", m[1], m[2], run))
    return found


def short(sha):
    return sha[:8] if sha else "--------"


# ---------------------------------------------------------------------------------------------------------------- start
jobs = [Job(f) for f in sys.argv[1:]]
own = hashlib.sha256(open(__file__, "rb").read()).hexdigest()[:8]
print(f"judge {own}; jobs " + "; ".join(f"{j.name} (" + ", ".join(f"{a} {h}/{x}" for a, (h, x) in sorted(j.pins.items())) + f", {len(j.order)} run lines)" for j in jobs))

kat = {}
for job in jobs:
    for f in sorted(os.listdir(job.folder)):
        m = re.fullmatch(r"(kat_(base|fix)_(P[12])(_ptlas)?)\.txt", f)
        if m:
            kat.setdefault(m[1], []).append(load_kat(job, m[1]))


def kat_run(name):
    """The one run of that name, or None with a printed reason (SKIP when absent, INVALID when in several jobs)."""
    found = kat.get(name, [])
    if len(found) > 1:
        bar(f"run {name}", "INVALID", f"in {len(found)} jobs {[r['job'].name for r in found]}")
        return None
    return found[0] if found and found[0]["ok"] else None


for name, found in sorted(kat.items()):
    for r in found:
        bar(f"run {name} ({r['job'].name})", "PASS" if r["ok"] else "INVALID",
            f"traced {r['done']}, {len(r['hits'])} of 28 probe answers ({len(r['tags'])} HIT lines), {len(r['roi'])} ROI reads")
runs = {name: kat_run(name) for name in ("kat_base_P1", "kat_base_P2", "kat_fix_P1", "kat_fix_P2", "kat_base_P1_ptlas", "kat_fix_P1_ptlas")}

# ---------------------------------------------------------------------------------------------------------------- K1'
for name in ("kat_base_P1", "kat_base_P2", "kat_fix_P1", "kat_fix_P2"):
    run = runs[name]
    if run is None:
        bar(f"K1' {name}", "SKIP" if name not in kat else "INVALID", "no run" if name not in kat else "run invalid")
        continue
    fix, p1 = "_fix_" in name, name.endswith("P1")
    grass_mask = (0x10 if p1 else 0x08) if fix else 0xC7
    grass_ok = all(only(run, o, grass_mask) and (not fix or run["hits"][(o, grass_mask)]["place"] == MAX + 3) for o in "ABC")
    bar(f"K1' grass {name}", "PASS" if grass_ok else "FAIL", f"want 0x{grass_mask:02X} only" + (" at MAX+3" if fix else "") + "; " +
        "; ".join(f"{o} {answers(run, o)}" for o in "ABC"))
    units_ok = all(only(run, o, 0xC7) and run["hits"][(o, 0xC7)]["place"] == MAX for o in UNITS)
    bar(f"K1' units {name}", "PASS" if units_ok else "FAIL", "want 0xC7 only at MAX+0; " + "; ".join(f"{o} {answers(run, o)}" for o in UNITS))

# ---------------------------------------------------------------------------------------------------------------- K1p'
K1P = ("kat_base_P1", "kat_fix_P1", "kat_base_P1_ptlas", "kat_fix_P1_ptlas")
present = [r for n in K1P for r in kat.get(n, [])]
if not present:
    bar("K1p' PTLAS", "SKIP", "no run")
else:
    problems = [f"{n} missing" for n in K1P if n not in kat]
    job, more = one_job(present, "K1p' runs")
    problems += more
    if job is not None and not problems:
        where = [job.position(n) for n in K1P]
        if None in where or where != sorted(where):
            problems.append(f"order in job.log {where} (want base P1, fix P1, base + PTLAS, fix + PTLAS)")
    for r in present:
        ptlas = r["name"].endswith("_ptlas")
        want = "PTLAS" if ptlas else "TLAS"
        if not r["ok"]:
            problems.append(f"{r['name']}: {len(r['hits'])} answers, done {r['done']}")
        if any(t != want for t in r["tags"]):
            problems.append(f"{r['name']}: {sum(t != want for t in r['tags'])} HIT lines not tagged {want}")
        if ptlas and "Partitioned TLAS: first built" not in (r["helper"] or ""):
            problems.append(f"{r['name']}: no 'Partitioned TLAS: first built' in its helper log")
    if problems:
        bar("K1p' PTLAS", "INVALID", "; ".join(problems))
    else:
        b, f, bp, fp = (runs[n] for n in K1P)
        clause = {}
        same = ("hit", "id", "geometry", "primitive", "front", "t")

        def a_diff(without, with_):
            return [f"{o}/m{m:02X}.{k}" for (o, m) in without["hits"] for k in same if without["hits"][(o, m)][k] != with_["hits"][(o, m)][k]]

        def b_diff(without, with_):
            hit_keys = [k for k in without["hits"] if without["hits"][k]["hit"]]
            return hit_keys, [f"{o}/m{m:02X} index MAX+{with_['hits'][(o, m)]['index'] - MAX} vs place MAX+{without['hits'][(o, m)]['place'] - MAX}"
                              for (o, m) in hit_keys if with_["hits"][(o, m)]["index"] != without["hits"][(o, m)]["place"]]

        d = a_diff(f, fp)
        clause["a"] = ("FAIL" if d else "PASS", f"{len(d)} fields differ {d[:4]}")
        keys, d = b_diff(f, fp)
        want_place = {**{o: MAX + 3 for o in "ABC"}, **{o: MAX for o in UNITS}}
        d += [f"{o}/m{m:02X} place MAX+{f['hits'][(o, m)]['place'] - MAX} (want MAX+{want_place[o] - MAX})" for (o, m) in keys if f["hits"][(o, m)]["place"] != want_place[o]]
        clause["b"] = ("FAIL" if d or len(keys) != 7 else "PASS", f"{len(keys)} hits (want 7), {d[:4]}")
        d = [f"{r['name']} {o}/m{m:02X} place {h['place']}" for r in (bp, fp) for (o, m), h in r["hits"].items() if h["hit"] and h["place"] != 0]
        clause["c"] = ("FAIL" if d else "PASS", f"{len(d)} hits with place != 0 {d[:4]}")
        d = a_diff(b, bp)
        keys, d2 = b_diff(b, bp)
        abc = [o for o in "ABC" if not only(bp, o, 0xC7)]
        clause["d"] = ("INVALID" if d or d2 or abc else "PASS", f"control: (a) {len(d)} differ {d[:3]}; (b) {len(keys)} hits, {d2[:3]}; A/B/C not 0xC7-only {abc}")
        lost = [int(n) for n in re.findall(r"Partitioned TLAS: (\d+) of \d+ instances lost to a shared place", fp["helper"] or "")]
        clause["e"] = ("FAIL" if any(n > 0 for n in lost) else "PASS", f"lost lines {lost}")
        try:
            k2 = ratio(fp, "sun_A", "sun")
            cov, unc = ratio(fp, "strip_covered", "sun", G + 4), ratio(fp, "strip_uncovered", "sun", G + 4)
            clause["f"] = ("PASS" if k2 <= 0.05 and cov <= 0.05 and unc >= 0.95 else "FAIL",
                           f"sun under A {k2:.4f} (<= 0.05); G+4 strips covered {cov:.5f} (<= 0.05) uncovered {unc:.5f} (>= 0.95)")
        except KeyError as e:
            clause["f"] = ("INVALID", f"no ROI {e}")
        for c, (v, text) in clause.items():
            bar(f"K1p' ({c})", v, text)
        bar("K1p' PTLAS", overall([v for v, _ in clause.values()]), f"job {job.name}, harness {next(iter(job.pins.values()))[1]}")

# ---------------------------------------------------------------------------------------------------------------- K2..K6
for name in ("kat_base_P1", "kat_base_P2", "kat_fix_P1", "kat_fix_P2"):
    run = runs[name]
    if run is None:
        continue
    fix = "_fix_" in name
    v = ratio(run, "sun_A", "sun")
    bar(f"K2 sun under A {name}", "PASS" if v <= 0.05 else "FAIL", f"{v:.4f} (<= 0.05)")
    v = ratio(run, "sun_B", "sun")
    bar(f"K2b sun under B {name}", "PASS" if (v >= 0.95 if fix else v <= 0.05) else "FAIL", f"{v:.4f} ({'>= 0.95' if fix else '<= 0.05'})")
    v = ratio(run, "under_A", "light")
    bar(f"K3 light under A {name}", "PASS" if (v >= 0.95 if fix else v <= 0.05) else "FAIL", f"{v:.4f} ({'>= 0.95' if fix else '<= 0.05'})")
    a = ratio(run, "under_A", "ambient")
    bar(f"K4 AO under A {name}", "PASS" if (a >= 0.98 if fix else a <= 0.65) else "FAIL", f"{a:.4f} ({'>= 0.98' if fix else '<= 0.65, expected 0.446'})")
    c = ratio(run, "under_C", "ambient")
    if not fix:
        ok, want = c <= 0.05, "<= 0.05, expected 0.008"
    elif name.endswith("P2"):
        ok, want = 0.10 <= c <= 0.22, "0.10-0.22, expected 0.16"
    else:
        ok, want = c >= 0.98, ">= 0.98 (S)"
    bar(f"K4 AO under C {name}", "PASS" if ok else "FAIL", f"{c:.4f} ({want})")

run = runs["kat_fix_P2"]
if run is not None:
    record = {o: run["hits"][(o, 0xC7)]["id"] + run["hits"][(o, 0xC7)]["geometry"] for o in ("U1", "L", "X", "U2")}
    record.update({o: run["hits"][(o, 0x08)]["id"] + run["hits"][(o, 0x08)]["geometry"] for o in ("A", "C", "B")})
    r = record["U1"]
    order = ("U1", "L", "X", "U2", "A", "C", "B")
    bar("K5 records fix P2", "PASS" if all(record[o] == r + i for i, o in enumerate(order)) else "FAIL",
        ", ".join(f"{o} r+{record[o] - r}" for o in order) + f" (r = {r})")
run = runs["kat_fix_P1"]
if run is not None:
    ids = {o: run["hits"][(o, 0x10)]["id"] for o in "ACB"}
    geometry = [run["hits"][(o, 0x10)]["geometry"] for o in "ACB"]
    bar("K5 records fix P1", "PASS" if len(set(ids.values())) == 1 and geometry == [0, 1, 2] else "FAIL", f"InstanceIDs {ids}, geometry A/C/B {geometry}")
for path in ("P1", "P2"):
    base, fix = runs[f"kat_base_{path}"], runs[f"kat_fix_{path}"]
    if base is None or fix is None:
        continue
    d = {n: abs(ratio(fix, n, "sun") - ratio(base, n, "sun")) for n in ("sun_smoke", "sun_S")}
    bar(f"K5 smoke / S sun {path}", "PASS" if all(v <= 0.005 for v in d.values()) else "FAIL",
        ", ".join(f"{n} fix {ratio(fix, n, 'sun'):.4f} base {ratio(base, n, 'sun'):.4f} |d| {v:.4f}" for n, v in d.items()) + " (<= 0.005)")

for path in ("P1", "P2"):
    run = runs[f"kat_fix_{path}"]
    if run is None:
        continue
    st = run["status"]
    problems = []
    steady = range(64, G)
    missing = [f for f in list(steady) + [G, G + 2, G + 4] if f not in st]
    if missing:
        bar(f"K6 refit {path}", "INVALID", f"no status for frames {missing}")
        continue
    blas = {"drawn grass": 0} if path == "P1" else {"drawn grass": 0, "units": 1}
    for b, i in blas.items():
        rebuilds = [f for f in steady if st[f][i] == "rebuilt"]
        other = [f"{f}:{st[f][i]}" for f in steady if st[f][i] not in ("rebuilt", "refitted")]
        windows_bad = [s for s in range(64, G - 30) if sum(1 for f in range(s, s + 31) if st[f][i] == "rebuilt") != 1]
        gaps = [b2 - b1 - 1 for b1, b2 in zip(rebuilds, rebuilds[1:])]
        if other or windows_bad or any(g != 30 for g in gaps):
            problems.append(f"{b} steady: rebuilds {rebuilds}, odd words {other[:3]}, bad 31-frame windows {windows_bad[:3]}")
    want = {G: {"drawn grass": "rebuilt", "units": "refitted"}, G + 2: {"drawn grass": "refitted", "units": "rebuilt"}, G + 4: {"drawn grass": "refitted"}}
    for f, w in want.items():
        for b, word in w.items():
            if b in blas and st[f][blas[b]] != word:
                problems.append(f"frame {f} {b} {st[f][blas[b]]} (want {word})")
    covered = ratio(run, "strip_covered", "sun", G + 4)
    uncovered = ratio(run, "strip_uncovered", "sun", G + 4)
    if covered > 0.05 or uncovered < 0.95:
        problems.append(f"strips covered {covered:.4f} (<= 0.05) uncovered {uncovered:.4f} (>= 0.95)")
    seq = " ".join(f"{f}:{'/'.join(st[f][i][:4] for i in blas.values())}" for f in (G - 3, G - 2, G - 1, G, G + 1, G + 2, G + 3, G + 4))
    rb = {b: [f for f in steady if st[f][i] == "rebuilt"] for b, i in blas.items()}
    bar(f"K6 refit {path}", "FAIL" if problems else "PASS",
        ("; ".join(problems) + "; " if problems else "") + f"steady rebuilds {rb}; G..G+4 {seq}; strips covered {covered:.4f} uncovered {uncovered:.4f}")

# ---------------------------------------------------------------------------------------------------------------- B2a
b2 = {}
for job in jobs:
    for kind, arm, path, run in b2_names(job.folder):
        b2.setdefault((kind, path), []).append(dict(load_b2(job, run), arm=arm))

b2a_ref = {}
for path in ("P1", "P2"):
    group = b2.get(("B2a", path), [])
    if not group:
        bar(f"B2a {path}", "SKIP", "no run")
        continue
    job, problems = one_job(group, f"B2a {path} runs")
    base = [r for r in group if r["arm"] == "base"]
    fix = [r for r in group if r["arm"] == "fix"]
    if job is not None:
        group.sort(key=lambda r: (job.position(r["name"]) is None, job.position(r["name"]) or 0, r["name"]))
        base = [r for r in group if r["arm"] == "base"]
        fix = [r for r in group if r["arm"] == "fix"]
        if any(job.position(r["name"]) is None for r in group):
            problems.append(f"{sum(job.position(r['name']) is None for r in group)} runs without a job.log line")
        elif [r["arm"] for r in group[:6]] != ["base", "fix"] * 3 or any(r["arm"] != "base" for r in group[6:]):
            problems.append("order " + ", ".join(r["arm"] for r in group) + " (want base, fix x3, then base only)")
    if len(fix) != 3 or not 3 <= len(base) <= B2A_BASE_CAP:
        problems.append(f"{len(base)} base + {len(fix)} fix runs (want 3 + 3, base up to {B2A_BASE_CAP})")
    for r in group:
        problems += r["problems"]
    if problems:
        bar(f"B2a {path}", "INVALID", "; ".join(problems))
        continue
    clause = {}
    ref = group[0]["first"]
    d = [f"{r['name']} {ray}" for r in group[1:] for ray in ref if r["first"].get(ray) != ref[ray]]
    clause["i"] = ("FAIL" if d else "PASS", f"20 FIRST HIT answers, {len(group)} runs: {len(d)} differ {d[:4]}")
    six = []
    for o in SIX:
        base_set = {r["digests"][o] for r in base}
        if len(base_set) > 1:
            six.append(("INVALID", f"{o}: base runs disagree {sorted(short(s) for s in base_set)} (a new state, R-new)"))
            continue
        b_sha = next(iter(base_set))
        off = [r["name"] for r in fix if r["digests"][o] != b_sha]
        six.append(("FAIL" if off else "PASS", f"{o} {short(b_sha)}" + (f" FIX DIFFERS in {off}" if off else "")))
        if not off:
            b2a_ref[(path, o)] = b_sha
    clause["ii"] = (overall([v for v, _ in six]), "; ".join(t for _, t in six))
    pairs = {(r["digests"]["visibility"], r["digests"]["fog"]) for r in base}
    orphans = [r["name"] for r in fix if (r["digests"]["visibility"], r["digests"]["fog"]) not in pairs]
    if orphans:
        more = min(3, B2A_BASE_CAP - len(base))
        if more > 0:
            needs.append(f"NEED b2a_base {path} {more}")
        clause["iii"] = ("INVALID", f"no twin for {orphans} after {len(base)} base runs" + (f" (NEED {more} more base runs)" if more > 0 else " (cap reached)"))
    else:
        clause["iii"] = ("PASS", f"every fix (visibility, fog) pair has a base twin ({len(base)} base runs)")
    states = {}
    for r in group:
        states.setdefault((short(r["digests"]["visibility"]), short(r["digests"]["fog"])), []).append(f"{r['arm']}:{r['name']}")
    for c, (v, text) in clause.items():
        bar(f"B2a {path} ({c})", v, text)
    bar(f"B2a {path}", overall([v for v, _ in clause.values()]),
        f"job {job.name}, {len(base)} base + {len(fix)} fix; R-new states (visibility, fog): " +
        "; ".join(f"{vis}/{fog} x{len(rs)} [{', '.join(rs)}]" for (vis, fog), rs in states.items()))

# ---------------------------------------------------------------------------------------------------------------- B2b
for path in ("P1", "P2"):
    group = b2.get(("B2b", path), [])
    if not group:
        bar(f"B2b {path}", "SKIP", "no run")
        continue
    b2a = b2.get(("B2a", path), [])
    job, problems = one_job(group + b2a, f"B2b {path} + B2a {path} runs")
    if not b2a:
        problems.append(f"no B2a {path} run (B2b must be in B2a's job)")
    base = [r for r in group if r["arm"] == "base"]
    fix = [r for r in group if r["arm"] == "fix"]
    if job is not None:
        fix.sort(key=lambda r: (job.position(r["name"]) is None, job.position(r["name"]) or 0, r["name"]))
    if len(base) != 1 or not 1 <= len(fix) <= B2B_FIX_CAP:
        problems.append(f"{len(base)} base + {len(fix)} fix default runs (want 1 + 1, fix up to {B2B_FIX_CAP})")
    for r in group + b2a:
        problems += r["problems"]
    if problems:
        bar(f"B2b {path}", "INVALID", "; ".join(problems))
        continue
    base = base[0]
    clause = {}
    # (1) Probe, base vs fix.
    d = []
    for r in fix:
        same = ("hit", "id", "place", "geometry", "primitive", "front", "t")
        if set(r["first"]) != set(base["first"]):
            d.append(f"{r['name']}: rays {sorted(set(r['first']) ^ set(base['first']))[:4]} in one build only")
            continue
        d += [f"{r['name']} {ray}.{k}" for ray in base["first"] for k in same if base["first"][ray][k] != r["first"][ray][k]]
        up =sorted(base["first"][ray]["index"] for ray in base["first"] if r["first"][ray]["index"] == base["first"][ray]["index"] + 1)
        if not up:
            d.append(f"{r['name']}: no answer at base + 1, so no N")
            continue
        n = up[0]
        below = [ray for ray in base["first"] if base["first"][ray]["index"] < n]
        d += [f"{r['name']} {ray} index {base['first'][ray]['index']} -> {r['first'][ray]['index']} (N {n})" for ray in base["first"]
              if r["first"][ray]["index"] != base["first"][ray]["index"] + (0 if base["first"][ray]["index"] < n else 1)]
        if not below:
            d.append(f"{r['name']}: no answer below N {n}")
        d += [f"{r['name']} {ray} place MAX+{base['first'][ray]['place'] - MAX} at index {base['first'][ray]['index']} >= N {n}"
              for ray in base["first"] if base["first"][ray]["place"] >= MAX and base["first"][ray]["index"] >= n]
        if path == "P1":
            d += [f"{x['name']} unit/sun place {x['first']['unit/sun']['place']} (want MAX+2)" for x in (base, r) if x["first"].get("unit/sun", {}).get("place") != MAX + 2]
        clause.setdefault("1_N", []).append(f"{r['name']} N {n} ({len(below)} below, {20 - len(below)} at or above)")
    clause["1"] = ("FAIL" if d else "PASS", f"{len(d)} problems {d[:4]}; " + "; ".join(clause.pop("1_N", [])))
    # (2) The claim, fix default vs B2a.
    outs = ("bounce", "reflection", "occlusion", "light_mask", "fog_lights") + (("ambient",) if path == "P1" else ())
    parts = []
    for o in outs:
        shas = {r["digests"][o] for r in b2a}
        if len(shas) != 1:
            parts.append(("INVALID", f"{o}: B2a's runs hold {len(shas)} values"))
            continue
        off = [r["name"] for r in fix if r["digests"][o] not in shas]
        parts.append(("FAIL" if off else "PASS", f"{o} {short(next(iter(shas)))}" + (f" DIFFERS in {off}" if off else "")))
    fogs = {r["digests"]["fog"] for r in b2a}
    hit = [r for r in fix if r["digests"]["fog"] in fogs]
    if hit:
        parts.append(("PASS", f"fog {short(hit[0]['digests']['fog'])} = a B2a run's ({hit[0]['name']})"))
    else:
        more = 1 if len(fix) < B2B_FIX_CAP else 0
        if more:
            needs.append(f"NEED b2b_fix {path} 1")
        parts.append(("INVALID", f"fog {[short(r['digests']['fog']) for r in fix]} matches no B2a run's {sorted(short(s) for s in fogs)} after {len(fix)} fix default runs" +
                      (" (NEED 1 more)" if more else " (cap reached)")))
    v = overall([p for p, _ in parts])
    clause["2"] = (v, "; ".join(t for _, t in parts) + ("; helpers from before 12-29 had a cap of 64 candidates, not readable from digests: see the report" if v == "FAIL" else ""))
    # (3) Validity: the bug is seen in base.
    base_b2a = [r for r in b2a if r["arm"] == "base"]
    same = [f"{o} = {r['name']}" for o in ("bounce", "reflection") for r in base_b2a if base["digests"][o] == r["digests"][o]]
    clause["3"] = ("INVALID" if same or not base_b2a else "PASS", f"base default bounce {short(base['digests']['bounce'])} reflection {short(base['digests']['reflection'])} vs base B2a: " +
                   (f"equal {same[:3]}" if same else f"differ from all {len(base_b2a)}"))
    # (4) The grass still shadows.
    if base["alpha"] != 0:
        clause["4"] = ("INVALID", f"base solid quarter {base['alpha']} (want 0)")
    else:
        off = [f"{r['name']} {r['alpha']}" for r in fix if r["alpha"] != 0]
        clause["4"] = ("FAIL" if off else "PASS", f"solid quarter base 0, fix {[r['alpha'] for r in fix]}; B2a {sorted({r['alpha'] for r in b2a}, key=str)}")
    for c, (v, text) in clause.items():
        bar(f"B2b {path} ({c})", v, text)
    vis = "equal" if all(r["digests"]["visibility"] == base["digests"]["visibility"] for r in fix) else "differs"
    amb = "equal" if all(r["digests"]["ambient"] in {x["digests"]["ambient"] for x in b2a} for r in fix) else "differs"
    bar(f"B2b {path}", overall([v for v, _ in clause.values()]),
        f"job {job.name}; print: visibility base {short(base['digests']['visibility'])} fix {[short(r['digests']['visibility']) for r in fix]} ({vis}); "
        f"ambient fix default vs B2a {amb}")

for line in needs:
    print(line)
print(f"SUMMARY {sum(v == 'FAIL' for _, v in results)} FAIL, {sum(v == 'INVALID' for _, v in results)} INVALID, "
      f"{sum(v == 'PASS' for _, v in results)} PASS, {sum(v == 'SKIP' for _, v in results)} SKIP; judge {own}")
sys.exit(1 if any(v == "FAIL" for _, v in results) else 2 if any(v == "INVALID" for _, v in results) else 0)
