"""Self-test of u3d_judge_liveness.py (B15): a planted job that follows the SDK's identities (every bar PASS) and one
planted edit a case: key-blind builds (thinning that ignores the count, the count read at the texel and not at prevPos,
a recount with a viewport test), each bar's own break, the mutants and the control that do not fire (UNJUDGED),
non-vacuity, pins, missing files.

Usage: python -I u3d_liveness_selftest.py <empty temp folder>
The planted state is 64 x 48 texels in a 64 x 64 texture (the padding rows hold sample IDs, so a viewport-tested recount
differs), motion (2.2, 1.4) px (prevPos = pixel + (2, 1)), a sky corner without a surface, 4 x 4 duplicate blocks, one
large one-sample patch and one firefly in every third 8 x 8 group. Its formulas are written here from the SDK, not taken
from the judge. Exit 0 when every case gives its expected verdicts and exit code.
"""
import itertools
import json
import os
import subprocess
import sys

import numpy as np

TEMP = sys.argv[1]
JUDGE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "u3d_judge_liveness.py")
H, W, HA, WA = 48, 64, 64, 64
BUILDS = {"lab": "1A2B3C4D", "ctl_nonrr": "5E6F7A8B", "mut_dup0": "9C0D1E2F", "mut_smooth": "3A4B5C6D", "mut_nodefine": "7E8F9A0B"}
HARNESS, DLSSD = "1D80247B", "B49435AE"
RUNS = {"fc": ("lab", "fc", "medium", "rr", (39, 40, 60)), "s": ("lab", "s", "medium", "rr", (40,)),
        "u": ("lab", "u", "medium", "rr", (40,)), "0": ("lab", "0", "medium", "rr", (40,)),
        "lean": ("lab", "fc", "lean", "rr", (39, 40)), "matched": ("lab", "fc", "matched", "rr", (40,)),
        "ctl": ("ctl_nonrr", "fc", "medium", "nonrr", (40,)), "mut_dup0": ("mut_dup0", "fc", "medium", "rr", (39, 40)),
        "mut_smooth": ("mut_smooth", "fc", "medium", "rr", (39, 40)), "mut_nodefine": ("mut_nodefine", "fc", "medium", "rr", (40,))}
BARS = [("L1", "fc"), ("L1", "lean"), ("L2", "fc"), ("L2", "lean"), ("L4", "fc"), ("L5", "fc"), ("L6", "fc"), ("L7", "fc"),
        ("L8", "fc"), ("L5", "lean"), ("L6", "lean"), ("L7", "lean"), ("L8", "lean"), ("L9", "fc"), ("L10", "fc"),
        ("L11", "arms"), ("Rows", "matched")]
CAP = np.maximum(1, (np.float32(20) - np.float32(19) * (np.arange(256, dtype=np.float32) / np.float32(288)) ** np.float32(0.1)).astype(np.int64))
Y = np.rint(np.arange(32, dtype=np.float32) / np.float32(40) * np.float32(255)).astype(np.int64)
MULT = np.float32(10) / np.float32(0.7) - np.float32(9)
DEFAULTS = {"cap": 20, "thin": True, "count_at_texel": False, "reset": True, "fireflies": True, "flags": True,
            "smooth_prev": True, "recount_viewport": False, "unique": (), "fixed_t": None, "sel_zero": False,
            "drop": (), "log_arm": None, "copy_of": None, "stale2": 0.0, "ids_edit": None, "keep_age": None,
            "flag_edit": None, "smooth_edit": None, "post": None, "write": True}
RUN_KNOBS = {"s": {"flags": False}, "u": {"flags": False}, "0": {"flags": False, "thin": False},
             "ctl": {"cap": 8, "thin": False, "reset": False, "flags": False}, "mut_dup0": {"thin": False},
             "mut_smooth": {"smooth_prev": False}, "mut_nodefine": {"flags": False}}
YS, XS = np.mgrid[0:H, 0:W]
PX, PY = XS + 2, YS + 1  # rint(x + 2.2), rint(y + 1.4)
INSIDE = (PX < W) & (PY < H)


def recount(ids):
    count = np.zeros(ids.shape, np.int64)
    for dy, dx in itertools.product(range(-8, 9), repeat=2):
        if dy or dx:
            shifted = np.zeros_like(ids)
            shifted[max(0, -dy):ids.shape[0] - max(0, dy), max(0, -dx):ids.shape[1] - max(0, dx)] = \
                ids[max(0, dy):ids.shape[0] - max(0, -dy), max(0, dx):ids.shape[1] - max(0, -dx)]
            count += shifted == ids
    return np.where(ids != 0, count, 0)


def make_run(folder, run, knobs, made):
    build, arm, row, route, frames = RUNS[run]
    k = {**DEFAULTS, **RUN_KNOBS.get(run, {}), **knobs}
    rng = np.random.default_rng(sum(map(ord, run)) * 7919)
    valid = np.ones((H, W), bool)
    valid[:6, :6] = False
    fast = row == "lean"
    prev, prev_seed2 = None, None
    for f in frames:
        seed = rng.integers(1, 2 ** 31, (H, W), dtype=np.int64)
        if f not in k["unique"]:
            seed[8:40, 8:40] = np.kron(seed[8:40:4, 8:40:4], np.ones((4, 4), np.int64))
            seed[20:48, 44:64] = seed[20, 44]
        ws = np.where(valid, rng.uniform(0.5, 2.0, (H, W)), 0).astype(np.float32)
        ids = np.zeros((HA, WA), np.uint32)
        ids[:H] = np.where(ws == 0, 0, seed)
        if f not in k["unique"]:
            ids[H:] = ids[H - 1]
        if k["ids_edit"] and k["ids_edit"] == f:
            ids[30, 50] = 12345
        count = recount(np.where(np.arange(HA)[:, None] < H, ids, 0) if k["recount_viewport"] else ids)
        took = valid & (rng.random((H, W)) < 0.2)
        age_t = np.where(valid, rng.integers(1, 32, (H, W)), 0)
        age_f = np.where(took, 0 if k["reset"] else rng.integers(1, 32, (H, W)), age_t)
        if k["keep_age"] == f:
            age_f[np.nonzero(took)[0][0], np.nonzero(took)[1][0]] = 5
        dmap = np.zeros((HA, WA, 2), np.uint8)
        dmap[..., 0] = 7
        dmap[:H, :, 0] = np.minimum(count[:H], 255)
        dmap[:H, :, 1] = Y[age_f]
        source = prev["dmap"] if prev is not None and prev["frame"] == f - 1 else dmap
        c = (source[YS, XS, 0] if k["count_at_texel"] else np.where(INSIDE, source[PY.clip(0, H - 1), PX.clip(0, W - 1), 0], 0)).astype(np.int64)
        m2 = valid.astype(np.int64)
        m_t = m2 + np.minimum(np.where(rng.random((H, W)) < 0.1, 0, 25), np.minimum(k["cap"], CAP[c] if k["thin"] else 99)) * valid
        t = (k["fixed_t"] if k["fixed_t"] is not None else f & 1) if fast else 0
        so = t if fast else 1
        M = np.zeros((3, H, W), np.int64)
        M[t], M[2] = m_t, m2
        if not fast:
            M[1] = m_t + 3 * valid
        else:
            M[1 - t] = rng.integers(0, 30, (H, W))
        seeds = np.stack([rng.integers(1, 2 ** 31, (H, W))] * 3)
        seeds[so] = seed
        if not fast:
            seeds[0] = np.where(took, seed ^ 0x5A5A, seed)
        seeds[2] = rng.integers(1, 2 ** 31, (H, W))
        if prev_seed2 is not None and k["stale2"]:
            seeds[2] = np.where(rng.random((H, W)) < k["stale2"], prev_seed2, seeds[2])
        prev_seed2 = seeds[2]
        ages = np.stack([np.where(valid, rng.integers(0, 32, (H, W)), 0)] * 3)
        ages[t], ages[so], ages[2] = age_t, age_f, 0
        wss = np.stack([np.where(valid, rng.uniform(0.5, 2, (H, W)), 0)] * 3).astype(np.float32)
        wss[so] = ws
        w = (wss * rng.uniform(0.5, 1.0, (3, H, W))).astype(np.float32)
        if k["fireflies"]:
            for gy, gx in itertools.product(range(H // 8), range(W // 8)):
                if (gx + gy) % 3 == 0:
                    w[so, gy * 8 + 7, gx * 8 + 7] = 40
        groups = w[so].reshape(H // 8, 8, W // 8, 8).astype(np.float64)
        thr = np.kron(groups.sum((1, 3)) / np.maximum((groups > 0).sum((1, 3)), 1) * MULT, np.ones((8, 8)))
        flags = np.zeros((3, H, W), np.uint8)
        flags[so] = (w[so] > thr) & valid & k["flags"] & (not fast)
        if k["flag_edit"] and k["flag_edit"][1] == f:
            if k["flag_edit"][0] == "clear":
                flags[so, 7, 7] = 0
            else:
                flags[so, 20, 20] = 1
        y = np.clip(dmap[:H, :, 1] / np.float32(255), 0, 1)
        if prev is not None and prev["frame"] == f - 1 and k["smooth_prev"]:
            total, taps = np.zeros((H, W), np.float32), np.zeros((H, W), np.float32)
            for dy, dx in itertools.product(range(-2, 3), repeat=2):
                tx, ty = PX + 2 * dx, PY + 2 * dy
                inb = (tx >= 0) & (tx < W) & (ty >= 0) & (ty < H)
                total += np.where(inb, prev["smooth"][ty.clip(0, H - 1), tx.clip(0, W - 1)].astype(np.float32), 0)
                taps += inb
            smooth_v = np.where(INSIDE, np.float32(0.2) * y + np.float32(0.8) * np.where(taps > 0, total / np.maximum(taps, 1), y), y)
        elif prev is not None and prev["frame"] == f - 1:
            smooth_v = y
        else:
            smooth_v = rng.random((H, W)).astype(np.float32)
        smooth = np.zeros((HA, WA), np.float16)
        smooth[:H] = smooth_v
        if k["smooth_edit"] == f:
            smooth[20, 20] = np.float16(float(smooth[20, 20]) + 0.01)
        p = np.where(flags[1] != 0, 1, np.clip(np.float32(1.6) * np.sqrt(np.clip(smooth[:H].astype(np.float32), 0, 1)), 0, 1)).astype(np.float32)
        sel = np.zeros((H, W, 4), np.uint32)
        if not k["sel_zero"]:
            sel[..., 0] = np.where(valid, np.where(XS + 3 < W, XS + 3, XS - 3) | (YS << 16), 0xFFFFFFFF)
        d = {"M": M.astype(np.uint32), "age": ages.astype(np.uint8), "flag": flags, "seed": seeds.astype(np.uint32),
             "ws": wss, "w": w, "valid": valid.astype(np.uint8), "mv": np.stack([np.full((H, W), 2.2), np.full((H, W), 1.4)], -1).astype(np.float32),
             "ids": ids, "dmap": dmap, "smooth": smooth,
             "bufidx": np.array((t, 1 - t, t, 0, 0, t, 2) if fast else (0, 1, 0, 0, 1, 1, 2), np.int32),
             **({"p": p} if run == "fc" else {}), **({"sel": sel} if run == "matched" else {})}
        if k["post"]:
            k["post"](f, d)
        if k["copy_of"]:
            d = {**made[(k["copy_of"], f)]}
            d.pop("p", None)
        made[(run, f)] = d
        if k["write"] and f not in k["drop"]:
            np.savez(os.path.join(folder, f"lu_{run}_f{f}.npz"), **d)
        prev = {**d, "frame": f}
    if k["write"]:
        open(os.path.join(folder, f"lu_{run}_helper.log"), "w").write(
            f"[TW ray tracing] memory line\n[K6] kernels: rt_pt_initial rt_pt_temporal rt_pt_spatial rt_pt_final"
            f" +pt_module set={route} row={row} arm={k['log_arm'] or arm}\n")


def write(case, log_edit=None, **plants):
    folder = os.path.join(TEMP, case)
    os.makedirs(folder)
    log = "".join(f"21:00:00 pin {b} helper {sha} harness {HARNESS} dlssd {DLSSD}\n" for b, sha in BUILDS.items())
    open(os.path.join(folder, "job.log"), "w").write(log_edit(log) if log_edit else log)
    made = {}
    for run in RUNS:
        make_run(folder, run, plants.get(run, {}), made)
    return folder


def edit(field, frame, fn):
    return lambda f, d: fn(d[field]) if f == frame else None


def every(bars, verdict="INVALID"):
    return {b: verdict for b in bars}


FC = [b for b in BARS if b[1] == "fc"] + [("L11", "arms")]
LEAN = [b for b in BARS if b[1] == "lean"]
CASES = {  # case: (folder, {bar: verdict} for the bars not PASS, exit code)
    "good": (write("good"), {}, 0),
    "thinning_ignores_count": (write("thinning_ignores_count", fc={"thin": False}), {("L2", "fc"): "FAIL"}, 1),
    "count_at_texel": (write("count_at_texel", fc={"count_at_texel": True}), {("L2", "fc"): "FAIL"}, 1),
    "recount_viewport_test": (write("recount_viewport_test", fc={"recount_viewport": True}), {("L7", "fc"): "FAIL"}, 1),
    "history_8": (write("history_8", fc={"cap": 8}), {("L1", "fc"): "FAIL"}, 1),
    "history_21": (write("history_21", fc={"post": edit("M", 60, lambda m: m.__setitem__((0, 30, 30), m[2, 30, 30] + 21))}),
                   {("L1", "fc"): "FAIL"}, 1),
    "lean_thinning_ignores_count": (write("lean_thinning_ignores_count", lean={"thin": False}), {("L2", "lean"): "FAIL"}, 1),
    "mut_dup0_silent": (write("mut_dup0_silent", mut_dup0={"thin": True}), {("L2", "fc"): "UNJUDGED"}, 3),
    "mut_smooth_silent": (write("mut_smooth_silent", mut_smooth={"smooth_prev": True}), {("L8", "fc"): "UNJUDGED"}, 3),
    "ctl_history_20": (write("ctl_history_20", ctl={"cap": 20}), {("L1", "fc"): "UNJUDGED"}, 3),
    "ctl_resets": (write("ctl_resets", ctl={"reset": True}), {("L4", "fc"): "UNJUDGED"}, 3),
    "ctl_missing": (write("ctl_missing", ctl={"write": False}), {("L1", "fc"): "INVALID", ("L4", "fc"): "INVALID"}, 2),
    "age_kept": (write("age_kept", fc={"keep_age": 40}), {("L4", "fc"): "FAIL"}, 1),
    "slot2_stale": (write("slot2_stale", fc={"stale2": 0.05}), {("L5", "fc"): "FAIL"}, 1),
    "slot2_age": (write("slot2_age", lean={"post": edit("age", 40, lambda a: a.__setitem__((2, 30, 30), 1))}), {("L5", "lean"): "FAIL"}, 1),
    "sample_id_wrong": (write("sample_id_wrong", fc={"ids_edit": 40}), {("L6", "fc"): "FAIL"}, 1),
    "map_y_wrong": (write("map_y_wrong", fc={"post": edit("dmap", 60, lambda m: m.__setitem__((30, 30, 1), m[30, 30, 1] + 3))}),
                    {("L6", "fc"): "FAIL"}, 1),
    "map_x_wrong": (write("map_x_wrong", lean={"post": edit("dmap", 40, lambda m: m.__setitem__((30, 30, 0), m[30, 30, 0] + 1))}),
                    {("L7", "lean"): "FAIL"}, 1),
    "smooth_wrong": (write("smooth_wrong", fc={"smooth_edit": 40}), {("L8", "fc"): "FAIL"}, 1),
    "firefly_unflagged": (write("firefly_unflagged", fc={"flag_edit": ("clear", 60)}), {("L9", "fc"): "FAIL"}, 1),
    "low_w_flagged": (write("low_w_flagged", fc={"flag_edit": ("set", 39)}), {("L9", "fc"): "FAIL"}, 1),
    "no_fireflies": (write("no_fireflies", fc={"fireflies": False}), {("L9", "fc"): "INVALID"}, 2),
    "arm_s_flags": (write("arm_s_flags", s={"flags": True}), {("L9", "fc"): "FAIL"}, 1),
    "nodefine_flags": (write("nodefine_flags", mut_nodefine={"flags": True}), {("L9", "fc"): "UNJUDGED"}, 3),
    "p_wrong": (write("p_wrong", fc={"post": edit("p", 39, lambda p: p.__setitem__((30, 10), p[30, 10] - 1e-3))}),
                {("L10", "fc"): "FAIL"}, 1),
    "arm_u_is_fc": (write("arm_u_is_fc", u={"copy_of": "fc"}), {("L11", "arms"): "FAIL"}, 1),
    "arm_u_logs_fc": (write("arm_u_logs_fc", u={"log_arm": "fc"}), {("L11", "arms"): "INVALID"}, 2),
    "count_vacuous": (write("count_vacuous", fc={"unique": (39,)}), {("L2", "fc"): "INVALID"}, 2),
    "recount_vacuous": (write("recount_vacuous", fc={"unique": (39, 40, 60)}), {("L2", "fc"): "INVALID", ("L7", "fc"): "INVALID"}, 2),
    "lean_no_alternate": (write("lean_no_alternate", lean={"fixed_t": 0}), every(LEAN), 2),
    "matched_unwritten": (write("matched_unwritten", matched={"sel_zero": True}), {("Rows", "matched"): "FAIL"}, 1),
    "wrong_pin": (write("wrong_pin", log_edit=lambda log: log.replace("lab helper 1A2B3C4D", "lab helper 14DE7BE4")), every(BARS), 2),
    "wrong_harness": (write("wrong_harness", log_edit=lambda log: log.replace(f"helper {BUILDS['ctl_nonrr']} harness {HARNESS}",
                                                                             f"helper {BUILDS['ctl_nonrr']} harness C8C19891")),
                      {("L1", "fc"): "INVALID", ("L4", "fc"): "INVALID"}, 2),
    "fc_frame_40_missing": (write("fc_frame_40_missing", fc={"drop": (40,)}), every(FC), 2),
    "fail_and_invalid": (write("fail_and_invalid", fc={"thin": False}, lean={"drop": (40,)}),
                         {("L2", "fc"): "FAIL", **every(LEAN)}, 1),
}

pins = os.path.join(TEMP, "pins.json")
json.dump({"builds": BUILDS, "harness": HARNESS, "dlssd": DLSSD}, open(pins, "w"))
failed = 0
for case, (folder, expected, code) in CASES.items():
    result = subprocess.run([sys.executable, "-I", JUDGE, pins, folder], capture_output=True, text=True)
    got = {}
    for line in result.stdout.splitlines():
        parts = line.split()
        if len(parts) > 2 and parts[0] in ("PASS", "FAIL", "INVALID", "UNJUDGED"):
            got[(parts[1], parts[2].rstrip(":"))] = parts[0]
    want = {b: expected.get(b, "PASS") for b in BARS}
    ok = got == want and result.returncode == code
    failed += not ok
    print(f"{'ok' if ok else 'WRONG':5} {case}: exit {result.returncode} (want {code})"
          + ("" if ok else f"; differs {[(b, got.get(b), want[b]) for b in BARS if got.get(b) != want[b]]}\n{result.stdout}{result.stderr}"))
print(f"{len(CASES) - failed} of {len(CASES)} cases as expected")
sys.exit(1 if failed else 0)
