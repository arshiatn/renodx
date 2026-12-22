# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
#
# Bar A-0: rt_di_presets.hpp field by field against NVIDIA's own text. A set is built the way NVIDIA's program builds it: the
# library's defaults, then the assignments of the preset's case in their order, then FullSample's rounding (or, for RTXPT's
# IntroSample, its settings struct on top). Must fail: one field of Unbiased taken from Medium, for every field they differ in.
# python -I presets_check.py <FullSample folder> <RTXDI-Library folder> <RTXPT folder>
import re
import sys
from pathlib import Path

HEADER = Path(__file__).resolve().parents[2] / "src/games/twattila/dlaa_helper/rt_di_presets.hpp"
LIBRARY_ENUMS = {"Uniform": 0, "Power_RIS": 1, "ReGIR_RIS": 2, "Off": 0, "Basic": 1, "Pairwise": 2, "Raytraced": 3,
                 "LowDiscrepancy": 0, "StratifiedLowDiscrepancy": 1, "ReSTIRDI_LocalLightSamplingMode_UNIFORM": 0}
OURS = {"torch_tries": "initial.numLocalLightSamples", "torch_pick": "initial.localLightSamplingMode",
        "light_triangle_tries": "triangles", "sun_tries": "initial.numInfiniteLightSamples", "sky_tries": "initial.numEnvironmentSamples",
        "surface_ray_tries": "initial.numBrdfSamples", "surface_ray_cutoff": "initial.brdfCutoff",
        "surface_ray_min_distance": "initial.brdfRayMinT", "first_pick_ray": "initial.enableInitialVisibility",
        "history_frames": "temporal.maxHistoryLength", "history_test": "temporal.biasCorrectionMode",
        "history_depth_threshold": "temporal.depthThreshold", "history_normal_threshold": "temporal.normalThreshold",
        "skip_fresh_history_ray": "temporal.enableVisibilityShortcut", "permutation": "temporal.enablePermutationSampling",
        "history_fallback": "temporal.enableFallbackSampling", "neighbours": "spatial.numSamples",
        "boost_neighbours": "spatial.numDisocclusionBoostSamples", "boost_below_history": "spatial.targetHistoryLength",
        "neighbour_radius": "spatial.samplingRadius", "neighbour_test": "spatial.biasCorrectionMode",
        "neighbour_depth_threshold": "spatial.depthThreshold", "neighbour_normal_threshold": "spatial.normalThreshold",
        "neighbour_material_test": "spatial.enableMaterialSimilarityTest", "leave_out_naive_samples": "spatial.discountNaiveSamples",
        "neighbour_table": "spatial.neighborOffsetSamplingMode", "flicker_filter": "filter", "reuse_final_ray": "shading.reuseFinalVisibility",
        "final_ray_max_age": "shading.finalVisibilityMaxAge", "final_ray_max_distance": "shading.finalVisibilityMaxDistance",
        "drop_blocked_light": "drop"}


def number(text, known=None):
    text = re.sub(r"static_cast<[\w:]+>\((.*)\)", r"\1", text.strip())
    if known is not None and text in known:
        return known[text]
    if text in ("true", "false"):
        return float(text == "true")
    name = text.split("::")[-1]
    return float(LIBRARY_ENUMS[name]) if name in LIBRARY_ENUMS else float(text.rstrip("f"))


def assignments(text, pattern):
    return [(m.group(1), m.group(2)) for m in re.finditer(pattern + r"\.?(\w+(?:\.\w+)?)\s*=\s*([^;]+);", text)]


def library_defaults(library):
    text = (library / "Source/ReSTIRDI.cpp").read_text()
    values = {}
    for part, name in (("initial", "InitialSampling"), ("temporal", "TemporalResampling"), ("boiling", "BoilingFilter"),
                       ("spatial", "SpatialResampling"), ("shading", "Shading")):
        body = re.search(r"GetDefaultReSTIRDI" + name + r"Params\(\)\s*\{(.*?)\n\}", text, re.S).group(1)
        values.update({f"{part}.{field}": number(value) for field, value in assignments(body, "params")})
    return values


def finish(values):
    values["filter"] = values["boiling.boilingFilterStrength"] if values["boiling.enableBoilingFilter"] else 0.0
    return {ours: values[theirs] for ours, theirs in OURS.items()}


def full_sample(sample, library, preset):
    text = (sample / "Source/UserInterface.cpp").read_text()
    values = library_defaults(library)
    body = re.search(r"case QualityPreset::" + preset + r":(.*?)\n\s*break;", text, re.S).group(1)
    parts = {"initialSamplingParams": "initial", "temporalResamplingParams": "temporal", "boilingFilter": "boiling",
             "spatialResamplingParams": "spatial", "shadingParams": "shading", "neeLocalLightSampling": "nee"}
    known = {}
    for name, value in assignments(body, r"(?<![\w.])restirDI"):
        if name == "resamplingMode":
            continue
        part, field = name.split(".")
        values[f"{parts[part]}.{field}"] = known[f"restirDI.{name}"] = number(value, known)
    rounding = re.search(r"sampleCount = \(dm::clamp\(sampleCount, 2u, maxSamples\) \+ 1u\) & ~1u;", text)
    assert rounding and re.search(r"NormalizeDISpatialSampleCounts\(\);", text)
    for field in ("spatial.numSamples", "spatial.numDisocclusionBoostSamples"):
        values[field] = float((int(min(max(values[field], 2), 32)) + 1) & ~1)
    values["triangles"] = 0.0  # one list of local lights, triangles among them
    assert "Discard Invisible Samples\", (bool*)&m_ui.restirDI.temporalResamplingParams.enableVisibilityShortcut" in text
    values["drop"] = values["temporal.enableVisibilityShortcut"]
    return finish(values)


def intro_sample(rtxpt, library):
    folder = rtxpt / "Rtxpt/IntroSample"
    text = (folder / "IntroSample.cpp").read_text()
    shaders = rtxpt / "Rtxpt/Shaders/IntroSample"
    assert re.search(r"kIntroDefaultStep = 8;", (folder / "IntroSampleUI.h").read_text())
    values = library_defaults(library)
    once = text[text.index("void IntroPathTracer::EnsureIntroReSTIRDIResources()"):text.index("void IntroPathTracer::FillIntroReSTIRDIConstants")]
    for part, name in (("initial", "initialParams"), ("temporal", "temporalParams"), ("spatial", "spatialParams"), ("shading", "shadingParams")):
        values.update({f"{part}.{field}": number(value) for field, value in assignments(once, r"\b" + name)})
    fields = (folder / "IntroSampleUI.h").read_text()
    ui = {m.group(1): number(m.group(2)) for m in re.finditer(r"\b(IntroReSTIR\w+)\s*=\s*([^;]+);", fields)}
    frame = text[text.index("void IntroPathTracer::FillIntroReSTIRDIConstants"):]
    for part, name in (("temporal", "temporal"), ("spatial", "spatial"), ("boiling", "boiling")):
        for field, value in assignments(frame, r"\b" + name):
            setting = re.search(r"m_introUIData\.(IntroReSTIR\w+)", value)
            if setting is None:
                continue
            choice = re.search(r"\?\s*([\w:]+)\s*:\s*([\w:]+)", value)
            picked = (choice.group(1) if ui[setting.group(1)] else choice.group(2)).rstrip("u") if choice else None
            values[f"{part}.{field}"] = number(picked) if picked else ui[setting.group(1)]
    values["initial.numLocalLightSamples"] = ui["IntroReSTIRNumAnalyticLocalSamples"]
    values["triangles"] = ui["IntroReSTIRNumTriangleLocalSamples"]
    values["initial.numInfiniteLightSamples"] = ui["IntroReSTIRNumInfiniteSamples"]
    values["initial.numEnvironmentSamples"] = ui["IntroReSTIRNumEnvironmentSamples"] if ui["IntroReSTIRSampleEnvironmentMap"] else 0.0
    # Its own shaders in place of the library's switches.
    first = (shaders / "IntroReSTIRDI_Initial.hlsl").read_text()
    final = (shaders / "IntroReSTIRDI_Final.hlsl").read_text()
    drop = "RTXDI_StoreVisibilityInDIReservoir(reservoir, float3(0, 0, 0), true);"
    values["initial.enableInitialVisibility"] = float("TraceVisibilityRay(" in first and drop in first)
    values["shading.reuseFinalVisibility"] = float("RTXDI_GetDIReservoirVisibility" in final)
    values["drop"] = float("TraceVisibilityRay(" in final and drop in final)
    # The two-argument call fills the table without quadrants (RtxdiUtils.cpp:155-160).
    assert "rtxdi::FillNeighborOffsetBuffer(offsets.data(), kIntroReSTIRNeighborOffsetCount);" in text
    values["spatial.neighborOffsetSamplingMode"] = 0.0
    return finish(values)


def ours():
    text = HEADER.read_text()
    enums = {f"{kind}::{name}": float(value) for kind, body in re.findall(r"enum class (\w+) : uint32_t \{(.*?)\};", text, re.S)
             for name, value in re.findall(r"(\w+) = (\d+)", body)}
    fields = [line.split(";")[0].split()[-1] for line in re.search(r"struct DiPreset \{(.*?)\n\};", text, re.S).group(1).splitlines()
              if re.match(r"\s*[\w:]+ \w+;", line)]
    assert fields == list(OURS), "a field of DiPreset without its source"
    sets = {}
    for name, body in re.findall(r"constexpr DiPreset (\w+) = \{(.*?)\n\};", text, re.S):
        sets[name] = {field: number(value.rstrip(","), enums) for field, value in re.findall(r"\.(\w+) = ([\w:.]+),", body)}
        assert list(sets[name]) == fields, f"{name}: a field left out"
    return sets


def differences(mine, theirs):
    return [f"{field}: ours {mine[field]:g}, NVIDIA's {theirs[field]:g}" for field in OURS if mine[field] != theirs[field]]


sample, library, rtxpt = (Path(argument) for argument in sys.argv[1:4])
nvidia = {"FULLSAMPLE_UNBIASED": full_sample(sample, library, "Unbiased"), "FULLSAMPLE_MEDIUM": full_sample(sample, library, "Medium"),
          "FULLSAMPLE_ULTRA": full_sample(sample, library, "Ultra"), "INTRO_STEP_8": intro_sample(rtxpt, library)}
mine = ours()
failures = [] if mine.keys() == nvidia.keys() else ["the sets differ"]
for name, theirs in nvidia.items():
    found = differences(mine[name], theirs)
    print(f"{'FAIL' if found else 'ok'} A-0 {name}: {len(OURS)} fields {'; '.join(found)}")
    failures += found
unbiased, medium = mine["FULLSAMPLE_UNBIASED"], mine["FULLSAMPLE_MEDIUM"]
planted = [field for field in OURS if unbiased[field] != medium[field]]
caught = [field for field in planted if differences({**unbiased, field: medium[field]}, nvidia["FULLSAMPLE_UNBIASED"])]
print(f"{'ok' if planted and caught == planted else 'FAIL'} planted: one field of Unbiased from Medium, caught {len(caught)} of {len(planted)} ({', '.join(planted)})")
sys.exit(1 if failures or not planted or caught != planted else 0)
