# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
#
# Bar A-0: rt_di_presets.hpp field by field against NVIDIA's own text. A set is built the way NVIDIA's program builds it: the
# library's defaults, then the assignments of the preset's case in their order, then FullSample's rounding (or, for RTXPT's
# IntroSample, its settings struct on top). RTXPT is read with the library it is built with, not with FullSample's newer one.
# A field of the library's parameters that DiPreset does not hold and that is not listed below as no value of a set fails too.
# Fast alone draws half of the pixels a frame, which DiPreset has no field for: left out, as FULLSAMPLE_FAST says; a second preset
# that did would fail here. TORCHES_ONLY: Unbiased but for its five fields, each from where it says. The history forms: FullSample's and RTX Remix's text.
# rt_di_settings.hpp's bits: the shaders' own (rt_di_surface.hlsli).
# Must fail: one field of Unbiased taken from Medium, and one of Medium from Fast, for every field they differ in; each field of DiPreset in turn unknown;
# each field of a form from the form beside it.
# python -I presets_check.py <FullSample folder> <RTXDI-Library folder> <RTXPT folder> <RTXPT's RTXDI-Library folder, a git clone>
#   <dxvk-remix folder>
import re
import subprocess
import sys
from pathlib import Path

HELPER = Path(__file__).resolve().parents[2] / "src/games/twattila/dlaa_helper"
HEADER = HELPER / "rt_di_presets.hpp"
PARTS = {"initial": "RTXDI_DIInitialSamplingParameters", "temporal": "RTXDI_DITemporalResamplingParameters",
         "boiling": "RTXDI_BoilingFilterParameters", "spatial": "RTXDI_DISpatialResamplingParameters", "shading": "RTXDI_ShadingParameters"}
NO_VALUE_OF_A_SET = {"temporal.uniformRandomNumber", "shading.enableDenoiserInputPacking"}
# What a library without the field does: no fallback, the one table it has.
OLDER_LIBRARY = {"temporal.enableFallbackSampling": 0.0, "spatial.neighborOffsetSamplingMode": 0.0}
LIBRARY_ENUMS = {"Uniform": 0, "Power_RIS": 1, "ReGIR_RIS": 2, "Off": 0, "Basic": 1, "Pairwise": 2, "Raytraced": 3,
                 "LowDiscrepancy": 0, "StratifiedLowDiscrepancy": 1, "ReSTIRDI_LocalLightSamplingMode_UNIFORM": 0}
BOOST_BELOW_FORM = -1.0  # DiPreset's mark, no count
OURS = {"torch_tries": "initial.numLocalLightSamples", "torch_pick": "initial.localLightSamplingMode",
        "light_triangle_tries": "triangles", "sun_tries": "initial.numInfiniteLightSamples", "sky_tries": "initial.numEnvironmentSamples",
        "surface_ray_tries": "initial.numBrdfSamples", "surface_ray_cutoff": "initial.brdfCutoff",
        "surface_ray_min_distance": "initial.brdfRayMinT", "sky_by_importance": "initial.environmentMapImportanceSampling",
        "first_pick_ray": "initial.enableInitialVisibility",
        "history_frames": "temporal.maxHistoryLength", "history_test": "temporal.biasCorrectionMode",
        "history_depth_threshold": "temporal.depthThreshold", "history_normal_threshold": "temporal.normalThreshold",
        "skip_fresh_history_ray": "temporal.enableVisibilityShortcut", "permutation": "temporal.enablePermutationSampling",
        "permutation_roughness_threshold": "temporal.permutationSamplingThreshold",
        "history_fallback": "temporal.enableFallbackSampling", "neighbours": "spatial.numSamples",
        "boost_neighbours": "spatial.numDisocclusionBoostSamples", "boost_below_history": "spatial.targetHistoryLength",
        "neighbour_radius": "spatial.samplingRadius", "neighbour_test": "spatial.biasCorrectionMode",
        "neighbour_depth_threshold": "spatial.depthThreshold", "neighbour_normal_threshold": "spatial.normalThreshold",
        "neighbour_material_test": "spatial.enableMaterialSimilarityTest", "leave_out_naive_samples": "spatial.discountNaiveSamples",
        "neighbour_table": "spatial.neighborOffsetSamplingMode", "flicker_filter": "filter", "final_ray": "shading.enableFinalVisibility", "reuse_final_ray": "shading.reuseFinalVisibility",
        "final_ray_max_age": "shading.finalVisibilityMaxAge", "final_ray_max_distance": "shading.finalVisibilityMaxDistance",
        "drop_blocked_light": "drop", "change_for_denoiser": "gradients"}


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


def library_fields(library):
    text = "".join((library / "Include/Rtxdi" / name).read_text() for name in ("RtxdiParameters.h", "DI/ReSTIRDIParameters.h"))
    fields = []
    for part, struct in PARTS.items():
        body = re.sub(r"//[^\n]*", "", re.search(r"struct " + struct + r"\s*\{(.*?)\n\};", text, re.S).group(1))
        fields += [f"{part}.{name}" for name in re.findall(r"(\w+)\s*;", body) if not re.fullmatch(r"pad\d+", name)]
    return fields


def unknown(fields, known):
    known = set(known) | NO_VALUE_OF_A_SET | {"boiling.enableBoilingFilter", "boiling.boilingFilterStrength"}  # "filter"
    return [field for field in fields if field not in known]


def library_defaults(library):
    text = (library / "Source/ReSTIRDI.cpp").read_text()
    fields = library_fields(library)
    # "params = {}": what is not assigned is 0.
    assert len(re.findall(r"RTXDI_(?:DI(?:InitialSampling|TemporalResampling|SpatialResampling)|BoilingFilter|Shading)Parameters params = \{\};", text)) == 5
    values = {**OLDER_LIBRARY, **{field: 0.0 for field in fields}}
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
    assert re.search(r"\benableCheckerboardSampling = (\w+);", body).group(1) == ("true" if preset == "Fast" else "false")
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
    values["gradients"] = number(re.search(r"\blightingSettings\.enableGradients = (\w+);", body).group(1))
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
    values["gradients"] = float(any("gradient" in file.read_text().lower() for file in shaders.glob("IntroReSTIRDI_*")))  # no such pass
    return finish(values)


def torches_only(unbiased, medium, rtxpt):
    # RTXPT gives the spatial pass the temporal pass's length as its target.
    assert "sparams.targetHistoryLength = g_RtxdiBridgeConst.restirDI.temporalResamplingParams.maxHistoryLength;" in (rtxpt / "Rtxpt/RTXDI/SpatialResampling.hlsl").read_text()
    return {**unbiased, "sun_tries": 0.0, "sky_tries": 0.0, "surface_ray_tries": 0.0, "boost_below_history": BOOST_BELOW_FORM, "flicker_filter": medium["flicker_filter"]}


def history_forms(unbiased, remix):
    options = (remix / "src/dxvk/rtx_render/rtx_rtxdi_rayquery.h").read_text()
    reuse = (remix / "src/dxvk/shaders/rtx/pass/rtxdi/rtxdi_temporal_reuse.comp.slang").read_text()
    depth, floor = re.search(r"tparams\.depthThreshold = ([\d.]+) / max\(viewDirectionDotGeometryNormal, ([\d.]+)\);", reuse).groups()
    assert float(floor) == 0.01  # rt_rtxdi_bridge.hlsli has it, the form only the threshold
    # Its last scene is kept while Ray Reconstruction is off or its bounce light is ReSTIR GI's.
    assert re.search(r"enablePreviousTLAS\(\) \{\s*return !isRayReconstructionEnabled\(\) \|\| useReSTIRGI\(\);", (remix / "src/dxvk/rtx_render/rtx_options.h").read_text())
    kept = {"frames": float(re.search(r"uint32_t, maxHistoryLength, (\d+),", options).group(1)),
            "normal_threshold": float(re.search(r"tparams\.normalThreshold = ([\d.]+);", reuse).group(1)), "depth_threshold": float(depth), "depth_over_cosine": 1.0,
            "scene": 1.0, "drop_turned": number(re.search(r"bool, enableDiscardEnlargedPixels, (\w+),", options).group(1))}
    return {"HISTORY_F20": {"frames": unbiased["history_frames"], "normal_threshold": unbiased["history_normal_threshold"],
                            "depth_threshold": unbiased["history_depth_threshold"], "depth_over_cosine": 0.0, "scene": 1.0, "drop_turned": 0.0},
            "HISTORY_F4": kept, "HISTORY_R": {**kept, "scene": 0.0}}


def our_forms():
    text = HEADER.read_text()
    scenes = {"HistoryScene::THIS_FRAME": 0.0, "HistoryScene::LAST_FRAME": 1.0}
    return {name: {field: number(value, scenes) for field, value in re.findall(r"\.(\w+) = ([\w:.]+),", body)}
            for name, body in re.findall(r"constexpr DiHistoryForm (\w+) = \{(.*?)\n\};", text, re.S)}


def ours():
    text = HEADER.read_text()
    enums = {f"{kind}::{name}": float(value) for kind, body in re.findall(r"enum class (\w+) : uint32_t \{(.*?)\};", text, re.S)
             for name, value in re.findall(r"(\w+) = (\d+)", body)}
    enums["BOOST_BELOW_FORM"] = BOOST_BELOW_FORM
    fields = [line.split(";")[0].split()[-1] for line in re.search(r"struct DiPreset \{(.*?)\n\};", text, re.S).group(1).splitlines()
              if re.match(r"\s*[\w:]+ \w+;", line)]
    assert fields == list(OURS), "a field of DiPreset without its source"
    sets = {}
    for name, body in re.findall(r"constexpr DiPreset (\w+) = \{(.*?)\n\};", text, re.S):
        sets[name] = {field: number(value.rstrip(","), enums) for field, value in re.findall(r"\.(\w+) = ([\w:.]+),", body)}
        assert list(sets[name]) == fields, f"{name}: a field left out"
    return sets


def differences(mine, theirs):
    return [f"{field}: ours {mine[field]:g}, NVIDIA's {theirs[field]:g}" for field in theirs if mine[field] != theirs[field]]


sample, library, rtxpt, rtxpt_library, remix = (Path(argument) for argument in sys.argv[1:6])
pinned = subprocess.run(["git", "-C", str(rtxpt), "ls-tree", "HEAD", "External/Rtxdi"], capture_output=True, text=True, check=True).stdout.split()[2]
found = subprocess.run(["git", "-C", str(rtxpt_library), "rev-parse", "HEAD"], capture_output=True, text=True, check=True).stdout.strip()
assert pinned == found, f"RTXPT is built with RTXDI-Library {pinned}, not {found}"
nvidia = {"FULLSAMPLE_UNBIASED": full_sample(sample, library, "Unbiased"), "FULLSAMPLE_FAST": full_sample(sample, library, "Fast"),
          "FULLSAMPLE_MEDIUM": full_sample(sample, library, "Medium"),
          "FULLSAMPLE_ULTRA": full_sample(sample, library, "Ultra"), "INTRO_STEP_8": intro_sample(rtxpt, rtxpt_library)}
nvidia["TORCHES_ONLY"] = torches_only(nvidia["FULLSAMPLE_UNBIASED"], nvidia["FULLSAMPLE_MEDIUM"], rtxpt)
mine = ours()
failures = [] if mine.keys() == nvidia.keys() else ["the sets differ"]
for name, theirs in nvidia.items():
    found = differences(mine[name], theirs)
    print(f"{'FAIL' if found else 'ok'} A-0 {name}: {len(OURS)} fields {'; '.join(found)}")
    failures += found
forms, their_forms = our_forms(), history_forms(nvidia["FULLSAMPLE_UNBIASED"], remix)
failures += [] if forms.keys() == their_forms.keys() else ["the forms differ"]
for name, theirs in their_forms.items():
    found = differences(forms[name], theirs) + [f"{field}: unknown" for field in forms[name].keys() - theirs.keys()]
    print(f"{'FAIL' if found else 'ok'} A-0 {name}: {len(theirs)} fields {'; '.join(found)}")
    failures += found
swaps = [(name, beside, field) for name, beside in (("HISTORY_F4", "HISTORY_F20"), ("HISTORY_F20", "HISTORY_F4"), ("HISTORY_R", "HISTORY_F4"), ("HISTORY_F4", "HISTORY_R"))
         for field in their_forms[name] if forms[name][field] != forms[beside][field]]
unseen = [swap for swap in swaps if len(differences({**forms[swap[0]], swap[2]: forms[swap[1]][swap[2]]}, their_forms[swap[0]])) != 1]
print(f"{'FAIL' if unseen or not swaps else 'ok'} planted: one field of a form from the form beside it, caught {len(swaps) - len(unseen)} of {len(swaps)}")
failures += unseen if swaps else ["no form fault"]
values = [{name: int(value) for name, value in re.findall(pattern, (HELPER / file).read_text())}
          for file, pattern in (("rt_di_settings.hpp", r"constexpr uint32_t (DI_\w+) = (\d+);"), ("rt_di_surface.hlsli", r"static const uint (DI_\w+) = (\d+)u;"))]
shared = values[0].keys() & values[1].keys()
other = [name for name in shared if values[0][name] != values[1][name]] + ([] if {"DI_NO_SPATIAL", "DI_LAST_SCENE", "DI_HISTORY_REMIX", "DI_NO_TURNING"} <= shared else ["a bit is missing"])
print(f"{'FAIL' if other else 'ok'} A-0 the bits of rt_di_settings.hpp in the shaders: {', '.join(sorted(shared))} {'; '.join(other)}; not in them yet: {', '.join(sorted(values[0].keys() - shared))}")
failures += other
for folder in (library, rtxpt_library):
    left_out = unknown(library_fields(folder), OURS.values())
    print(f"{'FAIL' if left_out else 'ok'} A-0 {folder.name}: every field of its parameters is known {'; '.join(left_out)}")
    failures += left_out
held = [field for field in library_fields(library) if field in OURS.values()]
missed = [field for field in held if unknown(library_fields(library), set(OURS.values()) - {field}) != [field]]
print(f"{'FAIL' if missed or not held else 'ok'} planted: a library field DiPreset does not hold, caught {len(held) - len(missed)} of {len(held)}")
failures += missed
for name, beside in (("FULLSAMPLE_UNBIASED", "FULLSAMPLE_MEDIUM"), ("FULLSAMPLE_MEDIUM", "FULLSAMPLE_FAST")):
    planted = [field for field in OURS if mine[name][field] != mine[beside][field]]
    missed = [field for field in planted if not differences({**mine[name], field: mine[beside][field]}, nvidia[name])]
    print(f"{'FAIL' if missed or not planted else 'ok'} planted: one field of {name} from {beside}, caught {len(planted) - len(missed)} of {len(planted)} ({', '.join(planted)})")
    failures += missed if planted else [f"{name}: no field fault"]
sys.exit(1 if failures else 0)
