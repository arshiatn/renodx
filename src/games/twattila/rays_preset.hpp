/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <span>
#include <string>
#include <string_view>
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
// Sprite Soldiers in Ray Tracing (graphics_page.hpp): 0 Off, 1 Sun Only, 2 Every Ray.
constexpr float SPRITES_EVERY_RAY = 2.f;

#if defined(RENODX_TW_TRACED_GI_FORM)
// Swaying Trees at Any Distance (64-bit Attila), the row's default and every preset's: the maintainer's choice, this one line, after its
// timing. 1: NVIDIA's form, the rays have the shape of the picture [NV: vk_lod_clusters 5da505b docs/raster_hybrid.md:39-46]. 0: trees
// past Swaying Shadows Range stand still in the rays.
constexpr float TREES_SWAY_DEFAULT = 0.f;
#else
constexpr float TREES_SWAY_DEFAULT = 0.f;  // no such row there
#endif

// What Ray-Traced Smoke Shadow Quality starts at, its row and this preset alike (ATN 2026-12-23): true, the smoke's shadow map
// [NV: Particle Shadow Mapping, GDC 2013: about the same cost in any smoke]; false, rays through every particle [NV: RTXDI,
// Falcor], the preset at Rays: Ultra, the row at Rays: Medium where no preset sets it.
constexpr bool SMOKE_MAP_BY_DEFAULT = true;

// Light Through Leaves: percent of the light a leaf of NVIDIA's lobe lets through where a ray meets it, her own strength [NV:
// dx12_forest_ray_tracing 86e32b7 renderer_scene.cpp:721]. The other games' row is a switch that nothing reads.
#ifdef TWATTILA_HIT_MATERIALS
constexpr float LEAF_LIGHT_PRESET = 38.f;
#else
constexpr float LEAF_LIGHT_PRESET = 1.f;
#endif

// ATN's 2026-11-12 settings (their screenshot of Attila's page): the RT/PT preset, and Warhammer III's defaults of what
// the methods leave (its addon.cpp). A game without one of these rows skips it (UpdateSettings). In the other games Torch and Fire
// Shadow Lights at 128 since the every-preset audit (2026-11-14, ATN's quality rows: +0.10 to +0.19 ms of the helper's GPU in
// Constantinople's bench, each screen tile still tracing its 32).
inline const Values RAYS_PRESET = {
    {"RayTracedSunShadows", 1.f},
    {"RayTracedShadowSoftness", SUN_SOFTNESS_DEFAULT},
    {"RayTracedLeafLight", LEAF_LIGHT_PRESET},
    {"RayTracedColouredShadows", 1.f},
    {"RayTracedSmokeShadows", 1.f},
    {"RayTracedSmokeQuality", (SMOKE_MAP_BY_DEFAULT ? 0.f : 3.f)},
    {"RayTracedLightSoftness", LIGHT_SOFTNESS_DEFAULT},
    {"RayTracedTorchLight", TORCH_LIGHT_DEFAULT},
    {"RayTracedTorchBrightness", TORCH_BRIGHTNESS_DEFAULT},
    {"RayTracedKeepLastScene", 1.f},
#if defined(RT_LIGHT_LIST)
    {"RayTracedTorchDi", 1.f},  // every torch, NVIDIA's way: no count, no range [NV: RTXDI FullSample fdbd9b3 SceneRenderer.cpp:1472-1480]
#else
    {"RayTracedLightImportance", 1.f},
    {"RayTracedLightCount", 2.f},
#endif
    {"RayTracedSpriteShadows", 1.f},
    {"RayTracedFarTreeShadows", 1.f},
#if !defined(RENODX_TW_TRACED_GI_FORM)  // no such row there: its cloth is known by its material
    {"RayTracedBannerLight", 1.f},
#endif
    {"RayTracedSheetsUnselfed", 1.f},
#if !defined(RENODX_TW_TRACED_GI_FORM)  // no such row there: rt_scene.hpp PathsBringSky
    {"RayTracedPathKeptCube", 1.f},
#endif
    {"RayTracingDenoiser", 1.f},
    {"RayTracedLightGlow", 1.f},
    {"RayTracedGrassSway", 1.f},
    {"RayTracedSwayRange", 50.f},
#if defined(RENODX_TW_TRACED_GI_FORM)
    {"RayTracedTreeSway", TREES_SWAY_DEFAULT},
#endif
    {"RayTracedOffScreenSway", 1.f},
#if !defined(RENODX_TW_TRACED_GI_FORM)
    {"RayTracedGrassShadowRange", 0.f},
    // Not in Attila 64: the paths always bring the sky.
    {"RayTracedPathAmbient", 1.f},
#endif
    // Ray Traced: RTX Remix's High and Ultra check every share with a ray, its Medium and Low do not [NV: dxvk-remix
    // rtx_options.cpp:502, :521, :440]; this preset is the high one (ATN 12-22, R-2377). The row's own default too.
    {"RayTracedReuseBalanced", 2.f},
#if defined(RENODX_TW_TRACED_GI_FORM)
    {"RayTracedSharc", 1.f},  // NVIDIA's default, as the row's (rt_scene.hpp SHARC_DEFAULT)
    {"RayTracedSharcUpdates", 1.f},  // RTX Remix's High (ATN 12-17); the row's own default is its Ultra
    {"RayTracedGrassEveryRay", 0.f},  // Every Ray is NVIDIA's; it waits for the proof that no blade shades itself (R-2509)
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
    {"RayTracedReflectionLimit", 0.f},  // every surface its own ray, NVIDIA's
    {"RayTracedReflectionReuse", 0.f},  // Off
    {"RayTracedWaterReflections", 1.f},
    {"RayTracedWaterSteady", 1.f},
#if !defined(RENODX_TW_TRACED_GI_FORM)
    {"RayTracedWaterSoft", 1.f},
    // No row in Attila 64 (rt_scene.hpp SettingsOf).
    {"RayTracedSpecularOcclusion", 1.f},
#endif
    {"WaterClarity", 1.f},
    {"WaterCaustics", 0.5f},
    {"RayTracedFogShadows", 1.f},
    {"RayTracedPointLightShadows", 1.f},  // Warhammer III's own row
};

// RT/PT Quality (graphics_page.hpp): what each of its levels writes, High the RT/PT button's. The names and the row's form are RTX
// Remix's [NV: dxvk-remix rtx_options.cpp:366-566], each value its own source's.
enum QualityLevel : int { LEVEL_NONE, LEVEL_LOW, LEVEL_MEDIUM, LEVEL_HIGH, LEVEL_ULTRA };
struct LevelRow {
  std::string_view key;
  std::array<float, 4> values;  // Low, Medium, High, Ultra
  // The row is older than the table it joined: every saved slot names it. Never for a row that RT/PT writes away from its default.
  bool stood = false;
};
struct LevelTable {
  int number;
  std::span<const LevelRow> rows;
};

// The three rows that a level does not simply write (graphics_page.hpp FitsRow, WriteLevel).
constexpr std::string_view RECONSTRUCTION_ROW = "AntiAliasingRayReconstruction";
constexpr std::string_view REFLECTIONS_ROW = "RayTracedReflections";
constexpr std::string_view CAUSTICS_ROW = "WaterCaustics";

// Table 1. Which rows make up Low, and which step stands at which level: [OURS OP-434: no program's list can be taken whole].
// Numbers, not RAYS_PRESET's: a released table stays as it is when the button changes (a test holds the newest High to the button).
// The same for every card: a value for one card would be the wrong one as soon as the player takes another upscaler. What pays only
// without Ray Reconstruction (Low's half-size bounce and Basic sharing) does nothing while it runs.
// Not in here: DLSS Frame Generation's lite preset C, which RTX Remix's Low and Medium take [NV: dxvk-remix rtx_options.cpp:534, :545].
// With it NVIDIA's plug-in turns HUD recomposition off (Remix has no HUD layer to lose), and Streamline 2.14.16 has no field for it:
// only the driver profile, read once at the start. The player's row Frame Generation Preset has it.
inline constexpr std::array LEVEL_ROWS_1 = std::to_array<LevelRow>({
    {RECONSTRUCTION_ROW, {1.f, 1.f, 1.f, 1.f}},  // [NV: dxvk-remix rtx_options.h:513, and none of her levels writes it; RTXPT CommandLine.h:51]
    {"RayTracedLightBounceResolution", {1.f, 0.f, 0.f, 0.f}},  // half of the rendered size [NV: "Beyond the High-End", slides 60, 61]
    {"AntiAliasingEffectsAtOutput", {1.f, 1.f, 1.f, 1.f}},
    {REFLECTIONS_ROW, {0.f, 1.f, 1.f, 1.f}},  // graphics_page.hpp WriteLevel: only where they are rays, back only where Low took them
    {"RayTracedReuseBalanced", {1.f, 1.f, 2.f, 2.f}},  // [NV: dxvk-remix rtx_options.cpp:440, :502, :521]
    {"PathTracingBounces", {0.f, 1.f, 1.f, 2.f}},  // [NV: RTXPT SampleUI.cpp:54-81], one less than hers: the surfaces past the first
    {"PathTracedUnifiedQuality", {0.f, 1.f, 1.f, 2.f}},  // [NV: RTXDI FullSample UserInterface.cpp:366-426]
    {"RayTracedSharcUpdates", {0.f, 0.f, 1.f, 2.f}},  // [NV: dxvk-remix rtx_spatially_hashed_radiance_cache.cpp:104-131], hers has no Low
    // [NV: RTXDI FullSample UserInterface.cpp:190-327]: Ultra her Ultra. Low and Medium keep the torches' own set: her Fast and Medium darken
    // torch light beside shadows; High too until her Unbiased is held against it by picture (R-3267).
    {"RayTracedTorchQuality", {0.f, 0.f, 0.f, 4.f}},
    {"RayTracedNrdExact", {0.f, 0.f, 0.f, 0.f}},  // who runs NRD in Ray Reconstruction's place has a weak card (ATN 12-28)
    // [OURS OP-434: about 1 ms near water that slower cards save (ATN 2026-12-26)] As the reflections: Low takes them, back only where it took them.
    {CAUSTICS_ROW, {0.f, 1.f, 1.f, 1.f}},
    {"RayTracedPathsByDlss", {1.f, 0.f, 0.f, 0.f}},  // half of the pixels send a path in both Performance modes [NV: RTXPT SampleUI.cpp:54-61]
});

// Every released table stays, the newest first: a saved level is held against the one it was written with (graphics_page.hpp
// RunLevelRule). A number stands for a release, not for a commit. The default of a row in here changes through a new table, never
// through ClearSavedRows: that runs first and turns a saved level into Custom (only a value that no table holds may go that way). The
// last, 0: the seven rows that stood before the levels, as the RT/PT button wrote them then, so that its saved picture is taken for High
// and gets what is new: a new row goes behind them.
inline constexpr std::array LEVEL_TABLES = {LevelTable{.number = 1, .rows = LEVEL_ROWS_1},
                                            LevelTable{.number = 0, .rows = std::span(LEVEL_ROWS_1).first(7)}};

}  // namespace twattila::graphics_page
