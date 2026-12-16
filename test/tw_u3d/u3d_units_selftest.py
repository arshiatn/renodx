"""Self-test of u3d_judge_units.py (B1, B5, B6, B8): a planted good job a bar and one planted edit a case, the judge run
as a subprocess, its verdict lines and exit code compared (test/tw_r1867/kat_r1867_cache_selftest.py's form).

Usage: python -I u3d_units_selftest.py <empty temp folder>
Exit 0 when every case gives its expected verdicts and exit code. B5's table is typed here from b_u3d_1215.md 5.3, not
imported from the judge, so a wrong literal in either reads WRONG.
"""
import json
import os
import struct
import subprocess
import sys

TEMP = sys.argv[1]
JUDGE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "u3d_judge_units.py")
SDK = {"restirpt_cpp": "D:/Dev/renodx/build/downloads/rtxdi/extracted/RTXDI-Library-b67f61cd/Source/ReSTIRPT.cpp",
       "user_interface_cpp": "C:/Users/arshi/.claude/projects/D--Dev-renodx/tools/nvsdk/RTXDI/Samples/FullSample/Source/UserInterface.cpp"}
BUILDS = {"u3d": "AAAA0001", "ctl_nonrr": "AAAA0002", "ctl_keep_history": "AAAA0003"}
PINS = {"builds": BUILDS, "harness": "1D80247B", "dlssd": "B49435AE"}
GOOD_LOG = "".join(f"06:00:00 pin {b} helper {h} harness 1D80247B dlssd B49435AE\n" for b, h in BUILDS.items())
ARMS, ROWS = ["fc", "s", "0", "u", "t", "i"], ["medium", "matched", "near", "lean", "raytraced", "basic"]
EVENTS = ["entry", "camera_cut", "rr_away_back", "removal", "recording_load", "row_switch"]
CENSUS = {"1080p": [1920, 1080], "1440p": [2560, 1440], "4k": [3840, 2160]}
BARS = {"sdk": SDK, "unit_offset": 0, "neighbor_offset_count": 8192, "arms": ARMS, "rows": ROWS,
        "key_runs": ["key_half"], "module_runs": ["mod_a", "mod_b"], "events": EVENTS, "smoke_run": "smoke",
        "control_run": "keep", "lookkey_run": "key_half", "moving_run": "moving", "census": CENSUS,
        "prev_gbuffer_bytes_per_texel": 0}
F32 = lambda x: repr(struct.unpack("<f", struct.pack("<f", x))[0])  # noqa: E731 (the uploaded float32 bytes as a decimal)


def jenkins(a):  # burtleburtle.net's 32-bit integer hash, as RTXDI's RtxdiUtils.cpp
    a = ((a + 0x7ed55d16) + (a << 12)) & 0xFFFFFFFF
    a = ((a ^ 0xc761c23c) ^ (a >> 19)) & 0xFFFFFFFF
    a = ((a + 0x165667b1) + (a << 5)) & 0xFFFFFFFF
    a = ((a + 0xd3a2646c) ^ (a << 9)) & 0xFFFFFFFF
    a = ((a + 0xfd7046c5) + (a << 3)) & 0xFFFFFFFF
    return ((a ^ 0xb55a4f09) ^ (a >> 16)) & 0xFFFFFFFF


def params(arm, row, frame, edit=None):
    """The bytes a correct build uploads (5.3's table, 3.2's arms, section 0's rows); render 1920 x 1080, rays 1, bounces 3."""
    p = {"render.width": 1920, "render.height": 1080, "player.rays": 1, "player.bounces": 3,
         "reservoirBuffer.reservoirBlockRowPitch": 120 * 256, "reservoirBuffer.reservoirArrayPitch": 120 * 256 * 68,
         "initialSampling.numInitialSamples": 1, "initialSampling.maxBounceDepth": 3, "initialSampling.maxRcVertexLength": 4,
         "hybridShift.maxBounceDepth": 3, "hybridShift.maxRcVertexLength": 4,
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


def kernels(run, module=True, row="medium", arm="fc", twin="rt_path_reuse_twin"):
    return (f"[K6] kernels: rt_pt_initial rt_pt_temporal +pt_module set=rr row={row} arm={arm}\n" if module else
            f"[K6] kernels: rt_path rt_reuse +gi_twin={twin}\n")


def write(case, log=GOOD_LOG, bars=None, files=None, drop=(), edit=None):
    """files: name -> text that replaces or adds a planted file; drop: names left out; edit: B5's per-dump field edits."""
    folder = os.path.join(TEMP, case)
    os.makedirs(folder)
    planted = {"job.log": log, "pins.json": json.dumps(PINS), "bars.json": json.dumps(bars or BARS),
               "key_half_helper.log": "[TW ray tracing] LightBounceResolutionUnderRR=1: Half / Quarter kept\n" + kernels("", False),
               "mod_a_helper.log": kernels(""), "mod_b_helper.log": kernels("", row="lean", arm="0"),
               "smoke_helper.log": kernels("") + "".join(f"PTSMOKE event={e} frame=1 maxM0=1 maxM2=1\n" for e in EVENTS)
               + kernels("", row="lean") + "[TW ray tracing] pt_module memory 1.675 GB\nPTSMOKE nonfinite=0\n",
               "keep_helper.log": kernels("") + "PTSMOKE event=camera_cut frame=1 maxM0=21 maxM2=1\n",
               "moving_helper.log": kernels("") + "PTSMOKE nonfinite=0\n"}
    for arm, row in [(a, "medium") for a in ARMS] + [("fc", r) for r in ROWS[1:]] + [("ctl", "medium")]:
        for frame in (1, 3):
            planted[f"params_{arm}_{row}_f{frame}.txt"] = params(arm, row, frame, edit)
    for label, (w, h) in CENSUS.items():
        pitch = -(-w // 16) * 256 * -(-h // 16)
        base = (f"PTALLOC render {w}x{h}\nPTALLOC reservoirs {pitch * 192} heap={pitch * 192 + 65536}\nPTALLOC dup_map {w * h * 2}\n"
                f"PTALLOC smoothed_0 {w * h * 2}\nPTALLOC smoothed_1 {w * h * 2}\nPTALLOC sample_ids {w * h * 4}\n"
                f"PTALLOC pt_neighbor_offsets 16384\nPTALLOC twin_gi_reservoirs {w * h * 64} allocated\n")
        planted[f"census_{label}_helper.log"] = base
        planted[f"census_{label}_matched_helper.log"] = base + f"PTALLOC selection {pitch * 16}\n"
    planted |= files or {}
    for name, body in planted.items():
        if name not in drop:
            open(os.path.join(folder, name), "w").write(body)
    return folder


B5_ITEMS = [f"{a} medium" for a in ARMS] + [f"fc {r}" for r in ROWS[1:]] + ["control CONTROL_PT_PARAMS_NONRR"]
B8_ITEMS = [f"census_{c}{m}" for c in CENSUS for m in ("", "_matched")]
ITEMS = {"B1": ["key_half", "mod_a", "mod_b"], "B5": B5_ITEMS, "B6": ["smoke"], "B8": B8_ITEMS}
EXIT = {"FAIL": 1, "INVALID": 2, "UNJUDGED": 3}
# case: (bar, folder, {item: verdict} for the items that do not PASS)
CASES = {
    "b1_good": ("B1", write("b1_good"), {}),
    "b1_key_runs_module": ("B1", write("b1_key_runs_module", files={"key_half_helper.log": "LightBounceResolutionUnderRR=1\n" + kernels("")}),
                           {"key_half": "FAIL"}),
    "b1_twin_unnamed": ("B1", write("b1_twin_unnamed", files={"key_half_helper.log": "LightBounceResolutionUnderRR=1\n[K6] kernels: rt_path\n"}),
                        {"key_half": "FAIL"}),
    "b1_module_row_with_key": ("B1", write("b1_module_row_with_key", files={"mod_a_helper.log": "LightBounceResolutionUnderRR=1\n" + kernels("")}),
                               {"mod_a": "FAIL"}),
    "b1_module_row_runs_twin": ("B1", write("b1_module_row_runs_twin", files={"mod_b_helper.log": kernels("", False)}), {"mod_b": "FAIL"}),
    "b1_key_not_set": ("B1", write("b1_key_not_set", files={"key_half_helper.log": kernels("", False)}), {"key_half": "INVALID"}),
    "b1_missing_run": ("B1", write("b1_missing_run", drop=("mod_a_helper.log",)), {"mod_a": "INVALID"}),
    "b1_wrong_pin": ("B1", write("b1_wrong_pin", log=GOOD_LOG.replace("AAAA0001", "BBBB0001")), {i: "INVALID" for i in ITEMS["B1"]}),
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
    "b5_hybrid_not_mirrored": ("B5", write("b5_hybrid_not_mirrored", edit={("fc", "medium", f): {"hybridShift.maxBounceDepth": 3,
                               "hybridShift.maxRcVertexLength": 5} for f in (1, 3)}), {"fc medium": "FAIL"}),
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
    "b5_wrong_sdk": ("B5", write("b5_wrong_sdk", bars=BARS | {"sdk": SDK | {"restirpt_cpp": JUDGE}}), {i: "INVALID" for i in B5_ITEMS}),
    "b5_missing_dump": ("B5", write("b5_missing_dump", drop=("params_fc_matched_f3.txt",)), {"fc matched": "INVALID"}),
    "b5_wrong_pin": ("B5", write("b5_wrong_pin", log=GOOD_LOG.replace("AAAA0002", "BBBB0002")), {i: "INVALID" for i in B5_ITEMS}),
    "b6_good": ("B6", write("b6_good"), {}),
    "b6_history_kept": ("B6", write("b6_history_kept", files={"smoke_helper.log": open(os.path.join(TEMP, "b6_good", "smoke_helper.log")).read().replace("event=removal frame=1 maxM0=1", "event=removal frame=1 maxM0=20")}),
                        {"smoke": "FAIL"}),
    "b6_control_silent": ("B6", write("b6_control_silent", files={"keep_helper.log": kernels("") + "PTSMOKE event=camera_cut frame=1 maxM0=1 maxM2=1\n"}),
                          {"smoke": "UNJUDGED"}),
    "b6_event_missing": ("B6", write("b6_event_missing", files={"smoke_helper.log": open(os.path.join(TEMP, "b6_good", "smoke_helper.log")).read()
                         .replace("PTSMOKE event=recording_load frame=1 maxM0=1 maxM2=1\n", "")}), {"smoke": "INVALID"}),
    "b6_nan": ("B6", write("b6_nan", files={"smoke_helper.log": open(os.path.join(TEMP, "b6_good", "smoke_helper.log")).read()
               .replace("nonfinite=0", "nonfinite=3")}), {"smoke": "FAIL"}),
    "b6_memory_twice": ("B6", write("b6_memory_twice", files={"smoke_helper.log": open(os.path.join(TEMP, "b6_good", "smoke_helper.log")).read()
                        + "[TW ray tracing] pt_module memory 1.675 GB\n"}), {"smoke": "FAIL"}),
    "b6_no_row_switch": ("B6", write("b6_no_row_switch", files={"smoke_helper.log": open(os.path.join(TEMP, "b6_good", "smoke_helper.log")).read()
                         .replace("row=lean", "row=medium")}), {"smoke": "INVALID"}),
    "b6_lookkey_module": ("B6", write("b6_lookkey_module", files={"key_half_helper.log": kernels("")}), {"smoke": "FAIL"}),
    "b8_good": ("B8", write("b8_good"), {}),
    "b8_pitch_unpadded": ("B8", write("b8_pitch_unpadded", files={"census_1080p_helper.log": open(os.path.join(TEMP, "b8_good", "census_1080p_helper.log"))
                          .read().replace(f"reservoirs {120 * 256 * 68 * 192}", f"reservoirs {1920 * 1080 * 192}")}), {"census_1080p": "FAIL"}),
    "b8_selection_missing": ("B8", write("b8_selection_missing", files={"census_4k_matched_helper.log": open(os.path.join(TEMP, "b8_good", "census_4k_helper.log")).read()}),
                             {"census_4k_matched": "FAIL"}),
    "b8_selection_unmatched": ("B8", write("b8_selection_unmatched", files={"census_1440p_helper.log": open(os.path.join(TEMP, "b8_good", "census_1440p_matched_helper.log")).read()}),
                               {"census_1440p": "FAIL"}),
    "b8_twin_released": ("B8", write("b8_twin_released", files={"census_4k_helper.log": open(os.path.join(TEMP, "b8_good", "census_4k_helper.log")).read()
                         .replace(f"twin_gi_reservoirs {3840 * 2160 * 64} allocated", "twin_gi_reservoirs 0 released")}), {}),
    "b8_twin_wrong": ("B8", write("b8_twin_wrong", files={"census_4k_helper.log": open(os.path.join(TEMP, "b8_good", "census_4k_helper.log")).read()
                      .replace(f"twin_gi_reservoirs {3840 * 2160 * 64}", f"twin_gi_reservoirs {3840 * 2160 * 32}")}), {"census_4k": "FAIL"}),
    "b8_no_twin_state": ("B8", write("b8_no_twin_state", files={"census_1080p_helper.log": open(os.path.join(TEMP, "b8_good", "census_1080p_helper.log")).read()
                         .replace(" allocated", "")}), {"census_1080p": "INVALID"}),
    "b8_wrong_render": ("B8", write("b8_wrong_render", files={"census_1440p_helper.log": open(os.path.join(TEMP, "b8_good", "census_1440p_helper.log")).read()
                        .replace("render 2560x1440", "render 2560x1442")}), {"census_1440p": "INVALID"}),
    "b8_prev_gbuffer_new": ("B8", write("b8_prev_gbuffer_new", bars=BARS | {"prev_gbuffer_bytes_per_texel": 8}),
                            {i: "FAIL" for i in B8_ITEMS}),
}

failed = 0
for case, (bar, folder, expected) in CASES.items():
    result = subprocess.run([sys.executable, "-I", JUDGE, bar, os.path.join(folder, "pins.json"), os.path.join(folder, "bars.json"), folder],
                            capture_output=True, text=True)
    got = {}
    for line in result.stdout.splitlines():
        head, _, _ = line.partition(":")
        parts = head.split(maxsplit=2)
        if len(parts) == 3 and parts[0] in ("PASS", "FAIL", "INVALID", "UNJUDGED") and parts[1] == bar:
            got[parts[2]] = parts[0]
    want = {i: expected.get(i, "PASS") for i in ITEMS[bar]}
    code = max((EXIT[w] for w in want.values() if w in EXIT), key=lambda c: {1: 3, 2: 2, 3: 1}[c], default=0)
    ok = got == want and result.returncode == code
    failed += not ok
    print(f"{'ok' if ok else 'WRONG':5} {case}: exit {result.returncode} (want {code})"
          + ("" if ok else f"; got {got}; want {want}; stderr {result.stderr[-300:]}"))
print(f"{len(CASES) - failed} of {len(CASES)} cases as expected")
sys.exit(1 if failed else 0)
