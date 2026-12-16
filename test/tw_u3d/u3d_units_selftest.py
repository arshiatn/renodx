"""Self-test of u3d_judge_units.py (B1, B5, B6, B8) and of u3d_common.py's shared rules: a planted good job a bar and
one planted edit a case, the judge run as a subprocess, its verdict lines and exit code compared
(test/tw_r1867/kat_r1867_cache_selftest.py's form).

Usage: python -I -B u3d_units_selftest.py <empty temp folder>
Exit 0 when every case gives its expected verdicts and exit code. B5's table is typed here from b_u3d_1215.md 5.3, not
imported from the judge, so a wrong literal in either reads WRONG. The helper logs use hab's own mode line
(rt_d3d12.hpp:6919-6920 at 639058461) with the U3d build's tokens; HAB_LOG is a block of a real helper log.
Fix-round cases (Fable M2-M5, S2-S5, N3, N8, N9; Opus A1, A2): each plants the hole the 12-16 checks found. The fix
check's follow-ups (opus_u3d_judge_fix_check_1216.md section 4): F1 (b1_mid_leave, b1_no_run_frames, b6_lookkey_mid_leave,
b8_mid_leave; common_frames_required, common_cell_marks), F2 (b6_unexplained_reentry, b6_off_line; the good smoke log
re-enters on three event frames), F7 (b1_no_job_pin); MUTANTS: one judge edit a fix, each must turn >= 1 of its cases
WRONG (killed, u3d_selftest_copy.py).
"""
import hashlib
import json
import os
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
TEMP = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))
JUDGE = os.path.join(HERE, "u3d_judge_units.py")
sys.path.insert(0, HERE)
import u3d_selftest_copy as sc  # noqa: E402
SDK = {"restirpt_cpp": "D:/Dev/renodx/build/downloads/rtxdi/extracted/RTXDI-Library-b67f61cd/Source/ReSTIRPT.cpp",
       "user_interface_cpp": "C:/Users/arshi/.claude/projects/D--Dev-renodx/tools/nvsdk/RTXDI/Samples/FullSample/Source/UserInterface.cpp"}
BUILDS = {"u3d": "AAAA0001", "ctl_nonrr": "AAAA0002", "ctl_keep_history": "AAAA0003"}
PINS = {"builds": BUILDS, "harness": "1D80247B", "dlssd": "B49435AE"}
GOOD_LOG = "".join(f"06:00:00 pin {b} helper {h} harness 1D80247B dlssd B49435AE\n" for b, h in BUILDS.items()) + \
    "06:00:00 pin job units_job.ps1 C0FFEE01\n"  # F7
ARMS, ROWS = ["fc", "s", "0", "u", "t", "i"], ["medium", "matched", "near", "lean", "raytraced", "basic"]
EVENTS = ["entry", "cut", "size", "stream", "scene", "gap", "new_scene", "rr_away_back", "removal", "recording_load", "row_switch"]
CENSUS = {"1080p": [1920, 1080], "1440p": [2560, 1440], "4k": [3840, 2160]}
# unit_offset 3: step-2 ruling R1 / Opus N14 (maxBounceDepth = PathTracingBounces + 3)
BARS = {"sdk": SDK, "unit_offset": 3, "neighbor_offset_count": 8192, "b5_cell": {"render": [1920, 1080], "rays": 1, "bounces": 3},
        "arms": ARMS, "rows": ROWS, "key_runs": ["key_half"], "module_runs": ["mod_a", "mod_b"], "events": EVENTS,
        "smoke_run": "smoke", "control_run": "keep", "lookkey_run": "key_half", "moving_run": "moving", "census": CENSUS,
        "prev_gbuffer_bytes_per_texel": 0, "run_frames": 100}  # F1: the side runs' mode-frame count
# A real helper log's block (hab's form, Log Details on): waits before the entry, the entry's kernels line, the replay's end.
HAB_LOG = ("[TW ray tracing] Unified mode GI waits at frame 0: no primary.\n"
           "[TW ray tracing] Static BLASes: 5 meshes, 0 MB in 2 pool chunks of 32 MB (as buffers of their own 0 MB).\n"
           "[TW ray tracing] Unified mode events at frame 186: mode.\n"
           "[TW ray tracing] Unified mode GI enters at frame 186: rt_path_one_unified rt_reuse_boil_unified rt_reuse_unified.\n"
           "[TW ray tracing] Unified mode GI leaves at frame 398: no primary.\n")
F32 = lambda x: repr(struct.unpack("<f", struct.pack("<f", x))[0])  # noqa: E731 (the uploaded float32 bytes as a decimal)


def sha8(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()[:8].upper()


def jenkins(a):  # burtleburtle.net's 32-bit integer hash, as RTXDI's RtxdiUtils.cpp
    a = ((a + 0x7ed55d16) + (a << 12)) & 0xFFFFFFFF
    a = ((a ^ 0xc761c23c) ^ (a >> 19)) & 0xFFFFFFFF
    a = ((a + 0x165667b1) + (a << 5)) & 0xFFFFFFFF
    a = ((a + 0xd3a2646c) ^ (a << 9)) & 0xFFFFFFFF
    a = ((a + 0xfd7046c5) + (a << 3)) & 0xFFFFFFFF
    return ((a ^ 0xb55a4f09) ^ (a >> 16)) & 0xFFFFFFFF


def params(arm, row, frame, edit=None):
    """The bytes a correct build uploads (5.3's table, 3.2's arms, section 0's rows); render 1920 x 1080, rays 1, bounces 3
    (depth 3 + 3 = 6, rcVertexLength depth + 1 = 7: step-2 ruling R1, Opus N14)."""
    p = {"render.width": 1920, "render.height": 1080, "player.rays": 1, "player.bounces": 3,
         "reservoirBuffer.reservoirBlockRowPitch": 120 * 256, "reservoirBuffer.reservoirArrayPitch": 120 * 256 * 68,
         "initialSampling.numInitialSamples": 1, "initialSampling.maxBounceDepth": 6, "initialSampling.maxRcVertexLength": 7,
         "hybridShift.maxBounceDepth": 6, "hybridShift.maxRcVertexLength": 7,
         "decorrelation.decorrelationFactor": 0.4, "decorrelation.decorrelationStagnancyExponent": 0.5,
         "decorrelation.decorrelationEmaFactor": 0.2, "decorrelation.decorrelationMode": 2,
         "decorrelation.fireflyReplacementFilterEnable": 1, "decorrelation.fireflyReplacementFilterStrength": 0.7,
         "decorrelation.fireflyReplacementBiasReduction": 1, "decorrelation.fireflyReplacementMultiplyBound": 15.0,
         "reconnection.minConnectionFootprint": 0.02, "reconnection.minConnectionFootprintSigma": 0.2,
         "reconnection.minPdfRoughness": 0.1, "reconnection.minPdfRoughnessSigma": 0.01, "reconnection.roughnessThreshold": 0.1,
         "reconnection.distanceThreshold": 0.0, "reconnection.reconnectionMode": 1,
         "temporalResampling.depthThreshold": 0.1, "temporalResampling.normalThreshold": 0.6,
         "temporalResampling.enablePermutationSampling": 0, "temporalResampling.maxHistoryLength": 20,
         "temporalResampling.maxReservoirAge": 30, "temporalResampling.enableFallbackSampling": 1,
         "temporalResampling.enableVisibilityBeforeCombine": 0, "temporalResampling.uniformRandomNumber": jenkins(100 + frame),
         "temporalResampling.duplicationBasedHistoryReduction": 1, "temporalResampling.historyReductionStrength": 0.5,
         "temporalResampling.enableAgeBasedRejection": 0, "boilingFilter.enableBoilingFilter": 0,
         "boilingFilter.boilingFilterStrength": 0.2, "spatialResampling.numSpatialSamples": 1,
         "spatialResampling.numDisocclusionBoostSamples": 4, "spatialResampling.maxTemporalHistory": 20,
         "spatialResampling.duplicationBasedHistoryReduction": 1, "spatialResampling.samplingRadius": 32.0,
         "spatialResampling.normalThreshold": 0.6, "spatialResampling.depthThreshold": 0.1,
         "spatialResampling.enableSpatialHeuristicMode": 0, "runtime.neighborOffsetMask": 8191,
         "runtime.activeCheckerboardField": 0, "runtime.frameIndex": 100 + frame,
         "bufferIndices.initialPathTracerOutputBufferIndex": 0, "bufferIndices.temporalResamplingInputBufferIndex": 1,
         "bufferIndices.temporalResamplingOutputBufferIndex": 0, "bufferIndices.spatialResamplingInputBufferIndex": 0,
         "bufferIndices.spatialResamplingOutputBufferIndex": 1, "bufferIndices.finalShadingInputBufferIndex": 1,
         "bufferIndices.initialPathTracerPreservedBufferIndex": 2}
    plain = {"decorrelation.decorrelationMode": 0, "decorrelation.fireflyReplacementFilterEnable": 0,
             "temporalResampling.enableVisibilityBeforeCombine": 1}
    thin_off = {"temporalResampling.duplicationBasedHistoryReduction": 0, "spatialResampling.duplicationBasedHistoryReduction": 0}
    p |= {"fc": {}, "s": {"decorrelation.fireflyReplacementFilterEnable": 0}, "0": plain | thin_off, "t": plain,
          "u": plain | thin_off | {"decorrelation.decorrelationMode": 1, "decorrelation.fireflyReplacementBiasReduction": 0},
          "i": {"decorrelation.decorrelationMode": 1, "decorrelation.decorrelationFactor": 1.0,
                "decorrelation.fireflyReplacementFilterEnable": 0, "decorrelation.fireflyReplacementBiasReduction": 0},
          "n": {"temporalResampling.enablePermutationSampling": 1}, "zz": {},
          "ctl": {"temporalResampling.maxHistoryLength": 8, "temporalResampling.duplicationBasedHistoryReduction": 0,
                  "temporalResampling.enableAgeBasedRejection": 1, "boilingFilter.enableBoilingFilter": 1,
                  "decorrelation.decorrelationMode": 0, "decorrelation.fireflyReplacementFilterEnable": 0,
                  "spatialResampling.duplicationBasedHistoryReduction": 0, "spatialResampling.maxTemporalHistory": 8}}[arm]
    odd = (100 + frame) & 1
    p |= {"medium": {}, "basic": {}, "matched": {"spatialResampling.enableSpatialHeuristicMode": 1},
          "near": {"spatialResampling.samplingRadius": 16.0},
          "raytraced": {"temporalResampling.enableVisibilityBeforeCombine": 1},
          "lean": {"spatialResampling.numDisocclusionBoostSamples": 2, "bufferIndices.initialPathTracerOutputBufferIndex": odd,
                   "bufferIndices.temporalResamplingInputBufferIndex": 1 - odd, "bufferIndices.temporalResamplingOutputBufferIndex": odd,
                   "bufferIndices.spatialResamplingOutputBufferIndex": 0, "bufferIndices.finalShadingInputBufferIndex": odd}}[row]
    p |= (edit or {}).get((arm, row, frame), {})
    return "".join(f"{k} = {F32(x) if isinstance(x, float) else x}\n" for k, x in p.items() if x is not None)


def kernels(module=True, row="medium", arm="fc", twin="rt_path_one_unified", frame=12, word="enters", extra=""):
    """hab's mode line (rt_d3d12.hpp:6919-6920) with the U3d build's tokens (3.2 "Logs")."""
    tail = (f"rt_pt_initial rt_pt_temporal rt_pt_spatial rt_pt_final{extra} +pt_module set=rr row={row} arm={arm}" if module else
            f"rt_path_one_unified rt_reuse_unified{extra} +gi_twin={twin}")
    return f"[TW ray tracing] Unified mode GI {word} at frame {frame}: {tail}.\n"


EV_FRAME = {e: 20 + 10 * i for i, e in enumerate(EVENTS)}  # the helper frame of each event's first module frame


def smoke_line(event, m0=1, m2=1, dup=0, smooth="0", tail=None):
    return f"PTSMOKE event={event} " + (tail or f"frame={EV_FRAME.get(event, 1)} maxM0={m0} maxM2={m2} maxDup={dup} maxSmooth={smooth}") + "\n"


def census_log(w, h, matched=False):
    pitch = -(-w // 16) * 256 * -(-h // 16)
    return (kernels(row="matched" if matched else "medium") + f"PTALLOC render {w}x{h}\nPTALLOC reservoirs {pitch * 192} heap={pitch * 192 + 65536}\n"
            f"PTALLOC dup_map {w * h * 2}\nPTALLOC smoothed_0 {w * h * 2}\nPTALLOC smoothed_1 {w * h * 2}\nPTALLOC sample_ids {w * h * 4}\n"
            f"PTALLOC pt_neighbor_offsets 16384\nPTALLOC twin_gi_reservoirs {w * h * 64} allocated\n"
            + (f"PTALLOC selection {pitch * 16}\n" if matched else ""))


LEAVE = "[TW ray tracing] Unified mode GI leaves at frame {}: no primary.\n"
# F2: RR away and back, the removal and the recording load re-enter on their events' frames (hab :5953)
REENTER = "".join(LEAVE.format(EV_FRAME[e] - 5) + kernels(frame=EV_FRAME[e]) for e in ("rr_away_back", "removal", "recording_load"))
SMOKE = (kernels() + "".join(smoke_line(e) for e in EVENTS) + kernels(row="lean", word="kernels", frame=40) + REENTER
         + "[TW ray tracing] pt_module memory 1.675 GB\nPTSMOKE nonfinite=0\n")


def write(case, log=GOOD_LOG, bars=None, files=None, drop=(), edit=None, file_pins=None):
    """files: name -> text that replaces or adds a planted file; drop: names left out; edit: B5's per-dump field edits;
    file_pins: an edit of job.log's file pin lines (judge, u3d_common, bars, pins sha8s, written from the planted bytes)."""
    folder = os.path.join(TEMP, case)
    os.makedirs(folder)
    planted = {"pins.json": json.dumps(PINS), "bars.json": json.dumps(BARS if bars is None else bars),
               "key_half_helper.log": "[TW ray tracing] LightBounceResolutionUnderRR=1: Half / Quarter kept\n" + kernels(False),
               "mod_a_helper.log": kernels(), "mod_b_helper.log": kernels(row="lean", arm="0"),
               "smoke_helper.log": SMOKE, "keep_helper.log": kernels() + smoke_line("cut", m0=21),
               "moving_helper.log": kernels() + "PTSMOKE nonfinite=0\n"}
    for arm, row in [(a, "medium") for a in ARMS + ["n", "zz"]] + [("fc", r) for r in ROWS[1:]] + [("ctl", "medium")]:
        for frame in (1, 3):
            planted[f"params_{arm}_{row}_f{frame}.txt"] = params(arm, row, frame, edit)
    for label, (w, h) in CENSUS.items():
        planted[f"census_{label}_helper.log"] = census_log(w, h)
        planted[f"census_{label}_matched_helper.log"] = census_log(w, h, True)
    planted |= files or {}
    for name, body in planted.items():
        if name not in drop:
            open(os.path.join(folder, name), "w", newline="\n").write(body)
    pins = "".join(f"06:00:00 pin judge {f} {sha8(os.path.join(HERE, f))}\n" for f in ("u3d_judge_units.py", "u3d_common.py"))
    pins += "".join(f"06:00:00 pin {k} {sha8(os.path.join(folder, f'{k}.json'))}\n" for k in ("bars", "pins")
                    if os.path.exists(os.path.join(folder, f"{k}.json")))
    open(os.path.join(folder, "job.log"), "w", newline="\n").write((file_pins(pins) if file_pins else pins) + log)
    return folder


B5_ITEMS = [f"{a} medium" for a in ARMS] + [f"fc {r}" for r in ROWS[1:]] + ["control CONTROL_PT_PARAMS_NONRR"]
B8_ITEMS = [f"census_{c}{m}" for c in CENSUS for m in ("", "_matched")]
ITEMS = {"B1": ["key_half", "mod_a", "mod_b"], "B5": B5_ITEMS, "B6": ["smoke"], "B8": B8_ITEMS}
EXIT = {"FAIL": 1, "INVALID": 2, "UNJUDGED": 3}
ALL = lambda bar, word="INVALID": {i: word for i in ITEMS[bar]}  # noqa: E731
# case: (bar, folder, {item: verdict} for the items that do not PASS[, items judged when not ITEMS[bar]])
CASES = {
    "b1_good": ("B1", write("b1_good"), {}),
    "b1_key_runs_module": ("B1", write("b1_key_runs_module", files={"key_half_helper.log": "LightBounceResolutionUnderRR=1\n" + kernels()}),
                           {"key_half": "FAIL"}),
    "b1_twin_unnamed": ("B1", write("b1_twin_unnamed", files={"key_half_helper.log": "LightBounceResolutionUnderRR=1\n"
                                                              "[TW ray tracing] Unified mode GI enters at frame 12: rt_path.\n"}),
                        {"key_half": "FAIL"}),
    "b1_module_row_with_key": ("B1", write("b1_module_row_with_key", files={"mod_a_helper.log": "LightBounceResolutionUnderRR=1\n" + kernels()}),
                               {"mod_a": "FAIL"}),
    "b1_module_row_runs_twin": ("B1", write("b1_module_row_runs_twin", files={"mod_b_helper.log": kernels(False)}), {"mod_b": "FAIL"}),
    "b1_key_not_set": ("B1", write("b1_key_not_set", files={"key_half_helper.log": kernels(False)}), {"key_half": "INVALID"}),
    "b1_missing_run": ("B1", write("b1_missing_run", drop=("mod_a_helper.log",)), {"mod_a": "INVALID"}),
    "b1_wrong_pin": ("B1", write("b1_wrong_pin", log=GOOD_LOG.replace("AAAA0001", "BBBB0001")), ALL("B1")),
    # fix round
    "b1_empty_lists": ("B1", write("b1_empty_lists", bars=BARS | {"key_runs": [], "module_runs": []}), {"runs": "INVALID"}, ["runs"]),  # M3
    "b1_no_key_run": ("B1", write("b1_no_key_run", bars=BARS | {"key_runs": []}), {"runs": "INVALID"}, ["runs", "mod_a", "mod_b"]),  # M3
    "b1_key_last_line_off": ("B1", write("b1_key_last_line_off", files={"key_half_helper.log": "LightBounceResolutionUnderRR=1\n"
                             + kernels(False) + "LightBounceResolutionUnderRR=0\n"}), {"key_half": "INVALID"}),  # N9
    "b1_old_k6_form": ("B1", write("b1_old_k6_form", files={"mod_a_helper.log": "[K6] kernels: rt_pt_initial +pt_module set=rr row=medium arm=fc\n"}),
                       {"mod_a": "INVALID"}),  # M2: the parent never wrote [K6] kernels:
    "b1_module_no_arm": ("B1", write("b1_module_no_arm", files={"mod_a_helper.log": kernels().replace(" arm=fc", "")}), {"mod_a": "INVALID"}),  # M2
    "b1_module_extra_token": ("B1", write("b1_module_extra_token", files={"mod_a_helper.log": kernels().replace("arm=fc.", "arm=fc +paired.")}), {}),  # M2
    "b1_module_reentry": ("B1", write("b1_module_reentry", files={"mod_a_helper.log": kernels() + "[TW ray tracing] Unified mode GI leaves at frame 30: no primary.\n"
                          + kernels(frame=31)}), {"mod_a": "INVALID"}),  # A1
    "b1_module_later_twin": ("B1", write("b1_module_later_twin", files={"mod_b_helper.log": kernels(row="lean", arm="0")
                             + "[TW ray tracing] RR profile off: pt_reservoirs\n" + kernels(False, word="kernels", frame=30)}),
                             {"mod_b": "INVALID"}),  # S1 (the off line) and the bar (the twin line)
    "b1_module_set_nonrr": ("B1", write("b1_module_set_nonrr", files={"mod_a_helper.log": kernels().replace("set=rr", "set=nonrr")}), {"mod_a": "FAIL"}),
    "b1_no_judge_pin": ("B1", write("b1_no_judge_pin", file_pins=lambda p: "".join(x for x in p.splitlines(True) if "u3d_judge_units" not in x)),
                        ALL("B1")),  # S5
    "b1_common_pin_wrong": ("B1", write("b1_common_pin_wrong", file_pins=lambda p: "".join(
        x if "u3d_common" not in x else x[:-9] + "0BADC0DE\n" for x in p.splitlines(True))), ALL("B1")),  # S5
    "b1_bars_pin_missing": ("B1", write("b1_bars_pin_missing", file_pins=lambda p: "".join(x for x in p.splitlines(True) if "pin bars" not in x)),
                            ALL("B1")),  # S5
    "b1_pin_twice": ("B1", write("b1_pin_twice", log=GOOD_LOG + "06:10:00 pin u3d helper BBBB0001 harness 1D80247B dlssd B49435AE\n"), ALL("B1")),  # S4
    "b1_unknown_build_key": ("B1", write("b1_unknown_build_key", log=GOOD_LOG.replace("pin u3d ", "pin lab ")), ALL("B1")),  # N1 (u3d unpinned)
    "b1_crash": ("B1", write("b1_crash", files={"bars.json": "{not json"}), {}, []),  # N3: exit 2, no FAIL code
    "b5_good": ("B5", write("b5_good"), {}),
    # key-blind: the arm switch ignored (arm s uploads fc's bytes)
    "b5_arm_ignored": ("B5", write("b5_arm_ignored", edit={("s", "medium", f): {"decorrelation.fireflyReplacementFilterEnable": 1} for f in (1, 3)}),
                       {"s medium": "FAIL"}),
    # key-blind: the rr flag ignored by the control build (it uploads the RR set): the control did not fire
    "b5_control_blind": ("B5", write("b5_control_blind", files={f"params_ctl_medium_f{f}.txt": params("fc", "medium", f) for f in (1, 3)}),
                         {"control CONTROL_PT_PARAMS_NONRR": "UNJUDGED"}),
    # the control's host rule missing: (false) set but age rejection forced off = 7 fields
    "b5_control_7": ("B5", write("b5_control_7", edit={("ctl", "medium", 1): {"temporalResampling.enableAgeBasedRejection": 0}}),
                     {"control CONTROL_PT_PARAMS_NONRR": "FAIL"}),
    "b5_hybrid_not_mirrored": ("B5", write("b5_hybrid_not_mirrored", edit={("fc", "medium", f): {"hybridShift.maxBounceDepth": 6,
                               "hybridShift.maxRcVertexLength": 8} for f in (1, 3)}), {"fc medium": "FAIL"}),
    "b5_l_boost_8": ("B5", write("b5_l_boost_8", edit={("0", "medium", 1): {"spatialResampling.numDisocclusionBoostSamples": 8},
                                                       ("0", "medium", 3): {"spatialResampling.numDisocclusionBoostSamples": 8}}),
                     {"0 medium": "FAIL"}),
    "b5_rng_frozen": ("B5", write("b5_rng_frozen", edit={("u", "medium", 3): {"temporalResampling.uniformRandomNumber": jenkins(101)}}),
                      {"u medium": "FAIL"}),
    "b5_frame_not_3": ("B5", write("b5_frame_not_3", edit={("t", "medium", 3): {"runtime.frameIndex": 102,
                       "temporalResampling.uniformRandomNumber": jenkins(102)}}), {"t medium": "INVALID"}),
    "b5_float_off_1ulp": ("B5", write("b5_float_off_1ulp", edit={("fc", "near", f): {"spatialResampling.samplingRadius": 16.000002}
                                                                 for f in (1, 3)}), {"fc near": "FAIL"}),
    "b5_basic_changes": ("B5", write("b5_basic_changes", edit={("fc", "basic", f): {"temporalResampling.enableVisibilityBeforeCombine": 1}
                                                               for f in (1, 3)}), {"fc basic": "FAIL"}),
    "b5_lean_slots_fixed": ("B5", write("b5_lean_slots_fixed", edit={("fc", "lean", f): {"bufferIndices.initialPathTracerOutputBufferIndex": 0,
                            "bufferIndices.temporalResamplingInputBufferIndex": 1, "bufferIndices.temporalResamplingOutputBufferIndex": 0,
                            "bufferIndices.finalShadingInputBufferIndex": 0} for f in (1, 3)}), {"fc lean": "FAIL"}),
    "b5_extra_field": ("B5", write("b5_extra_field", edit={("i", "medium", 1): {"temporalResampling.extra": 1}}), {"i medium": "FAIL"}),
    "b5_wrong_sdk": ("B5", write("b5_wrong_sdk", bars=BARS | {"sdk": SDK | {"restirpt_cpp": JUDGE}}), ALL("B5")),
    "b5_missing_dump": ("B5", write("b5_missing_dump", drop=("params_fc_matched_f3.txt",)), {"fc matched": "INVALID"}),
    "b5_wrong_pin": ("B5", write("b5_wrong_pin", log=GOOD_LOG.replace("AAAA0002", "BBBB0002")), ALL("B5")),
    # fix round
    "b5_no_arms_rows": ("B5", write("b5_no_arms_rows", bars=BARS | {"arms": [], "rows": []}), {}),  # M3: the minimum is in code
    "b5_no_arms_t_missing": ("B5", write("b5_no_arms_t_missing", bars=BARS | {"arms": ["fc"]}, drop=("params_t_medium_f1.txt",)),
                             {"t medium": "INVALID"}),  # M3: a dropped arm is still judged
    "b5_arm_n_added": ("B5", write("b5_arm_n_added", bars=BARS | {"arms": ARMS + ["n"]}), {}, B5_ITEMS + ["n medium"]),  # bars may add
    "b5_unknown_arm": ("B5", write("b5_unknown_arm", bars=BARS | {"arms": ARMS + ["zz"]}), {"zz medium": "INVALID"}, B5_ITEMS + ["zz medium"]),  # N3
    "b5_render_not_cell": ("B5", write("b5_render_not_cell", edit={("fc", "near", f): {"render.width": 2560,
                           "reservoirBuffer.reservoirBlockRowPitch": 160 * 256, "reservoirBuffer.reservoirArrayPitch": 160 * 256 * 68}
                           for f in (1, 3)}), {"fc near": "FAIL"}),  # N8: a dump of another cell, consistent with itself
    "b5_no_cell": ("B5", write("b5_no_cell", bars={k: x for k, x in BARS.items() if k != "b5_cell"}), ALL("B5")),  # N8
    "b5_nan_value": ("B5", write("b5_nan_value", edit={("fc", "medium", 1): {"decorrelation.decorrelationFactor": float("nan")}}),
                     {"fc medium": "FAIL"}),  # M5: a non-finite upload is not the table's
    "b5_text_value": ("B5", write("b5_text_value", files={"params_s_medium_f3.txt": params("s", "medium", 3).replace(
        "maxHistoryLength = 20", "maxHistoryLength = twenty")}), {"s medium": "INVALID"}),  # N3
    "b6_good": ("B6", write("b6_good"), {}),
    "b6_history_kept": ("B6", write("b6_history_kept", files={"smoke_helper.log": SMOKE.replace(smoke_line("removal"), smoke_line("removal", m0=20))}),
                        {"smoke": "FAIL"}),
    "b6_control_silent": ("B6", write("b6_control_silent", files={"keep_helper.log": kernels() + smoke_line("cut")}), {"smoke": "UNJUDGED"}),
    "b6_event_missing": ("B6", write("b6_event_missing", files={"smoke_helper.log": SMOKE.replace(smoke_line("recording_load"), "")}),
                         {"smoke": "INVALID"}),
    "b6_nan": ("B6", write("b6_nan", files={"smoke_helper.log": SMOKE.replace("nonfinite=0", "nonfinite=3")}), {"smoke": "FAIL"}),
    "b6_memory_twice": ("B6", write("b6_memory_twice", files={"smoke_helper.log": SMOKE + "[TW ray tracing] pt_module memory 1.675 GB\n"}),
                        {"smoke": "FAIL"}),
    "b6_no_row_switch": ("B6", write("b6_no_row_switch", files={"smoke_helper.log": SMOKE.replace("row=lean", "row=medium")}), {"smoke": "INVALID"}),
    "b6_lookkey_module": ("B6", write("b6_lookkey_module", files={"key_half_helper.log": kernels()}), {"smoke": "FAIL"}),
    # fix round (S2, M3)
    "b6_event_twice_first_bad": ("B6", write("b6_event_twice_first_bad", files={"smoke_helper.log": smoke_line("cut", m0=21) + SMOKE}),
                                 {"smoke": "INVALID"}),
    "b6_all_zero": ("B6", write("b6_all_zero", files={"smoke_helper.log": SMOKE.replace("maxM0=1 maxM2=1", "maxM0=0 maxM2=0")}), {"smoke": "INVALID"}),
    "b6_dup_map_kept": ("B6", write("b6_dup_map_kept", files={"smoke_helper.log": SMOKE.replace(smoke_line("cut"), smoke_line("cut", dup=3))}),
                        {"smoke": "FAIL"}),
    "b6_smooth_kept": ("B6", write("b6_smooth_kept", files={"smoke_helper.log": SMOKE.replace(smoke_line("gap"), smoke_line("gap", smooth="0.25"))}),
                       {"smoke": "FAIL"}),
    "b6_smooth_nan": ("B6", write("b6_smooth_nan", files={"smoke_helper.log": SMOKE.replace(smoke_line("size"), smoke_line("size", smooth="nan"))}),
                      {"smoke": "FAIL"}),
    "b6_old_line_form": ("B6", write("b6_old_line_form", files={"smoke_helper.log": SMOKE.replace(smoke_line("stream"),
                         smoke_line("stream", tail="frame=1 maxM0=1 maxM2=1"))}), {"smoke": "INVALID"}),
    "b6_bars_drop_events": ("B6", write("b6_bars_drop_events", bars=BARS | {"events": []},
                            files={"smoke_helper.log": SMOKE.replace(smoke_line("new_scene"), "")}), {"smoke": "INVALID"}),  # M3
    "b6_lookkey_reentry": ("B6", write("b6_lookkey_reentry", files={"key_half_helper.log": kernels(False) + kernels(False, frame=50)}),
                           {"smoke": "INVALID"}),  # A1
    "b8_good": ("B8", write("b8_good"), {}),
    "b8_pitch_unpadded": ("B8", write("b8_pitch_unpadded", files={"census_1080p_helper.log": census_log(1920, 1080)
                          .replace(f"reservoirs {120 * 256 * 68 * 192}", f"reservoirs {1920 * 1080 * 192}")}), {"census_1080p": "FAIL"}),
    "b8_selection_missing": ("B8", write("b8_selection_missing", files={"census_4k_matched_helper.log": census_log(3840, 2160).replace(
        "row=medium", "row=matched")}), {"census_4k_matched": "FAIL"}),
    "b8_selection_unmatched": ("B8", write("b8_selection_unmatched", files={"census_1440p_helper.log": census_log(2560, 1440, True).replace(
        "row=matched", "row=medium")}), {"census_1440p": "FAIL"}),
    "b8_twin_released": ("B8", write("b8_twin_released", files={"census_4k_helper.log": census_log(3840, 2160)
                         .replace(f"twin_gi_reservoirs {3840 * 2160 * 64} allocated", "twin_gi_reservoirs 0 released")}), {}),
    "b8_twin_wrong": ("B8", write("b8_twin_wrong", files={"census_4k_helper.log": census_log(3840, 2160)
                      .replace(f"twin_gi_reservoirs {3840 * 2160 * 64}", f"twin_gi_reservoirs {3840 * 2160 * 32}")}), {"census_4k": "FAIL"}),
    "b8_no_twin_state": ("B8", write("b8_no_twin_state", files={"census_1080p_helper.log": census_log(1920, 1080).replace(" allocated", "")}),
                         {"census_1080p": "INVALID"}),
    "b8_wrong_render": ("B8", write("b8_wrong_render", files={"census_1440p_helper.log": census_log(2560, 1440).replace("render 2560x1440", "render 2560x1442")}),
                        {"census_1440p": "INVALID"}),
    "b8_prev_gbuffer_new": ("B8", write("b8_prev_gbuffer_new", bars=BARS | {"prev_gbuffer_bytes_per_texel": 8}), ALL("B8", "FAIL")),
    # fix round (S3, M3, S1)
    "b8_empty_census": ("B8", write("b8_empty_census", bars=BARS | {"census": {}}), {}),  # M3: the three sizes are in code
    "b8_census_other_size": ("B8", write("b8_census_other_size", bars=BARS | {"census": {"1080p": [1920, 1088]}}), ALL("B8")),
    "b8_size_added": ("B8", write("b8_size_added", bars=BARS | {"census": CENSUS | {"720p": [1280, 720]}},
                                  files={"census_720p_helper.log": census_log(1280, 720), "census_720p_matched_helper.log": census_log(1280, 720, True)}),
                      {}, B8_ITEMS + ["census_720p", "census_720p_matched"]),
    "b8_double_alloc": ("B8", write("b8_double_alloc", files={"census_1080p_helper.log": census_log(1920, 1080)
                        + f"PTALLOC reservoirs {120 * 256 * 68 * 192}\n"}), {"census_1080p": "FAIL"}),  # S3
    "b8_twin_alloc_twice": ("B8", write("b8_twin_alloc_twice", files={"census_4k_helper.log": census_log(3840, 2160)
                            + f"PTALLOC twin_gi_reservoirs {3840 * 2160 * 64} allocated\n"}), {"census_4k": "FAIL"}),  # S3
    "b8_twin_alloc_release_alloc": ("B8", write("b8_twin_alloc_release_alloc", files={"census_4k_helper.log": census_log(3840, 2160)
                                    + f"PTALLOC twin_gi_reservoirs 0 released\nPTALLOC twin_gi_reservoirs {3840 * 2160 * 64} allocated\n"}), {}),
    "b8_no_kernels_line": ("B8", write("b8_no_kernels_line", files={"census_1440p_matched_helper.log": census_log(2560, 1440, True).split("\n", 1)[1]}),
                           {"census_1440p_matched": "INVALID"}),  # S1
    # ---- the fix check's follow-ups (opus_u3d_judge_fix_check_1216.md section 4) ----
    "b1_mid_leave": ("B1", write("b1_mid_leave", files={"mod_a_helper.log": kernels() + LEAVE.format(20)}), {"mod_a": "INVALID"}),  # F1
    "b1_no_run_frames": ("B1", write("b1_no_run_frames", bars={k: x for k, x in BARS.items() if k != "run_frames"}), ALL("B1")),  # F1
    "b6_lookkey_mid_leave": ("B6", write("b6_lookkey_mid_leave", files={"key_half_helper.log": kernels(False) + LEAVE.format(20)}),
                             {"smoke": "INVALID"}),  # F1 (B6's side runs)
    "b8_mid_leave": ("B8", write("b8_mid_leave", files={"census_1080p_helper.log": census_log(1920, 1080) + LEAVE.format(20)}),
                     {"census_1080p": "INVALID"}),  # F1
    "b6_unexplained_reentry": ("B6", write("b6_unexplained_reentry", files={"smoke_helper.log": SMOKE + LEAVE.format(125) + kernels(frame=130)}),
                               {"smoke": "INVALID"}),  # F2: 130 is no event's frame
    "b6_off_line": ("B6", write("b6_off_line", files={"smoke_helper.log": SMOKE + "[TW ray tracing] RR profile off: pt_reservoirs\n"}),
                    {"smoke": "FAIL"}),  # F2: a piece lost at an event
    "b1_no_job_pin": ("B1", write("b1_no_job_pin", log=GOOD_LOG.replace("06:00:00 pin job units_job.ps1 C0FFEE01\n", "")), ALL("B1")),  # F7
}
# mutant: (judge edits, the cases that must kill it); one a follow-up fix (F11: "a mutant per fix that the new cases kill")
MUTANTS = {
    "F1_side_frames_ignored": ([("u3d_common.py", "return counts.get(run) if isinstance(counts, dict) else counts", "return 1")],
                               ("b1_mid_leave", "b6_lookkey_mid_leave", "b8_mid_leave")),
    "F2_reentry_free": ([("u3d_judge_units.py", "[1:] if f not in frames]", "[1:] if False]")], ("b6_unexplained_reentry",)),
    "F2_off_line_free": ([("u3d_judge_units.py", "for m in uc.OFF_LINE.findall(smoke)]", "for m in []]")], ("b6_off_line",)),
    "F7_job_pin_optional": ([("u3d_common.py", "problems += [] if jobs else [", "problems += [] if True else [")], ("b1_no_job_pin",)),
}

# u3d_common's shared rules, run directly (each a snippet with its expected output word and exit code).
SNIPPETS = {
    "common_zero_rows": ("import u3d_common as uc; uc.Verdicts('t').finish()", "INVALID  judge: no verdict line", 2),  # M3
    "common_crash_first": ("import u3d_common as uc; v = uc.Verdicts('t'); v.add('PASS', 'x', 'y'); 1 / 0", "INVALID  judge: crash ZeroDivisionError", 2),  # N3
    "common_crash_after_fail": ("import u3d_common as uc; v = uc.Verdicts('t'); v.add('FAIL', 'x', 'y'); [][1]", "INVALID  judge: crash IndexError", 1),
    "common_crash_before": ("import u3d_common as uc; raise KeyError('bars')", "INVALID  judge: crash KeyError", 2),
    "common_finite": ("import u3d_common as uc, math; assert uc.finite(1, 2.5) and not uc.finite(math.nan) and not uc.finite(None)"
                      " and not uc.finite(True) and not uc.finite(math.inf) and uc.not_finite({'a': 1, 'b': None}) == ['b']; print('finite ok')",
                      "finite ok", 0),  # M5
    "common_hab_line": ("import u3d_common as uc; log = open(r'%s').read(); k = uc.kernel_lines(log); p, e, l = uc.run_problems(log, 'hab', frames=212);"
                        " assert len(k) == 1 and not k[0]['module'] and k[0]['names'] == ['rt_path_one_unified', 'rt_reuse_boil_unified',"
                        " 'rt_reuse_unified'] and p == [] and e == 186 and l == 398, (k, p, e, l);"
                        " assert uc.run_problems(log, 'hab', frames=213)[0], 'leaves inside 213 frames';"
                        " assert uc.run_problems(log, 'hab', module=('rr', None, None), frames=212)[0], 'twin read as module'; print('hab ok')",
                        "hab ok", 0),  # M2 / A1 on a real log block (398 - 186 = 212 mode frames)
    "common_frames_required": ("import u3d_common as uc; log = open(r'%s').read();"
                               " assert all('mode-frame count' in ' '.join(uc.run_problems(log, 'hab', frames=n)[0]) for n in (None, 0, True, 2.5));"
                               " print('frames ok')", "frames ok", 0),  # F1: the count is part of the rule
    "common_cell_marks": ("import u3d_common as uc; assert uc.entry_problems({'a': (5, 400), 'b': (5, 400), 'c': (None, None)}, 'x') == [];"
                          " p = uc.entry_problems({'a': (5, 400), 'b': (5, 410)}, 'x'); assert len(p) == 1 and 'leaves' in p[0], p;"
                          " p = uc.entry_problems({'a': (5, 400), 'b': (5, None)}, 'x'); assert len(p) == 1, p;"
                          " p = uc.entry_problems({'a': (5, 400), 'b': (6, 401)}, 'x'); assert len(p) == 2, p; print('marks ok')",
                          "marks ok", 0),  # F1: one entry frame and one first leaves frame a cell
}

failed = 0
open(os.path.join(TEMP, "hab_helper.log"), "w", newline="\n").write(HAB_LOG)
for case, (code_text, want_text, want_code) in SNIPPETS.items():
    result = subprocess.run([sys.executable, "-I", "-B", "-c", f"import sys; sys.path.insert(0, r'{HERE}'); "
                             + (code_text % os.path.join(TEMP, "hab_helper.log") if "%s" in code_text else code_text)],
                            capture_output=True, text=True)
    ok = want_text in result.stdout and result.returncode == want_code
    failed += not ok
    print(f"{'ok' if ok else 'WRONG':5} {case}: exit {result.returncode} (want {want_code})"
          + ("" if ok else f"; stdout {result.stdout[-400:]}; stderr {result.stderr[-400:]}"))


def check(case, folder, judge):
    """(as expected, detail) of one case's job folder judged by the judge files in `judge`."""
    bar, _, expected, *items = CASES[case]
    result = subprocess.run([sys.executable, "-I", "-B", os.path.join(judge, "u3d_judge_units.py"), bar, os.path.join(folder, "pins.json"),
                             os.path.join(folder, "bars.json"), folder], capture_output=True, text=True)
    got = {}
    for line in result.stdout.splitlines():
        head, _, _ = line.partition(":")
        parts = head.split(maxsplit=2)
        if len(parts) == 3 and parts[0] in ("PASS", "FAIL", "INVALID", "UNJUDGED") and parts[1] == bar:
            got[parts[2]] = parts[0]
    want = {i: expected.get(i, "PASS") for i in (items[0] if items else ITEMS[bar])}
    code = max((EXIT[w] for w in want.values() if w in EXIT), key=lambda c: {1: 3, 2: 2, 3: 1}[c], default=0) if want else 2
    ok = got == want and result.returncode == code
    return ok, f"exit {result.returncode} (want {code})" + ("" if ok else f"; got {got}; want {want}; stdout {result.stdout[-600:]}; stderr {result.stderr[-300:]}")


for case, (bar, folder, *_) in CASES.items():
    ok, detail = check(case, folder, HERE)
    failed += not ok
    print(f"{'ok' if ok else 'WRONG':5} {case}: {detail}")
survived = 0
for mutant, (edits, cases) in MUTANTS.items():
    killed = []
    for case in cases:
        folder = sc.mutant_folder(CASES[case][1], mutant)
        killed += [] if check(case, folder, sc.judge_copy(HERE, folder, edits))[0] else [case]
    survived += not killed
    print(f"{'ok' if killed else 'WRONG':5} mutant {mutant}: " + (f"killed by {killed}" if killed else f"SURVIVED {list(cases)}"))
total = len(CASES) + len(SNIPPETS)
print(f"{total - failed} of {total} cases as expected; {len(MUTANTS) - survived} of {len(MUTANTS)} mutants killed")
sys.exit(1 if failed or survived else 0)
