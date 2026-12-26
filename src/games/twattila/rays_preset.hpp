/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <string>
#include <utility>
#include <vector>

// The RT/PT preset's one list (graphics_page.hpp's page and the add-ons that build their own ray tracing rows: Ryse),
// apart from graphics_page.hpp so an add-on without the Total War shaders it includes has it too.
namespace twattila::graphics_page {

using Values = std::vector<std::pair<std::string, float>>;

// Ray-Traced Shadow Softness (the sun's angular radius in degrees): the real sun's, RTXPT's 0.5332 deg wide disk
// [NV: RTXPT 1.9.0 Rtxpt/Lighting/Distant/SampleProceduralSky.h:84 m_sunAngularDiameterDeg], every row's default and the
// RT/PT preset's (ATN 2026-12-17, R-1998; 0.5 the rows' and 0.8 the preset's before, the preset's also the row's
// wherever graphics_page.hpp SetRaysPresetDefaults runs; both still on the slider).
constexpr float SUN_SOFTNESS_DEFAULT = 0.2666f;
// Torch and Fire Shadow Softness, the radius in metres. 64-bit Attila, whose torches can be RTX Remix's sphere lights: hers
// [NV: dxvk-remix rtx_light_manager.h:212, 4 units of 1 cm].
#if defined(RT_LIGHT_LIST)
constexpr float LIGHT_SOFTNESS_DEFAULT = 0.04f;
#else
constexpr float LIGHT_SOFTNESS_DEFAULT = 0.25f;
#endif
// Torch Light: 0 Real, 1 Game's Look. The one constant of the row's default and the presets. 64-bit Attila: RTX Remix's sphere lights
// [NV: dxvk-remix rtx_light_utils.cpp:122-182] with RTXPT's shine [NV: BxDF.hlsli:285-309] (ATN 2026-12-22).
#if defined(RT_LIGHT_LIST)
constexpr float TORCH_LIGHT_DEFAULT = 0.f;
#else
constexpr float TORCH_LIGHT_DEFAULT = 1.f;
#endif
constexpr float TORCH_BRIGHTNESS_DEFAULT = 100.f;

// What Ray-Traced Smoke Shadow Quality starts at, its row and this preset alike (ATN 2026-12-23): true, the smoke's shadow map
// [NV: Particle Shadow Mapping, GDC 2013: about the same cost in any smoke]; false, rays through every particle [NV: RTXDI,
// Falcor], the preset at Rays: Ultra, the row at Rays: Medium where no preset sets it.
constexpr bool SMOKE_MAP_BY_DEFAULT = true;

// ATN's 2026-11-12 settings (their screenshot of Attila's page): the RT/PT preset, and Warhammer III's defaults of what
// the methods leave (its addon.cpp). A game without one of these rows skips it (UpdateSettings). Torch and Fire Shadow
// Lights at 128 since the every-preset audit (2026-11-14, ATN's quality rows: +0.10 to +0.19 ms of the helper's GPU in
// Constantinople's bench, each screen tile still tracing its 32).
inline const Values RAYS_PRESET = {
    {"RayTracedSunShadows", 1.f},
    {"RayTracedShadowSoftness", SUN_SOFTNESS_DEFAULT},
    {"RayTracedLeafLight", 1.f},
    {"RayTracedColouredShadows", 1.f},
    {"RayTracedSmokeShadows", 1.f},
    {"RayTracedSmokeQuality", (SMOKE_MAP_BY_DEFAULT ? 0.f : 3.f)},
    {"RayTracedLightSoftness", LIGHT_SOFTNESS_DEFAULT},
    {"RayTracedTorchLight", TORCH_LIGHT_DEFAULT},
    {"RayTracedTorchBrightness", TORCH_BRIGHTNESS_DEFAULT},
    {"RayTracedLightImportance", 1.f},
    {"RayTracedLightCount", 2.f},
    {"RayTracedSpriteShadows", 1.f},
    {"RayTracedFarTreeShadows", 1.f},
    {"RayTracedBannerLight", 1.f},
    {"RayTracedSheetsUnselfed", 1.f},
#if !defined(RENODX_TW_TRACED_GI_FORM)  // no such row there: rt_scene.hpp PathsBringSky
    {"RayTracedPathKeptCube", 1.f},
#endif
    {"RayTracingDenoiser", 1.f},
    {"RayTracedLightGlow", 1.f},
    {"RayTracedGrassSway", 1.f},
    {"RayTracedSwayRange", 50.f},
    {"RayTracedOffScreenSway", 1.f},
    {"RayTracedGrassShadowRange", 0.f},
#if !defined(RENODX_TW_TRACED_GI_FORM)  // NVIDIA's path tracer has no sky rays of their own: the paths always bring the sky
    {"RayTracedPathAmbient", 1.f},
    {"RayTracedPathSkyApart", 1.f},
#endif
    // Ray Traced: RTX Remix's High and Ultra check every share with a ray, its Medium and Low do not [NV: dxvk-remix
    // rtx_options.cpp:502, :521, :440]; this preset is the high one (ATN 12-22, R-2377). The row's own default too.
    {"RayTracedReuseBalanced", 2.f},
#if defined(RENODX_TW_TRACED_GI_FORM)
    {"RayTracedSharc", 1.f},  // NVIDIA's default, as the row's (rt_scene.hpp SHARC_DEFAULT)
    {"RayTracedPathTorchLight", 1.f},  // NVIDIA's too (rt_scene.hpp PATH_TORCH_LIGHT_DEFAULT)
#endif
    {"RayTracedLightBounce", 2.f},
    {"light_bounce_strength", 1.f},
    {"RayTracedLightBounceRays", 1.f},
    {"RayTracedLightBounceResolution", 0.f},
#if defined(RENODX_TW_TRACED_GI_FORM)
    {"PathTracedUnifiedRange", 0.f},  // both forms' Range: no limit, ATN's word for every preset [NV: RTXPT 1.9.0 IndirectPathTracer.hlsl:93 TMax]
#else
    {"RayTracedLightBounceRange", 50.f},
#endif
    {"PathTracingBounces", 1.f},
    {"RayTracedReflections", 1.f},
    {"RayTracedReflectionSamples", 1.f},
    {"RayTracedReflectionReuse", 0.f},  // not Own ReSTIR (2): its weight is wrong
    {"RayTracedWaterReflections", 1.f},
    {"RayTracedWaterSteady", 1.f},
    {"RayTracedWaterSoft", 1.f},
#if !defined(RENODX_TW_TRACED_GI_FORM)  // the whole reflections' rays bring what it stands for
    {"RayTracedSpecularOcclusion", 1.f},
#endif
    {"WaterClarity", 1.f},
    {"WaterCaustics", 0.5f},
    {"RayTracedFogShadows", 1.f},
    {"RayTracedPointLightShadows", 1.f},  // Warhammer III's own row
};

}  // namespace twattila::graphics_page
