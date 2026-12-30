# R-2386: at which place of the blue noise each kernel's rays ask whether they meet a thing that the game fades out (rt_scene.hlsli fade_pixel): the
# dispatch's own index, a column of a dispatch in depth the one, as in every pass of RTX Remix [NV: dxvk-remix a437ee8 noise.slangh:210-215,
# common.slangh:27-34]. The masks are even over neighbours of one dispatch, not over pixels picked from the picture.
# python -I -B fade_index.py <repository root>: exit 1 on another place, on a kernel that does not say it, and where a planted fault is not found (in memory).
import re
import sys
from pathlib import Path

OTHERS = {
    "rt_hit_decoded.hlsl": ["uint2(number & 63u, number >> 6u)"],  # the test's: a grid of pixels by a list
    # The update's first ray stands for RTX Remix's G-buffer pass, which asks at the pixel (gbuffer.slang:72-83); the rays after it are the
    # update's own dispatch (integrate_indirect.slangh:172-180).
    "rt_sharc_update.hlsl": ["pixel"],
    "rt_sharc_update.hlsli": ["cell", "pixel"],  # the second: the same first ray in the paths' own dispatch (SharcOnePassThread)
    # Fewer paths than pixels: a thread becomes the pixel it traces, and every number of the path is that pixel's [NV: RTXPT 303b408
    # PathTracerSample.hlsl:251-261, ThreadToPixel writes pixelPos over itself in front of EmptyPathInitialize].
    "rt_path.hlsli": ["id"],
}
# Kernels that take in rt_scene.hlsli and ask no ray whether it meets something.
NO_RAYS = {"rt_ao_filter.hlsl", "rt_cache_resolve.cs_6_5.hlsl", "rt_compact.cs_6_5.hlsl", "rt_di_confidence.hlsl", "rt_light_pdf.hlsl", "rt_neeat_inputs.hlsl",
           "rt_nrd_front.hlsl", "rt_pt_dupmap.hlsl", "rt_pt_dupmap_smooth.hlsl", "rt_pt_group_tests.hlsl", "rt_pt_select.hlsl", "rt_pt_truth.hlsl", "rt_reflect_filter.cs_6_5.hlsl",
           "rt_reflect_normal.cs_6_5.hlsl", "rt_regir_presample.hlsl", "rt_rope_strips.hlsl", "rt_rrg_pack.hlsl", "rt_scene_data.cs_6_5.hlsl", "rt_sharc_resolve.hlsl", "rt_sky_tiles.hlsl", "rt_smoke_boxes.cs_6_5.hlsl"}
SAID = re.compile(r"(?<!static uint2 )\bfade_pixel = ([^;]+);")
FAULTS = {
    "the update's first number for its whole path": ("rt_sharc_update.hlsli", "fade_pixel = cell;", "fade_pixel = pixel;"),
    "the update's block handed over as its pixel": ("rt_sharc_update.hlsl", "CacheUpdatePath(pixel, cell.xy,", "CacheUpdatePath(pixel, pixel,"),
    "the same in the paths' own dispatch": ("rt_sharc_update.hlsli", "CacheUpdatePath(pixel, cell,", "CacheUpdatePath(pixel, pixel,"),
    "a fog cell by its depth too": ("rt_fog_cells.hlsl", "fade_pixel = id.xy;", "fade_pixel = seed;"),
    "a torch's change at the pixel of its pick": ("rt_di_gradient.hlsl", "fade_pixel = id.xy;", "fade_pixel = uint2(picked);"),
    "a kernel that does not say its place": ("rt_late_sun.hlsl", "fade_pixel = id.xy;", ""),
}


def taken(name, texts, files):  # what a kernel is made of: its own text and all it includes
    if name in texts and name not in files:
        files.add(name)
        for other in re.findall(r'#include "(?:\./)?([\w.]+)"', texts[name]):
            taken(other, texts, files)
    return files


def wrong(texts):
    faults = []
    for name, text in texts.items():
        said = SAID.findall(text)
        files = taken(name, texts, set()) if name.endswith(".hlsl") and name not in NO_RAYS else set()
        if "rt_scene.hlsli" in files and not any(SAID.search(texts[file]) for file in files):
            faults.append(f"{name}: does not say its place")
        if name in OTHERS:
            if said != OTHERS[name]:
                faults.append(f"{name}: {said}, not {OTHERS[name]}")
            continue
        own = [number if width == "2" else number + ".xy" for width, number in re.findall(r"uint([23]) (\w+) : SV_DispatchThreadID", text)]
        if name.endswith(".hlsli"):
            own.append("id.xy")  # its kernels hand their id over
        if ".lib_" in name:
            own += ["DispatchRaysIndex().xy"] + re.findall(r"uint2 (\w+) = DispatchRaysIndex\(\)\.xy;", text)
        faults += [f"{name}: {place}" for place in said if place not in own]
    if "CacheUpdatePath(pixel, cell.xy," not in texts["rt_sharc_update.hlsl"]:
        faults.append("rt_sharc_update.hlsl: the path's rays do not get the block")
    if "CacheUpdatePath(pixel, cell," not in texts["rt_sharc_update.hlsli"]:
        faults.append("rt_sharc_update.hlsli: the path's rays do not get the block")
    return faults


def main():
    helper = Path(sys.argv[1]) / "src/games/twattila/dlaa_helper"
    texts = {path.name: re.sub(r"//[^\n]*", "", path.read_text(encoding="utf-8")) for path in sorted(helper.glob("*.hlsl*"))}
    faults = wrong(texts)
    print(f"{'FAIL' if faults else 'PASS'} every kernel asks at its own index: {'; '.join(faults) or 'all'}")
    bad = bool(faults)
    for fault, (name, old, new) in FAULTS.items():
        caught = texts[name].count(old) == 1 and len(wrong(texts | {name: texts[name].replace(old, new)})) > len(faults)
        bad |= not caught
        print(f"{'PASS' if caught else 'FAIL'} planted: {fault}: {'found' if caught else 'NOT found'}")
    return bad


sys.exit(main())
