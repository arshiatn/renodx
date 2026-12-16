"""Self-test of kat_r1867_judge.py: planted PASS / FAIL / INVALID cases for every clause of opus_r1867_amend_check_1215.md
section 4 (K1', K1p' (a)-(f) and its validity, B2a validity / (i) / (ii) / (iii), B2b validity / (1) / (2) / (3) / (4)),
the section 5 cases on the kept folders, and the O1 / O2 cases (a correct build must not FAIL them).

Usage: python judge_selftest.py <kept runs root D:\\RenoDX_runs\\r1867_1215> <empty temp folder>
Builds a "good" job from the kept files (one job.log, one harness, the rerun's names and order), then one copy per case
with one planted edit. Exit 0 when every case gives the expected verdicts.
"""
import os
import re
import shutil
import subprocess
import sys

ROOT, TEMP = sys.argv[1], sys.argv[2]
JUDGE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "kat_r1867_judge.py")
OUTPUTS = ("ambient", "bounce", "fog", "fog_lights", "light_mask", "occlusion", "reflection", "visibility")
K341, K708, K843 = (os.path.join(ROOT, f"kat_20261215_{s}") for s in ("185341", "185708", "185843"))
FAKE = "f" * 64


def copy_run(src, name, dst, new):
    for suffix in [".txt", ".hits", ".rays", "_helper.log"] + [f"_{o}.bin.dig" for o in OUTPUTS]:
        if os.path.exists(os.path.join(src, name + suffix)):
            shutil.copyfile(os.path.join(src, name + suffix), os.path.join(dst, new + suffix))


# The good job: (new name, source folder, source name), in job order.
GOOD = [("kat_base_P1", K341, "kat_base_P1"), ("kat_fix_P1", K341, "kat_fix_P1"),
        ("kat_base_P1_ptlas", K708, "kat_base_P1_ptlas"), ("kat_fix_P1_ptlas", K341, "kat_fix_P1_ptlas"),
        ("b2a_base_P1_1", K708, "b2ng_base_P1"), ("b2a_fix_P1_1", K708, "b2ng_fix_P1"),
        ("b2a_base_P1_2", K843, "b2ng_base_P1"), ("b2a_fix_P1_2", K843, "b2ng_fix_P1"),
        ("b2a_base_P1_3", K843, "b2ngaa_base_P1"), ("b2a_fix_P1_3", K843, "b2ngaa_fix_P1"),
        ("b2a_base_P2_1", K708, "b2ng_base_P2"), ("b2a_fix_P2_1", K708, "b2ng_fix_P2"),
        ("b2a_base_P2_2", K708, "b2ng_base_P2"), ("b2a_fix_P2_2", K708, "b2ng_fix_P2"),
        ("b2a_base_P2_3", K708, "b2ng_base_P2"), ("b2a_fix_P2_3", K708, "b2ng_fix_P2"),
        ("b2b_base_P1_1", K341, "b2_base_P1"), ("b2b_fix_P1_1", K341, "b2_fix_P1"),
        ("b2b_base_P2_1", K341, "b2_base_P2"), ("b2b_fix_P2_1", K341, "b2_fix_P2")]


def job_log(folder, order, harness=("DFC38892", "DFC38892"), helpers=("66682DF3", "0CECE050")):
    lines = [f"20:00:00 pin base helper {helpers[0]} harness {harness[0]} dlssd B49435AE",
             f"20:00:00 pin fix helper {helpers[1]} harness {harness[1]} dlssd B49435AE"]
    lines += [f"20:00:{i:02d} {name} exit 2 in 4.4 s" for i, name in enumerate(order)]
    open(os.path.join(folder, "job.log"), "w").write("\n".join(lines) + "\n")


def build(case, runs=GOOD, **log):
    folder = os.path.join(TEMP, re.sub(r"[^\w.-]+", "_", case))
    os.makedirs(folder)
    for new, src, name in runs:
        copy_run(src, name, folder, new)
    job_log(folder, [r[0] for r in runs], **log)
    return folder


def edit(folder, file, pattern, repl, count=1):
    path = os.path.join(folder, file)
    text = open(path, encoding="utf-8", errors="replace").read()
    new, n = re.subn(pattern, repl, text, count=count, flags=re.M)
    assert n, f"{file}: no '{pattern}'"
    open(path, "w", encoding="utf-8").write(new)


def dig(folder, run, output, sha):
    edit(folder, f"{run}_{output}.bin.dig", r"^sha256 \w+", f"sha256 {sha}")


def sha_of(src, name, output):
    return re.search(r"(?m)^sha256 (\w+)", open(os.path.join(src, f"{name}_{output}.bin.dig")).read())[1]


X_VIS, X_FOG = sha_of(K708, "b2ng_base_P1", "visibility"), sha_of(K708, "b2ng_base_P1", "fog")


def judge(folders):
    out = subprocess.run([sys.executable, "-I", JUDGE] + folders, capture_output=True, text=True).stdout
    verdicts = {m[2]: m[1] for m in re.finditer(r"(?m)^(PASS|FAIL|INVALID|SKIP)\s+(.+?): ", out)}
    return verdicts, sorted(re.findall(r"(?m)^NEED .+$", out)), out


ALL_PASS = {"K1' grass kat_base_P1": "PASS", "K1' units kat_base_P1": "PASS", "K1' grass kat_fix_P1": "PASS", "K1' units kat_fix_P1": "PASS",
            "K1p' PTLAS": "PASS", "B2a P1": "PASS", "B2a P2": "PASS", "B2b P1": "PASS", "B2b P2": "PASS"}
cases = []


def case(name, expect, needs=(), runs=GOOD, setup=None, extra=None, **log):
    cases.append((name, expect, sorted(needs), runs, setup, extra, log))


# Section 5 on the kept folders.
cases.append(("kept folders", {"K1' grass kat_fix_P1": "PASS", "K1' units kat_fix_P1": "PASS", "K1' grass kat_fix_P2": "PASS", "K1' units kat_fix_P2": "PASS",
                               "K1' units kat_base_P1": "PASS", "K1' units kat_base_P2": "PASS", "K1p' PTLAS": "INVALID", "B2a P1": "INVALID",
                               "B2a P2": "INVALID", "B2b P1": "INVALID", "B2b P2": "INVALID", "K6 refit P1": "PASS", "K5 records fix P2": "PASS"},
              [], None, None, None, {}))
# Planted PASS.
case("good job", ALL_PASS)
# Validity -> INVALID.
case("one .dig deleted", {**ALL_PASS, "B2a P1": "INVALID", "B2b P1": "INVALID"}, setup=lambda f: os.remove(os.path.join(f, "b2a_fix_P1_2_fog.bin.dig")))
case("one HIT tag PTLAS -> TLAS", {**ALL_PASS, "K1p' PTLAS": "INVALID"}, setup=lambda f: edit(f, "kat_fix_P1_ptlas.txt", r"PTLAS A/m10", "TLAS A/m10"))
case("non-PTLAS HIT tagged PTLAS", {**ALL_PASS, "K1p' PTLAS": "INVALID"}, setup=lambda f: edit(f, "kat_base_P1.txt", r" TLAS U1/mC7", " PTLAS U1/mC7"))
case("'first built' removed", {**ALL_PASS, "K1p' PTLAS": "INVALID"}, setup=lambda f: edit(f, "kat_fix_P1_ptlas_helper.log", r"^.*Partitioned TLAS: first built.*$", ""))
case("K1p' run order", {**ALL_PASS, "K1p' PTLAS": "INVALID"},
     runs=[GOOD[0], GOOD[2], GOOD[1]] + GOOD[3:])
case("PTLAS run answers 27", {**ALL_PASS, "K1p' PTLAS": "INVALID"}, setup=lambda f: edit(f, "kat_base_P1_ptlas.txt", r"^KAT1867 HIT .* X/m08 .*$\n", ""))
case("FIRST HIT line missing", {**ALL_PASS, "B2a P2": "INVALID", "B2b P2": "INVALID"}, setup=lambda f: edit(f, "b2a_base_P2_2.txt", r"^FIRST HIT .*unit/fog.*$\n", ""))
case("RR line missing", {**ALL_PASS, "B2b P1": "INVALID"}, setup=lambda f: edit(f, "b2b_fix_P1_1.txt", r"^RR evaluated 8 frames", "RR evaluated 7 frames"))
case("two harness shas", {**ALL_PASS, "K1p' PTLAS": "INVALID", "B2a P1": "INVALID", "B2a P2": "INVALID", "B2b P1": "INVALID", "B2b P2": "INVALID"},
     harness=("DFC38892", "772823BE"))
case("wrong helper pin", {**ALL_PASS, "K1p' PTLAS": "INVALID", "B2a P1": "INVALID", "B2a P2": "INVALID", "B2b P1": "INVALID", "B2b P2": "INVALID"},
     helpers=("66682DF3", "12345678"))
case("B2a not interleaved", {**ALL_PASS, "B2a P1": "INVALID"}, runs=GOOD[:6] + [GOOD[7], GOOD[6]] + GOOD[8:])
case("B2a 2 + 3 runs", {**ALL_PASS, "B2a P2": "INVALID", "B2b P2": "PASS"}, runs=[r for r in GOOD if r[0] != "b2a_base_P2_3"])
case("B2b in another job", {**ALL_PASS, "B2b P1": "INVALID", "B2b P2": "INVALID"}, runs=GOOD[:16],
     extra=lambda: build("B2b in another job_b2b", GOOD[16:]))
case("B2a (ii) base runs disagree", {**ALL_PASS, "B2a P1": "INVALID", "B2b P1": "INVALID"}, setup=lambda f: dig(f, "b2a_base_P1_2", "bounce", FAKE))
case("B2b (3) base default = B2a", {**ALL_PASS, "B2b P2": "INVALID"},
     setup=lambda f: [dig(f, "b2b_base_P2_1", o, sha_of(K708, "b2ng_base_P2", o)) for o in ("bounce", "reflection")])
case("B2b (4) base alpha not 0", {**ALL_PASS, "B2b P1": "INVALID"}, setup=lambda f: edit(f, "b2b_base_P1_1.txt", r"solid quarter 0 / 255", "solid quarter 63 / 255"))
case("K1p' (d) control id differs", {**ALL_PASS, "K1p' PTLAS": "INVALID"},
     setup=lambda f: edit(f, "kat_base_P1_ptlas.txt", r"PTLAS A/mC7 hit id (\d+)", r"PTLAS A/mC7 hit id 99"))
# Planted FAIL.
case("K1' fix units at MAX+2", {**ALL_PASS, "K1' units kat_fix_P1": "FAIL", "K1p' PTLAS": "FAIL"},
     setup=lambda f: edit(f, "kat_fix_P1.txt", r"(TLAS U1/mC7 hit id \d+ index \d+ place )524288", r"\g<1>524290"))
case("K1' fix grass at 0xC7 (the bug)", {**ALL_PASS, "K1' grass kat_fix_P1": "FAIL", "K1p' PTLAS": "FAIL"},
     setup=lambda f: [edit(f, "kat_fix_P1.txt", r"TLAS A/mC7 miss", "TLAS A/mC7 hit")])
case("K1' base grass not 0xC7", {**ALL_PASS, "K1' grass kat_base_P1": "FAIL", "K1p' PTLAS": "INVALID"},
     setup=lambda f: edit(f, "kat_base_P1.txt", r"TLAS B/m08 miss", "TLAS B/m08 hit"))
case("K1p' (a) id differs", {**ALL_PASS, "K1p' PTLAS": "FAIL", "K1p' (a)": "FAIL"}, setup=lambda f: edit(f, "kat_fix_P1_ptlas.txt", r"(PTLAS A/m10 hit id )17412", r"\g<1>17413"))
case("K1p' (a) primitive differs", {**ALL_PASS, "K1p' PTLAS": "FAIL", "K1p' (a)": "FAIL"}, setup=lambda f: edit(f, "kat_fix_P1_ptlas.txt", r"(PTLAS B/m10 hit .* primitive )(\d+)", r"\g<1>99"))
case("K1p' (b) units index", {**ALL_PASS, "K1p' PTLAS": "FAIL", "K1p' (b)": "FAIL"}, setup=lambda f: edit(f, "kat_fix_P1_ptlas.txt", r"(PTLAS U1/mC7 hit id \d+ index )524288", r"\g<1>524290"))
case("K1p' (c) place field set", {**ALL_PASS, "K1p' PTLAS": "FAIL", "K1p' (c)": "FAIL"}, setup=lambda f: edit(f, "kat_fix_P1_ptlas.txt", r"(PTLAS C/m10 hit id \d+ index \d+ place )0", r"\g<1>3"))
case("K1p' (e) lost line", {**ALL_PASS, "K1p' PTLAS": "FAIL", "K1p' (e)": "FAIL"},
     setup=lambda f: open(os.path.join(f, "kat_fix_P1_ptlas_helper.log"), "a").write("[TW ray tracing] Partitioned TLAS: 3 of 9 instances lost to a shared place.\n"))
case("K1p' (f) sun under A", {**ALL_PASS, "K1p' PTLAS": "FAIL", "K1p' (f)": "FAIL"}, setup=lambda f: edit(f, "kat_fix_P1_ptlas.txt", r"(frame 64 sun_A sun )0\.00000", r"\g<1>0.50000"))
case("K1p' (f) G+4 strip", {**ALL_PASS, "K1p' PTLAS": "FAIL", "K1p' (f)": "FAIL"}, setup=lambda f: edit(f, "kat_fix_P1_ptlas.txt", r"(frame 100 strip_covered sun )0\.00000", r"\g<1>0.40000"))
case("B2a (i) FIRST HIT t", {**ALL_PASS, "B2a P1": "FAIL"}, setup=lambda f: edit(f, "b2a_fix_P1_2.txt", r"(box_z2.00/fog hit .* t )[\d.]+", r"\g<1>9.9999"))
case("B2a (ii) fix bounce changed", {**ALL_PASS, "B2a P1": "FAIL", "B2b P1": "INVALID"}, setup=lambda f: dig(f, "b2a_fix_P1_3", "bounce", FAKE))
case("B2a (ii) fix fog_lights changed", {**ALL_PASS, "B2a P2": "FAIL", "B2b P2": "INVALID"}, setup=lambda f: dig(f, "b2a_fix_P2_1", "fog_lights", FAKE))
case("B2b (1) box index not shifted", {**ALL_PASS, "B2b P1": "FAIL"}, setup=lambda f: edit(f, "b2b_fix_P1_1.txt", r"(box_z2.00/sun hit id \d+ index )10", r"\g<1>9"))
case("B2b (1) id differs", {**ALL_PASS, "B2b P2": "FAIL"}, setup=lambda f: edit(f, "b2b_fix_P2_1.txt", r"(placed_4th/sun hit id )2", r"\g<1>3"))
case("B2b (1) placed answer above N", {**ALL_PASS, "B2b P2": "FAIL"},
     setup=lambda f: [edit(f, n, r"(unit/sun hit id \d+ index )(\d+)", r"\g<1>9") for n in ("b2b_base_P2_1.txt",)] and edit(f, "b2b_fix_P2_1.txt", r"(unit/sun hit id \d+ index )(\d+)", r"\g<1>10"))
case("B2b (1) P1 unit/sun place", {**ALL_PASS, "B2b P1": "FAIL"},
     setup=lambda f: [edit(f, n, r"(unit/sun hit id \d+ index \d+ place )524290", r"\g<1>524288") for n in ("b2b_base_P1_1.txt", "b2b_fix_P1_1.txt")])
case("B2b (2) fix reflection changed", {**ALL_PASS, "B2b P1": "FAIL"}, setup=lambda f: dig(f, "b2b_fix_P1_1", "reflection", FAKE))
case("B2b (2) P1 ambient changed", {**ALL_PASS, "B2b P1": "FAIL"}, setup=lambda f: dig(f, "b2b_fix_P1_1", "ambient", FAKE))
case("B2b (4) fix alpha 63", {**ALL_PASS, "B2b P2": "FAIL"}, setup=lambda f: edit(f, "b2b_fix_P2_1.txt", r"solid quarter 0 / 255", "solid quarter 63 / 255"))
# B2a (iii): a changed fog digest = no twin (more base runs, never FAIL); O1: base 3 x Y, fix shows X.
case("B2a (iii) fix fog changed: no twin", {**ALL_PASS, "B2a P1": "INVALID"}, needs=["NEED b2a_base P1 3"], setup=lambda f: dig(f, "b2a_fix_P1_2", "fog", FAKE))
O1 = GOOD[:4] + [("b2a_base_P1_1", K843, "b2ng_base_P1"), ("b2a_fix_P1_1", K708, "b2ng_fix_P1"), ("b2a_base_P1_2", K843, "b2ng_base_P1"),
                 ("b2a_fix_P1_2", K843, "b2ng_fix_P1"), ("b2a_base_P1_3", K843, "b2ngaa_base_P1"), ("b2a_fix_P1_3", K843, "b2ngaa_fix_P1")] + GOOD[10:]
case("O1 base 3 x Y, fix X: more base runs", {**ALL_PASS, "B2a P1": "INVALID"}, needs=["NEED b2a_base P1 3"], runs=O1)
case("O1 then a base X in 3 more", ALL_PASS, runs=O1 + [("b2a_base_P1_4", K843, "b2ng_base_P1"), ("b2a_base_P1_5", K708, "b2ng_base_P1"), ("b2a_base_P1_6", K843, "b2ng_base_P1")])
O1_12 = O1 + [(f"b2a_base_P1_{k}", K843, "b2ng_base_P1") for k in range(4, 13)]
case("O1 no twin after 12 base runs", {**ALL_PASS, "B2a P1": "INVALID"}, runs=O1_12)
case("13 base runs", {**ALL_PASS, "B2a P1": "INVALID"}, runs=O1_12 + [("b2a_base_P1_13", K708, "b2ng_base_P1")])
# O2: the fix default run lands in a fog state the B2a runs lack (P1: B2a all Y, default fix X).
O2 = O1[:4] + [("b2a_base_P1_1", K843, "b2ng_base_P1"), ("b2a_fix_P1_1", K843, "b2ng_fix_P1"), ("b2a_base_P1_2", K843, "b2ng_base_P1"),
               ("b2a_fix_P1_2", K843, "b2ng_fix_P1"), ("b2a_base_P1_3", K843, "b2ngaa_base_P1"), ("b2a_fix_P1_3", K843, "b2ng_fix_P1")] + GOOD[10:]
x_fog = lambda f: dig(f, "b2b_fix_P1_1", "fog", X_FOG)
case("O2 default fog X, B2a all Y: 1 more", {**ALL_PASS, "B2b P1": "INVALID"}, needs=["NEED b2b_fix P1 1"], runs=O2, setup=x_fog)
case("O2 then a default Y", ALL_PASS, runs=O2 + [("b2b_fix_P1_2", K341, "b2_fix_P1")], setup=x_fog)
case("O2 no match after 3", {**ALL_PASS, "B2b P1": "INVALID"}, runs=O2 + [("b2b_fix_P1_2", K341, "b2_fix_P1"), ("b2b_fix_P1_3", K341, "b2_fix_P1")],
     setup=lambda f: [dig(f, f"b2b_fix_P1_{k}", "fog", X_FOG) for k in (1, 2, 3)])
case("O2 the B2a fog matched may be base's", ALL_PASS, setup=lambda f: dig(f, "b2b_fix_P1_1", "fog", X_FOG))

failed = 0
for name, expect, needs, runs, setup, extra, log in cases:
    if runs is None:
        folders = [K341, K708, K843]
    else:
        folders = [build(name, runs, **log)]
        if setup:
            setup(folders[0])
        if extra:
            folders.append(extra())
    verdicts, got_needs, out = judge(folders)
    bad = [f"{k}: {verdicts.get(k)} (want {v})" for k, v in expect.items() if verdicts.get(k) != v]
    if runs is not None:
        bad += [f"unexpected {k}: {v}" for k, v in verdicts.items() if v in ("FAIL", "INVALID") and k not in expect and not re.match(r"(K1p'|B2a P\d|B2b P\d) \(|run ", k)]
    if got_needs != needs:
        bad.append(f"NEED {got_needs} (want {needs})")
    failed += bool(bad)
    print(f"{'ok  ' if not bad else 'BAD '} {name}" + (": " + "; ".join(bad) if bad else ""))
    if bad:
        print("\n".join("      " + l for l in out.splitlines() if not l.startswith("PASS")))
print(f"SELFTEST {len(cases) - failed} of {len(cases)} cases as expected")
sys.exit(1 if failed else 0)
