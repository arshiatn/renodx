/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <ranges>
#include <shared_mutex>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/float16.hpp"
#include "../../utils/hash.hpp"
#include "../../utils/path.hpp"
#include "../../utils/state.hpp"
#include "./anti_aliasing.hpp"
#include "./rt_core.hpp"
#include "./ao_pass.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_trace.hpp"
#include "./feature_settings.hpp"
#include "./object_motion.hpp"
#include "./ray_regeneration.hpp"
#include "./light_bounce.hpp"
#include "./rt_light_match.h"
#include "./screen_space_lights.hpp"
#include "./settings_pages.hpp"
#include "./ssr_hiz.hpp"
#if defined(RENODX_TW_TRACED_GI_FORM)
#include "./ssr_nvidia.hpp"
#endif
#ifdef TWATTILA_HIT_MATERIALS
#include "./water_effects.hpp"  // its shaders are embedded only in the games that have Water Clarity
#endif

// Ray tracing in the Total War games (rt_core.hpp's core with the TW games' passes and settings): at the game's ambient
// occlusion pass (its depth and camera bound) the frame's trace; its ambient visibility then goes over the pass's
// result (rt_ambient_apply, red only), and the sun's visibility goes to the patched sun shaders' occlusion (t49;
// screen_space_shadows.hpp asks: rt_occlusion, the darker with its own). The sun's direction: the frame's first sun
// light draw's lighting buffer (rt_sun), for the next frame's trace. Games without an ambient occlusion pass of the
// addon's (Warhammer: their own line sweeps) trace at the frame's first sun light draw instead (its G-buffer depth and
// camera), and its ambient visibility replaces the AO the sun draws read (rt_ambient_combine, bound in its place). The
// Light Bounce's trace (light_bounce.hpp) goes through rays when on; the reflection passes read the reflections. The
// scene's captures: rt_capture_*.vs (tools\tw\attila_motion\make_wind_motion_vs.py: the game's code giving the world
// position), Warhammer III's the game's own shaders. Needs DLAA / DLSS (the bridge). D3D11.
namespace twattila::rt_scene {

// The pixel trace's look at the rays' AO (a game with rt_ambient_combine): the rays and the combine run past ReShade's
// events, so the trace's commands never show them. While wanted, each combine writes `text`.
struct AmbientProbe {
  std::shared_mutex mutex;
  bool wanted = false;
  std::array<float, 2> position = {};  // 0-1 of the picture
  std::string text;
};
inline AmbientProbe ambient_probe;

using Microsoft::WRL::ComPtr;

// The traced Light Bounce's defaults (Reset, a first start): the RT/PT preset's (rays_preset.hpp RAYS_PRESET, ATN
// 2026-11-22: the paths 6.50 -> 2.82 ms). The rows below, graphics_page.hpp and add-ons with their own rows (Ryse) read these.
constexpr float LIGHT_BOUNCE_RAYS_DEFAULT = 1.f;
constexpr float LIGHT_BOUNCE_RESOLUTION_DEFAULT = 0.f;  // full
#if defined(RENODX_TW_TRACED_GI_FORM)
// The steps of the paths' Range row (graphics_page.hpp PathTracedUnifiedRange), metres: "No limit" is NVIDIA's path tracing sample's [NV: RTXPT 1.9.0
// IndirectPathTracer.hlsl:93 TMax; its full path tracer 1e15, Config.h:93]. Past a ray's end the open sky is seen (the game's ambient is out).
constexpr std::array<float, 4> LIGHT_RANGE_METRES = {1.0e6f, 100.f, 50.f, 25.f};
#else
constexpr float LIGHT_BOUNCE_RANGE_DEFAULT = 50.f;
constexpr float LIGHT_BOUNCE_RANGE_MAX = 50.f;
#endif
constexpr float PATH_BOUNCES_DEFAULT = 1.f;
constexpr float FAR_TREES_EVERY_RAY = 2.f;  // Far Trees in Ray Tracing, Attila's Far Tree Shadows: Off, Sun Only, this
#ifdef TWATTILA_HIT_MATERIALS
// Whether that choice is there: tests alone (RENODX_TW_FAR_TREES_EVERY_RAY) until the hits read the cards' baked colours and a far tree's own rays
// start on its card; without them mirrors and bounced light show it in wrong colours. A saved one is Sun Only.
inline bool FarTreesAtEveryRay() {
  static const bool asked = GetEnvironmentVariableW(L"RENODX_TW_FAR_TREES_EVERY_RAY", nullptr, 0) != 0;
  return asked;
}
#endif
// Ray-Traced AO Range's default, metres: NVIDIA's (R-2000) [NV: RTXPT 1.9.0 SampleUI.h:365 AORadius]. Before: 6 m.
constexpr float AMBIENT_RANGE_DEFAULT = 50.f;
#if defined(RENODX_TW_TRACED_GI_FORM)
// SHaRC with Path Tracing [NV: RTXPT 1.9.0 SampleUI.h:359 RadianceCacheMode; dxvk-remix rtx_options.h:498 IntegrateIndirectMode::SHaRC].
constexpr float SHARC_DEFAULT = 1.f;
// Torch Light in Path-Traced GI: the lights asked at every surface a path meets, the cache's update too [NV: RTXPT 1.9.0
// PathTracerHandleHit.hlsli:443 HandleNEE, PathTracerSHaRC.hlsli:360; RTXDI FullSample LightingPasses.cpp:58-59].
constexpr float PATH_TORCH_LIGHT_DEFAULT = 1.f;
// Path-Traced Torch Light: every light by rays, whichever denoiser runs [NV: RTXDI FullSample fdbd9b3 SceneRenderer.cpp:890-898, :1472-1480].
constexpr float TORCH_DI_DEFAULT = 1.f;
// Ray-Traced AO as NVIDIA's: one ray [NV: RTXPT 1.9.0 IntroSample/RTAOTrace.hlsl:88] for every 2 x 2 pixels [NV: AORenderer.cpp:189-190].
constexpr float AMBIENT_RAYS_DEFAULT = 1.f;
constexpr float AMBIENT_RATE_DEFAULT = 2.f;
#else
// The other add-ons keep theirs: several send no G-buffer normal at the trace, and their own ambient filter runs over NVIDIA's.
constexpr float SHARC_DEFAULT = 0.f;
constexpr float PATH_TORCH_LIGHT_DEFAULT = 0.f;
constexpr float TORCH_DI_DEFAULT = 0.f;
constexpr float AMBIENT_RAYS_DEFAULT = 2.f;
constexpr float AMBIENT_RATE_DEFAULT = 0.f;
#endif

// Smoke Light: Simple until the maintainer has seen the picture and its cost (R-2522); then Auto, 1.
constexpr float SMOKE_LIGHT_DEFAULT = 0.f;
// Torch Light in Path-Traced GI needs no Ray-Traced Shadows: the paths ask the torches' list themselves.
#if defined(RT_LIGHT_LIST)
constexpr bool PATH_TORCHES_ALONE = true;
#else
constexpr bool PATH_TORCHES_ALONE = false;
#endif

// The settings as the addon's sliders hold them (in the anti-aliasing section: with DLAA / DLSS).
struct Sliders {
  float sun_shadows = 0.f;
  float sun_softness = graphics_page::SUN_SOFTNESS_DEFAULT;  // the sun's angular radius in degrees (0: hard)
  float light_softness = graphics_page::LIGHT_SOFTNESS_DEFAULT;  // the torches' and fires' radius (metres; 0: hard)
  float light_glow = 1.f;          // torch and fire light in fog and smoke (0: none)
  float smoke_light = SMOKE_LIGHT_DEFAULT;  // Smoke Light: 0 Simple, then RT_VOLUME_AUTO to _ULTRA + 1
  float output_rays = 0.f;         // Rays a Pixel: 0 one, 1 the output pixels a render pixel stands for, 2-8 that many
  float rays_shadows = 1.f;        // what it counts for
  float rays_ambient = 1.f;
  float rays_reflections = 1.f;
  float rays_paths = 1.f;
  float debug_log = 0.f;           // the statistics in the log every 10 s
  float sprite_shadows = 0.f;      // the flat far soldiers in the scene (graphics_page.hpp: on by default where tested); 2: in every ray
  float far_tree_shadows = 0.f;    // the flat far trees in the scene (the same)
  float leaf_light = 0.f;          // Attila 64: percent; elsewhere nothing reads it
  float coloured_shadows = 1.f;    // Attila (its sun light shaders' colour)
  float grass_sway = 1.f;          // placed grass's swaying copies (Attila)
  float grass_every_ray = 0.f;     // Grass in Ray Tracing (Attila 64): 0 Sun and Contact, 1 Every Ray
  float sway_range = 0.f;          // metres (0: everywhere)
  float sway_off_screen = 1.f;
  float trees_sway = graphics_page::TREES_SWAY_DEFAULT;  // whatever the two above (Attila 64)
  float fast_leaves = 0.f;
  float grass_shadow_range = 0.f;  // metres (0: everywhere)
  float grass_range = 0.f;         // metres (0: everywhere; placed, compact and drawn grass)
  float grass_fade = 0.f;          // percent of that range over which placed grass thins out before its end
  float units_range = 0.f;         // metres (0: everywhere; compact unit draws)
  float batched_units = 1.f;       // Batched Unit Capture (games whose scene shaders have batch versions)
  float river_mirror = 0.f;        // River Mirror in Rays (graphics_page.hpp's row): 0 the game's 15 %, 1 real water's 2 %
  float keep_seen_casters = 0.f;   // Keep Buildings and Trees Out of View (graphics_page.hpp's row)
  float path_ser = 0.f;
  float sharc = SHARC_DEFAULT;
  float sharc_form = 0.f;  // Radiance Cache Form: RTX Remix, SHaRC Guide, RTX Path Tracing
  float sharc_depth = 0.f;  // Radiance Cache Depth: 0 SHaRC's 2, 1 3
  float sharc_detail = 2.f;  // Radiance Cache Detail: SHaRC's scene scale 35, 40 or 50
  float sharc_leaves = 0.f;  // Leaves Share Cells
  float sharc_updates = 2.f;  // Radiance Cache Updates: 32,768 or 65,536 surfaces a frame, or a path a 4 x 4 block
  float reuse_balanced = 2.f;
  float light_importance = 0.f;
  float light_steady = 0.f;
  float path_torch_light = PATH_TORCH_LIGHT_DEFAULT;  // Torch Light in Path-Traced GI: its row in graphics_page.hpp
  float path_short_range = 0.f;    // Short Ray Light Fix: its row in graphics_page.hpp (Global Illumination's)
  float torch_di = TORCH_DI_DEFAULT;  // Path-Traced Torch Light (Host::torch_di_ask's hosts): its row after path_torch_light's
  float keep_last_scene = 1.f;     // Keep Last Frame's Scene (the same hosts' row after it)
  float torch_quality = 0.f;       // Torch Light Quality (the same hosts' row after it): 0 Standard, 1 Fast, 2 Medium, 3 Unbiased, 4 Ultra
  float torch_lists = 0.f;         // Torch Lists (the same hosts' row after it): 0 Low, 1 High, 2 Ultra
  float torch_light = 1.f;         // Torch Light (the same hosts' row after it): 0 Real, 1 Game's Look; a host without the row: the game's
  float torch_brightness = graphics_page::TORCH_BRIGHTNESS_DEFAULT;  // Torch Brightness: its row after that one, percent
  // Path-Traced (ReSTIR PT), the Global Illumination slider's place (graphics_page.hpp ChooseGi), and its three rows.
  float unified = 0.f;
  float unified_quality = 1.f;  // 0 Fast, 1 Medium (NVIDIA's default), 2 Ultra
  float unified_bounces = 1.f;  // lit surfaces past the first: 1 (RTXDI's default) to 3
  float unified_range = 0.f;    // 0 no limit (NVIDIA's), 1 100 m, 2 50 m, 3 25 m; Attila 64: both forms' Range (LIGHT_RANGE_METRES)
  float unified_reflections = 0.f;  // Reflections in Path Tracing: 0 Shared Paths, 1 Own Pass
  float no_caustics = 0.f;          // Path Tracing without Caustics (graphics_page.hpp's row)
  float water_in_light = 0.f;       // Water in Bounced Light: 0 Auto, by Path Tracing Quality; 1 Straight, 2 Bend
  float pt_fallback = 0.f;          // Light Reuse in New Areas: 0 Auto, by Path Tracing Quality; 1 On, 2 Off
  // The Light Bounce alone by ReSTIR PT (its row in graphics_page.hpp): 0 off, 1 while NRD denoises it, 2 with every denoiser (tests).
  float bounce_pt = 0.f;
  float light_count = 0.f;  // Torch and Fire Shadow Lights: 32, 64, 128 (RT_LIGHT_LIST: no such row, every torch)
  float light_range = 0.f;  // metres (0: any distance; no row there either)
  float game_point_shadows = 0.f;  // Rays Replace Point Light Shadows (games that InstallPointShadowLights)
  float ambient_occlusion = 0.f;  // off, on (Attila: in place of the game's and GT-VBAO)
  float ambient_range = AMBIENT_RANGE_DEFAULT;  // metres
  float ambient_nrd_range = 1.f;                // Ray-Traced AO NVIDIA Reach: NRD's AO as far as NVIDIA's, not ambient_range
  float ambient_rays = AMBIENT_RAYS_DEFAULT;
  float ambient_quarter = AMBIENT_RATE_DEFAULT;  // Rate: 0 Every pixel, 1 Quarter (a quarter of the rays), 2 Half Resolution (NVIDIA)
#if defined(RENODX_TW_TRACED_GI_FORM)
  float ambient_form = 1.f;        // What our AO (the rays' or GT-VBAO) darkens: 0 as the game's own, 1 NVIDIA's (the sky's light alone)
#endif
  float fog_shadows = 0.f;  // the fog's (games whose fog InstallFogShadows hooks)
  float fog_light = 0.f;    // Fog Light: 0 Simple, 1 Fog (Settings::fog_light)
  float local_lights = 1.f;  // with Ray-Traced Shadows; a row only where the game's light draws aren't proven yet
  float micromaps = 1.f;
  float gpu_micromaps = 1.f;
  float smoke_shadows = 0.f;  // games whose particles InstallSmokeShadows hooks
  float smoke_quality = (graphics_page::SMOKE_MAP_BY_DEFAULT ? 0.f : 1.f);
  float smoke_fast_build = 0.f;  // SmokeFastBuildRow's (every game's graphics page)
  float tlas_fast_build = 0.f;   // TLAS Build (graphics_page.hpp's row): 0 Fast Trace, 1 Fast Build
  float denoiser = 1.f;  // Ray Tracing Denoiser (Attila's page): Built-in, NRD
  float denoiser_fsr = 0.f;  // the same row where AMD FSR Ray Regeneration can run (ray_regeneration.hpp Denoiser)
  float nrd_exact = 0.f;  // NRD Exact Light (graphics_page's row)
  float faster_ao = 0.f;  // Faster AO (graphics_page's row): NRD's AO from the share of escaping rays
  float start_past = 0.f;  // Rays Start Past Hidden Shapes (Bindings::rays_start_past)
  float smooth_edges = 0.f;     // Smooth Shadow Edges (Bindings::rays_smooth_edges): off, on, NVIDIA's lift alone
  float light_bounce = 0.f;  // the Light Bounce's tracer: 0 its own (screen space), 1 rays, 2 paths
  float light_bounce_rays = LIGHT_BOUNCE_RAYS_DEFAULT;
#if !defined(RENODX_TW_TRACED_GI_FORM)
  float light_bounce_range = LIGHT_BOUNCE_RANGE_DEFAULT;
#endif
  float light_bounce_resolution = LIGHT_BOUNCE_RESOLUTION_DEFAULT;  // 0 full, 1 half, 2 quarter
  float path_bounces = PATH_BOUNCES_DEFAULT;
#if !defined(RENODX_TW_TRACED_GI_FORM)  // there traced Global Illumination always brings the sky (PathsBringSky)
  float path_ambient = 0.f;  // Path-Traced Ambient (games InstallSunDraws gives the ambient cube's place)
#endif
#if defined(RENODX_TW_TRACED_GI_FORM)
  float sky_light = 0.f;  // Sky Light (graphics_page.hpp's row): 0 Game's Look, 1 NVIDIA's
  float bounce_camera_range = 0.f;  // Bounced Light Distance (graphics_page.hpp's row): metres, 0 no limit
  float paths_by_dlss = 0.f;        // Fewer Rays by DLSS Mode (graphics_page.hpp's row)
#endif
#if !defined(RENODX_TW_TRACED_GI_FORM)
  float path_kept_cube = 0.f;  // Path-Traced AO: the bounces' stand-in light from the game's cube
#endif
  float reflections = 0.f;
  float specular_occlusion = 0.f;
  float water_reflections = 1.f;  // the water's from its own surface (games whose reflection pass OnReflectionDraw hooks)
  float reflection_samples = 1.f;
  float reflection_reuse = 0.f;  // 0 off, 1 from ReSTIR GI
  float reflection_fog = 0.f;    // the game's haze on the rays' ways (hosts with Host::fog_numbers)
  float water_steady = 1.f;  // Steadier Water Reflections
#if defined(RENODX_TW_TRACED_GI_FORM)
  // No row: calm water is an exact mirror, one ray [NV: dxvk-remix translucent_surface_material_interaction.slangh:380-382].
  float water_soft = 0.f;
#else
  float water_soft = 1.f;    // Softer Water Reflections
#endif
  float far_water = 0.f;     // Far Water (Experimental): 1 From Waves, 2 Flatter Waves
  float reflection_graze = 0.f;  // Grazing-Angle Reflections (Experimental)
  float reflection_material = 0.f;  // Shine on Rough Surfaces: 0 NVIDIA's, 1 the game's look (WholeReflections' hosts; the screen's reflections too)
  float reflection_limit = 0.f;     // Reflections on Rough Surfaces: 0 Every Surface, 1 Medium Rough, 2 Smooth Only (REFLECTION_LIMITS)
  float reflection_limit_test = 0.f;  // Reflection Ray Limit (Test), over that row: the linear roughness from which on no surface gets a ray of its own; 0: none
  float reflection_faint = 0.f;     // Skip Faint Reflections (Test): 0 off, 1 RTX Remix's rule, 2 NRD-Sample's share
  float debug_view = 0.f;  // games whose tone mapper hook calls OnTonemapDrawn
  float scene_test = 0.f;  // with the Debug View on
};

// False: SHaRC's row (RayTracedSharc) greyed and off, a saved On too.
inline constexpr bool SHARC_READY = true;

namespace internal {
// The sun draws' lighting buffer's ambient cube, its first float (InstallSunDraws; 0: none): the paths' sky.
static UINT ambient_cube = 0;
static bool fog_shadows_installed = false;
static bool sky_cover_installed = false;
static bool smoke_light_installed = false;
static bool smoke_shadows_installed = false;
// The host's rays reflect on every surface that shines (Host::environment_copy).
inline bool WholeReflections() { return !host.environment_copy.empty(); }
static bool unified_installed = false;  // the host has ReSTIR PT's place and its helper runs it (dlaa_bridge.h RT_UNIFIED_PATHS)

// Cloth, sails or banners among the captures (thin): what Coloured Shadows colours. Without them it has nothing to do.
inline bool ThinInScene() {
  return std::ranges::any_of(scene_shaders, [](const SceneShader& shader) { return shader.thin || shader.thin_row != nullptr || shader.thin_when_written; });
}

// Grass among the captures. Without it the grass rows have nothing to do.
inline bool GrassInScene() {
  return std::ranges::any_of(scene_shaders, [](const SceneShader& shader) { return shader.grass; });
}
}  // namespace internal

// Ray Tracing Denoiser at NRD, for the rows that are NRD's own.
inline bool NrdChosen(const Sliders& sliders) {
  return ray_regeneration::Chosen(sliders.denoiser, sliders.denoiser_fsr) == ray_regeneration::DENOISER_NRD;
}

// A denoiser in the helper takes light as raw as ReSTIR PT's: Ray Reconstruction, or without it NRD [NV: RTXDI FullSample
// SceneRenderer.cpp:890-898], also beside AMD's Ray Regeneration, which gets the rest (dlaa_helper rt_d3d12.hpp: the BOUNCE's `unified`,
// `rrg_asked`). "Built-in" has none. The torches go to NRD beside all of them (rt_core.hpp torch_pair_wanted).
inline bool HelperDenoises(const Sliders& sliders, bool ray_reconstruction) {
  return ray_reconstruction || ray_regeneration::Chosen(sliders.denoiser, sliders.denoiser_fsr) != ray_regeneration::DENOISER_BUILT_IN;
}

// The helper's paths make the Light Bounce: Path Tracing, and in Attila 64 the Rays step too [NV: RTXPT 1.9.0 IntroSample/RTGI.hlsl].
inline bool PathsTraced(const Sliders& sliders) {
#if defined(RENODX_TW_TRACED_GI_FORM)
  return sliders.light_bounce != 0.f;
#else
  return sliders.light_bounce == 2.f;
#endif
}

// The helper's paths bring the sky's light in place of the game's ambient. Attila 64: whenever they make the Light Bounce, no
// row for it [NV: RTXPT 1.9.0 IntroSample.cpp:1151-1153, DeferredLightingCombine.hlsl:48-50]; elsewhere Path-Traced Ambient's row.
inline bool PathsBringSky(const Sliders& sliders) {
#if defined(RENODX_TW_TRACED_GI_FORM)
  return PathsTraced(sliders);
#else
  return PathsTraced(sliders) && sliders.path_ambient != 0.f;
#endif
}

// The unified mode (ReSTIR PT) chosen and able to run: it brings the sky's light (`path_ambient`: SettingsOf's), and its
// noise is for the helper's denoiser. It takes the torches and some rows over (SettingsOf; greyed or hidden in graphics_page.hpp);
// what those rows saved stays.
inline bool UnifiedOn(const Sliders& sliders, bool path_ambient, bool ray_reconstruction) {
  return internal::unified_installed && sliders.unified != 0.f && path_ambient && HelperDenoises(sliders, ray_reconstruction);
}

// The linear roughness from which on a surface sends no reflection ray of its own, by the row Reflections on Rough Surfaces; 0: none [NV: NVIDIA's
// Unreal Engine 4 ray tracing guide .6; Omniverse RTX Real-Time 2.0 .3].
inline constexpr std::array<float, 3> REFLECTION_LIMITS = {0.f, 0.6f, 0.3f};

// `light_bounce_strength`: the game's Light Bounce (its rays and paths replace the Light Bounce's trace; off, nothing to
// trace for them, so they keep ray tracing off).
// `game_render_scale` above 0: the render's scale where the game owns it (else the rows').
// Under the game's MSAA the upscalers can't run, so neither can the rays: all off, and Screen-Space Shadows (they read its depth) stay.
inline Settings SettingsOf(const Sliders& sliders, const feature_settings::AaSliders& aa_rows, float light_bounce_strength, float game_render_scale = 0.f) {
  feature_settings::AaSliders aa = aa_rows;
  if (anti_aliasing::GameMsaa()) {
    aa.method = 0.f;
  }
  const bool dlaa = feature_settings::Upscaling(aa) && !dlaa_bridge::RaysRefused();
  const bool bounce = light_bounce_strength > 0.f && dlaa;
  const bool path_ambient = PathsBringSky(sliders) && bounce && internal::ambient_cube != 0 && !screen_space_shadows::AmbientNotAsExpected();
  // Without a word of the choice: `aa` is not always the player's own (the page asks about its levels, the game's MSAA takes the upscaler
  // out), and a refused DLSS is asked for again at each new choice.
  const bool ray_reconstruction = feature_settings::Reconstructing(aa);
  const bool unified = sliders.light_bounce == 2.f && UnifiedOn(sliders, path_ambient, ray_reconstruction);
  const bool bounce_pt = internal::unified_installed && !unified && sliders.light_bounce == 2.f && bounce
                         && (sliders.bounce_pt == 2.f || (sliders.bounce_pt == 1.f && NrdChosen(sliders) && !ray_reconstruction));
  const bool bounce_pt_full = bounce_pt && internal::bounce_pt_full.load(std::memory_order_relaxed);
  const bool restir_pt = unified || bounce_pt_full;  // it makes the bounced light: the rows ReSTIR GI has for it stand still
  // The shine, mirrors and water in ReSTIR PT's paths [NV: RTXDI FullSample: no reflection pass beside them], for Ray Reconstruction or NRD. NRD
  // gets shine and matte light apart, the shine without its colour, so only with NVIDIA's Shine on Rough Surfaces, which has one (dlaa_helper
  // rt_d3d12 `lobes_sent`); AMD's Ray Regeneration cleans the separate reflection rays.
  const bool reflections_unified = unified && (ray_reconstruction || (NrdChosen(sliders) && sliders.reflection_material == 0.f)) && sliders.reflections != 0.f
                                   && sliders.unified_reflections == 0.f && internal::WholeReflections();
  // The Rays step as NVIDIA's one ray: no surface past the first, the hit's own light and its one ray to the sky.
  const bool one_ray = PathsTraced(sliders) && sliders.light_bounce != 2.f;
  // Rays a Pixel: the picture is at the render size until DLSS, nothing traced can be kept finer than that: each render pixel
  // traces more rays instead, each from its own spot of it. Match Output: those of the output pixels it stands for (at most
  // 8), as many on screen as at DLAA (ATN: RR Performance's 1080p rays looked noisy at 4K).
  const float render_scale = (game_render_scale > 0.f) ? game_render_scale : feature_settings::RenderScale(aa);
  const auto density = static_cast<uint32_t>(
      (sliders.output_rays == 1.f) ? std::clamp(std::lround(1.f / (render_scale * render_scale)), 1l, 8l)
                                   : std::clamp(std::lround(sliders.output_rays), 1l, 8l));
#if defined(RT_LIGHT_LIST)
  // Real torches: where the helper lights them.
  const bool torch_real = sliders.torch_light == 0.f && (sliders.torch_di != 0.f || unified);
#endif
  const auto sharc_form = static_cast<uint32_t>(std::clamp(static_cast<int>(sliders.sharc_form), 0, 2));
  const auto rays_of = [density](float on) { return (on != 0.f) ? density : 1u; };
  // Smoke Light's step: the row's own, or what the helper calls Auto on this card (0 until its first trace said so).
  uint32_t smoke_light = 0;
  if (internal::smoke_light_installed && sliders.sun_shadows != 0.f && dlaa) {
    if (sliders.smoke_light >= 2.f) {
      smoke_light = static_cast<uint32_t>(sliders.smoke_light) - 1;
    } else if (sliders.smoke_light == 1.f && dlaa_bridge::bridge.shared != nullptr) {
      smoke_light = dlaa_bridge::bridge.shared->rt_volume_auto;
    }
  }
  // Both forms: the split's sky is the environment along the pixel's one random wave: a river's rays bring theirs only whole.
  const bool far_water = internal::WholeReflections() && sliders.far_water != 0.f && sliders.reflections != 0.f && sliders.water_reflections != 0.f && dlaa;
  Settings settings = {
      .sun_shadows = sliders.sun_shadows != 0.f && dlaa,
      .ambient_occlusion = sliders.ambient_occlusion != 0.f && dlaa && !path_ambient,
      .ambient_range = sliders.ambient_range,
      .ambient_nrd_range = sliders.ambient_nrd_range != 0.f,
      .ambient_rays = static_cast<uint32_t>(sliders.ambient_rays) * rays_of(sliders.rays_ambient),
      // Effects at Output Resolution: every pixel each frame from one step of 2 down (as many rays on screen as at 100%;
      // with Rays a Pixel the rays make up for it).
      .ambient_quarter = sliders.ambient_quarter == 1.f && (rays_of(sliders.rays_ambient) > 1u || frame_history::EffectSteps() < 1.f),
      .ambient_half = sliders.ambient_quarter == 2.f,
#if defined(RENODX_TW_TRACED_GI_FORM)
      .ambient_indirect_alone = sliders.ambient_form != 0.f,
#endif
      .sun_softness = sliders.sun_softness,
      .light_size = sliders.light_softness,
      .shadow_rays = rays_of(sliders.rays_shadows),
      .light_glow = sliders.light_glow,
      .smoke_light = smoke_light,
      .light_bounce = sliders.light_bounce != 0.f && bounce,
      .light_bounce_rays = std::min(static_cast<uint32_t>(sliders.light_bounce_rays) * rays_of(sliders.rays_paths), 16u),
#if defined(RENODX_TW_TRACED_GI_FORM)
      .light_bounce_range = LIGHT_RANGE_METRES[std::clamp(static_cast<int>(sliders.unified_range), 0, 3)],
      .bounce_camera_range = sliders.bounce_camera_range,
#else
      .light_bounce_range = sliders.light_bounce_range,
#endif
      .light_bounce_resolution = sliders.light_bounce_resolution,
      .path_tracing = PathsTraced(sliders) && bounce,
      // ReSTIR PT's own row: its paths take no light off the screen, so each surface more adds light everywhere. The other paths' 3 is
      // RTX Remix's Ultra, 4 indirect bounces [NV: dxvk-remix rtx_options.cpp:491]; 4 is no program's step [NV: up to 15, rtx_options.h:806].
      .path_bounces = restir_pt ? static_cast<uint32_t>(std::clamp(sliders.unified_bounces, 1.f, 3.f))
                              : (one_ray ? 0u : static_cast<uint32_t>(std::clamp(sliders.path_bounces, 0.f, 4.f))),
      .path_one_ray = one_ray,
      .path_ambient = path_ambient,
#if defined(RENODX_TW_TRACED_GI_FORM)
      // The sky is the game's own ambient light, known from the first sun draw on: nothing to learn from the view first
      // (rt_core.hpp TraceLightBounce), as NVIDIA's rays read their sky map from the first frame [NV: RTXPT 1.9.0 IntroSample/RTGI.hlsl:153-157].
      .path_kept_cube = true,
      .sky_picture = sliders.sky_light != 0.f && path_ambient,
#else
      .path_kept_cube = sliders.path_kept_cube != 0.f,
#endif
      .reflections = sliders.reflections != 0.f && dlaa,
      .specular_occlusion = sliders.specular_occlusion != 0.f && dlaa,
      .water_reflections = sliders.water_reflections != 0.f,
      .reflection_samples = reflections_unified ? 1u : (static_cast<uint32_t>(sliders.reflection_samples) * rays_of(sliders.rays_reflections)),
      .reflection_reuse = !internal::WholeReflections() && sliders.reflection_reuse == 1.f && sliders.light_bounce == 2.f && !restir_pt,
      .water_steady = sliders.water_steady != 0.f && !reflections_unified,
      .reflection_fog = sliders.reflection_fog != 0.f && !internal::host.fog_numbers.empty(),
      // Not in the shared paths: their water's layer is told by the guide's own roughness (dlaa_helper/rt_pt_water.hlsl WATER_GUIDE_ROUGHNESS).
      .water_soft = sliders.water_soft != 0.f && sliders.reflections != 0.f && sliders.water_reflections != 0.f && dlaa && !reflections_unified,
      .far_water = far_water,
      .flat_water = far_water && sliders.far_water == 2.f,
      // The lobe follows the sky's cube, not the host: a frame without it is the split's on today's lobe.
      .reflection_squared_lobe = internal::whole_ready.load(std::memory_order_relaxed),
      .reflection_graze = sliders.reflection_graze != 0.f && !reflections_unified,
      .reflection_material = sliders.reflection_material == 0.f,
      .reflection_limit = (reflections_unified || internal::host.ground_colour.empty())
                              ? 0u
                              : static_cast<uint32_t>(std::lround(((sliders.reflection_limit_test > 0.f) ? std::min(sliders.reflection_limit_test, 1.f)
                                                                                                         : REFLECTION_LIMITS[static_cast<size_t>(std::clamp(sliders.reflection_limit, 0.f, 2.f))])
                                                                  * 255.f)),
      .reflection_faint = static_cast<uint32_t>(std::clamp(sliders.reflection_faint, 0.f, 2.f)),
      // Ray-traced sun shadows are every shadow: the point lights' too (games whose light draws InstallPointLights hooks),
      // the game's sun shadow maps not drawn (games that InstallShadowsOnly). ReSTIR PT takes the torches whatever Shadows says:
      // its paths know no other torch light [NV: RTXDI FullSample App/SceneRenderer.cpp:1476: every light, every frame].
      .local_lights = (sliders.local_lights != 0.f && sliders.sun_shadows != 0.f && dlaa) || unified,
#if defined(RT_LIGHT_LIST)
      // Torches on surfaces by rays are NVIDIA's alone here: Path-Traced Torch Light, or ReSTIR PT. Off, the game lights them itself; fog
      // and smoke keep theirs.
      .torches_on_surfaces = sliders.torch_di != 0.f || unified,
      .light_count = dlaa_bridge::RT_ALL_LIGHTS,  // the nearest, for the smoke and the stand-in (dlaa_helper rt_d3d12.hpp EnsureDi)
      .light_range = 0.f,
      .all_lights = true,  // [NV: RTXDI FullSample SceneRenderer.cpp:1472-1480 PrepareLights: every light, every frame]
#else
      .light_count = dlaa_bridge::RT_MAX_LIGHTS << std::clamp(static_cast<int>(sliders.light_count), 0, 2),
      .light_range = sliders.light_range,
#endif
      // While paths run, the glow of a cloth's far side is all the sun it passes on: a straight ray beside it counts it twice
      // [NV: RTXPT AlphaTestVisibilityRay; vk_gltf_renderer pathtrace_functions.h.slang]. Without paths, RTXDI's straight ray
      // [NV: RTXDI FullSample RAB_RTShaders.hlsli ConsiderTransparentMaterial]. [OURS OP-683: one condition decides between the two. Each of those
      // programs has one form alone; RTX Remix has both in one picture, its straight part a stand-in of at most .029 (a437ee8).]
      .coloured_shadows = sliders.coloured_shadows != 0.f && internal::ambient_cube != 0 && internal::ThinInScene() && !(PathsTraced(sliders) && bounce),
      .grass_sway = sliders.grass_sway != 0.f,
      .grass_every_ray = sliders.grass_every_ray != 0.f,
      .sway_range = sliders.sway_range,
      .sway_off_screen = sliders.sway_off_screen != 0.f,
      .trees_sway = sliders.trees_sway != 0.f,
      .fast_leaves = sliders.fast_leaves != 0.f,
      // Pixels past Grass Ray Tracing Range trace without grass too: past it there is none, and their grass rays met nothing
      // at full cost (harness at 4K, high camera, 60 m: trace 2.42-2.50 ms without, 2.02-2.14 with the cut alone, 1.89-1.95
      // with this).
      .grass_shadow_range = (sliders.grass_range > 0.f && (sliders.grass_shadow_range <= 0.f || sliders.grass_range < sliders.grass_shadow_range))
                                ? sliders.grass_range
                                : sliders.grass_shadow_range,
      .grass_range = sliders.grass_range,
      .grass_fade = sliders.grass_fade / 100.f,
      .units_range = sliders.units_range,
      .batched_units = sliders.batched_units != 0.f,
      .smoke_fast_build = sliders.smoke_fast_build != 0.f,
      .tlas_fast_build = sliders.tlas_fast_build != 0.f,
      .river_real_water = sliders.river_mirror != 0.f,
      .path_ser = sliders.path_ser != 0.f,
      .sharc = SHARC_READY && sliders.sharc != 0.f,
      // The guide's form [NV: SHARC AGENTS.md:309, :312; docs\Integration.md:173] and RTXPT's [NV: RTXPT Rtxpt\Sharc\SharcIntegration.h:45-46;
      // Shaders\Bindings\SharcBindings.hlsli:23-26] have a size, a depth and a path a block of their own; RTX Remix's takes the rows.
      .sharc_form = sharc_form,
      .sharc_depth_3 = std::array{sliders.sharc_depth != 0.f, false, true}[sharc_form],
      .sharc_scene_scale = SharcSceneScale(std::array{sliders.sharc_detail, 2.f, 0.f}[sharc_form]),
      .sharc_leaves = sharc_form == 0 && sliders.sharc_leaves != 0.f,
      .sharc_records = (sharc_form == 0) ? std::array{32768u, 65536u, 0u}[std::clamp(static_cast<int>(sliders.sharc_updates), 0, 2)] : 0u,
      .reuse_balanced = static_cast<uint32_t>(std::clamp(sliders.reuse_balanced, 1.f, 2.f)),
#if !defined(RT_LIGHT_LIST)
      .light_importance = sliders.light_importance != 0.f,
      .light_steady = sliders.light_steady != 0.f,
#endif
      // NVIDIA's one ray lights every hit with a lamp, whatever the paths' row says [NV: RTXPT IntroHitLighting.hlsli:53-81]. The row is a
      // part of ReSTIR PT too: of the reflections' own rays beside it, and of the paths that stand in for it until it runs.
      .path_torch_light = sliders.path_torch_light != 0.f || one_ray || unified,
      .path_short_range = !one_ray && sliders.path_short_range != 0.f && !restir_pt,
      .torch_di = sliders.torch_di != 0.f || unified,
      .keep_last_scene = sliders.keep_last_scene != 0.f,
      .torch_quality = static_cast<uint32_t>(std::clamp(static_cast<int>(sliders.torch_quality), 0, 4)),
      .torch_lists = static_cast<uint32_t>(std::clamp(sliders.torch_lists, 0.f, 2.f)),
#if defined(RT_LIGHT_LIST)
      .torch_real = torch_real,
      .torch_brightness = std::clamp(sliders.torch_brightness / 100.f, 0.25f, 4.f),
#endif
      .unified = unified,
      .unified_quality = std::array<uint32_t, 3>{1u, 0u, 2u}[std::clamp(static_cast<int>(sliders.unified_quality), 0, 2)],
      .unified_range = static_cast<uint32_t>(std::clamp(static_cast<int>(sliders.unified_range), 0, 3)),
      .no_caustics = sliders.no_caustics != 0.f,
      // [NV: RTX Remix a437ee8 rtx_options.cpp:434, :492, :514: straight through at Low, Medium and High, a surface at Ultra]
      .water_bent = (sliders.water_in_light == 0.f) ? (sliders.unified_quality >= 2.f) : (sliders.water_in_light >= 2.f),
      .pt_fallback = (sliders.pt_fallback == 0.f) ? (sliders.unified_quality < 1.f) : (sliders.pt_fallback < 2.f),
      .reflections_unified = reflections_unified,
      .bounce_pt = bounce_pt,
      .bounce_pt_full = bounce_pt_full,
      // A page's preset can set it where no fog is hooked: nothing would read the trace.
      .fog_shadows = sliders.fog_shadows != 0.f && dlaa && internal::fog_shadows_installed,
      .fog_light = sliders.fog_light != 0.f && dlaa && internal::host.fog_march,
      // Its row is hidden where the card has none: a saved Off, which only makes cut-outs in motion solid there, could not be undone.
      .micromaps = sliders.micromaps != 0.f || dlaa_bridge::CardRefuses(dlaa_bridge::RT_DI_OK_NO_MICROMAPS),
      .gpu_micromaps = sliders.gpu_micromaps != 0.f,
      .smoke_shadows = sliders.smoke_shadows != 0.f && sliders.sun_shadows != 0.f && dlaa && internal::smoke_shadows_installed,
      .smoke_quality = static_cast<uint32_t>(sliders.smoke_quality),
      // NRD beside AMD's: it draws until AMD's picture may be shown, and where AMD's can not run.
      .nrd = ray_regeneration::Chosen(sliders.denoiser, sliders.denoiser_fsr) != ray_regeneration::DENOISER_BUILT_IN,
      // As the page shows it: NRD cleans too where the helper refused the chosen Ray Reconstruction.
      .nrd_exact = sliders.nrd_exact != 0.f && NrdChosen(sliders) && (!ray_reconstruction || dlaa_bridge::bridge.rr_refused),
      .ray_regeneration = ray_regeneration::row != nullptr && dlaa_bridge::gpu_vendor.load(std::memory_order_relaxed) == ray_regeneration::AMD_VENDOR
                          && static_cast<int>(sliders.denoiser_fsr) == ray_regeneration::DENOISER_RAY_REGENERATION,
      .faster_ao = sliders.faster_ao != 0.f,
      .ray_reconstruction = ray_reconstruction,
      .guides_rewritten = ray_reconstruction && !anti_aliasing::last_guides_shader.empty()
                          && (anti_aliasing::LastGuidesAsked().fogged || anti_aliasing::LastGuidesAsked().gray),
#if defined(RENODX_TW_TRACED_GI_FORM)
      // Before the tone mapper, RTXPT's place: behind its curve the untraced pixels and the others' scale no longer meet in the mean.
      .preset_paths = sliders.paths_by_dlss != 0.f && ray_reconstruction && !one_ray && anti_aliasing::internal::BeforeToneMap(feature_settings::AaSettings(aa)),
#endif
      .start_past = sliders.start_past != 0.f,
      .smooth_edges = static_cast<uint32_t>(sliders.smooth_edges),
      .shadows_only = sliders.sun_shadows != 0.f && dlaa,
      .debug_view = static_cast<uint32_t>(sliders.debug_view),
      .scene_test = ((sliders.debug_view != 0.f) ? static_cast<uint32_t>(sliders.scene_test) : 0u),
      .debug_log = sliders.debug_log != 0.f,
      .sprite_shadows = sliders.sprite_shadows != 0.f,
      .sprite_every_ray = sliders.sprite_shadows == 2.f,
      .far_tree_shadows = sliders.far_tree_shadows != 0.f,
#ifdef TWATTILA_HIT_MATERIALS
      .far_tree_species = sliders.far_tree_shadows == FAR_TREES_EVERY_RAY && FarTreesAtEveryRay(),
#endif
      .keep_seen_casters = sliders.keep_seen_casters != 0.f,
  };
  // The cloth one looks at is lit from both its sides by its material, whether the sun also goes straight through it (coloured_shadows) or not
  // [NV: RTXPT 303b408 BxDF.hlsli:845-846]. In the game's own shadow map cloth shadows its other side whole: only with the rays' shadows alone.
  settings.sun_through_sheets = settings.shadows_only && internal::ambient_cube != 0 && internal::ThinInScene() && screen_space_shadows::SheetsSplit();
#if !defined(RENODX_TW_TRACED_GI_FORM)
  // Alone it would start the whole ray tracing for itself: off then, the game's look (RaysBesideSpecularOcclusion).
  settings.specular_occlusion = settings.specular_occlusion && RaysBesideSpecularOcclusion(settings);
#endif
  settings.lights_collected = settings.local_lights || bounce_pt_full || (PATH_TORCHES_ALONE && settings.path_tracing && settings.path_torch_light);
  // Without the rays' reflections, whose lobe comes first, the guides tell Ray Reconstruction the roughness real torches shine by
  // (tw_point_light.hlsli TwPointLightNvidiaShine) [NV: DLSS-RR guide 3.4.4: the surface's linear roughness].
  settings.reflection_squared_lobe = settings.reflection_squared_lobe
                                     || (settings.torch_real && settings.local_lights && !settings.reflections && dlaa_bridge::bridge.reconstructing && internal::TorchShines());
#if defined(RENODX_TW_TRACED_GI_FORM)
  // The occlusion of the screen's reflections, while the paths bring the sky and no AO is drawn; the rays' own need none once they stand whole. No
  // setting [NV: RTXPT 1.9.0 IntroSample.cpp:172, IntroSampleUI.cpp:50 and :394; DeferredLightingCombine.hlsl:82-87, always whole].
  settings.specular_occlusion = path_ambient && !(settings.reflections && settings.reflection_squared_lobe);
#endif
  return settings;
}

// What the anti-aliasing's bridge makes for these settings: the ray tracing textures, the G-buffer guides (the paths read
// them) and the reflections' textures.
inline void Configure(const Settings& settings, anti_aliasing::Settings* aa) {
  aa->ray_tracing = RaysBesideSpecularOcclusion(settings) || settings.specular_occlusion;
  // Ray Reconstruction only with rays to denoise: without them DLSS's usual model (ATN 2026-11-01). The fog's shadows alone light
  // no surface (Settings::cheap_fog_alone).
  aa->ray_reconstruction = aa->ray_reconstruction && aa->ray_tracing && !internal::CheapFogAlone(settings);
  aa->ray_traced_guides = settings.path_tracing || settings.reflections || settings.specular_occlusion;
  // The guides at the trace point, at every method (d_r1994 4.2 step 0). By the rows alone: whether Ray Reconstruction denoises is known only
  // at the trace (NrdAsked), so both ways are asked.
  aa->trace_guides = internal::TraceTakesGuides(settings, settings.nrd, false) || internal::TraceTakesGuides(settings, settings.nrd, settings.ray_reconstruction);
  aa->ray_traced_reflections = settings.reflections || settings.specular_occlusion;
  aa->whole_reflections = settings.reflections && internal::WholeReflections();
  aa->sky_picture = settings.sky_picture;
  // With the reflections whatever the row says, so that it makes no new textures; else for the haze on the Light Bounce's paths.
  aa->fog_sky = !internal::host.fog_numbers.empty() && (aa->whole_reflections || (settings.light_bounce && settings.reflection_fog));
  aa->shine_marks = anti_aliasing::SHINE_MARKS_NONE;
  if (aa->whole_reflections && settings.reflection_squared_lobe) {
    constexpr std::array NVIDIA_MARKS = {anti_aliasing::SHINE_MARKS_NVIDIA, anti_aliasing::SHINE_MARKS_FAINT, anti_aliasing::SHINE_MARKS_SHARE};
    aa->shine_marks = (settings.reflection_material ? NVIDIA_MARKS[settings.reflection_faint] : anti_aliasing::SHINE_MARKS_GAME);
  }
  const bool unified_nrd = settings.nrd && settings.unified;  // by the rows alone, as trace_guides
  aa->torch_di = settings.torch_di && settings.local_lights;
  aa->sun_share = aa->torch_di && settings.unified && settings.sun_shadows && internal::SunInMemory();
  aa->sun_share_tint = aa->sun_share && (settings.coloured_shadows || settings.sun_through_sheets);
  // With every denoiser [NV: RTXPT 303b408 Rtxpt\Sample.cpp:2271]. Read only where a game hands its tone mapper's points over (anti_aliasing.hpp
  // SceneReaders::exposure_shader): Attila 64 and Thrones, both {black, white}.
  aa->middle_grey = settings.path_tracing || settings.reflections || aa->torch_di;
  // Smoke Shadows by rays, or by the smoke's map alone (its particles streamed): the fog takes its smoke from a map of its own.
  // None at Rays: Maximum, whose fog takes the rays too.
  aa->fog_smoke = settings.fog_shadows && ((settings.smoke_shadows && settings.smoke_quality < SMOKE_QUALITY_MAXIMUM) || settings.stream_particles)
                  && internal::fog_smoke != nullptr;
  // Whatever compares with last frame's places: the paths, the reflections, the ambient occlusion's and the local lights' own memory.
  // The water's reflections write places of their own (Reflections).
  const bool keeps_places = settings.path_tracing || settings.reflections || settings.specular_occlusion || settings.ambient_occlusion
                            || settings.local_lights;
  aa->places = keeps_places ? ((settings.reflections && settings.water_reflections) ? 3u : 2u) : 1u;
  aa->fog_march = settings.fog_shadows && settings.fog_light;
  aa->bodies = settings.unified || settings.bounce_pt;  // ReSTIR PT keeps its paths on what moves
  // Torch light for smoke, in cells of the last trace's render size: another size makes the set again. With the inputs at the render
  // size, in cells of the frame to come (anti_aliasing PrepareBridge).
  aa->volume_cells = {};
  aa->volume_quality = (internal::StoresSmokeLight(settings) ? settings.smoke_light : 0u);
  if (internal::StoresSmokeLight(settings)) {
    const std::shared_lock lock(internal::runtime.mutex);
    if (const auto [across, down] = internal::runtime.traced_size; across != 0) {
      aa->volume_cells = dlaa_bridge::VolumeCells(settings.smoke_light, across, down);
    }
  }
  // Without that store the sun's share for smoke gets one of its own.
  aa->volume_sun = internal::smoke_light_installed && internal::StoresSmokeSun(settings) && aa->ray_tracing && !internal::StoresSmokeLight(settings);
  // The Light Bounce through rays: at their own resolution, no Checkerboard; per pixel on the clamped request above, and with ReSTIR
  // PT cleaned by NRD: the helper runs it at a texel a render pixel alone. Its denoiser or its own memory refused, ReSTIR GI goes on at the
  // player's own resolution [OURS OP-294].
  const bool pair_refused = [] {
    const std::shared_lock lock(internal::runtime.mutex);
    return internal::PairRefused();
  }();
  const bool mode_at_every_pixel = unified_nrd && !pair_refused && internal::bounce_pt_full.load(std::memory_order_relaxed);
#if defined(RENODX_TW_TRACED_GI_FORM)
  // Refused on this card, DLSS runs without it: the player's own resolution, as with any other upscaler.
  const bool reconstructs = aa->ray_reconstruction && !dlaa_bridge::bridge.rr_refused;
#else
  const bool reconstructs = aa->ray_reconstruction;
#endif
  light_bounce::SetRayTraced(settings.light_bounce, settings.light_bounce_resolution, settings.path_tracing,
                             RayTracedLightBouncePerPixel(reconstructs || mode_at_every_pixel) || settings.bounce_pt_full);
  aa->water_roughness =
      settings.water_soft ? (settings.reflection_squared_lobe ? WATER_SOFT_ROUGHNESS_SQUARED : WATER_SOFT_ROUGHNESS) : 0.f;
  aa->water_lobe = settings.far_water;
  aa->vertex_rows = internal::VertexRows();
  // As the helper's lobe (rt_d3d12.hpp: PATH_SQUARED_LOBE with reflections only).
  aa->reflection_squared_lobe = settings.reflection_squared_lobe && (settings.reflections || settings.screen_chain || settings.torch_real);
  // Neither reflections nor real torches: the guides tell Ray Reconstruction the width of the highlight the game's own look gives the
  // torches [NV: DLSS-RR guide 3.4.4: the surface's linear roughness; RTXDI FullSample PT/FinalShading.hlsl:206, the one it shades by].
  aa->game_shine = settings.local_lights && !settings.reflections && !aa->reflection_squared_lobe && dlaa_bridge::bridge.reconstructing;
#if defined(RENODX_TW_TRACED_GI_FORM)
  // Nor any light of ours that shines: the surface's own roughness (GlossRoughness). The other lobe is as wide as the rays that are drawn from it
  // and says 0.32 for all that is rougher [NV: DLSS-RR guide 310.9.16 3.4.4].
  aa->reflection_squared_lobe = aa->reflection_squared_lobe || (!settings.reflections && !aa->game_shine && dlaa_bridge::bridge.reconstructing);
#endif
}

// The TW games' view: DLAA's (anti_aliasing.hpp); a rigid draw DLAA's motion saw moving stays out of the scene.
inline const Host TW_HOST = {
    .camera = [](ID3D11Buffer* buffer, Camera* camera) {
      anti_aliasing::internal::Camera main;
      if (!anti_aliasing::MainCamera(buffer, &main)) return false;
      *camera = {
          .view_projection = main.view_projection,
          .inverse_view_projection = main.inverse_view_projection,
          .position = main.position,
          .jitter_clip = main.jitter_clip,
      };
      return true;
    },
    .render_size = anti_aliasing::RenderSize,
    .guides_written = anti_aliasing::GuidesWritten,
    .moving = [](ID3D11Buffer* index_buffer, UINT index_offset, const renodx::utils::command_action::DrawArguments& arguments) {
      return object_motion::MovingMesh(object_motion::MeshKey(index_buffer, index_offset, arguments));
    },
    .moving_indexed = [](ID3D11Buffer* index_buffer, UINT index_offset, const renodx::utils::command_action::DrawIndexedArguments& arguments) {
      return object_motion::MovingMesh(object_motion::MeshKey(index_buffer, index_offset, arguments));
    },
    .body_record = object_motion::TakeBodyRecord<renodx::utils::command_action::DrawArguments>,
    .body_record_indexed = object_motion::TakeBodyRecord<renodx::utils::command_action::DrawIndexedArguments>,
    .moving_known = object_motion::Active,
    .main_view = frame_history::MainViewport,
    .rewrite_guides = anti_aliasing::RewriteGuides,
    .trace_guides = anti_aliasing::TraceGuides,
#if __has_include(<embed/rt_light_table.h>)
    .light_table_code = __rt_light_table,
#endif
#if __has_include(<embed/rt_positions_eye.h>)
    .positions_code = __rt_positions_eye,  // a game without the shader keeps rt_positions
#endif
#if defined(_WIN64) && __has_include(<embed/rt_smoke_cards.h>)
    .smoke_cards_code = __rt_smoke_cards,  // Attila's: no other game's stream holds the cards
#endif
};

namespace internal {
// A reflection pass OnReflectionDraw hooks ran (Attila's shaders: Ray-Traced Water Reflections shown).
static bool water_pass = false;
// The rays' reflections are bound in the reflection pass between OnReflectionDraw and OnReflectionDrawn.
static bool pass_reflected = false;
#if defined(RENODX_TW_TRACED_GI_FORM)
// The game's AO view and sampler during a light draw without them (OnTorchAmbientDraw, the immediate context's thread).
static struct {
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11SamplerState> sampler;
} torch_ambient_kept;
#endif
static ComPtr<ID3D11UnorderedAccessView> hit_distance_target;  // that draw's (OnReflectionDraw)

#if defined(RENODX_TW_TRACED_GI_FORM)
// Our AO (the rays', else GT-VBAO) on the marched reflections' environment alone, not on what a reflection met [NV: RTXPT 1.9.0
// IntroSample/DeferredLightingCombine.hlsl:82-87]: at t46, where BindReflections left it empty, as the specular occlusion (every build of the
// game's reflection pass dims its environment by it and leaves its own AO out). The main view's pass, at the scene's size or at half of it
// (its g_buffers_scale). The rays' also where the sun draws read it (OnSunDraw). Only where the pass itself mixes
// what was met into its picture (the game's march, before the game's blurs); not with ssr_nvidia.hpp's (PrepareReflectionDraw).
inline void BindAmbientOnEnvironment(ID3D11DeviceContext* native) {
  if (!frame_history::MainOrHalfViewport(native)) return;
  ComPtr<ID3D11ShaderResourceView> specular_occlusion;
  native->PSGetShaderResources(46, 1, specular_occlusion.GetAddressOf());
  if (specular_occlusion) return;
  {
    const std::shared_lock lock(runtime.mutex);
    if (!runtime.settings.ambient_indirect_alone) return;
    ID3D11ShaderResourceView* const traced =
        ((runtime.ambient_frame == runtime.frame || runtime.combined_frame == runtime.frame) ? TracedAmbient() : nullptr);
    if (traced != nullptr) {
      native->PSSetShaderResources(46, 1, &traced);
      return;
    }
  }
  // Without this module's lock: it takes the AO pass's own.
  if (const auto drawn = ao_pass::GtvbaoView(native); drawn) {
    native->PSSetShaderResources(46, 1, drawn.GetAddressOf());
  }
}
#endif
// The game has sprite soldiers in its scene shaders (Sprite Soldier Shadows shown).
static bool sprite_shadows_installed = false;
static bool far_tree_shadows_installed = false;
}  // namespace internal

// The game's reflection pass (environment_specular_light, Attila's shaders: Attila, Thrones), before its draws: the
// ray-traced reflections (the water's from its own surface: the depth-stencil the draw reads its stencil from at t8;
// their hits' light: the light buffer it reads at t6),
// and the screen-space march's pyramid and resolve (ssr_hiz.hpp) for what keeps the march (everything without them;
// with them water, with Ray-Traced Water Reflections off), its hits asked for where Ray Reconstruction runs. True: draw.
// `screen_chain`: NVIDIA's screen-space reflections (ssr_nvidia.hpp) in the march's place where their row is on.
inline bool PrepareReflectionDraw(reshade::api::command_list* cmd_list, [[maybe_unused]] bool screen_chain) {
  internal::water_pass = true;
  ComPtr<ID3D11ShaderResourceView> depth_stencil;
  ComPtr<ID3D11ShaderResourceView> light_buffer;
  ComPtr<ID3D11ShaderResourceView> environment;
  if (auto* native = internal::NativeContext(cmd_list); native != nullptr) {
    ComPtr<ID3D11ShaderResourceView> depth;
    native->PSGetShaderResources(ssr_hiz::internal::DEPTH_SLOT, 1, depth.GetAddressOf());
    anti_aliasing::KeepReflectionDepth(depth.Get());
    native->PSGetShaderResources(4, 1, environment.GetAddressOf());
    native->PSGetShaderResources(6, 1, light_buffer.GetAddressOf());
    native->PSGetShaderResources(8, 1, depth_stencil.GetAddressOf());
    // The colour of the ground under the horizon into the sun texture, for the reflections past Settings::reflection_limit (rt_ground.cs_5_0.hlsl):
    // of the map this pass is about to read, bound with its lighting buffer. Once a frame, in front of the frame's one request (Reflections).
    {
      auto& runtime = internal::runtime;
      const std::unique_lock lock(runtime.mutex);
      const auto& bridge = dlaa_bridge::bridge;
      auto& objects = runtime.objects;
      const bool asked = runtime.settings.reflections && runtime.settings.reflection_limit != 0 && bridge.ray_tracing && bridge.rt_sun.uav
                         && runtime.traced_frame == runtime.frame && runtime.reflected_frame != runtime.frame;
      if (asked && !objects.ground_colour_shader) {
        ComPtr<ID3D11Device> device;
        native->GetDevice(device.GetAddressOf());
        device->CreateComputeShader(internal::host.ground_colour.data(), internal::host.ground_colour.size(), nullptr, objects.ground_colour_shader.GetAddressOf());
      }
      if (asked && objects.ground_colour_shader) {
        ComPtr<ID3D11Buffer> lighting;
        ComPtr<ID3D11ShaderResourceView> map;
        native->PSGetConstantBuffers(1, 1, lighting.GetAddressOf());
        native->PSGetShaderResources(5, 1, map.GetAddressOf());
        D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
        if (map) map->GetDesc(&view);
        if (!lighting || view.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) {
          map.Reset();  // the shader then marks it as missing
          if (!std::exchange(runtime.ground_missing_logged, true)) {
            renodx::utils::log::w("[Total War] Ray-traced reflections: the game's map from above is missing: rough surfaces reflect the sky alone.");
          }
        }
        const internal::ComputeState kept(native);  // the shader, b0, t0, t1, u0, u1
        ComPtr<ID3D11Buffer> game_third;
        ComPtr<ID3D11ShaderResourceView> game_seventh;
        native->CSGetConstantBuffers(2, 1, game_third.GetAddressOf());
        native->CSGetShaderResources(6, 1, game_seventh.GetAddressOf());
        dlaa_bridge::BeforeSharedWrites(native);
        native->CSSetConstantBuffers(2, 1, lighting.GetAddressOf());
        native->CSSetShaderResources(6, 1, map.GetAddressOf());
        native->CSSetUnorderedAccessViews(0, 1, bridge.rt_sun.uav.GetAddressOf(), nullptr);
        native->CSSetShader(objects.ground_colour_shader.Get(), nullptr, 0);
        native->Dispatch(1, 1, 1);
        native->CSSetConstantBuffers(2, 1, game_third.GetAddressOf());
        native->CSSetShaderResources(6, 1, game_seventh.GetAddressOf());
      }
    }
  }
  const bool reflected = BindReflections(cmd_list, false, true, depth_stencil.Get(), light_buffer.Get(), environment.Get());
  bool water_traced = false;
  {
    const std::unique_lock lock(internal::runtime.mutex);
    water_traced = internal::runtime.water_traced;
  }
  internal::pass_reflected = reflected;
  // OnReflectionDrawn's target, where the march's hits become Ray Reconstruction's distances (they need its shader).
  const auto& bridge = dlaa_bridge::bridge;
  internal::hit_distance_target = ((bridge.reconstructing && !ssr_hiz::hit_distance_shader.empty()) ? bridge.rr_hit_distance.uav : nullptr);
#if defined(RENODX_TW_TRACED_GI_FORM)
  const uint32_t form = ReflectionForm();
  if ((form & 1u) != 0u) {
    ssr_nvidia::HoldRays(cmd_list, (anti_aliasing::internal::water_lobe != nullptr ? anti_aliasing::internal::water_lobe() : nullptr));
  }
  if (screen_chain && !(reflected && water_traced)
      && ssr_nvidia::OnReflectionDraw(cmd_list, internal::hit_distance_target != nullptr, form)) {
    // The AO stays in the pass's factor: the game's second blur dims the blurred environment by it at the pixel and lays what was met over
    // that [NV: RTXPT 1.9.0 IntroSample/DeferredLightingCombine.hlsl:82-87: the environment at its rough mip x the pixel's AO, then the
    // lerp]. At t46 it would be inside that blur.
    return true;
  }
  // The game's march mixes what it met into the picture before the blurs: the AO goes on the environment before it. (The rays'
  // reflections take no AO already.)
  if (auto* native = internal::NativeContext(cmd_list); native != nullptr && !reflected) {
    internal::BindAmbientOnEnvironment(native);
  }
#endif
  return ssr_hiz::OnReflectionDraw(cmd_list, ssr_hiz::internal::DEPTH_SLOT, !(reflected && water_traced),
                                   internal::hit_distance_target != nullptr);
}

inline bool OnReflectionDraw(reshade::api::command_list* cmd_list) {
  return PrepareReflectionDraw(cmd_list, false);
}

#if defined(RENODX_TW_TRACED_GI_FORM)
// The same pass under the game's MSAA (no rays, no march of ours there): GT-VBAO on its environment alone, unbound after its draws.
inline bool OnMultisampledReflectionDraw(reshade::api::command_list* cmd_list) {
  BindReflections(cmd_list, false, false);
  if (auto* native = internal::NativeContext(cmd_list); native != nullptr) {
    internal::BindAmbientOnEnvironment(native);
  }
  return true;
}

inline void OnMultisampledReflectionDrawn(reshade::api::command_list* cmd_list) {
  BindReflections(cmd_list, false, false);
}
#endif

// After its draws: the views unbound, the screen-space march's resolve when it ran, and its hits as Ray Reconstruction's
// specular hit distance (the rays' own kept where they reflect).
inline void OnReflectionDrawn(reshade::api::command_list* cmd_list) {
  auto& bridge = dlaa_bridge::bridge;
  const ComPtr<ID3D11UnorderedAccessView> hit_distance = std::move(internal::hit_distance_target);
  // The target is shared with the helper: only a pass that marched writes it.
  bool hits_asked = ssr_hiz::HitsAsked();
#if defined(RENODX_TW_TRACED_GI_FORM)
  hits_asked = hits_asked || ssr_nvidia::HitsAsked();
#endif
  if (hit_distance && hits_asked) {
    if (auto* native = internal::NativeContext(cmd_list); native != nullptr) {
      dlaa_bridge::BeforeSharedWrites(native);
    }
  }
  const bool keep_rays = internal::pass_reflected && bridge.hit_distance_written;
  bool hits_written = ssr_hiz::OnReflectionDrawn(cmd_list, hit_distance.Get(), keep_rays, bridge.roughness.srv.Get());
#if defined(RENODX_TW_TRACED_GI_FORM)
  hits_written = ssr_nvidia::OnReflectionDrawn(cmd_list, hit_distance.Get(), bridge.roughness.srv.Get(), keep_rays) || hits_written;
#endif
  if (hits_written) {
    bridge.hit_distance_written = true;
    bridge.hit_distance_filled = false;
  }
  BindReflections(cmd_list, false, false);
}

namespace internal {

// The Debug View's copy of `resource` (read as `format`), made again when that changes. Under the lock.
inline void PrepareDebugAmbient(ID3D11DeviceContext* native, const ComPtr<ID3D11Resource>& resource, DXGI_FORMAT format, bool whole_2d_view) {
  auto& objects = runtime.objects;
  if (!resource || resource.Get() == objects.debug_ambient_resource.Get()) return;
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format,
                                                     .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                     .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
  objects.debug_ambient.Reset();
  objects.debug_ambient_copy.Reset();
  objects.debug_ambient_resource = resource;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  D3D11_TEXTURE2D_DESC copy_desc = {};
  if (whole_2d_view && SUCCEEDED(resource.As(&texture))) {
    texture->GetDesc(&copy_desc);
    copy_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    copy_desc.MiscFlags = 0;
    if (copy_desc.SampleDesc.Count == 1 && SUCCEEDED(device->CreateTexture2D(&copy_desc, nullptr, objects.debug_ambient_copy.GetAddressOf()))) {
      device->CreateShaderResourceView(objects.debug_ambient_copy.Get(), &view_desc, objects.debug_ambient.GetAddressOf());
    }
  }
}

}  // namespace internal

// A game whose AO no pass here draws (OnAmbientOcclusionDraw): what its sun draws read, for the Debug View's Screen-Space AO;
// `mapping`: how much further they read that texture than a pixel's share of the picture.
inline void KeepDebugAmbient(ID3D11DeviceContext* native, ID3D11ShaderResourceView* view, float mapping) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (runtime.settings.debug_view < 8) return;
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
  view->GetDesc(&view_desc);
  internal::PrepareDebugAmbient(native, resource, view_desc.Format, view_desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D);
  auto& objects = runtime.objects;
  if (!objects.debug_ambient_copy) return;
  native->CopyResource(objects.debug_ambient_copy.Get(), resource.Get());
  runtime.debug_ambient_mapping = mapping;
  runtime.debug_ambient_frame = runtime.frame;
}

namespace internal {
// InstallSunDebugAmbient's: the addon's sliders, whose Debug View each sun draw reads first.
static const Sliders* debug_ambient_sliders = nullptr;
}  // namespace internal

// A sun light draw where no AO pass hook keeps the Debug View's Screen-Space AO: the AO it reads at ao_slot (the game's SSAO
// or GT-VBAO, blurred), copied before the rays' combine and the AO filter put theirs there. Mapping 1 (rt_debug's own): the
// sun shaders of Pharaoh, Troy, Warhammer and Warhammer II read it at (SV_Position + g_vpos_texel_offset) x g_screen_size.zw,
// the textures' own uv (their render's share at the top left), as their G-buffer.
constexpr auto OnSunDebugAmbient = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (internal::debug_ambient_sliders->debug_view < 8.f) return {};
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr || !frame_history::MainViewport(native)) return {};
  const auto& draw = command.template GetCallbackData<light_bounce::SunDraw>();
  ComPtr<ID3D11ShaderResourceView> game_ambient;
  native->PSGetShaderResources(draw.ao_slot, 1, game_ambient.GetAddressOf());
  if (!game_ambient) return {};
  KeepDebugAmbient(native, game_ambient.Get(), 1.f);
  static std::atomic_bool logged = false;
  if (!logged.exchange(true)) {
    renodx::utils::log::i(std::format("[Total War] First run: the Debug View's Screen-Space AO from sun draw {:08X} (t{}).", draw.shader_hash,
                                      draw.ao_slot));
  }
  return {};
};

// The Debug View's Screen-Space AO at the sun draws with an ao_slot (OnSunDebugAmbient), the addon's, kept while installed:
// before every other sun draw hook (InstallSunDraws', the AO filter's: they bind their AO in its place). `sliders`: the
// addon's, kept too.
inline void InstallSunDebugAmbient(std::span<const light_bounce::SunDraw> sun_draws, const Sliders* sliders) {
  internal::debug_ambient_sliders = sliders;
  for (const auto& draw : sun_draws) {
    if (draw.ao_slot == UINT_MAX) continue;
    renodx::utils::command_action::Register(
        OnSunDebugAmbient, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
  }
}

namespace internal {

// The light draws' instance data as the game's input layouts give it: their POSITION elements past the mesh's (the light
// shaders' inputs), by input layout; InstallPointLights' LightInstances says which hold a light's colour and position.
struct InputPosition {
  uint32_t semantic_index = 0;
  uint32_t slot = 0;
  uint32_t offset = 0;
};
// A light draw's: its instances' buffer slot, the colour's and the position's byte offsets in each.
struct PointLightLayout {
  uint32_t slot = 0;
  uint32_t colour = 0;
  uint32_t position = 0;

  bool operator==(const PointLightLayout&) const = default;
};
static std::shared_mutex point_light_mutex;
static std::unordered_map<uint64_t, std::vector<InputPosition>> point_light_layouts;
static bool point_lights_installed = false;
static bool point_lights_read = false;
static bool point_light_layout_missed = false;
static bool shadow_readers_installed = false;

// The light draws' instances copied for the CPU into a ring of staging buffers, read when the ring comes round (three
// frames on: the GPU done with them) into the lights the next trace picks from.
using screen_space_lights::POINT_LIGHT_BYTES;
struct PointLightCopy {
  UINT offset = 0;  // bytes into the staging buffer
  UINT count = 0;
  UINT stride = 0;
  PointLightLayout layout;
  bool shadows_only = false;  // LightInstances'
  bool streamed = false;      // LightInstances::stream_shader's records: an undrawn instance's reach 0, left out
  uint8_t falloff = dlaa_bridge::RT_LIGHT_SMOOTH;  // the drawing shader's (InstallLinearFalloff)
  bool main_view = true;  // LocalLight's
};
// The game's light shaders whose light falls off as 1 - distance / reach (InstallLinearFalloff); the others' squared.
static std::vector<uint32_t> linear_falloff_shaders;
// A streamed light record (LightInstances::stream_shader): the light (position, reach), then its colour.
constexpr UINT STREAMED_LIGHT_BYTES = 32;
// After a frame whose twin draw could not be left out, the frames that read every record before it is tried again.
constexpr uint32_t TWIN_RETRY_FRAMES = 64;
// A read light's position and reach as four keys (each float's bits ordered as the floats compare, -0 as +0) and its place
// in the frame's read order (TurnLightRing's sort).
struct LightKey {
  std::array<uint32_t, 4> key;
  uint32_t index;
};
struct PointLightReadback {
  ComPtr<ID3D11Device> device;
  std::array<ComPtr<ID3D11Buffer>, 3> staging;
  std::array<std::vector<PointLightCopy>, 3> copies;
  std::array<UINT, 3> used = {};
  std::array<kept_lights::LightsFill, 3> fills;  // what each buffer's lights belong to (Runtime::light_history)
  uint64_t frame = UINT64_MAX;  // the frame the current buffer fills in
  size_t current = 0;
  // LightInstances::stream_shader's (made at its first draw on the device; one family streamed).
  ComPtr<ID3D11GeometryShader> stream_output;
  ComPtr<ID3D11Buffer> streamed;
  bool stream_failed = false;
  // The last sorted frame's keys in read order, its sort's adjacent equal keys (their read places), and the read places its
  // sort and unique kept, in their order.
  std::vector<LightKey> keys;
  std::vector<std::array<uint32_t, 2>> ties;
  std::vector<uint32_t> order;
  // The read frame's lights, their keys, the keys sorted and the lights in that order: emptied each frame, their room kept.
  std::vector<LocalLight> lights;
  std::vector<LightKey> read_keys;
  std::vector<LightKey> sorted_keys;
  std::vector<LocalLight> sorted;
  std::vector<LocalLight> main_lights;  // of the lights read, the main view's torches (Runtime::light_history)
  // Frames left that read every record (a twin draw's left out changed the lights: equal keys, other bytes).
  uint32_t full_reads = 0;
};
static PointLightReadback point_light_readback;

// E-ID0 (d_r1942_1216 5.4): a bench's log of the light records the readback reads, for the CPU check's join to the
// 64-bit engine plugin's rows (attila64_plugin ROW_LIGHT_ID and its LightIdLog test arm). RENODX_TW_LIGHT_ID_LOG=<read
// frames> arms it; then each renodx_light_id_now beside the exe (looked for every LIGHT_ID_MARKER_FRAMES read frames,
// removed) starts a window: the plugin's row is wanted from then on, LIGHT_ID_LEAD_FRAMES read frames go unlogged, the
// next <read frames> are logged, and the window's file is written at its end on the render thread. The file
// (renodx_light_records_<window>.bin): a LightRecordLogHeader, then per read frame a LightRecordFrame and, per copy of
// the frame's ring slot, a LightRecordCopy and its records (LIGHT_RECORD_BYTES each: position and reach, then the colour as
// the game's own record holds it and 0; version 1, before 12-22: position and reach alone),
// every copy (a twin draw's too) in copy order. Since version 3 the cameras too, to find the frame whose camera the game
// chose the lights with: the trace's in each LightRecordFrame, the game's own of each draw in its LightRecordCopy.
inline constexpr wchar_t LIGHT_ID_LOG_ENV[] = L"RENODX_TW_LIGHT_ID_LOG";
inline constexpr wchar_t LIGHT_ID_MARKER[] = L"renodx_light_id_now";
inline constexpr uint32_t LIGHT_ID_MARKER_FRAMES = 15;  // a window begins within half a second, with the camera keys sent beside it
// [OURS: the ring's three frames and up to five frames of the game's own lag between its submits and the draw that
// reads them: the plugin's window then holds the submit frame of every logged record (5.3 R4 item 4 keeps five).]
inline constexpr uint32_t LIGHT_ID_LEAD_FRAMES = 8;
inline constexpr uint32_t LIGHT_ID_FRAMES_MAX = 100000;
inline constexpr std::array<char, 4> LIGHT_RECORD_LOG_MAGIC = {'R', 'L', 'I', 'A'};
inline constexpr uint32_t LIGHT_RECORD_BYTES = 32;
struct LightRecordLogHeader {
  std::array<char, 4> magic = LIGHT_RECORD_LOG_MAGIC;
  uint32_t version = 3;
  uint32_t window = 0;
  uint32_t frames = 0;  // read frames in the file
  uint32_t lead_frames = LIGHT_ID_LEAD_FRAMES;
  uint32_t record_bytes = LIGHT_RECORD_BYTES;
};
struct LightRecordFrame {
  uint64_t read_frame = 0;      // rt_core's frame of this read
  uint64_t fill_frame = 0;      // the frame its ring slot was filled in (the staging age k = read_frame - fill_frame)
  uint32_t submit_at_read = 0;  // the plugin's newest submit frame at this read
  uint32_t submit_at_fill = 0;  // and when the slot's fill began
  uint32_t copies = 0;
  uint32_t records = 0;
  // Version 3: the trace's camera of fill_frame (rows acting on column vectors, without the jitter), all 0: not traced.
  std::array<float, 16> view_projection = {};
  uint32_t cut = 0;  // that frame's camera cut (camera_cut::frame_cut), as the kept torches were told it
  uint32_t reserved = 0;
};
inline constexpr uint32_t LIGHT_COPY_SHADOWS_ONLY = 1u << 0;
inline constexpr uint32_t LIGHT_COPY_STREAMED = 1u << 1;
inline constexpr uint32_t LIGHT_COPY_OTHER_VIEW = 1u << 2;  // not the main view's draw (PointLightCopy::main_view)
inline constexpr uint32_t LIGHT_COPY_FALLOFF_SHIFT = 8;
struct LightRecordCopy {
  uint32_t count = 0;
  uint32_t stride = 0;
  uint32_t position = 0;  // the position's byte offset in a record
  uint32_t flags = 0;     // LIGHT_COPY_*
  // Version 3, the draw's own view: its viewport (x, y, width, height), its render target's size and the camera in its
  // pixel shader's constants (as above; all 0: a buffer without the main view's camera, so another view's).
  std::array<float, 4> viewport = {};
  std::array<uint32_t, 2> target = {};
  std::array<float, 16> view_projection = {};
};
static_assert(sizeof(LightRecordLogHeader) == 24 && sizeof(LightRecordFrame) == 104 && sizeof(LightRecordCopy) == 104);
enum LightIdPhase : uint8_t {
  LIGHT_ID_IDLE,
  LIGHT_ID_LEAD,
  LIGHT_ID_LOGGING,
};
struct LightSlotFill {
  uint64_t frame = 0;
  uint32_t submit = 0;
  uint32_t cut = 0;
  std::array<float, 16> view_projection = {};  // LightRecordFrame's, from its light draws
  std::vector<LightRecordCopy> copies;         // the slot's, in copy order (the log armed only)
};
// The render thread's, but `wanted` (read by the present's Update) and `submit_frame` (the plugin's callback, on the
// game's submitting threads).
struct LightIdLog {
  std::atomic<bool> wanted = false;
  std::atomic<uint32_t> submit_frame = 0;
  LightIdPhase phase = LIGHT_ID_IDLE;
  uint32_t frames_left = 0;
  uint32_t idle_frames = 0;
  uint32_t window = 0;
  uint32_t frames_logged = 0;
  std::filesystem::path folder;  // the exe's, at the first read frame
  std::array<LightSlotFill, 3> fills = {};
  std::vector<std::byte> bytes;  // the window's frames
};
static LightIdLog light_id_log;
// RENODX_TW_LIGHT_ID_LOG's read frames (0: off), read at load (the bench's environment).
static const uint32_t light_id_frames = [] {
  std::array<wchar_t, 16> value = {};
  const DWORD length = GetEnvironmentVariableW(LIGHT_ID_LOG_ENV, value.data(), static_cast<DWORD>(value.size()));
  if (length == 0 || length >= value.size()) return 0u;
  return static_cast<uint32_t>(std::min<unsigned long>(std::wcstoul(value.data(), nullptr, 10), LIGHT_ID_FRAMES_MAX));
}();

// The light readback's turn in `frame`: at its first light draw, or before its trace (TurnLightRingBeforeTrace). Not under the
// runtime's lock.
inline void TurnLightRing(ID3D11DeviceContext* native, uint64_t frame) {
  auto& readback = internal::point_light_readback;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  // The rays' readback (the screen-space shadows' copies stay on the GPU).
  if (readback.device != device) {
    readback = {.device = device};
    const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = internal::POINT_LIGHT_BYTES, .Usage = D3D11_USAGE_STAGING,
                                            .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    for (auto& buffer : readback.staging) device->CreateBuffer(&staging_desc, nullptr, buffer.GetAddressOf());
  }
  // A new frame: the buffer filled three frames ago read (each light once) into this frame's lights, then filled again.
  if (readback.frame != frame) {
    readback.frame = frame;
    readback.current = (readback.current + 1) % readback.staging.size();
    auto& buffer = readback.staging[readback.current];
    auto& copies = readback.copies[readback.current];
    // E-ID0 (LightIdLog): a logged read frame's header, with its slot's fill, and its copies' records as mapped.
    auto& light_id = internal::light_id_log;
    const bool light_id_logged = (light_id.phase == internal::LIGHT_ID_LOGGING);
    const auto append_light_id = [&light_id](const void* data, size_t size) {
      const auto* first = static_cast<const std::byte*>(data);
      light_id.bytes.insert(light_id.bytes.end(), first, first + size);
    };
    const auto& light_id_fill = light_id.fills[readback.current];
    internal::LightRecordFrame light_id_frame = {
        .read_frame = frame,
        .fill_frame = light_id_fill.frame,
        .submit_at_read = light_id.submit_frame.load(std::memory_order_relaxed),
        .submit_at_fill = light_id_fill.submit,
        .view_projection = light_id_fill.view_projection,
        .cut = light_id_fill.cut};
    {
      // Filled before a loading screen: another battle's torches, for the 128 as for the whole list.
      const std::shared_lock lock(internal::runtime.mutex);
      if (!internal::runtime.light_history.Holds(readback.fills[readback.current])) {
        copies.clear();
      }
      if (light_id_logged && light_id_fill.copies.empty()) {  // a frame without a light draw: its trace's view
        light_id_frame.view_projection = internal::runtime.light_history.ViewOf(light_id_fill.frame).value_or(std::array<float, 16>{});
      }
    }
    // The main view's torches for the whole list. None: no light draw in that frame. Not read: the list stays.
    bool lights_read = copies.empty();
    auto& main_lights = readback.main_lights;
    main_lights.clear();
    if (D3D11_MAPPED_SUBRESOURCE mapped = {}; !copies.empty() && SUCCEEDED(native->Map(buffer.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      const auto* records = static_cast<const std::byte*>(mapped.pData);
      if (light_id_logged) {
        internal::LightRecordFrame logged_frame = light_id_frame;
        logged_frame.copies = static_cast<uint32_t>(copies.size());
        for (const auto& copy : copies) logged_frame.records += copy.count;
        append_light_id(&logged_frame, sizeof(logged_frame));
        for (size_t copy_index = 0; copy_index < copies.size(); ++copy_index) {
          const auto& copy = copies[copy_index];
          append_light_id(&light_id_fill.copies[copy_index], sizeof(internal::LightRecordCopy));
          for (UINT index = 0; index < copy.count; ++index) {
            const auto* instance = records + copy.offset + (index * copy.stride);
            std::array<float, internal::LIGHT_RECORD_BYTES / sizeof(float)> record = {};
            std::memcpy(record.data(), instance + copy.layout.position, 4 * sizeof(float));
            std::memcpy(&record[4], instance + copy.layout.colour, 3 * sizeof(float));
            append_light_id(record.data(), sizeof(record));
          }
        }
      }
      auto& lights = readback.lights;
      // The frame's lights in read order. `twins_left_out`: without a copy whose records are, byte for byte, the first records
      // of an earlier copy's (the game draws every light twice, a stencil variant each: night1's 9,593 twice); returns the
      // records left out.
      const auto read = [&](bool twins_left_out) {
        lights.clear();
        size_t left_out = 0;
        for (size_t copy_index = 0; copy_index < copies.size(); ++copy_index) {
          const auto& copy = copies[copy_index];
          const auto* first = records + copy.offset;
          if (twins_left_out && !copy.streamed
              && std::ranges::any_of(std::span(copies).first(copy_index), [&](const internal::PointLightCopy& earlier) {
                   return !earlier.streamed && earlier.stride == copy.stride && earlier.count >= copy.count
                          && earlier.layout.colour == copy.layout.colour && earlier.layout.position == copy.layout.position
                          && earlier.shadows_only == copy.shadows_only && earlier.falloff == copy.falloff && earlier.main_view == copy.main_view
                          && std::memcmp(records + earlier.offset, first, size_t{copy.count} * copy.stride) == 0;
                 })) {
            left_out += copy.count;
            continue;
          }
          for (UINT index = 0; index < copy.count; ++index) {
            const auto* instance = first + (index * copy.stride);
            LocalLight light = {.shadows_only = copy.shadows_only, .falloff = copy.falloff, .main_view = copy.main_view};
            std::memcpy(light.light.data(), instance + copy.layout.position, sizeof(light.light));
            if (copy.streamed && !(light.light[3] > 0.f)) continue;
            std::memcpy(light.colour.data(), instance + copy.layout.colour, sizeof(light.colour));
            for (size_t channel = 0; channel < 3; ++channel) light.colour[channel] *= internal::host.local_light_scale;
            lights.push_back(light);
          }
        }
        // A torch that two views draw is the main view's, whichever of its records stays below (the whole list alone asks) [NV: RTX
        // Remix takes no light of a draw into another target: d3d9_rtx.cpp:571-576, :436-449].
        if (internal::all_lights_wanted.load(std::memory_order_relaxed)
            && std::ranges::any_of(copies, [](const internal::PointLightCopy& copy) { return !copy.main_view; })) {
          std::vector<std::array<float, 4>> main_places;
          for (const LocalLight& light : lights) {
            if (light.main_view) main_places.push_back(light.light);
          }
          std::ranges::sort(main_places);
          for (LocalLight& light : lights) light.main_view = light.main_view || std::ranges::binary_search(main_places, light.light);
        }
        return left_out;
      };
      // After a frame whose twins could not be left out (below), the full read for TWIN_RETRY_FRAMES frames.
      const bool twins_tried = readback.full_reads == 0;
      if (!twins_tried) {
        --readback.full_reads;
      }
      size_t left_out = read(twins_tried);
      // Each position once, in the order std::ranges::sort(lights, {}, &LocalLight::light) and std::ranges::unique leave
      // them (AddLocalLights keeps that order up to its cap; the trace's partial sort follows it in ties). The same sort and
      // unique run on LightKey: the same comparisons' outcomes, so the same order, without moving the lights or comparing
      // four floats each time. That outcome is the keys' alone: a frame whose keys are the last sorted frame's (lights in
      // the same places, a still camera) takes its order, whatever the colours (the float sort took 0.8 ms a frame of
      // Attila's render thread at Constantinople). A NaN coordinate has no order: the float sort then, of every record.
      uint32_t light_order = 2u;
      if (std::ranges::any_of(lights, [](const LocalLight& light) { return std::ranges::any_of(light.light, [](float value) { return std::isnan(value); }); })) {
        if (left_out != 0) {
          left_out = read(false);
        }
        std::ranges::sort(lights, {}, &LocalLight::light);
        const auto repeated = std::ranges::unique(lights, {}, &LocalLight::light);
        lights.erase(repeated.begin(), repeated.end());
      } else {
        const auto ordered = [](float value) {
          const auto bits = std::bit_cast<uint32_t>(value);
          if ((bits & 0x7FFFFFFFu) == 0u) return 0x80000000u;
          return ((bits & 0x80000000u) != 0u) ? ~bits : (bits | 0x80000000u);
        };
        const auto same_place = [](const internal::LightKey& a, const internal::LightKey& b) { return a.key == b.key; };
        const auto same_light = [&lights](const std::array<uint32_t, 2>& tie) {
          const LocalLight& a = lights[tie[0]];
          const LocalLight& b = lights[tie[1]];
          return std::memcmp(a.light.data(), b.light.data(), sizeof(a.light)) == 0 && std::memcmp(a.colour.data(), b.colour.data(), sizeof(a.colour)) == 0
                 && a.shadows_only == b.shadows_only && a.falloff == b.falloff;
        };
        // The twins left out give the full read's lights while the kept records with equal keys are the same bytes: each
        // equal-key run of the full read is then copies of one light, unique keeping any. False: they aren't (nothing kept).
        const auto order_by_keys = [&] {
          auto& keys = readback.read_keys;
          keys.clear();
          for (const LocalLight& light : lights) {
            keys.push_back({.key = {ordered(light.light[0]), ordered(light.light[1]), ordered(light.light[2]), ordered(light.light[3])},
                            .index = static_cast<uint32_t>(keys.size())});
          }
          // Whether the game's light draws repeat (the order taken without a sort): the profile's light_order, a frame trace's
          // mark (no live count).
          if (std::ranges::equal(keys, readback.keys, same_place)) {
            if (left_out != 0 && !std::ranges::all_of(readback.ties, same_light)) return false;
            light_order = 1u;
            return true;
          }
          auto& sorted_keys = readback.sorted_keys;
          sorted_keys = keys;
          std::ranges::sort(sorted_keys, [](const internal::LightKey& a, const internal::LightKey& b) {
            for (size_t coordinate = 0; coordinate < a.key.size(); ++coordinate) {
              if (a.key[coordinate] != b.key[coordinate]) return a.key[coordinate] < b.key[coordinate];
            }
            return false;
          });
          const auto tie_at = [&](size_t at) { return std::array<uint32_t, 2>{sorted_keys[at].index, sorted_keys[at + 1].index}; };
          for (size_t at = 0; left_out != 0 && at + 1 < sorted_keys.size(); ++at) {
            if (same_place(sorted_keys[at], sorted_keys[at + 1]) && !same_light(tie_at(at))) return false;
          }
          light_order = 2u;
          std::swap(readback.keys, keys);
          readback.ties.clear();
          for (size_t at = 0; at + 1 < sorted_keys.size(); ++at) {
            if (same_place(sorted_keys[at], sorted_keys[at + 1])) {
              const auto tie = tie_at(at);
              readback.ties.push_back(tie);
              if (lights[tie[0]].falloff != lights[tie[1]].falloff) {
                internal::LightFalloffsDisagree();
              }
            }
          }
          const auto repeated = std::ranges::unique(sorted_keys, same_place);
          sorted_keys.erase(repeated.begin(), repeated.end());
          readback.order.clear();
          for (const internal::LightKey& key : sorted_keys) readback.order.push_back(key.index);
          return true;
        };
        if (!order_by_keys()) {
          readback.full_reads = internal::TWIN_RETRY_FRAMES;
          left_out = read(false);
          order_by_keys();
        }
        if (frame_trace::Tracing()) {
          frame_trace::Mark(std::format("local lights read back: {}{}, {}", lights.size() + left_out,
                                        (left_out != 0 ? std::format(" ({} a twin draw's, left out)", left_out) : std::string()),
                                        (light_order == 1u ? "the last sorted frame's order" : "sorted again")));
        }
        auto& sorted = readback.sorted;
        sorted.clear();
        for (const uint32_t index : readback.order) sorted.push_back(lights[index]);
        std::swap(lights, sorted);
      }
      native->Unmap(buffer.Get(), 0);
      if (!lights.empty() && !std::exchange(internal::point_lights_read, true)) {
        renodx::utils::log::i(std::format("[Total War] Local lights: first {} read from the light draws.", lights.size()));
      }
      AddLocalLights(lights, light_order);
      lights_read = true;
      if (internal::all_lights_wanted.load(std::memory_order_relaxed)) {
        // One whose colour is below 0, or 0 in all three, is off [NV: RTX Remix a437ee8 rtx_light_manager.cpp:665-669]; nor one that is
        // no number: it would spoil the powers of all.
        std::ranges::copy_if(lights, std::back_inserter(main_lights), [](const LocalLight& light) {
          const auto& [red, green, blue, unused] = light.colour;
          return light.main_view && !light.shadows_only && light.light[3] > 0.f && red >= 0.f && green >= 0.f && blue >= 0.f && red + green + blue > 0.f
                 && std::isfinite(red + green + blue) && std::ranges::all_of(light.light, [](float value) { return std::isfinite(value); });
        });
      }
    } else if (light_id_logged) {
      append_light_id(&light_id_frame, sizeof(light_id_frame));
    }
    {
      const std::unique_lock lock(internal::runtime.mutex);
      auto& history = internal::runtime.light_history;
      if (lights_read && internal::all_lights_wanted.load(std::memory_order_relaxed)) {
        history.TakeIn(main_lights, readback.fills[readback.current]);
      }
      readback.fills[readback.current] = history.BeginFrame(frame, camera_cut::frame_cut.load(std::memory_order_relaxed));
    }
    copies.clear();
    readback.used[readback.current] = 0;
    light_id.fills[readback.current] = {.frame = frame, .submit = light_id.submit_frame.load(std::memory_order_relaxed),
                                        .cut = uint32_t{camera_cut::frame_cut.load(std::memory_order_relaxed)}};
    // E-ID0's window, one step a read frame.
    if (internal::light_id_frames != 0) {
      switch (light_id.phase) {
        case internal::LIGHT_ID_IDLE:
          if (light_id.folder.empty()) {
            std::wstring exe(MAX_PATH, L'\0');
            exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
            light_id.folder = std::filesystem::path(exe).parent_path();
          }
          if (++light_id.idle_frames % internal::LIGHT_ID_MARKER_FRAMES == 0
              && DeleteFileW((light_id.folder / internal::LIGHT_ID_MARKER).c_str()) != 0) {
            light_id.phase = internal::LIGHT_ID_LEAD;
            light_id.frames_left = internal::LIGHT_ID_LEAD_FRAMES;
            light_id.frames_logged = 0;
            light_id.bytes.clear();
            ++light_id.window;
            light_id.wanted.store(true, std::memory_order_relaxed);
            renodx::utils::log::i(std::format("[Total War] Light identity log: window {} at frame {} ({} lead and {} logged read frames).",
                                              light_id.window, frame, internal::LIGHT_ID_LEAD_FRAMES, internal::light_id_frames));
          }
          break;
        case internal::LIGHT_ID_LEAD:
          if (--light_id.frames_left == 0) {
            light_id.phase = internal::LIGHT_ID_LOGGING;
            light_id.frames_left = internal::light_id_frames;
          }
          break;
        case internal::LIGHT_ID_LOGGING:
          ++light_id.frames_logged;
          if (--light_id.frames_left == 0) {
            light_id.phase = internal::LIGHT_ID_IDLE;
            light_id.wanted.store(false, std::memory_order_relaxed);
            const internal::LightRecordLogHeader header = {.window = light_id.window, .frames = light_id.frames_logged};
            const auto path = light_id.folder / std::format(L"renodx_light_records_{}.bin", light_id.window);
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file.write(reinterpret_cast<const char*>(&header), sizeof(header));
            file.write(reinterpret_cast<const char*>(light_id.bytes.data()), static_cast<std::streamsize>(light_id.bytes.size()));
            file.close();
            renodx::utils::log::i(std::format("[Total War] Light identity log: window {}, {} read frames ({} bytes) {} {}.", light_id.window,
                                              light_id.frames_logged, light_id.bytes.size(), (file.good() ? "written to" : "NOT written to"),
                                              renodx::utils::path::ToUtf8(path)));
            light_id.bytes = {};
          }
          break;
      }
    }
  }
}

// The whole list asked: the turn in every frame that draws the scene, also one without a light draw (kept_lights.hpp
// LightHistory), at the pass that traces it. The frame's camera cut first: the turn tells it to the history. The main camera at
// `camera_slot`. [NV: every frame: RTX Remix's garbageCollection, rtx_scene_manager.cpp:536, :2733. OURS: before the trace, with the
// camera noted first: Remix has its lights on the processor and reads none back.]
inline void TurnLightRingBeforeTrace(ID3D11DeviceContext* native, UINT camera_slot) {
  const uint64_t traced_light_frame = light_frame.load(std::memory_order_relaxed);
  if ((traced_light_frame & 1u) == 0u || !all_lights_wanted.load(std::memory_order_relaxed) || !frame_history::MainViewport(native)) return;
  ComPtr<ID3D11Buffer> main_camera;
  native->PSGetConstantBuffers(camera_slot, 1, main_camera.GetAddressOf());
  anti_aliasing::NoteMainCamera(main_camera.Get());
  TurnLightRing(native, traced_light_frame >> 2);
  // A cut seen only after the ring's turn (the pass before found no main camera): told late. Told twice is one cut.
  if (camera_cut::frame_cut.load(std::memory_order_relaxed)) {
    const std::unique_lock lock(runtime.mutex);
    point_light_readback.fills[point_light_readback.current] = runtime.light_history.BeginFrame(traced_light_frame >> 2, true);
    light_id_log.fills[point_light_readback.current].cut = 1;
  }
}

}  // namespace internal

// The game's ambient occlusion pass (pre callback): this frame's trace; after it (post), the traced ambient visibility over
// its result: the rays' AO replaces the game's and GT-VBAO, the frame the rays start included (the pass writes white for
// them from the next present on: rt_ambient_alone). Attila 64: a trace that reads the G-buffer's normal is left to the frame's first
// sun draw (OnSunDraw, as with the in-game SSAO off): the game draws its decals' normals into the G-buffer between the two, and the
// rays take the whole one [NV: RTXPT 1.9.0 IntroSample.cpp:158, :182-187].
constexpr auto OnAmbientOcclusionDraw = []<typename T, typename Context>(
                                            Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (!internal::active.load(std::memory_order_relaxed)) return {};
    auto* native = internal::NativeContext(command.cmd_list);
    if (native == nullptr) return {};
    internal::TurnLightRingBeforeTrace(native, ao_pass::internal::CAMERA_SLOT);
    auto& runtime = internal::runtime;
    const std::unique_lock lock(runtime.mutex);
    // The Debug View's Screen-Space AO: this pass's target (the game's or GT-VBAO's ambient occlusion), copied after it
    // and before the traced ambient visibility goes in (it showed both, ATN 2026-10-28).
    const bool keep_ambient = runtime.settings.debug_view >= 8;
    if (keep_ambient) {
      ComPtr<ID3D11RenderTargetView> target;
      native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
      ComPtr<ID3D11Resource> resource;
      if (target) target->GetResource(resource.GetAddressOf());
      if (target) {
        D3D11_RENDER_TARGET_VIEW_DESC target_desc = {};
        target->GetDesc(&target_desc);
        internal::PrepareDebugAmbient(native, resource, target_desc.Format, target_desc.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D);
      }
    }
    ComPtr<ID3D11ShaderResourceView> depth;
    ComPtr<ID3D11Buffer> camera;
    native->PSGetShaderResources(ao_pass::internal::DEPTH_SLOT, 1, depth.GetAddressOf());
    native->PSGetConstantBuffers(ao_pass::internal::CAMERA_SLOT, 1, camera.GetAddressOf());
    // The trace tells the helper this frame's camera cut: seen here where no pass before it looked.
    if (frame_history::MainViewport(native)) {
      anti_aliasing::NoteMainCamera(camera.Get());
    }
    bool traces_here = true;
#if defined(RENODX_TW_TRACED_GI_FORM)
    traces_here = !internal::TraceReadsNormals(runtime.settings, internal::NrdAsked(runtime.settings), internal::ReconstructionExpected(runtime.settings));
#endif
    if (traces_here) {
      internal::Trace(native, depth.Get(), camera.Get());
    } else {
      runtime.trace_left_frame = runtime.frame;
    }
    if (!keep_ambient && (!traces_here || internal::TracedAmbient() == nullptr)) return {};
    return {.post_callback = [](Context& post, const void*) {
      auto* post_native = internal::NativeContext(post.cmd_list);
      if (post_native == nullptr) return;
      auto& post_runtime = internal::runtime;
      const std::unique_lock post_lock(post_runtime.mutex);
      auto& objects = post_runtime.objects;
      if (post_runtime.settings.debug_view >= 8 && objects.debug_ambient_copy) {
        post_native->CopyResource(objects.debug_ambient_copy.Get(), objects.debug_ambient_resource.Get());
        post_runtime.debug_ambient_frame = post_runtime.frame;
      }
      ID3D11ShaderResourceView* ambient = internal::TracedAmbient();
      if (ambient == nullptr || post_runtime.trace_left_frame == post_runtime.frame) return;
      post_runtime.ambient_frame = post_runtime.frame;
      std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> viewports = {};
      UINT viewport_count = static_cast<UINT>(viewports.size());
      post_native->RSGetViewports(&viewport_count, viewports.data());
      if (viewport_count == 0 || viewports[0].Width <= 0.f || viewports[0].Height <= 0.f) return;
      // The game's bindings this changes, put back after.
      ComPtr<ID3D11VertexShader> game_vertex_shader;
      ComPtr<ID3D11PixelShader> game_pixel_shader;
      ComPtr<ID3D11BlendState> game_blend;
      std::array<float, 4> blend_factor = {};
      UINT sample_mask = 0;
      ComPtr<ID3D11RasterizerState> game_rasterizer;
      ComPtr<ID3D11DepthStencilState> game_depth;
      UINT stencil_reference = 0;
      ComPtr<ID3D11ShaderResourceView> game_view;
      ComPtr<ID3D11SamplerState> game_sampler;
      ComPtr<ID3D11Buffer> game_constants;
      ComPtr<ID3D11InputLayout> game_layout;
      D3D11_PRIMITIVE_TOPOLOGY game_topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
      post_native->VSGetShader(game_vertex_shader.GetAddressOf(), nullptr, nullptr);
      post_native->PSGetShader(game_pixel_shader.GetAddressOf(), nullptr, nullptr);
      post_native->OMGetBlendState(game_blend.GetAddressOf(), blend_factor.data(), &sample_mask);
      post_native->RSGetState(game_rasterizer.GetAddressOf());
      post_native->OMGetDepthStencilState(game_depth.GetAddressOf(), &stencil_reference);
      post_native->PSGetShaderResources(0, 1, game_view.GetAddressOf());
      post_native->PSGetSamplers(0, 1, game_sampler.GetAddressOf());
      post_native->PSGetConstantBuffers(0, 1, game_constants.GetAddressOf());
      post_native->IAGetInputLayout(game_layout.GetAddressOf());
      post_native->IAGetPrimitiveTopology(&game_topology);
      const std::array<float, 4> constants = {
          static_cast<float>(post_runtime.traced_size[0]) / viewports[0].Width,
          static_cast<float>(post_runtime.traced_size[1]) / viewports[0].Height,
          1.f / static_cast<float>(dlaa_bridge::bridge.input_width),
          1.f / static_cast<float>(dlaa_bridge::bridge.input_height),
      };
      std::array<uint8_t, 96> padded = {};
      std::memcpy(padded.data(), constants.data(), sizeof(constants));
      post_native->UpdateSubresource(objects.constants.Get(), 0, nullptr, padded.data(), 0, 0);
      post_native->VSSetShader(objects.fullscreen_shader.Get(), nullptr, 0);
      post_native->PSSetShader(objects.ambient_shader.Get(), nullptr, 0);
      post_native->PSSetShaderResources(0, 1, &ambient);
      post_native->PSSetSamplers(0, 1, objects.linear_clamp.GetAddressOf());
      post_native->PSSetConstantBuffers(0, 1, objects.constants.GetAddressOf());
      post_native->IASetInputLayout(nullptr);
      post_native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      post_native->OMSetBlendState(objects.red_only.Get(), nullptr, 0xFFFFFFFF);
      post_native->RSSetState(objects.rasterizer.Get());
      post_native->OMSetDepthStencilState(objects.no_depth.Get(), 0);
      post_native->Draw(3, 0);
      post_native->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
      post_native->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
      post_native->OMSetBlendState(game_blend.Get(), blend_factor.data(), sample_mask);
      post_native->RSSetState(game_rasterizer.Get());
      post_native->OMSetDepthStencilState(game_depth.Get(), stencil_reference);
      post_native->PSSetShaderResources(0, 1, game_view.GetAddressOf());
      post_native->PSSetSamplers(0, 1, game_sampler.GetAddressOf());
      post_native->PSSetConstantBuffers(0, 1, game_constants.GetAddressOf());
      post_native->IASetInputLayout(game_layout.Get());
      post_native->IASetPrimitiveTopology(game_topology);
    }};
  }
};

// Whether the rays' AO or Path-Traced Ambient stands in for the game's ambient occlusion (its pass then writes white: the
// shader injection's rt_ambient_alone). Not by the rows alone: with the game's own MSAA the bridge stays off, nothing is
// traced, and a white AO left the picture without any (2026-11-16 audit: MSAA + DLSS + Path-Traced Ambient). Lock-free:
// AmbientReplacedNow as its writers last published it; RENODX_TW_STATE_CHECK=1: read under the lock and compared with
// AmbientReplacedNow (a writer that does not publish shows).
inline bool AmbientReplaced() {
  if (!internal::StateCheck()) return internal::ambient_replaced.load(std::memory_order_acquire);
  const std::shared_lock lock(internal::runtime.mutex);
  const bool published = internal::ambient_replaced.load(std::memory_order_acquire);
  if (published != internal::AmbientReplacedNow()) internal::StateMismatch("AmbientReplaced's published answer", 0);
  return published;
}

// Batched Unit Capture wanted now: its scene shaders' batch versions, its row on in `settings` (this present's, after
// Update took them) and the rays on (`active`, stored by that Update). A host whose flush must be asked for asks
// while this holds (the 64-bit port's BONE_FLUSH row): with the rays or the row off nothing is registered for it.
inline bool UnitBatchWanted(const Settings& settings) {
  return internal::BatchInScene() && settings.batched_units && internal::active.load(std::memory_order_relaxed);
}

// The game's blurs of its ambient occlusion (AmbientOcclusionDraw::blurs) under Path-Traced Ambient: the pass wrote white
// and nothing multiplies into it (the paths are the occlusion), so they would blur white: left out (their cost), the last
// one's target cleared white in their place (test/tw_ao_blurs: the game's blurs of white give exactly 1 there).
constexpr auto OnAmbientBlurDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    auto* native = internal::NativeContext(command.cmd_list);
    if (native == nullptr) return {};
    {
      const std::shared_lock lock(internal::runtime.mutex);
      if (!internal::runtime.settings.path_ambient || !internal::AmbientReplacedNow()) return {};
    }
    const auto& blurs = command.template GetCallbackData<ao_pass::AmbientOcclusionDraw>().blurs;
    if (command.matched_shader_hash == ((blurs[1] != 0u) ? blurs[1] : blurs[0])) {
      ComPtr<ID3D11RenderTargetView> target;
      native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
      if (!target) return {};
      constexpr std::array<FLOAT, 4> WHITE = {1.f, 1.f, 1.f, 1.f};
      native->ClearRenderTargetView(target.Get(), WHITE.data());
      static std::atomic_bool logged = false;
      if (!logged.exchange(true)) renodx::utils::log::i("[Total War] Path-Traced Ambient: the game's AO blurs left out, their target white.");
    }
    return {.bypass = true};
  }
};

namespace internal {

// Ray-Traced Shadows Only: the sun draws' shadow map (rt_core.hpp shadow_map) is learned at each frame's first sun draw; while it is bound alone for drawing, the casters are skipped (the game's clear leaves it
// shadowing nothing) as long as the sun draws took the rays' shadows the frame before (a sun shader without the
// patch, screen_space_shadows.hpp, keeps the game's).
static bool shadows_only_installed = false;
// The Debug View: shown once the addon's tone mapper hook draws it (OnTonemapDrawn).
static std::atomic_bool debug_view_drawn = false;

}  // namespace internal

// A sun light draw (pre callback): the frame's first writes the sun's direction (from its lighting buffer, as the game's
// layout for the draw says) for the next trace. A frame not traced yet (no ambient occlusion pass in the game, its SSAO
// off, a trace that pass left to this draw, or a miss there) is traced here, from the draw's G-buffer depth and camera.
// Without the rays' AO in that pass's target this frame (ambient_frame) each draw then reads the traced ambient visibility
// in place of its AO.
constexpr auto OnSunDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!internal::active.load(std::memory_order_relaxed)) return {};
  const auto& draw = command.template GetCallbackData<light_bounce::SunDraw>();
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr || !frame_history::MainViewport(native)) return {};
  internal::TurnLightRingBeforeTrace(native, draw.camera_slot);
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  runtime.sun_drawn_frame = runtime.frame;
  if (runtime.settings.shadows_only && runtime.sun_frame != runtime.frame) {
    BoundSlots<ID3D11ShaderResourceView, 16> views;
    native->PSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    uint64_t map = 0;
    for (auto* view : views) {
      if (view == nullptr) continue;
      ComPtr<ID3D11Resource> resource;
      view->GetResource(resource.GetAddressOf());
      ComPtr<ID3D11Texture2D> texture;
      D3D11_TEXTURE2D_DESC desc = {};
      if (FAILED(resource.As(&texture))) continue;
      texture->GetDesc(&desc);
      // The host's per-frame map where it names one (Pharaoh: never its kept baked map, a square R16 too).
      const bool per_frame_map = ((internal::host.cascade_target != nullptr)
                                      ? internal::host.cascade_target(desc)
                                      : (desc.Width == desc.Height && desc.Width >= 1024
                                         && (desc.Format == DXGI_FORMAT_R32_TYPELESS || desc.Format == DXGI_FORMAT_R24G8_TYPELESS
                                             || desc.Format == DXGI_FORMAT_R16_TYPELESS)));
      if (per_frame_map) {
        map = reinterpret_cast<uintptr_t>(resource.Get());
      }
    }
    if (internal::shadow_map.exchange(map, std::memory_order_relaxed) != map) {
      runtime.map_named_frame = runtime.frame;
    }
    runtime.sun_shadowless = draw.shadowless;
  }
  // Also where the ambient occlusion pass missed and drew the last frame's AO: the sun's visibility needs this frame's.
  if (runtime.traced_frame != runtime.frame) {
    ComPtr<ID3D11ShaderResourceView> depth;
    ComPtr<ID3D11Buffer> camera;
    native->PSGetShaderResources(draw.gbuffer_slot + 3, 1, depth.GetAddressOf());
    native->PSGetConstantBuffers(draw.camera_slot, 1, camera.GetAddressOf());
    anti_aliasing::NoteMainCamera(camera.Get());
    if (!internal::Trace(native, depth.Get(), camera.Get()) && (runtime.bounce_summed || camera_cut::frame_cut.load(std::memory_order_relaxed))) {
      // The game lights the torches then, so the last bounce, with their light in it, is not shown again (TraceLightBounce), nor the old
      // view's at a camera cut: said here, before this draw's own ambient light is taken out (OnPathAmbientDraw).
      internal::KeepGameAmbient();
    }
  }
  if (runtime.ambient_frame != runtime.frame) {
    auto& objects = runtime.objects;
    // This frame's trace or the last's (bridge.rt_ambient keeps it): the hosts that skip the game's SSAO skip it in the same
    // window (ao_skip.hpp GameSsaoOut) and clear its target to open, so a trace that fails right after a traced
    // frame left the sun draws without AO.
    ComPtr<ID3D11ShaderResourceView> game_ao;
    ID3D11ShaderResourceView* const traced_ambient = internal::TracedAmbient();
    const bool reads_ao = traced_ambient != nullptr && draw.ao_slot != UINT_MAX;
    if (reads_ao) {
      native->PSGetShaderResources(draw.ao_slot, 1, game_ao.GetAddressOf());
    }
    if (reads_ao && runtime.combined_frame != runtime.frame) {
      // Nothing bound there reads as 0, every ambient black: open in its place. (With its SSAO off Attila binds a white 1 x 1.)
      if (!game_ao && !objects.open_ao) {
        constexpr uint32_t WHITE = UINT32_MAX;
        const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
        const D3D11_SUBRESOURCE_DATA data = {.pSysMem = &WHITE, .SysMemPitch = sizeof(WHITE)};
        ComPtr<ID3D11Texture2D> texture;
        if (SUCCEEDED(objects.device->CreateTexture2D(&desc, &data, texture.GetAddressOf()))) {
          objects.device->CreateShaderResourceView(texture.Get(), nullptr, objects.open_ao.GetAddressOf());
        }
      }
      ID3D11ShaderResourceView* const drawn_ao = (game_ao ? game_ao.Get() : objects.open_ao.Get());
      // The display's size, not the inputs': the game's own sun shaders read it with the display's coordinates.
      const std::array<UINT, 2> combined_size = (internal::host.sun_ao_whole_view
                                                     ? runtime.traced_size
                                                     : std::array<UINT, 2>{dlaa_bridge::bridge.width, dlaa_bridge::bridge.height});
      D3D11_TEXTURE2D_DESC current = {};
      if (objects.combined) objects.combined->GetDesc(&current);
      if (current.Width != combined_size[0] || current.Height != combined_size[1]) {
        objects.combined.Reset();
        objects.combined_srv.Reset();
        objects.combined_uav.Reset();
        const D3D11_TEXTURE2D_DESC desc = {
            .Width = combined_size[0],
            .Height = combined_size[1],
            .MipLevels = 1,
            .ArraySize = 1,
            .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
            .SampleDesc = {.Count = 1},
            .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
        };
        if (FAILED(objects.device->CreateTexture2D(&desc, nullptr, objects.combined.GetAddressOf()))
            || FAILED(objects.device->CreateShaderResourceView(objects.combined.Get(), nullptr, objects.combined_srv.GetAddressOf()))
            || FAILED(objects.device->CreateUnorderedAccessView(objects.combined.Get(), nullptr, objects.combined_uav.GetAddressOf()))) {
          objects.combined.Reset();
          objects.combined_srv.Reset();
          objects.combined_uav.Reset();
        }
      }
      if (objects.combined && drawn_ao != nullptr) {
        const internal::ComputeState kept(native);
        ComPtr<ID3D11SamplerState> game_sampler;
        native->CSGetSamplers(0, 1, game_sampler.GetAddressOf());
        native->CSSetSamplers(0, 1, objects.linear_clamp.GetAddressOf());
        ComPtr<ID3D11Buffer> game_second;
        if (draw.ssao_constants_slot != UINT_MAX) {
          ComPtr<ID3D11Buffer> sun_mapping;
          native->PSGetConstantBuffers(draw.ssao_constants_slot, 1, sun_mapping.GetAddressOf());
          native->CSGetConstantBuffers(1, 1, game_second.GetAddressOf());
          native->CSSetConstantBuffers(1, 1, sun_mapping.GetAddressOf());
        }
        const std::array<uint32_t, 4> size = {runtime.traced_size[0], runtime.traced_size[1], runtime.settings.ambient_alone ? 1u : 0u, 0u};
        internal::Dispatch(native, objects.combine_shader.Get(), {drawn_ao, traced_ambient},
                           {objects.combined_uav.Get(), nullptr}, size.data(), sizeof(size), (combined_size[0] + 7) / 8,
                           (combined_size[1] + 7) / 8);
        if (draw.ssao_constants_slot != UINT_MAX) native->CSSetConstantBuffers(1, 1, game_second.GetAddressOf());
        native->CSSetSamplers(0, 1, game_sampler.GetAddressOf());
        runtime.combined_frame = runtime.frame;
        runtime.game_ao = game_ao;
        if (const std::unique_lock probe_lock(ambient_probe.mutex); ambient_probe.wanted) {
          constexpr int RADIUS = 2;
          const int traced_width = static_cast<int>(runtime.traced_size[0]);
          const int traced_height = static_cast<int>(runtime.traced_size[1]);
          const int pixel_x = std::min(static_cast<int>(ambient_probe.position[0] * static_cast<float>(traced_width)), traced_width - 1);
          const int pixel_y = std::min(static_cast<int>(ambient_probe.position[1] * static_cast<float>(traced_height)), traced_height - 1);
          const int left = std::max(pixel_x - RADIUS, 0);
          const int top = std::max(pixel_y - RADIUS, 0);
          const int right = std::min(pixel_x + RADIUS + 1, traced_width);
          const int bottom = std::min(pixel_y + RADIUS + 1, traced_height);
          // The texels' values as floats, row after row; empty if the copy failed.
          const auto read = [&](ID3D11Texture2D* texture, const D3D11_BOX& box) {
            std::vector<std::array<float, 4>> texels;
            if (texture == nullptr) return texels;
            D3D11_TEXTURE2D_DESC desc = {};
            texture->GetDesc(&desc);
            const D3D11_TEXTURE2D_DESC staging_desc = {
                .Width = box.right - box.left,
                .Height = box.bottom - box.top,
                .MipLevels = 1,
                .ArraySize = 1,
                .Format = desc.Format,
                .SampleDesc = {.Count = 1},
                .Usage = D3D11_USAGE_STAGING,
                .CPUAccessFlags = D3D11_CPU_ACCESS_READ,
            };
            ComPtr<ID3D11Texture2D> staging;
            if (FAILED(objects.device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()))) return texels;
            native->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture, 0, &box);
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (FAILED(native->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return texels;
            for (UINT row = 0; row < staging_desc.Height; ++row) {
              const auto* bytes = static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(row) * mapped.RowPitch);
              for (UINT column = 0; column < staging_desc.Width; ++column) {
                std::array<float, 4> texel = {};
                if (desc.Format == DXGI_FORMAT_R8_UNORM) {
                  texel[0] = static_cast<float>(bytes[column]) / 255.f;
                } else if (desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
                  std::array<uint16_t, 4> halves = {};
                  std::memcpy(halves.data(), bytes + (static_cast<size_t>(column) * sizeof(halves)), sizeof(halves));
                  for (size_t channel = 0; channel < texel.size(); ++channel) texel[channel] = renodx::utils::float16::Decode(halves[channel]);
                } else {
                  std::memcpy(texel.data(), bytes + (static_cast<size_t>(column) * sizeof(texel)), sizeof(texel));
                }
                texels.push_back(texel);
              }
            }
            native->Unmap(staging.Get(), 0);
            return texels;
          };
          const D3D11_BOX box = {.left = static_cast<UINT>(left), .top = static_cast<UINT>(top), .front = 0, .right = static_cast<UINT>(right), .bottom = static_cast<UINT>(bottom), .back = 1};
          const auto ambient_texels = read(dlaa_bridge::bridge.rt_ambient.texture.Get(), box);
          const auto combined_texels = read(objects.combined.Get(), box);
          const auto position_texels = read(dlaa_bridge::bridge.rt_positions.texture.Get(), box);
          const auto camera_texels = read(dlaa_bridge::bridge.rt_sun.texture.Get(), {.left = 1, .top = 0, .front = 0, .right = 2, .bottom = 1, .back = 1});
          const int columns = right - left;
          std::string& text = ambient_probe.text;
          text = std::format("Rays' AO at the cross: render pixel {},{} of {}x{}, range {:.2f} m (x the game's scale in the request), {} rays a frame, quarter rate {}, half resolution (NVIDIA) {}, in place of the game's AO {}, flags 0x{:X}.\n",
                             pixel_x, pixel_y, traced_width, traced_height, runtime.settings.ambient_range, runtime.settings.ambient_rays,
                             runtime.settings.ambient_quarter, runtime.settings.ambient_half, runtime.settings.ambient_alone, dlaa_bridge::bridge.shared != nullptr ? dlaa_bridge::bridge.shared->rt_flags : 0u);
          text += "Each block: the texels around it, the pixel in the middle (fewer at a screen edge). AO 1 is open, 0 black: every ray hit within the range.\n";
          const auto block = [&](const char* title, const std::vector<std::array<float, 4>>& texels, size_t channel) {
            text += std::format("{}:\n", title);
            for (size_t index = 0; index < texels.size(); ++index) {
              text += std::format("{:10.4f}{}", texels[index][channel], (index + 1) % static_cast<size_t>(columns) == 0 ? "\n" : " ");
            }
          };
          block("AO the rays left", ambient_texels, 0);
          block("AO the sun draws read", combined_texels, 0);
          block("View depth, metres (0: sky)", position_texels, 3);
          if (position_texels.size() == static_cast<size_t>(columns * (bottom - top)) && camera_texels.size() == 1) {
            const auto position_at = [&](int x, int y) {
              return position_texels[static_cast<size_t>(((std::clamp(y, 0, traced_height - 1) - top) * columns) + std::clamp(x, 0, traced_width - 1) - left)];
            };
            const auto& position = position_at(pixel_x, pixel_y);
            const auto difference = [](const std::array<float, 4>& a, const std::array<float, 4>& b) {
              return std::array<float, 3>{a[0] - b[0], a[1] - b[1], a[2] - b[2]};
            };
            // As the helper's SurfaceNormalBy (rt_surface_normal.hlsli), from the same positions.
            const auto& rows = runtime.traced_view_projection;
            const auto inverse_view_depth = [&](const std::array<float, 4>& place) {
              const auto from_eye = difference(place, camera_texels[0]);
              return 1.f / ((rows[12] * from_eye[0]) + (rows[13] * from_eye[1]) + (rows[14] * from_eye[2]));
            };
            const auto along = [&](int x, int y) {
              const auto seen = [&](int steps) {
                const int at_x = pixel_x + (steps * x);
                const int at_y = pixel_y + (steps * y);
                return at_x >= 0 && at_y >= 0 && at_x < traced_width && at_y < traced_height && position_at(at_x, at_y)[3] > 0.f;
              };
              const auto miss = [&](int side) {
                if (!seen(side) || !seen(2 * side)) return 1.0e30f;
                const float near_depth = inverse_view_depth(position_at(pixel_x + (side * x), pixel_y + (side * y)));
                const float far_depth = inverse_view_depth(position_at(pixel_x + (2 * side * x), pixel_y + (2 * side * y)));
                return std::abs((near_depth - far_depth) + (near_depth - inverse_view_depth(position)));
              };
              const float before = miss(-1);
              const float after = miss(1);
              const bool no_plane = before >= 1.0e30f && after >= 1.0e30f;
              if (no_plane ? seen(1) : (after <= before)) return difference(position_at(pixel_x + x, pixel_y + y), position);
              if (!no_plane || seen(-1)) return difference(position, position_at(pixel_x - x, pixel_y - y));
              const size_t row = (x != 0 ? 0 : 4);
              const float share = ((rows[row] * rows[12]) + (rows[row + 1] * rows[13]) + (rows[row + 2] * rows[14]))
                                  / ((rows[12] * rows[12]) + (rows[13] * rows[13]) + (rows[14] * rows[14]));
              return std::array<float, 3>{rows[row] - (share * rows[12]), rows[row + 1] - (share * rows[13]), rows[row + 2] - (share * rows[14])};
            };
            const auto along_x = along(1, 0);
            const auto along_y = along(0, 1);
            std::array<float, 3> normal = {(along_y[1] * along_x[2]) - (along_y[2] * along_x[1]),
                                           (along_y[2] * along_x[0]) - (along_y[0] * along_x[2]),
                                           (along_y[0] * along_x[1]) - (along_y[1] * along_x[0])};
            const float normal_length = std::sqrt((normal[0] * normal[0]) + (normal[1] * normal[1]) + (normal[2] * normal[2]));
            const auto to_camera = difference(camera_texels[0], position);
            const float facing = (normal[0] * to_camera[0]) + (normal[1] * to_camera[1]) + (normal[2] * to_camera[2]);
            const float sign_to_camera = (facing < 0.f ? -1.f : 1.f);
            const float length = (normal_length > 0.f ? normal_length : 1.f);
            const auto& eye = runtime.eye;
            text += std::format("World position {:.3f}, {:.3f}, {:.3f}, camera {:.3f}, {:.3f}, {:.3f}.\n", position[0] + eye[0], position[1] + eye[1],
                                position[2] + eye[2], camera_texels[0][0] + eye[0], camera_texels[0][1] + eye[1], camera_texels[0][2] + eye[2]);
            text += std::format("Normal the rays start from {:.3f}, {:.3f}, {:.3f} (y up{}), steps to its neighbours {:.4f} and {:.4f} m.\n",
                                normal[0] * sign_to_camera / length, normal[1] * sign_to_camera / length, normal[2] * sign_to_camera / length,
                                normal_length > 0.f ? "" : "; none: the rays use the way to the camera",
                                std::sqrt((along_x[0] * along_x[0]) + (along_x[1] * along_x[1]) + (along_x[2] * along_x[2])),
                                std::sqrt((along_y[0] * along_y[0]) + (along_y[1] * along_y[1]) + (along_y[2] * along_y[2])));
          }
        }
      }
    }
    if (reads_ao && game_ao == runtime.game_ao && runtime.combined_frame == runtime.frame) {
      native->PSSetShaderResources(draw.ao_slot, 1, objects.combined_srv.GetAddressOf());
    }
  }
  // The paths, the reflections' rays and the fog's read it too (the sun on what they meet, their sky), also with the game's shadows.
  if ((!runtime.settings.sun_shadows && !runtime.settings.path_tracing && !runtime.settings.reflections && !runtime.settings.fog_shadows) || runtime.sun_frame == runtime.frame
      || !dlaa_bridge::bridge.ray_tracing
      || !runtime.objects.constants) {
    return {};
  }
  ComPtr<ID3D11Buffer> lighting;
  native->PSGetConstantBuffers(draw.lighting_slot, 1, lighting.GetAddressOf());
  if (!lighting) return {};
  const internal::ComputeState kept(native);
  ComPtr<ID3D11Buffer> game_second;
  native->CSGetConstantBuffers(1, 1, game_second.GetAddressOf());
  const bool probe_sky = runtime.settings.path_ambient && runtime.settings.path_probe_sky && draw.environment_slot != UINT_MAX;
  const std::array<uint32_t, 8> offset = {draw.sun_direction, internal::ambient_cube, runtime.settings.path_ambient ? 1u : 0u, probe_sky ? 1u : 0u,
                                          internal::sun_colour, 0u, 0u, 0u};
  native->UpdateSubresource(runtime.objects.sun_constants.Get(), 0, nullptr, offset.data(), 0, 0);
  native->CSSetShader(runtime.objects.sun_shader.Get(), nullptr, 0);
  ID3D11UnorderedAccessView* sun = dlaa_bridge::bridge.rt_sun.uav.Get();
  constexpr UINT KEEP_COUNT = UINT_MAX;
  native->CSSetUnorderedAccessViews(0, 1, &sun, &KEEP_COUNT);
  ID3D11Buffer* constants[] = {lighting.Get(), runtime.objects.sun_constants.Get()};
  native->CSSetConstantBuffers(0, 2, constants);
  ComPtr<ID3D11Buffer> game_third;
  if (draw.sky_harmonics_slot != UINT_MAX) {
    ComPtr<ID3D11ShaderResourceView> harmonics;
    native->PSGetShaderResources(draw.sky_harmonics_slot, 1, harmonics.GetAddressOf());
    native->CSSetShaderResources(0, 1, harmonics.GetAddressOf());
    ComPtr<ID3D11Buffer> camera;
    native->PSGetConstantBuffers(draw.camera_slot, 1, camera.GetAddressOf());
    native->CSGetConstantBuffers(2, 1, game_third.GetAddressOf());
    native->CSSetConstantBuffers(2, 1, camera.GetAddressOf());
  }
  // The environment maps at t1 (ComputeState puts the game's back), their weights at b3, their sampler at s0.
  ComPtr<ID3D11Buffer> game_fourth;
  ComPtr<ID3D11SamplerState> game_sampler;
  if (probe_sky) {
    ComPtr<ID3D11ShaderResourceView> environment_maps;
    native->PSGetShaderResources(draw.environment_slot, 1, environment_maps.GetAddressOf());
    native->CSSetShaderResources(1, 1, environment_maps.GetAddressOf());
    ComPtr<ID3D11Buffer> environment;
    native->PSGetConstantBuffers(draw.environment_slot, 1, environment.GetAddressOf());
    native->CSGetConstantBuffers(3, 1, game_fourth.GetAddressOf());
    native->CSSetConstantBuffers(3, 1, environment.GetAddressOf());
    ComPtr<ID3D11SamplerState> sampler;
    native->PSGetSamplers(draw.environment_slot, 1, sampler.GetAddressOf());
    native->CSGetSamplers(0, 1, game_sampler.GetAddressOf());
    native->CSSetSamplers(0, 1, sampler.GetAddressOf());
  }
  native->Dispatch(1, 1, 1);
  native->CSSetConstantBuffers(1, 1, game_second.GetAddressOf());
  if (draw.sky_harmonics_slot != UINT_MAX) native->CSSetConstantBuffers(2, 1, game_third.GetAddressOf());
  if (probe_sky) {
    native->CSSetConstantBuffers(3, 1, game_fourth.GetAddressOf());
    native->CSSetSamplers(0, 1, game_sampler.GetAddressOf());
  }
  runtime.sun_frame = runtime.frame;
  return {};
};

#if defined(RENODX_TW_TRACED_GI_FORM)
// Our AO on the game's own ambient in RTXPT's multi-bounce form (screen_space_shadows.hpp PatchAmbient; DeferredLightingCombine.hlsl
// :56-66: only where no bounce is traced), the add-on's OnPresent: Global Illumination Off.
static std::atomic_bool multi_bounce_ao = false;

// At each main view's sun draw patched for it, with our AO (GT-VBAO's or the rays') in the pass's target this frame, or the rays'
// put at the sun draws in place of it (OnSunDraw: no AO pass of the game's, its SSAO off, or a trace left to these draws; the same rays as there): t51 = (0, 1),
// the game's ambient cube kept and the factor on; unbound after the draw (the Light Bounce's bypass skips post callbacks).
constexpr auto OnMultiBounceDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!multi_bounce_ao.load(std::memory_order_relaxed)) return {};
  const auto& draw = command.template GetCallbackData<light_bounce::SunDraw>();
  auto* native = internal::NativeContext(command.cmd_list);
  bool foliage = false;
  if (native == nullptr || !frame_history::MainViewport(native) || PathsReplaceAmbient()
      || !screen_space_shadows::AmbientPatched(draw.shader_hash, &foliage)) {
    return {};
  }
  // Before this module's lock: it takes the AO pass's own.
  const bool in_pass_target = ao_pass::OursThisFrame();
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (!in_pass_target && !(runtime.combined_frame == runtime.frame && dlaa_bridge::AmbientDenoisedElsewhere())) return {};
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (runtime.ambient_kept_device != device) {
    constexpr std::array<float, 2> KEPT = {0.f, 1.f};
    const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32_FLOAT,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = KEPT.data(), .SysMemPitch = sizeof(KEPT)};
    ComPtr<ID3D11Texture2D> texture;
    runtime.ambient_kept_device = device;
    runtime.ambient_kept.Reset();
    if (SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf()))) {
      device->CreateShaderResourceView(texture.Get(), nullptr, runtime.ambient_kept.GetAddressOf());
    }
  }
  if (!runtime.ambient_kept) return {};
  native->PSSetShaderResources(screen_space_shadows::internal::AMBIENT_SLOT, 1, runtime.ambient_kept.GetAddressOf());
  return {.finalize_callback = [](Context& post, const void*) {
    if (auto* post_native = internal::NativeContext(post.cmd_list); post_native != nullptr) {
      ID3D11ShaderResourceView* none = nullptr;
      post_native->PSSetShaderResources(screen_space_shadows::internal::AMBIENT_SLOT, 1, &none);
    }
  }};
};
#endif

namespace internal {
// A texture of one texel of 1, its view; null: not made.
inline ComPtr<ID3D11ShaderResourceView> MakeOnes(ID3D11Device* device) {
  constexpr float ONE = 1.f;
  const D3D11_TEXTURE2D_DESC one = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                    .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = &ONE, .SysMemPitch = 4};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  if (FAILED(device->CreateTexture2D(&one, &data, texture.GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()))) {
    return {};
  }
  return view;
}

// Six float3 registers from `ambient_cube` on.
constexpr UINT AMBIENT_CUBE_BYTES = 96;
// The game's lighting constants with `bytes` of them from `offset` on at 0: a copy made once a frame. Null: not made. Under the lock.
inline ID3D11Buffer* LightingWithout(ID3D11DeviceContext* native, ID3D11Buffer* game_lighting, UINT offset, UINT bytes, DeviceObjects::LightingCopy* copy) {
  auto& objects = runtime.objects;
  if (game_lighting == nullptr || !objects.device) return nullptr;
  D3D11_BUFFER_DESC desc = {};
  game_lighting->GetDesc(&desc);
  if (desc.ByteWidth < offset + bytes) return nullptr;
  if (copy->bytes != desc.ByteWidth) {
    *copy = {};
    const D3D11_BUFFER_DESC constants = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_BUFFER_DESC changed = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
    if (FAILED(objects.device->CreateBuffer(&constants, nullptr, copy->constants.GetAddressOf()))
        || FAILED(objects.device->CreateBuffer(&changed, nullptr, copy->changed.GetAddressOf()))) {
      return nullptr;
    }
    copy->bytes = desc.ByteWidth;
  }
  if (!objects.lighting_zeros) {
    constexpr std::array<float, AMBIENT_CUBE_BYTES / 4> ZEROS = {};
    const D3D11_BUFFER_DESC zeros = {.ByteWidth = AMBIENT_CUBE_BYTES, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = ZEROS.data()};
    if (FAILED(objects.device->CreateBuffer(&zeros, &data, objects.lighting_zeros.GetAddressOf()))) return nullptr;
  }
  if (copy->frame != runtime.frame || copy->source.Get() != game_lighting) {
    native->CopyResource(copy->changed.Get(), game_lighting);
    const D3D11_BOX zeros = {.left = 0, .top = 0, .front = 0, .right = bytes, .bottom = 1, .back = 1};
    native->CopySubresourceRegion(copy->changed.Get(), 0, offset, 0, 0, objects.lighting_zeros.Get(), 0, &zeros);
    native->CopyResource(copy->constants.Get(), copy->changed.Get());
    copy->frame = runtime.frame;
    copy->source = game_lighting;
    // A copy made of this one holds the numbers before.
    for (DeviceObjects::LightingCopy* const further : {&objects.no_ambient_cube, &objects.no_environment}) {
      if (further->source.Get() == copy->constants.Get()) further->source.Reset();
    }
  }
  return copy->constants.Get();
}

// Without its ambient cube.
inline ID3D11Buffer* WithoutAmbientCube(ID3D11DeviceContext* native, ID3D11Buffer* game_lighting) {
  return LightingWithout(native, game_lighting, ambient_cube * 4, AMBIENT_CUBE_BYTES, &runtime.objects.no_ambient_cube);
}

// Without its environment's reflection: Attila's `g_apply_environment_specular`, the first number, at 0.
inline ID3D11Buffer* WithoutEnvironment(ID3D11DeviceContext* native, ID3D11Buffer* game_lighting) {
  return LightingWithout(native, game_lighting, 0, sizeof(uint32_t), &runtime.objects.no_environment);
}

// objects.ambient_off made once; false: not made. Under the lock.
inline bool MakeOpenAmbient() {
  auto& objects = runtime.objects;
  if (!objects.ambient_off) {
    objects.ambient_off = MakeOnes(objects.device.Get());
  }
  return objects.ambient_off != nullptr;
}
}  // namespace internal

// Path-Traced Ambient, at each sun light draw after OnSunDraw (its rt_sun read the game's ambient cube first: the
// paths' sky; the paths bring the occluded sky's light instead). A sun shader whose diffuse ambient screen_space_shadows
// patched: t51 a texel of 1 (its diffuse ambient off, the foliage's sky sheen from the cube kept; ATN's debug32: zeroing
// the cube took that sheen too, the far ground came out darker and warmer), its foliage ones also t52 the sun texture
// (their share of the bounce: light_bounce_apply); both unbound after it. Else the draw's lighting constants without the
// game's ambient cube (the copy made once a frame), the game's put back after it. Only while the paths run (a frame
// after neither their bounce nor a kept one, TraceLightBounce's PATHS_KEPT_FRAMES, keeps the game's ambient). Put back in
// finalize callbacks: the Light Bounce draws the sun draw itself (bypass), which skips post callbacks (ATN's debug33: t51
// left bound took the ambient away under Rays and Off).
constexpr auto OnPathAmbientDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!internal::active.load(std::memory_order_relaxed)) return {};
  const auto& draw = command.template GetCallbackData<light_bounce::SunDraw>();
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr || !frame_history::MainViewport(native) || !PathsReplaceAmbient()) return {};
  // Before this module's lock: it takes the screen-space shadows' own (neither module holds its lock while it asks the other).
  bool foliage = false;
  const bool patched = screen_space_shadows::AmbientPatched(draw.shader_hash, &foliage);
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& objects = runtime.objects;
  // Asked under the first lock; the device can have ended before this one.
  if (!internal::PathsReplaceAmbientNow() || !objects.device) return {};
  if (patched) {
    if (!internal::MakeOpenAmbient()) return {};
    std::array<ID3D11ShaderResourceView*, 2> views = {objects.ambient_off.Get(), foliage ? dlaa_bridge::bridge.rt_sun.srv.Get() : nullptr};
#if defined(RENODX_TW_TRACED_GI_FORM)
    // The rays' whole light on every lighting model [NV: RTXPT DeferredLightingCombine.hlsl:68]. The game's share on its foliage and
    // skin (0.6 or 0.8) belongs to the ambient cube taken out here: a test alone (RENODX_TW_BOUNCE_GAME_SHARE set).
    static const bool game_share = GetEnvironmentVariableA("RENODX_TW_BOUNCE_GAME_SHARE", nullptr, 0) != 0;
    if (!game_share) {
      views[1] = nullptr;
    }
#endif
    native->PSSetShaderResources(screen_space_shadows::internal::AMBIENT_SLOT, static_cast<UINT>(views.size()), views.data());
    return {.finalize_callback = [](Context& post, const void*) {
      auto* post_native = internal::NativeContext(post.cmd_list);
      if (post_native == nullptr) return;
      const std::array<ID3D11ShaderResourceView*, 2> none = {};
      post_native->PSSetShaderResources(screen_space_shadows::internal::AMBIENT_SLOT, static_cast<UINT>(none.size()), none.data());
    }};
  }
  ComPtr<ID3D11Buffer> game_lighting;
  native->PSGetConstantBuffers(draw.lighting_slot, 1, game_lighting.GetAddressOf());
  ID3D11Buffer* const no_cube = internal::WithoutAmbientCube(native, game_lighting.Get());
  if (no_cube == nullptr) return {};
  native->PSSetConstantBuffers(draw.lighting_slot, 1, &no_cube);
  runtime.ambient_game_lighting = std::move(game_lighting);
  runtime.ambient_slot = draw.lighting_slot;
  return {.finalize_callback = [](Context& post, const void*) {
    auto* post_native = internal::NativeContext(post.cmd_list);
    auto& post_runtime = internal::runtime;
    const std::unique_lock post_lock(post_runtime.mutex);
    if (post_native != nullptr) {
      post_native->PSSetConstantBuffers(post_runtime.ambient_slot, 1, post_runtime.ambient_game_lighting.GetAddressOf());
    }
    post_runtime.ambient_game_lighting.Reset();
  }};
};

namespace internal {

// InstallPointLights' light source where a light draw holds its one light in a pixel shader constant buffer (Rome II's
// point_light_PS: position c0, colour c1.xyz, reach c1.w) instead of instances: the buffers seen bound at that slot at the
// light draws (the oldest given up for a new one), each with its last upload's first two rows, read on the CPU as the
// game writes them (Map / Unmap, UpdateSubresource).
constexpr UINT NO_LIGHT_CONSTANTS = UINT_MAX;
static UINT light_constants_slot = NO_LIGHT_CONSTANTS;
struct LightUpload {
  std::atomic<ID3D11Buffer*> buffer = nullptr;
  std::array<float, 8> rows = {};  // c0, c1 of its last upload
  bool valid = false;              // `rows` are its last upload
};
static std::shared_mutex light_upload_mutex;  // rows, valid, light_upload_next
static std::array<LightUpload, 4> light_uploads;
static size_t light_upload_next = 0;
static bool light_uploads_full_logged = false;
// Set while the rays trace the local lights (by the light draws): else every buffer event returns on this alone.
static std::atomic_bool light_uploads_watched = false;
// The watched buffer this thread mapped for writing, and where: copied at its unmap.
static thread_local LightUpload* mapped_light_upload = nullptr;
static thread_local const std::byte* mapped_light_data = nullptr;
// The light of the light draw at hand (OnPointLightDraw's thread; DrawnLightTraced): place and reach, 0 where no upload told it.
static thread_local std::array<float, 4> drawn_light = {};

inline LightUpload* FindLightUpload(ID3D11Buffer* buffer) {
  const auto found = std::ranges::find_if(light_uploads, [buffer](const LightUpload& upload) {
    return upload.buffer.load(std::memory_order_relaxed) == buffer;
  });
  return (found == light_uploads.end()) ? nullptr : &*found;
}

inline void OnMapLightConstants(reshade::api::device*, reshade::api::resource resource, uint64_t offset, uint64_t,
                                reshade::api::map_access access, void** data) {
  if (!light_uploads_watched.load(std::memory_order_relaxed) || access == reshade::api::map_access::read_only) return;
  auto* upload = FindLightUpload(reinterpret_cast<ID3D11Buffer*>(resource.handle));
  if (upload == nullptr) return;
  {
    const std::unique_lock lock(light_upload_mutex);
    upload->valid = false;
  }
  if (offset == 0 && data != nullptr && *data != nullptr) {
    mapped_light_upload = upload;
    mapped_light_data = static_cast<const std::byte*>(*data);
  }
}

// Before the native Unmap, while the pointer is still valid.
inline void OnUnmapLightConstants(reshade::api::device*, reshade::api::resource resource) {
  if (mapped_light_upload == nullptr || mapped_light_upload->buffer.load(std::memory_order_relaxed) != reinterpret_cast<ID3D11Buffer*>(resource.handle)) {
    return;
  }
  {
    const std::unique_lock lock(light_upload_mutex);
    std::memcpy(mapped_light_upload->rows.data(), mapped_light_data, sizeof(mapped_light_upload->rows));
    mapped_light_upload->valid = true;
  }
  mapped_light_upload = nullptr;
  mapped_light_data = nullptr;
}

// UpdateSubresource (ReShade reports the immediate context's only): kept where it writes both rows.
inline bool OnUpdateLightConstants(reshade::api::device*, const void* data, reshade::api::resource resource, uint64_t offset,
                                   uint64_t size) {
  if (!light_uploads_watched.load(std::memory_order_relaxed)) return false;
  auto* upload = FindLightUpload(reinterpret_cast<ID3D11Buffer*>(resource.handle));
  if (upload == nullptr) return false;
  const std::unique_lock lock(light_upload_mutex);
  upload->valid = data != nullptr && offset == 0 && size >= sizeof(upload->rows);
  if (upload->valid) {
    std::memcpy(upload->rows.data(), data, sizeof(upload->rows));
  }
  return false;
}

// The game's device is going away: its readback buffers with it, and the light buffers watched.
// Rays Replace Point Light Shadows (InstallPointShadowLights): our builds of the game's point-shadowed light shaders (made at
// their first draw).
constexpr size_t POINT_SHADOW_LIGHT_COUNT = 32;
static bool point_shadow_lights_installed = false;
static std::array<std::span<const uint8_t>, POINT_SHADOW_LIGHT_COUNT> point_shadow_codes = {};
struct PointShadowObjects {
  ComPtr<ID3D11Device> device;
  std::array<ComPtr<ID3D11PixelShader>, POINT_SHADOW_LIGHT_COUNT> shaders = {};
};
static PointShadowObjects point_shadow_objects;
// The game's shader of a replaced draw, put back after it (the draw's thread's).
static thread_local ComPtr<ID3D11PixelShader> point_shadow_kept;
static std::atomic_bool point_shadows_applied = false;

inline void OnDestroyPointLightDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  if (point_light_readback.device.Get() == reinterpret_cast<ID3D11Device*>(device->get_native())) {
    point_light_readback = {};
  }
  if (point_shadow_objects.device.Get() == reinterpret_cast<ID3D11Device*>(device->get_native())) {
    point_shadow_objects = {};
  }
  const std::unique_lock lock(light_upload_mutex);
  for (auto& upload : light_uploads) {
    upload.buffer.store(nullptr, std::memory_order_relaxed);
    upload.valid = false;
  }
}

inline void OnInitInputLayout(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                              const reshade::api::pipeline_subobject* subobjects, reshade::api::pipeline pipeline) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    if (subobject.type != reshade::api::pipeline_subobject_type::input_layout) continue;
    std::vector<InputPosition> positions;
    for (const auto& element : std::span(static_cast<const reshade::api::input_element*>(subobject.data), subobject.count)) {
      if (element.semantic != nullptr && std::string_view(element.semantic) == "POSITION" && element.semantic_index != 0) {
        positions.push_back({.semantic_index = element.semantic_index, .slot = element.buffer_binding, .offset = element.offset});
      }
    }
    if (positions.size() < 2) continue;
    const std::unique_lock lock(point_light_mutex);
    point_light_layouts[pipeline.handle] = std::move(positions);
  }
}

inline void OnDestroyInputLayout(reshade::api::device*, reshade::api::pipeline pipeline) {
  const std::unique_lock lock(point_light_mutex);
  point_light_layouts.erase(pipeline.handle);
}

}  // namespace internal

// Where a light draw's instances keep each light: the POSITION semantic indices of its colour (16 bytes) and of its world
// position with its reach after it (16 bytes). `shadows_only`: LocalLight's (Warhammer II's spot lights: POSITION4, then
// POSITION1 with POSITION2.x its range). `stream_shader`: lights the vertex shader makes from a particle list, not from
// instance buffers (Troy's and Pharaoh's fires, particle lights 643FC156 / 5AD46115): a geometry shader taking that vertex
// shader's outputs, one point an instance, and streaming out each light's record (STREAMED_LIGHT_BYTES: position and
// reach, then colour; reach 0 where the instance is not drawn); for the rays alone (the screen-space torch shadows take
// instance buffers). Empty: the instances' semantics. `enabled`: a row of the family's own (its binding; Pharaoh's Fire
// Shadows from Particle Lights): its draws left alone while it is 0. Null: Torch and Fire Shadows' rows alone.
struct LightInstances {
  uint32_t colour = 1;
  uint32_t position = 2;
  bool shadows_only = false;
  std::span<const uint8_t> stream_shader = {};
  const float* enabled = nullptr;
};
// Attila's and the other games' point lights.
inline constexpr LightInstances POINT_LIGHTS = {};
namespace internal {
// The point-shadowed light draws' (InstallPointShadowLights): POINT_LIGHTS' layout, read only while their row is on.
static LightInstances point_shadow_instances = {};

// Where the light draw bound now keeps each light in its instances; none: its input layout has no such two places in one buffer.
inline std::optional<PointLightLayout> BoundLightLayout(ID3D11DeviceContext* native, const LightInstances& light_instances) {
  ComPtr<ID3D11InputLayout> input_layout;
  native->IAGetInputLayout(input_layout.GetAddressOf());
  const std::shared_lock lock(point_light_mutex);
  const auto found = point_light_layouts.find(reinterpret_cast<uintptr_t>(input_layout.Get()));
  if (found == point_light_layouts.end()) return std::nullopt;
  const auto& positions = found->second;
  const auto colour = std::ranges::find(positions, light_instances.colour, &InputPosition::semantic_index);
  const auto position = std::ranges::find(positions, light_instances.position, &InputPosition::semantic_index);
  if (colour == positions.end() || position == positions.end() || colour->slot != position->slot) return std::nullopt;
  return PointLightLayout{.slot = position->slot, .colour = colour->offset, .position = position->offset};
}
}  // namespace internal

// The 64-bit engine plugin's frame rows (attila64_plugin_link.hpp OnLightRow): the newest submit frame, for E-ID0's log.
inline void NoteSubmitFrame(uint32_t submit_frame) {
  internal::light_id_log.submit_frame.store(submit_frame, std::memory_order_relaxed);
}

// Whether an E-ID0 window wants the engine plugin's light rows (the present's Update).
inline bool LightIdWanted() {
  return internal::light_id_log.wanted.load(std::memory_order_relaxed);
}

// Whether the light of the light draw at hand (one a draw, InstallPointLights' light_constants; asked after OnPointLightDraw) is among
// the lights BindLocalLights bound for it, by its place as rt_local_lights.hlsli RtLocalLightTraced finds it. Not among them (past
// Torch and Fire Shadow Lights, its first frames in view, its upload not seen): no ray shadows it.
inline bool DrawnLightTraced() {
  const auto& drawn = internal::drawn_light;
  if (!(drawn[3] > 0.f)) return false;
  auto& runtime = internal::runtime;
  const std::shared_lock lock(runtime.mutex);
  return runtime.traced_frame == runtime.frame && std::ranges::any_of(runtime.lights, [&](const std::array<float, 4>& light) {
    const float x = light[0] - drawn[0];
    const float y = light[1] - drawn[1];
    const float z = light[2] - drawn[2];
    return (x * x) + (y * y) + (z * z) < RT_LIGHT_MATCH_DISTANCE * RT_LIGHT_MATCH_DISTANCE;
  });
}

// A point light draw (the addon's replaced light shaders with rt_local_lights.hlsli): its instances copied for the next
// traces; this frame's traced lights' bits and positions bound (put back after). Without rays tracing them, the
// screen-space shadows' Torch and Fire Shadows' (screen_space_lights.hpp) where on.
constexpr auto OnPointLightDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const auto& light_instances = command.template GetCallbackData<LightInstances>();
  // Real torches are lit by the whole list, so its row does not leave a family out.
  if (light_instances.enabled != nullptr && *light_instances.enabled == 0.f && !internal::TorchReal()) return {};
  // The callback data is one for every hash of a family: the falloff by the draw's own shader.
  const uint8_t falloff = (std::ranges::find(internal::linear_falloff_shaders, command.matched_shader_hash)
                                   != internal::linear_falloff_shaders.end()
                               ? dlaa_bridge::RT_LIGHT_LINEAR
                               : dlaa_bridge::RT_LIGHT_SMOOTH);
  const uint64_t light_frame = internal::light_frame.load(std::memory_order_relaxed);
  const bool collected = (light_frame & 1u) != 0u;
  const bool traced = (light_frame & 2u) != 0u;
  // A family with a row is the rays' alone: the screen-space shadows never stand in for the game's own ones.
  const bool screen_shadows = !traced && light_instances.enabled == nullptr && screen_space_lights::Wanted();
  const uint64_t frame = light_frame >> 2;
  // The draw's one light in a pixel shader constant buffer (InstallPointLights' light_constants): its last upload (this
  // draw's) for the next trace, the buffer watched from now (its first light missed). Not traced: nothing watched, what
  // was kept stale.
  if (internal::light_constants_slot != internal::NO_LIGHT_CONSTANTS) {
    internal::drawn_light = {};
    if (!traced) {
      if (internal::light_uploads_watched.exchange(false, std::memory_order_relaxed)) {
        const std::unique_lock lock(internal::light_upload_mutex);
        for (auto& upload : internal::light_uploads) upload.valid = false;
      }
      return {};
    }
    auto* native = internal::NativeContext(command.cmd_list);
    if (native == nullptr) return {};
    ComPtr<ID3D11Buffer> constants;
    native->PSGetConstantBuffers(internal::light_constants_slot, 1, constants.GetAddressOf());
    D3D11_BUFFER_DESC desc = {};
    if (constants) constants->GetDesc(&desc);
    std::array<float, 8> rows = {};
    bool uploaded = false;
    if (desc.ByteWidth >= sizeof(rows)) {
      const std::unique_lock lock(internal::light_upload_mutex);
      if (auto* upload = internal::FindLightUpload(constants.Get()); upload == nullptr) {
        auto& replaced = internal::light_uploads[internal::light_upload_next];
        internal::light_upload_next = (internal::light_upload_next + 1) % internal::light_uploads.size();
        if (replaced.buffer.load(std::memory_order_relaxed) != nullptr && !std::exchange(internal::light_uploads_full_logged, true)) {
          renodx::utils::log::i(std::format("[Total War] Local lights: one buffer more at b{} than the {} watched; the oldest is given up.",
                                            internal::light_constants_slot, internal::light_uploads.size()));
        }
        replaced.valid = false;
        replaced.buffer.store(constants.Get(), std::memory_order_relaxed);
      } else if (upload->valid) {
        rows = upload->rows;
        uploaded = true;
      }
    }
    internal::light_uploads_watched.store(true, std::memory_order_relaxed);
    if (uploaded) {
      const float scale = internal::host.local_light_scale;
      internal::drawn_light = {rows[0], rows[1], rows[2], rows[7]};
      AddLocalLight({.light = internal::drawn_light, .colour = {rows[4] * scale, rows[5] * scale, rows[6] * scale, 0.f}, .falloff = falloff});
      if (!std::exchange(internal::point_lights_read, true)) {
        renodx::utils::log::i(std::format("[Total War] Local lights: the first read from a light draw's constants (b{}).", internal::light_constants_slot));
      }
    }
    if (!BindLocalLights(native)) return {};
    return {.post_callback = [](Context& post, const void*) {
      auto* post_native = internal::NativeContext(post.cmd_list);
      if (post_native != nullptr) UnbindLocalLights(post_native);
    }};
  }
  if (!collected && !screen_shadows) return {};
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr) return {};
  if (collected) {
    internal::TurnLightRing(native, frame);
  }
  auto& readback = internal::point_light_readback;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  // The log armed: a new copy's header with its draw's view, and the slot's camera (the frame's trace comes before its light
  // draws, which read it).
  const auto log_light_copy = [&](const internal::PointLightCopy& copy) {
    if (internal::light_id_frames == 0) return;
    auto& fill = internal::light_id_log.fills[readback.current];
    {
      const std::shared_lock lock(internal::runtime.mutex);
      if (internal::runtime.traced_frame == frame) {
        fill.view_projection = internal::runtime.traced_view_projection;
      }
    }
    D3D11_VIEWPORT viewport = {};
    UINT viewports = 1;
    native->RSGetViewports(&viewports, &viewport);
    ComPtr<ID3D11RenderTargetView> target_view;
    native->OMGetRenderTargets(1, target_view.GetAddressOf(), nullptr);
    D3D11_TEXTURE2D_DESC target_desc = {};
    if (target_view) {
      ComPtr<ID3D11Resource> target;
      target_view->GetResource(target.GetAddressOf());
      if (ComPtr<ID3D11Texture2D> texture; SUCCEEDED(target.As(&texture))) {
        texture->GetDesc(&target_desc);
      }
    }
    ComPtr<ID3D11Buffer> camera_buffer;
    native->PSGetConstantBuffers(internal::host.camera_slot, 1, camera_buffer.GetAddressOf());
    Camera camera;
    if (!camera_buffer || internal::host.camera == nullptr || !internal::host.camera(camera_buffer.Get(), &camera)) {
      camera = {};
    }
    fill.copies.push_back({.count = copy.count,
                           .stride = copy.stride,
                           .position = copy.layout.position,
                           .flags = (copy.shadows_only ? internal::LIGHT_COPY_SHADOWS_ONLY : 0u) | (copy.streamed ? internal::LIGHT_COPY_STREAMED : 0u)
                                    | (copy.main_view ? 0u : internal::LIGHT_COPY_OTHER_VIEW)
                                    | (uint32_t{copy.falloff} << internal::LIGHT_COPY_FALLOFF_SHIFT),
                           .viewport = {viewport.TopLeftX, viewport.TopLeftY, viewport.Width, viewport.Height},
                           .target = {target_desc.Width, target_desc.Height},
                           .view_projection = camera.view_projection});
  };
  // Lights a particle list makes (LightInstances::stream_shader): the draw again as points, one vertex an instance, its
  // vertex shader's outputs streamed out as light records into the ring, read as instances are; the game's geometry and pixel
  // stages, stream targets and topology put back.
  if (!light_instances.stream_shader.empty()) {
    if (!collected) return {};
    if constexpr (requires { command.arguments.first_index; }) {
      constexpr UINT RECORD = internal::STREAMED_LIGHT_BYTES;
      if (!readback.stream_output && !readback.stream_failed) {
        const std::array<D3D11_SO_DECLARATION_ENTRY, 2> entries = {{
            {.SemanticName = "POSITION", .SemanticIndex = 0, .ComponentCount = 4},
            {.SemanticName = "COLOR", .SemanticIndex = 0, .ComponentCount = 4},
        }};
        const D3D11_BUFFER_DESC streamed_desc = {.ByteWidth = internal::POINT_LIGHT_BYTES, .Usage = D3D11_USAGE_DEFAULT,
                                                 .BindFlags = D3D11_BIND_STREAM_OUTPUT};
        readback.stream_failed =
            FAILED(device->CreateBuffer(&streamed_desc, nullptr, readback.streamed.GetAddressOf()))
            || FAILED(device->CreateGeometryShaderWithStreamOutput(light_instances.stream_shader.data(), light_instances.stream_shader.size(), entries.data(),
                                                                   static_cast<UINT>(entries.size()), &RECORD, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                                   readback.stream_output.GetAddressOf()));
        renodx::utils::log::i(readback.stream_failed ? "[Total War] Local lights: no stream output for the particle lights: not read."
                                                     : "[Total War] Local lights: the particle lights streamed from their vertex shader.");
      }
      auto& buffer = readback.staging[readback.current];
      UINT& used = readback.used[readback.current];
      const UINT count = std::min(command.arguments.instance_count, (internal::POINT_LIGHT_BYTES - used) / RECORD);
      if (buffer && readback.stream_output && count != 0) {
        ComPtr<ID3D11GeometryShader> game_geometry_shader;
        ComPtr<ID3D11PixelShader> game_pixel_shader;
        ComPtr<ID3D11Buffer> game_output;
        D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
        native->GSGetShader(game_geometry_shader.GetAddressOf(), nullptr, nullptr);
        native->PSGetShader(game_pixel_shader.GetAddressOf(), nullptr, nullptr);
        native->SOGetTargets(1, game_output.GetAddressOf());
        native->IAGetPrimitiveTopology(&topology);
        ID3D11Buffer* target = readback.streamed.Get();
        constexpr UINT START = 0;
        native->GSSetShader(readback.stream_output.Get(), nullptr, 0);
        native->PSSetShader(nullptr, nullptr, 0);
        native->SOSetTargets(1, &target, &START);
        native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
        native->DrawIndexedInstanced(1, count, command.arguments.first_index, command.arguments.vertex_offset, command.arguments.first_instance);
        ID3D11Buffer* output = game_output.Get();
        constexpr UINT APPEND = UINT_MAX;
        native->SOSetTargets(1, &output, &APPEND);
        native->GSSetShader(game_geometry_shader.Get(), nullptr, 0);
        native->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
        native->IASetPrimitiveTopology(topology);
        const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = count * RECORD, .bottom = 1, .back = 1};
        native->CopySubresourceRegion(buffer.Get(), 0, used, 0, 0, readback.streamed.Get(), 0, &box);
        readback.copies[readback.current].push_back({.offset = used, .count = count, .stride = RECORD, .layout = {.colour = 16},
                                                     .shadows_only = light_instances.shadows_only, .streamed = true, .falloff = falloff,
                                                     .main_view = frame_history::MainViewport(native)});
        log_light_copy(readback.copies[readback.current].back());
        used += count * RECORD;
      }
    }
    if (!traced || !BindLocalLights(native)) return {};
    return {.post_callback = [](Context& post, const void*) {
      auto* post_native = internal::NativeContext(post.cmd_list);
      if (post_native != nullptr) UnbindLocalLights(post_native);
    }};
  }
  const auto known_layout = internal::BoundLightLayout(native, light_instances);
  const bool layout_known = known_layout.has_value();
  const auto layout = known_layout.value_or(internal::PointLightLayout{});
  ComPtr<ID3D11Buffer> instances;
  UINT stride = 0;
  UINT offset = 0;
  // Without its layout the instances' place isn't known: the mesh's vertices would be read as lights.
  if (layout_known) {
    native->IAGetVertexBuffers(layout.slot, 1, instances.GetAddressOf(), &stride, &offset);
  } else if (!std::exchange(internal::point_light_layout_missed, true)) {
    renodx::utils::log::i(std::format("[Total War] Local lights: a light draw's input layout has no POSITION{} and POSITION{} in one buffer: not read.",
                                      light_instances.colour, light_instances.position));
  }
  UINT instance_count = 0;
  UINT first_instance = 0;
  if constexpr (requires { command.arguments.instance_count; }) {
    instance_count = command.arguments.instance_count;
    first_instance = command.arguments.first_instance;
  }
  const bool readable = instances && std::max(layout.colour, layout.position) + 16 <= stride;
  const UINT first = offset + (first_instance * stride);
  if (collected) {
    auto& buffer = readback.staging[readback.current];
    UINT& used = readback.used[readback.current];
    const UINT count = (stride == 0) ? 0 : std::min(instance_count, (internal::POINT_LIGHT_BYTES - used) / stride);
    if (readable && buffer && count != 0) {
      const D3D11_BOX box = {.left = first, .top = 0, .front = 0, .right = first + (count * stride), .bottom = 1, .back = 1};
      native->CopySubresourceRegion(buffer.Get(), 0, used, 0, 0, instances.Get(), 0, &box);
      readback.copies[readback.current].push_back(
          {.offset = used, .count = count, .stride = stride, .layout = layout, .shadows_only = light_instances.shadows_only, .falloff = falloff,
           .main_view = frame_history::MainViewport(native)});
      log_light_copy(readback.copies[readback.current].back());
      used += count * stride;
    }
  }
  if (traced) {
    if (!BindLocalLights(native)) return {};
  } else if (!screen_shadows) {
    return {};
  } else if (!screen_space_lights::OnLightDraw(native, {.buffer = (readable ? instances.Get() : nullptr),
                                                         .first = first,
                                                         .count = instance_count,
                                                         .stride = stride,
                                                         .position = layout.position,
                                                         .colour = layout.colour})) {
    return {};
  }
  return {.post_callback = [](Context& post, const void*) {
    auto* post_native = internal::NativeContext(post.cmd_list);
    if (post_native != nullptr) UnbindLocalLights(post_native);
  }};
};

// Attila's and Thrones' point light shaders without the game's point shadow maps (shaders/pointlight00-07: smooth and
// linear falloff, standard and skin lighting, high and low detail).
constexpr std::array<uint32_t, 8> POINT_LIGHT_SHADERS = {0x6426B042, 0x90981DA1, 0x89FF812E, 0xFD3BF1A8,
                                                         0x593989DE, 0x0D7A1213, 0xB8F368CF, 0xC9E4E52D};

#if defined(RENODX_TW_TRACED_GI_FORM)
// Attila's point light shaders that multiply the game's AO in: the 20 that light stone, metal and cloth (slm), each by one
// Sample of s_ssao at t4 with s0, which nothing else in them reads (test/tw_ao_indirect).
constexpr std::array<uint32_t, 20> TORCH_AO_SHADERS = {
    0x6426B042, 0x89FF812E, 0x593989DE, 0xB8F368CF, 0xC15B836C, 0xC499C463, 0x2F02F050, 0xEA5A7C4F, 0xD0F7E8B9, 0xA932AFD8,
    0x181545DF, 0xA7D5B0B1, 0x463D51CA, 0x194C988B, 0xD18997A5, 0xB5C224DF, 0xD17728DD, 0x490DFC4B, 0xE48A600D, 0x5C3798EA};

// Such a light's draw with our AO (the rays' or GT-VBAO) in the game's target this frame: a texel of 1 in its place, so the AO darkens the
// sky's light alone [NV: RTXPT 1.9.0 IntroSample/DeferredLightingCombine.hlsl:135-137, IntroSample.cpp:165-173: direct
// light takes none]. [OURS: a view at the game's draw; RTXPT owns its lighting pass and leaves the factor out.] The game's view and
// sampler back in a finalize callback: a later callback can draw the light itself (bypass). Clamped: a border would mix in.
// Darkens' "Game's Look" keeps the game's own picture; where that was left white for the Light Bounce's march (ao_pass::LeftWhite) or for
// rays traced at the sun draws, what the sun draws read stands there.
constexpr auto OnTorchAmbientDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  constexpr UINT AO_SLOT = 4;
  constexpr UINT AO_SAMPLER = 0;
  // Before this module's lock: it takes the AO pass's own. GT-VBAO needs no rays and no upscaler.
  const bool drawn_ao = ao_pass::GtvbaoThisFrame();
  const bool left_white = ao_pass::LeftWhite();
  if (!drawn_ao && !internal::active.load(std::memory_order_relaxed)) return {};
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr || !frame_history::MainViewport(native)) return {};
  ComPtr<ID3D11ShaderResourceView> open_share = (left_white ? ao_pass::GtvbaoView(native) : nullptr);
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  const bool game_look = !runtime.settings.ambient_indirect_alone;
  const bool rays_at_sun = runtime.trace_left_frame == runtime.frame && runtime.combined_frame == runtime.frame;
  if (rays_at_sun) {
    open_share = runtime.objects.combined_srv;
  }
  if ((game_look && !open_share) || (!drawn_ao && !rays_at_sun && runtime.ambient_frame != runtime.frame)) return {};
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (runtime.torch_open_device != device) {
    constexpr D3D11_SAMPLER_DESC CLAMP = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    runtime.torch_open_device = device;
    runtime.torch_open_sampler.Reset();
    runtime.torch_open = internal::MakeOnes(device.Get());
    if (FAILED(device->CreateSamplerState(&CLAMP, runtime.torch_open_sampler.GetAddressOf()))) {
      runtime.torch_open.Reset();
    }
  }
  if (!runtime.torch_open) return {};
  auto& kept = internal::torch_ambient_kept;
  native->PSGetShaderResources(AO_SLOT, 1, kept.view.ReleaseAndGetAddressOf());
  native->PSGetSamplers(AO_SAMPLER, 1, kept.sampler.ReleaseAndGetAddressOf());
  native->PSSetShaderResources(AO_SLOT, 1, (game_look ? open_share : runtime.torch_open).GetAddressOf());
  native->PSSetSamplers(AO_SAMPLER, 1, runtime.torch_open_sampler.GetAddressOf());
  return {.finalize_callback = [](Context& drawn, const void*) {
    auto& game = internal::torch_ambient_kept;
    if (auto* drawn_native = internal::NativeContext(drawn.cmd_list); drawn_native != nullptr) {
      drawn_native->PSSetShaderResources(AO_SLOT, 1, game.view.GetAddressOf());
      drawn_native->PSSetSamplers(AO_SAMPLER, 1, game.sampler.GetAddressOf());
    }
    game = {};
  }};
};
#endif

// The point light draws (the addon's replaced pixel shaders reading rt_local_lights.hlsli), kept while installed: the
// game's input layouts tracked from now (before the device: install at load), Ray-Traced Point Light Shadows shown.
// `light_constants`: the pixel shader constant buffer slot holding each draw's one light (position c0, colour c1.xyz, reach
// c1.w; Rome II's point_light_PS b2), its uploads read instead of instances; the screen-space torch shadows, which take a
// draw's instances, stay hidden there. `instances`: where the draws' instances keep each light (static storage). A second
// call (another light family with instances of its own layout: Warhammer II's spot lights) adds its draws alone.
inline void InstallPointLights(std::span<const uint32_t> shader_hashes, UINT light_constants = internal::NO_LIGHT_CONSTANTS,
                               const LightInstances* instances = &POINT_LIGHTS) {
  if (!std::exchange(internal::point_lights_installed, true)) {
    internal::light_constants_slot = light_constants;
    if (light_constants == internal::NO_LIGHT_CONSTANTS) {
      screen_space_lights::installed = true;
      reshade::register_event<reshade::addon_event::init_pipeline>(internal::OnInitInputLayout);
      reshade::register_event<reshade::addon_event::destroy_pipeline>(internal::OnDestroyInputLayout);
    } else {
      reshade::register_event<reshade::addon_event::map_buffer_region>(internal::OnMapLightConstants);
      reshade::register_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapLightConstants);
      reshade::register_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateLightConstants);
    }
    reshade::register_event<reshade::addon_event::destroy_device>(internal::OnDestroyPointLightDevice);
  }
  for (const uint32_t shader_hash : shader_hashes) {
    renodx::utils::command_action::Register(
        OnPointLightDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, instances);
  }
}

// Of the installed light shaders (InstallPointLights), those whose light falls off as 1 - distance / reach, not squared
// (each host's table, read from its shaders' code): their lights' falloff goes to the paths, the fog and the glow
// (bridge v32). At load, before the device.
inline void InstallLinearFalloff(std::span<const uint32_t> shader_hashes) {
  internal::linear_falloff_shaders.insert(internal::linear_falloff_shaders.end(), shader_hashes.begin(), shader_hashes.end());
}

// The game's point light builds with its point light shadows on (dx11_enable_point_shadows_*: Cutscene Point Light Shadows;
// gather 4.1 at shader model 4.1, gather 5.0 at 5; the MSAA ones left out: DLAA has none), Attila's and Thrones' (the same
// bytes; names.tsv, drawn in no trace: level B). The shadowed ones read the game's point shadow map (a 2D array, its cube's
// faces). Their replacements: twattila/shaders/pointlight08-39, in this order.
inline constexpr std::array<uint32_t, internal::POINT_SHADOW_LIGHT_COUNT> POINT_SHADOW_LIGHT_SHADERS = {
    // Gather 4.1: linear falloff (skinlm, slm; high, low definition), then shadowed, then smooth falloff the same.
    0xF59F5A63, 0x80A99678, 0xC15B836C, 0xC499C463,
    0x448E583F, 0x3DD3CC25, 0x2F02F050, 0xEA5A7C4F,
    0xE521F992, 0x27D78FB0, 0xD0F7E8B9, 0xA932AFD8,
    0x42375E7D, 0x0CF2D4D9, 0x181545DF, 0xA7D5B0B1,
    // Gather 5.0, the same order.
    0x43CA2116, 0xBB678513, 0x463D51CA, 0x194C988B,
    0x507F23D6, 0x819D9051, 0xD18997A5, 0xB5C224DF,
    0x2CDF370B, 0xA2EDBD29, 0xD17728DD, 0x490DFC4B,
    0xC1FE2079, 0x134C5AA8, 0xE48A600D, 0x5C3798EA};

// Attila's and Thrones' linear-falloff point lights (InstallLinearFalloff; names.tsv pointlightlinearfalloff*, their code
// 1 - saturate(d / r) used once where the smooth ones square it: shaders/pointlight04-15, 24-31; WARP
// tools/tw/reference/warp_lights): POINT_LIGHT_SHADERS' last 4, POINT_SHADOW_LIGHT_SHADERS' 8 first of each gather.
constexpr std::array<uint32_t, 20> LINEAR_FALLOFF_LIGHT_SHADERS = {
    0x593989DE, 0x0D7A1213, 0xB8F368CF, 0xC9E4E52D, 0xF59F5A63, 0x80A99678, 0xC15B836C, 0xC499C463, 0x448E583F, 0x3DD3CC25,
    0x2F02F050, 0xEA5A7C4F, 0x43CA2116, 0xBB678513, 0x463D51CA, 0x194C988B, 0x507F23D6, 0x819D9051, 0xD18997A5, 0xB5C224DF};

// A point-shadowed light draw with the traced lights bound at t42 (OnPointLightDraw, registered before, bound them: the row on
// and the rays tracing torches): our build of its shader in place of the game's, put back after. A light the rays trace at the pixel
// has the traced visibility alone, another keeps the game's shadow map. Real torches without a mask: our build, which knows their
// light. Otherwise the game's bytes draw.
constexpr auto OnPointShadowLightDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const bool torch_real = internal::TorchReal();
  if (*internal::point_shadow_instances.enabled == 0.f && !torch_real) return {};
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr) return {};
  ComPtr<ID3D11ShaderResourceView> mask;
  native->PSGetShaderResources(42, 1, mask.GetAddressOf());
  if (!mask && !torch_real) return {};
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  auto& objects = internal::point_shadow_objects;
  if (objects.device != device) {
    objects = {.device = device};
  }
  const auto& light = command.template GetCallbackData<uint32_t>();
  const size_t index = &light - POINT_SHADOW_LIGHT_SHADERS.data();
  auto& shader = objects.shaders[index];
  const auto code = internal::point_shadow_codes[index];
  if (!shader && FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) return {};
  native->PSGetShader(internal::point_shadow_kept.ReleaseAndGetAddressOf(), nullptr, nullptr);
  native->PSSetShader(shader.Get(), nullptr, 0);
  if (!internal::point_shadows_applied.exchange(true, std::memory_order_relaxed)) {
    renodx::utils::log::i(std::format("[Total War] Rays Replace Point Light Shadows applied: ps {:08X}.", light));
  }
  // In finalize: a later callback's bypass skips post callbacks.
  return {.finalize_callback = [](Context& post, const void*) {
    if (auto* post_native = internal::NativeContext(post.cmd_list); post_native != nullptr) {
      post_native->PSSetShader(internal::point_shadow_kept.Get(), nullptr, 0);
    }
    internal::point_shadow_kept.Reset();
  }};
};

// Our builds of POINT_SHADOW_LIGHT_SHADERS out of the game's custom shaders (renodx::mods::shader::CustomShaders, before its
// Use; a template: not every includer has mods::shader): they never replace the game's at creation, OnPointShadowLightDraw
// puts them in at a traced draw.
inline void TakePointShadowLightCodes(auto* custom_shaders) {
  for (size_t index = 0; index < POINT_SHADOW_LIGHT_SHADERS.size(); ++index) {
    if (const auto entry = custom_shaders->find(POINT_SHADOW_LIGHT_SHADERS[index]); entry != custom_shaders->end()) {
      internal::point_shadow_codes[index] = entry->second.code;
      custom_shaders->erase(entry);
    }
  }
}

// Rays Replace Point Light Shadows (Experimental, `row`): the point-shadowed light draws (POINT_SHADOW_LIGHT_SHADERS) read for
// the traced lights and drawn by our builds (TakePointShadowLightCodes' first) while traced. After InstallPointLights (its hook
// runs first at their draws). Its row shown.
inline void InstallPointShadowLights(const float* row) {
  if (std::ranges::any_of(internal::point_shadow_codes, [](std::span<const uint8_t> code) { return code.empty(); })) {
    renodx::utils::log::w("[Total War] Rays Replace Point Light Shadows: not installed, a point light build missing.");
    return;
  }
  internal::point_shadow_lights_installed = true;
  internal::point_shadow_instances = {.enabled = row};
  InstallPointLights(POINT_SHADOW_LIGHT_SHADERS, internal::NO_LIGHT_CONSTANTS, &internal::point_shadow_instances);
  for (const uint32_t& shader_hash : POINT_SHADOW_LIGHT_SHADERS) {
    renodx::utils::command_action::Register(
        OnPointShadowLightDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &shader_hash);
  }
}

// Attila's and Thrones' battle fog (shaders/battlefog00, shader model 3; the MSAA one left out: DLAA has none).
constexpr std::array<uint32_t, 1> FOG_SHADERS = {0xA6A0F887};

// A fog draw (the addon's replaced fog shaders with rt_fog.hlsli): this frame's fog shadows bound (put back after).
constexpr auto OnFogDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!internal::active.load(std::memory_order_relaxed)) return {};
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr) return {};
  if (!internal::host.fog_numbers.empty()) {
    // The fog's numbers for the helper, at a frame's first fog draw. Before BindFogShadows, which returns early with Fog
    // Shadows off and takes this lock itself.
    auto& runtime = internal::runtime;
    auto& objects = runtime.objects;
    const std::unique_lock lock(runtime.mutex);
    const auto& bridge = dlaa_bridge::bridge;
    // Who reads the numbers (rt_battle_fog.hlsli). Each new reader adds its own term.
    const bool wanted = ((runtime.settings.reflections || runtime.settings.light_bounce) && runtime.settings.reflection_fog) || internal::TorchReal()
                        || (runtime.settings.ray_reconstruction && anti_aliasing::LastGuidesAsked().fogged)
                        || (runtime.settings.fog_shadows && runtime.settings.fog_light);
    ComPtr<ID3D11Buffer> lighting;
    ComPtr<ID3D11Buffer> fog;
    if (wanted) {
      native->PSGetConstantBuffers(1, 1, lighting.GetAddressOf());
      native->PSGetConstantBuffers(2, 1, fog.GetAddressOf());
    }
    if (wanted && runtime.fog_numbers_frame != runtime.frame && bridge.ray_tracing && bridge.rt_sun.uav && objects.constants && lighting && fog) {
      if (!objects.fog_numbers_shader) {
        ComPtr<ID3D11Device> device;
        native->GetDevice(device.GetAddressOf());
        device->CreateComputeShader(internal::host.fog_numbers.data(), internal::host.fog_numbers.size(), nullptr, objects.fog_numbers_shader.GetAddressOf());
      }
      if (objects.fog_numbers_shader) {
        const internal::ComputeState kept(native);  // the shader, b0, t0, t1, u0, u1
        ComPtr<ID3D11Buffer> game_second;
        ComPtr<ID3D11Buffer> game_third;
        native->CSGetConstantBuffers(1, 1, game_second.GetAddressOf());
        native->CSGetConstantBuffers(2, 1, game_third.GetAddressOf());
        const std::array<float, 24> numbers = {*internal::host.fog_strength};  // objects.constants' 96 bytes
        native->UpdateSubresource(objects.constants.Get(), 0, nullptr, numbers.data(), 0, 0);
        dlaa_bridge::BeforeSharedWrites(native);
        const std::array<ID3D11Buffer*, 3> constants = {lighting.Get(), fog.Get(), objects.constants.Get()};
        native->CSSetConstantBuffers(0, 3, constants.data());
        native->CSSetUnorderedAccessViews(0, 1, bridge.rt_sun.uav.GetAddressOf(), nullptr);
        native->CSSetShader(objects.fog_numbers_shader.Get(), nullptr, 0);
        native->Dispatch(1, 1, 1);
        native->CSSetConstantBuffers(1, 1, game_second.GetAddressOf());
        native->CSSetConstantBuffers(2, 1, game_third.GetAddressOf());
        runtime.fog_numbers_frame = runtime.frame;
        anti_aliasing::NoteFogNumbers();
        // The cube the fog reads (t1), kept for the next copy of the sky's (CopySkyCube), which takes it along. Copied here only while it is not
        // in this frame's: a cube not met before, and a frame without that copy (neither reflections nor NVIDIA's Sky Light, or no draw with a
        // sky cube), then at the side of the battles' sky cube, for the haze on the Light Bounce's paths.
        constexpr uint32_t BATTLE_SKY_SIDE = 256;
        ComPtr<ID3D11ShaderResourceView> sky;
        native->PSGetShaderResources(1, 1, sky.GetAddressOf());
        const uint32_t side = ((bridge.rt_environment.frame == runtime.frame) ? runtime.environment_side : BATTLE_SKY_SIDE);
        if (runtime.settings.reflection_fog && !objects.environment_copy_shader && !internal::host.environment_copy.empty()) {
          ComPtr<ID3D11Device> device;
          native->GetDevice(device.GetAddressOf());
          device->CreateComputeShader(internal::host.environment_copy.data(), internal::host.environment_copy.size(), nullptr,
                                      objects.environment_copy_shader.GetAddressOf());
        }
        if (runtime.settings.reflection_fog && sky && bridge.options.fog_sky && bridge.rt_environment.uav && objects.environment_copy_shader) {
          ComPtr<ID3D11Resource> resource;
          sky->GetResource(resource.GetAddressOf());
          const bool new_cube = objects.fog_sky_resource != resource.Get();
          if (new_cube) {
            objects.fog_sky_faces.Reset();
            objects.fog_sky_side = 0;
            D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
            sky->GetDesc(&view);
            ComPtr<ID3D11Texture2D> texture;
            if (view.ViewDimension == D3D11_SRV_DIMENSION_TEXTURECUBE && SUCCEEDED(resource.As(&texture))) {
              const D3D11_SHADER_RESOURCE_VIEW_DESC faces = {
                  .Format = view.Format,
                  .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY,
                  .Texture2DArray = {.MostDetailedMip = view.TextureCube.MostDetailedMip, .MipLevels = 1, .ArraySize = 6},
              };
              ComPtr<ID3D11Device> device;
              native->GetDevice(device.GetAddressOf());
              D3D11_TEXTURE2D_DESC desc = {};
              texture->GetDesc(&desc);
              if (SUCCEEDED(device->CreateShaderResourceView(resource.Get(), &faces, objects.fog_sky_faces.GetAddressOf()))) {
                objects.fog_sky_side = std::max(desc.Width >> view.TextureCube.MostDetailedMip, 1u);
              }
            }
            // Kept only with its view, which holds it: else a later texture at its address would pass for it.
            objects.fog_sky_resource = (objects.fog_sky_faces ? resource.Get() : nullptr);
          }
          runtime.fog_sky_drawn_frame = runtime.frame;
          if (new_cube || runtime.fog_sky_frame != runtime.frame) {
            internal::CopyFogCube(native, side);
          }
        }
      }
    }
  }
  if (!BindFogShadows(native)) return {};
  return {.post_callback = [](Context& post, const void*) {
    auto* post_native = internal::NativeContext(post.cmd_list);
    if (post_native != nullptr) UnbindFogShadows(post_native);
  }};
};

// Attila's and Thrones' particles (particle_vfx_main: one vertex a particle, a geometry shader makes its quad; vs50_main
// A7F257B5 at Shader Model 5, vs40_main A3966664 at 4 / 4.1: the same outputs, its sorted list a texture, test/tw_attila_builds
// S) and the main pass's lit pixel shaders: ps_main_high_quality by the game's shadow mode (gather, fetch4, pcf, software,
// none) and shader model, ps_main without a shadow map. A draw holds every lit emitter, fires too, and has one of the two: 324 of
// 345 recorded frames have the first, none has ps_main. Fire's glow is added, the overlay pass's.
constexpr std::array<uint32_t, 2> PARTICLE_VERTEX_SHADER_HASHES = {0xA7F257B5, 0xA3966664};
constexpr std::array<SmokeVertexShader, 2> PARTICLE_VERTEX_SHADERS = {{{.hash = PARTICLE_VERTEX_SHADER_HASHES[0], .behaviours_at_cb3 = true},
                                                                       {.hash = PARTICLE_VERTEX_SHADER_HASHES[1], .behaviours_at_cb3 = true}}};
// Without the game's shadow map their pictures and constants stand one slot lower (t4 is the normal map there).
constexpr std::array<SmokePixelShader, 13> LIT_PARTICLE_PIXEL_SHADERS = {
    {{.hash = 0xACE33D5D}, {.hash = 0xDF0F041A}, {.hash = 0x905429B6}, {.hash = 0x79A71E7B},
     {.hash = 0xF9D9D3FB, .diffuse = 3, .constants = 5}, {.hash = 0xF5379F78, .diffuse = 3, .constants = 5},
     {.hash = 0xF5F73B79}, {.hash = 0x1F60E59D}, {.hash = 0x2F66954B}, {.hash = 0x3A12A66D},
     {.hash = 0xEA5AB372, .diffuse = 3, .constants = 5}, {.hash = 0x2CA01137, .diffuse = 3, .constants = 5},
     {.hash = 0x6DCB7DA0, .diffuse = 3, .constants = 5}}};
constexpr auto LIT_PARTICLE_PIXEL_SHADER_HASHES = [] {
  std::array<uint32_t, LIT_PARTICLE_PIXEL_SHADERS.size()> hashes = {};
  std::ranges::transform(LIT_PARTICLE_PIXEL_SHADERS, hashes.begin(), &SmokePixelShader::hash);
  return hashes;
}();
// The lit particles' builds besides vfx00 / vfx01 (ps_main_high_quality with the gather 4.1, software, pcf and fetch4 shadows
// or none, ps_main at Shader Model 4 / 4.1), replaced with their edits (shaders/vfx00<method>_*, vfx01_*): they read the rays'
// sun at t49 and the torch lights at b9 as vfx00 / vfx01 do (InstallShadowReaders).
constexpr std::array<uint32_t, 11> PARTICLE_BUILD_READERS = {0xF5F73B79, 0x79A71E7B, 0x1F60E59D, 0x905429B6, 0x2F66954B, 0xDF0F041A,
                                                             0x3A12A66D, 0xF9D9D3FB, 0xEA5AB372, 0x2CA01137, 0x6DCB7DA0};

// The particle draws (one of `vertex_shaders`' with one of `pixel_shaders`), kept while installed (after Install, before
// the device: the vertex shaders' code is kept as it is made, by the scene's code hook, made here when the scene has none):
// Ray-Traced Smoke Shadows shown.
inline void InstallSmokeShadows(std::span<const SmokeVertexShader> vertex_shaders, std::span<const SmokePixelShader> pixel_shaders) {
  internal::smoke_shadows_installed = true;
  internal::smoke_vertex_shaders = vertex_shaders;
  internal::smoke_pixel_shaders = pixel_shaders;
  if (!internal::clip_captures) reshade::register_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  for (const SmokeVertexShader& shader : vertex_shaders) {
    const uint32_t indirect = shader.indirect ? renodx::utils::command_action::COMMAND_TYPE_INDIRECT : 0u;
    renodx::utils::command_action::Register(
        OnParticleDraw, {.shader_hash = shader.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW | indirect});
  }
}

// The fog draws (the addon's replaced pixel shaders reading rt_fog.hlsli), kept while installed: Ray-Traced Fog Shadows
// shown.
inline void InstallFogShadows(std::span<const uint32_t> shader_hashes) {
  internal::fog_shadows_installed = true;
  for (const uint32_t shader_hash : shader_hashes) {
    renodx::utils::command_action::Register(
        OnFogDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
}

namespace internal {

// The face of a cube a draw goes into: a target of one slice and the first mip of a texture of six faces (no `cube`: another target).
struct CubeFace {
  ComPtr<ID3D11Resource> cube;
  uint32_t side = 0;
  D3D11_RENDER_TARGET_VIEW_DESC view = {};
};
inline CubeFace CubeFaceOf(ID3D11RenderTargetView* target) {
  CubeFace face;
  if (target == nullptr) return face;
  target->GetDesc(&face.view);
  const auto& slices = face.view.Texture2DArray;
  if (face.view.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2DARRAY || slices.ArraySize != 1 || slices.MipSlice != 0) return face;
  ComPtr<ID3D11Resource> resource;
  target->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(resource.As(&texture))) return face;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  if (desc.ArraySize != 6 || (desc.MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE) == 0) return face;
  face.cube = resource;
  face.side = desc.Width;
  return face;
}

}  // namespace internal

// Attila's sky dome (sky00, sky01 at the lowest Sky setting) and its cloud layers, whose alpha is their cover.
constexpr std::array<uint32_t, 2> SKY_DOME_SHADERS = {0xA5BA3E04, 0x9436471B};
constexpr std::array<uint32_t, 1> SKY_CLOUD_SHADERS = {0x8B932BEC};

// A sky dome into a face of the cube the reflections read: all of that face is bare sky until its clouds come (SkyCover). Whatever the
// rows say: the game draws the cube at a change of weather alone, and a row may come on after it.
constexpr auto OnSkyDomeDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr) return {};
  ComPtr<ID3D11RenderTargetView> target;
  native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  const internal::CubeFace face = internal::CubeFaceOf(target.Get());
  if (!face.cube) return {};
#if defined(RENODX_TW_TRACED_GI_FORM)
  sky_filter::sky_draws.fetch_add(1, std::memory_order_relaxed);
#endif
  const std::unique_lock lock(internal::runtime.mutex);
  auto& cover = internal::runtime.sky_cover;
  if (cover.cube.Get() != face.cube.Get()) {
    cover = {.cube = face.cube, .side = face.side};
    native->GetDevice(cover.device.GetAddressOf());
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = face.side,
        .Height = face.side,
        .MipLevels = 1,
        .ArraySize = 6,
        .Format = DXGI_FORMAT_R8_UNORM,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
    };
    ComPtr<ID3D11Texture2D> slices;
    bool made = SUCCEEDED(cover.device->CreateTexture2D(&desc, nullptr, slices.GetAddressOf()))
                && SUCCEEDED(cover.device->CreateShaderResourceView(slices.Get(), nullptr, cover.seen.GetAddressOf()));
    // The game's own view in our format: it fits the game's depth.
    D3D11_RENDER_TARGET_VIEW_DESC view = face.view;
    view.Format = desc.Format;
    for (uint32_t slice = 0; made && slice < cover.faces.size(); ++slice) {
      view.Texture2DArray.FirstArraySlice = slice;
      made = SUCCEEDED(cover.device->CreateRenderTargetView(slices.Get(), &view, cover.faces[slice].GetAddressOf()));
    }
    D3D11_BLEND_DESC blend = CD3D11_BLEND_DESC(D3D11_DEFAULT);
    blend.RenderTarget[0] = {
        .BlendEnable = TRUE,
        .SrcBlend = D3D11_BLEND_ZERO,
        .DestBlend = D3D11_BLEND_INV_SRC_ALPHA,
        .BlendOp = D3D11_BLEND_OP_ADD,
        .SrcBlendAlpha = D3D11_BLEND_ZERO,
        .DestBlendAlpha = D3D11_BLEND_ONE,
        .BlendOpAlpha = D3D11_BLEND_OP_ADD,
        .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED,
    };
    made = made && SUCCEEDED(cover.device->CreateBlendState(&blend, cover.blend.GetAddressOf()));
    if (!made) {
      renodx::utils::log::w(std::format("[Total War] Fog on Reflected and Bounced Light: no room for the clouds' cover of the sky's cube of {}.", face.side));
      cover.faces = {};
    }
  }
  const uint32_t slice = face.view.Texture2DArray.FirstArraySlice;
  if (cover.faces[slice]) {
    constexpr std::array<float, 4> BARE = {1.f, 1.f, 1.f, 1.f};
    native->ClearRenderTargetView(cover.faces[slice].Get(), BARE.data());
    cover.begun |= 1u << slice;
  }
  // Drawn behind this frame's copy, which the sun's draw takes: the reflection pass copies it again.
  if (auto& copied = dlaa_bridge::bridge.rt_environment.frame; copied == internal::runtime.frame) {
    copied = UINT64_MAX;
  }
  return {};
};

// A cloud layer into such a face: the game's draw again, with its depth, into the cover's slice, which its alpha darkens.
constexpr auto OnSkyCloudDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
#if defined(RENODX_TW_TRACED_GI_FORM)
  // Here, not behind the draw: another callback's bypass skips the post callbacks.
  if (auto* native = internal::NativeContext(command.cmd_list); native != nullptr) {
    ComPtr<ID3D11RenderTargetView> target;
    native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
    if (internal::CubeFaceOf(target.Get()).cube) sky_filter::sky_draws.fetch_add(1, std::memory_order_relaxed);
  }
#endif
  if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                || std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {.post_callback = [](Context& drawn, const void*) {
      auto* native = internal::NativeContext(drawn.cmd_list);
      if (native == nullptr) return;
      ComPtr<ID3D11RenderTargetView> target;
      ComPtr<ID3D11DepthStencilView> depth;
      native->OMGetRenderTargets(1, target.GetAddressOf(), depth.GetAddressOf());
      const internal::CubeFace face = internal::CubeFaceOf(target.Get());
      if (!face.cube) return;
      const std::unique_lock lock(internal::runtime.mutex);
      auto& cover = internal::runtime.sky_cover;
      const uint32_t slice = face.view.Texture2DArray.FirstArraySlice;
      if (cover.cube.Get() != face.cube.Get() || (cover.begun & (1u << slice)) == 0) return;
      ComPtr<ID3D11BlendState> blend;
      std::array<float, 4> blend_factor = {};
      UINT sample_mask = 0;
      native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &sample_mask);
      native->OMSetRenderTargets(1, cover.faces[slice].GetAddressOf(), depth.Get());
      native->OMSetBlendState(cover.blend.Get(), blend_factor.data(), sample_mask);
      frame_history::DrawAgain(native, drawn.arguments);
      native->OMSetRenderTargets(1, target.GetAddressOf(), depth.Get());
      native->OMSetBlendState(blend.Get(), blend_factor.data(), sample_mask);
      ++cover.clouds;
    }};
  } else {
    return {};
  }
};

// The sky's draws, kept while installed: a game whose reflections read a cube with its clouds in it (Attila).
inline void InstallSkyCover() {
  internal::sky_cover_installed = true;
  for (const uint32_t shader_hash : SKY_DOME_SHADERS) {
    renodx::utils::command_action::Register(
        OnSkyDomeDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  for (const uint32_t shader_hash : SKY_CLOUD_SHADERS) {
    renodx::utils::command_action::Register(
        OnSkyCloudDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
}

// Attila's forward passes reading the sun's shadow map (ReShade.log 2026-10-28: lit everywhere under Ray-Traced Shadows
// Only): two of the game's (patched: screen_space_shadows::PatchForwardShadows) and the particles' (shaders/vfx00, which
// reads t49 itself); with them the particles' other path (shaders/vfx01: no shadow map, the traced lights at b9,
// in Attila 64 the store's shares: InstallSmokeLight).
// The campaign's sea too (waterplane ps30_campaign: high to ultra, low; ATN's debug37: lit in the rays' shadows). The
// game's (FORWARD_SHADOW_READERS) are patched at their shadow's end in Attila 64 (G1 S2), the particles' at each
// comparison.
constexpr std::array<uint32_t, 2> CAMPAIGN_SEA_SHADERS = {0x05A111E1, 0x450F6992};
constexpr std::array<uint32_t, 4> FORWARD_SHADOW_READERS = {0xC9FBACCB, 0x2E9F5935, CAMPAIGN_SEA_SHADERS[0], CAMPAIGN_SEA_SHADERS[1]};
constexpr std::array<uint32_t, 2> PARTICLE_SHADOW_READERS = {0xACE33D5D, 0xF5379F78};

namespace internal {
static ID3D11ShaderResourceView* (*smoke_dimmed)() = nullptr;
}  // namespace internal

// Who has the rays' occlusion with the smoke's map in it from now on (smoke_map::Dimmed; null: nobody).
inline void SetSmokeDimmed(ID3D11ShaderResourceView* (*function)()) {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::smoke_dimmed = function;
}

// The rays' sun occlusion of the main view this frame, where it replaces the game's shadow map (Ray-Traced Shadows Only); else null. With the
// smoke's map in it where that shades the smoke. Valid until the scene's next dispatch or device change: bind it at once.
inline ID3D11ShaderResourceView* SunOcclusion() {
  if (!internal::active.load(std::memory_order_relaxed)) return nullptr;
  const std::shared_lock lock(internal::runtime.mutex);
  const bool traced = internal::runtime.settings.shadows_only && internal::runtime.occlusion_frame == internal::runtime.frame;
  if (!traced) return nullptr;
  auto* const smoked = (internal::smoke_dimmed != nullptr) ? internal::smoke_dimmed() : nullptr;
  return (smoked != nullptr ? smoked : internal::runtime.objects.occlusion_srv.Get());
}

// A forward pass's draw reading the sun's shadow map: under Ray-Traced Shadows Only (its map empty) the rays' occlusion
// at t49 (the patched sun draws', this frame's; with the smoke in it where its map stands in for the rays, SmokeMapStrength, as
// theirs), else none (t49 reads 0: the game's shadow).
constexpr auto OnShadowReaderDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr) return {};
  ID3D11ShaderResourceView* occlusion = SunOcclusion();
  ID3D11ShaderResourceView* tint = nullptr;  // Coloured Shadows' filter (t50)
  ID3D11Buffer* lights = nullptr;  // the particles' (vfx00): torches and fires light the smoke and dust near them
  if (internal::active.load(std::memory_order_relaxed)) {
    const std::shared_lock lock(internal::runtime.mutex);
    if (occlusion != nullptr && internal::runtime.settings.coloured_shadows) tint = dlaa_bridge::bridge.rt_tint.srv.Get();
    if (internal::runtime.air_lights && internal::runtime.traced_frame == internal::runtime.frame) {
      const auto& objects = internal::runtime.objects;
      const auto& constants = (internal::runtime.air_apart ? objects.air_light_constants : objects.light_constants);
      lights = constants.Get();
    }
  }
  native->PSSetShaderResources(49, 1, &occlusion);
  native->PSSetShaderResources(50, 1, &tint);
  native->PSSetConstantBuffers(9, 1, &lights);
  return {};
};

// Attila 64's G1 readers (S4, d_g1_forward_shadow_1218.md M-A): as OnShadowReaderDraw in the main view alone, as the sun
// draws (OnSunDraw); outside it (the battle portrait's and the campaign's small views, after the tone mapper) t49 is
// other pixels': t49, t50 and b9 null there (t49 reads 0: the game's map, empty under Shadows Only: lit). The particles
// keep OnShadowReaderDraw (their layer sets its own viewport before: particle_layer.hpp's OnParticleDraw).
constexpr auto OnMainViewShadowReaderDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr) return {};
  if (frame_history::MainViewport(native)) return OnShadowReaderDraw(command);
  const std::array<ID3D11ShaderResourceView*, 2> none = {};
  ID3D11Buffer* const no_lights = nullptr;
  native->PSSetShaderResources(49, static_cast<UINT>(none.size()), none.data());
  native->PSSetConstantBuffers(9, 1, &no_lights);
  return {};
};

#ifdef TWATTILA_HIT_MATERIALS
// The main view's waters (water_effects.hpp WATER_SHADERS), for the next frame's rays (rt_water.hpp). Registered behind Water Clarity's hook: the
// rays lose the light that the player's water takes.
constexpr auto OnWaterForRays = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments> || std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>) {
    auto* native = internal::NativeContext(command.cmd_list);
    const auto& water = command.template GetCallbackData<water_effects::WaterShader>();
    if (native == nullptr || !internal::Enabled() || !frame_history::MainViewport(native)) return {};
    const std::unique_lock lock(internal::runtime.mutex);
    if (rt_material::surfaces.On() && !rt_material::surfaces.CornersAlone()) {
      rt_water::Keep(native, command.arguments, water.hash, water.world_input, internal::runtime.frame);
    }
  }
  return {};
};
#endif

// The forward passes reading the sun's shadow map (`shader_hashes`), kept while installed: the rays' shadows under
// Ray-Traced Shadows Only. `main_view_only`: OnMainViewShadowReaderDraw's (Attila 64's G1 readers).
inline void InstallShadowReaders(std::span<const uint32_t> shader_hashes, bool main_view_only = false) {
  internal::shadow_readers_installed = true;
  {
    const std::unique_lock lock(internal::runtime.mutex);
    internal::runtime.reader_shaders.insert(shader_hashes.begin(), shader_hashes.end());
  }
  for (const uint32_t shader_hash : shader_hashes) {
    const renodx::utils::command_action::Filter filter = {.shader_hash = shader_hash,
                                                          .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW};
    if (main_view_only) {
      renodx::utils::command_action::Register(OnMainViewShadowReaderDraw, filter);
    } else {
      renodx::utils::command_action::Register(OnShadowReaderDraw, filter);
    }
  }
}

// A lit particle's draw (rt_smoke_light.hlsli), after OnShadowReaderDraw gave it the torches' b9 and the surfaces' shadow at t49: the
// store of light in space where this frame's trace writes it, else nothing at b10 (the shader's sign for the brightest torches and
// t49). What of the store counts, the trace has written there (rt_core.hpp SmokeLightView).
constexpr auto OnSmokeLightDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  static thread_local ComPtr<ID3D11SamplerState> game_sampler;
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr || !internal::active.load(std::memory_order_relaxed)) return {};
  {
    const std::shared_lock lock(internal::runtime.mutex);
    const auto& runtime = internal::runtime;
    const auto& bridge = dlaa_bridge::bridge;
    if (runtime.smoke_light_frame != runtime.frame || !bridge.rt_volume_light[0].srv) return {};
    const uint32_t set = static_cast<uint32_t>(runtime.frame) & 1u;
    const std::array<ID3D11ShaderResourceView*, 4> store = {bridge.rt_volume_light[set].srv.Get(), bridge.rt_volume_torches[set].srv.Get(),
                                                            bridge.rt_volume_all[set].srv.Get(), bridge.rt_volume_age[set].srv.Get()};
    native->PSSetShaderResources(43, static_cast<UINT>(store.size()), store.data());
    native->PSSetConstantBuffers(10, 1, runtime.objects.smoke_light_constants.GetAddressOf());
    // The game's own sampler goes back after the draw.
    native->PSGetSamplers(11, 1, game_sampler.ReleaseAndGetAddressOf());
    native->PSSetSamplers(11, 1, runtime.objects.linear_clamp.GetAddressOf());
  }
  return {.post_callback = [](Context& post, const void*) {
    auto* post_native = internal::NativeContext(post.cmd_list);
    if (post_native == nullptr) return;
    const std::array<ID3D11ShaderResourceView*, 4> no_views = {};
    ID3D11Buffer* const no_buffer = nullptr;
    post_native->PSSetShaderResources(43, static_cast<UINT>(no_views.size()), no_views.data());
    post_native->PSSetConstantBuffers(10, 1, &no_buffer);
    post_native->PSSetSamplers(11, 1, game_sampler.GetAddressOf());
    game_sampler.Reset();
  }};
};

// The lit particles' pixel shaders that read the store (after InstallShadowReaders of the same ones): Smoke Light shown.
inline void InstallSmokeLight(std::span<const uint32_t> shader_hashes) {
  internal::smoke_light_installed = true;
  for (const uint32_t shader_hash : shader_hashes) {
    renodx::utils::command_action::Register(
        OnSmokeLightDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
}

// A shadow pass draw that alpha-tests its mesh: its diffuse map (t0) noted, the scene's meshes with it cut out as well (ATN's
// debug37: campaign palms and pines were solid cards, blocks of black shadow). Runs before OnCasterDraw: skipped casters too.
// A G-buffer draw that does the same (InstallCutOuts' third list): the shadows-off preset has no shadow pass, and fences, nets
// and tents were solid there. Noted before the draw, so its own capture (after it) is cut out already.
constexpr auto OnCutOutShadowDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = internal::NativeContext(command.cmd_list);
  if (native == nullptr || !internal::active.load(std::memory_order_relaxed)) return {};
  if (frame_trace::Tracing() && command.matched_shader_hash == internal::cut_out_shadow_shader) {
    internal::Count(internal::CENSUS_SUN_CUT_OUT);
  }
  ComPtr<ID3D11ShaderResourceView> view;
  native->PSGetShaderResources(0, 1, view.GetAddressOf());
  if (!view) return {};
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  const std::unique_lock lock(internal::runtime.mutex);
  internal::NoteCutOutTexture(resource.Get());
  return {};
};

// The game's shadow pass pixel shader that alpha-tests its meshes, the units' G-buffer pixel shaders that clip (sorted), and the
// rigid meshes' G-buffer pixel shaders that clip at t0's alpha as the shadow pass's does (they stand in for it with the in-game
// shadows off).
inline void InstallCutOuts(uint32_t shadow_shader_hash, std::span<const uint32_t> unit_pixel_shaders,
                           std::span<const uint32_t> rigid_pixel_shaders = {}) {
  internal::cut_out_pixel_shaders = unit_pixel_shaders;
  internal::cut_out_shadow_shader = shadow_shader_hash;
  renodx::utils::command_action::Register(
      OnCutOutShadowDraw, {.shader_hash = shadow_shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  for (const uint32_t shader_hash : rigid_pixel_shaders) {
    renodx::utils::command_action::Register(
        OnCutOutShadowDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
}

// The G-buffer pixel shaders whose opacity is known (SceneShader::clip_cut_outs; sorted by pixel shader).
inline void InstallCutOutMasks(std::span<const PixelMask> masks) {
  internal::cut_out_masks = masks;
}

// Ray-Traced Shadows Only: whether the frame's draws into the sun's shadow map are skipped (OnBindTargets: the sun draws
// took the rays' shadows the frame before, its map known). Asked after Update (a present), the next frame's: the game's
// own work for those draws can stop then (Attila's soldier shadows, graphics_hooks Scales::unit_shadows).
inline bool CastersSkipped() {
  if (!internal::shadows_only_installed || internal::shadow_map.load(std::memory_order_relaxed) == 0) return false;
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.settings.shadows_only && !internal::runtime.masks_wait && internal::runtime.occlusion_frame + 1 >= internal::runtime.frame;
}

// Whether the rays shadow this game's sun, for what the game prepares ahead (Attila's Two Shadow Cascades Under Rays): yes
// after a frame whose sun draws took their shadows, whether its map's casters are skipped then, still drawn (Pharaoh's
// Skip the Shadow Maps off), or there is no map (the in-game shadows off: SunDraw::shadowless); no at once under the
// game's MSAA (no upscaler, so no rays), and once SUN_FRAMES_WITHOUT_RAYS frames had sun draws without them, none with
// them in between (no helper, a GPU without ray tracing); else unknown (the menus, a battle's first frames). Every
// present after Update.
inline std::optional<bool> RaysShadowTheSun() {
  constexpr uint32_t SUN_FRAMES_WITHOUT_RAYS = 600;  // [OURS: ten seconds at 60 fps, longer than the helper takes to start]
  static uint32_t without = 0;
  const bool game_msaa = anti_aliasing::GameMsaa();
  const auto& runtime = internal::runtime;
  const std::shared_lock lock(internal::runtime.mutex);
  if (runtime.settings.sun_shadows && !runtime.masks_wait && runtime.occlusion_frame + 1 >= runtime.frame) {
    without = 0;
    return true;
  }
  if (game_msaa) return false;
  // Not sun_frame: without the helper no sun is ever written, and the last session's yes would stay for good.
  const uint64_t sun_frame = runtime.sun_drawn_frame;
  if (!runtime.settings.sun_shadows || sun_frame == UINT64_MAX || sun_frame + 1 != runtime.frame) return std::nullopt;
  if (++without < SUN_FRAMES_WITHOUT_RAYS) return std::nullopt;
  without = SUN_FRAMES_WITHOUT_RAYS;
  return false;
}

// Whether the draws now go to the sun's shadow map and are skipped (OnBindTargets' last bind; the render thread's).
inline bool SkippingCasters() {
  return internal::skipping_casters.load(std::memory_order_relaxed);
}

// Ray-Traced Shadows Only: draws are skipped while the sun's shadow map is bound alone (depth only) for drawing.
inline void OnBindTargets(reshade::api::command_list* cmd_list, uint32_t count, const reshade::api::resource_view*,
                          reshade::api::resource_view dsv) {
  bool skip = false;
  bool sun_map = false;
  const uint64_t map = internal::shadow_map.load(std::memory_order_relaxed);
  if (count == 0 && dsv.handle != 0 && map != 0 && cmd_list->get_device()->get_resource_from_view(dsv).handle == map) {
    sun_map = true;
    skip = CastersSkipped();
  }
  internal::skipping_casters.store(skip, std::memory_order_relaxed);
  if (frame_trace::Tracing()) {
    internal::census_sun_map.store(sun_map, std::memory_order_relaxed);
  }
}

// The sun map census (a traced frame's draws while the sun's shadow map is bound alone): its draws by the quadrant of the
// atlas their viewport starts in, and those skipped here.
inline void CountSunMapDraw(reshade::api::command_list* cmd_list) {
  if (!frame_trace::Tracing() || !internal::census_sun_map.load(std::memory_order_relaxed)) return;
  internal::Count(internal::CENSUS_SUN_DRAWS);
  if (internal::skipping_casters.load(std::memory_order_relaxed)) {
    internal::Count(internal::CENSUS_SUN_SKIPPED);
  }
  auto* native = internal::NativeContext(cmd_list);
  if (native == nullptr) return;
  const reshade::api::resource_desc map_desc =
      cmd_list->get_device()->get_resource_desc({internal::shadow_map.load(std::memory_order_relaxed)});
  internal::Count(static_cast<internal::Census>(internal::CENSUS_SUN_QUADRANT_0
                                                + internal::SunMapSquare(native, map_desc.texture.width, map_desc.texture.height) - 1));
}

// Under it, in the frame Update picks every 10 s: a draw whose pixel shader reads the sun's shadow map and is no patched
// sun draw (forward-lit: lit everywhere, the map has no casters) has its pixel shader noted for the report.
inline void NoteShadowReader(reshade::api::command_list* cmd_list) {
  auto& runtime = internal::runtime;
  if (runtime.readers_frame != runtime.frame) return;
  const uint64_t map = internal::shadow_map.load(std::memory_order_relaxed);
  auto* native = internal::NativeContext(cmd_list);
  if (map == 0 || native == nullptr) return;
  BoundSlots<ID3D11ShaderResourceView, 16> views;
  native->PSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  bool reads = false;
  for (auto* view : views) {
    if (view == nullptr) continue;
    ComPtr<ID3D11Resource> resource;
    view->GetResource(resource.GetAddressOf());
    reads = reads || reinterpret_cast<uintptr_t>(resource.Get()) == map;
  }
  if (!reads) return;
  const uint32_t shader = renodx::utils::state::GetCurrentShaderHash(cmd_list, reshade::api::pipeline_stage::pixel_shader);
  const uint32_t vertex_shader = renodx::utils::state::GetCurrentShaderHash(cmd_list, reshade::api::pipeline_stage::vertex_shader);
  const std::unique_lock lock(runtime.mutex);
  if (!runtime.sun_draw_shaders.contains(shader) && !runtime.reader_shaders.contains(shader)) {
    runtime.shadow_readers.insert((uint64_t{shader} << 32) | vertex_shader);
  }
}

inline bool OnCasterDraw(reshade::api::command_list* cmd_list, uint32_t, uint32_t, uint32_t, uint32_t) {
  NoteShadowReader(cmd_list);
  CountSunMapDraw(cmd_list);
  return internal::skipping_casters.load(std::memory_order_relaxed);
}

inline bool OnCasterDrawIndexed(reshade::api::command_list* cmd_list, uint32_t, uint32_t, uint32_t, int32_t, uint32_t) {
  NoteShadowReader(cmd_list);
  CountSunMapDraw(cmd_list);
  return internal::skipping_casters.load(std::memory_order_relaxed);
}

inline bool OnCasterDrawIndirect(reshade::api::command_list* cmd_list, reshade::api::indirect_command, reshade::api::resource, uint64_t,
                                 uint32_t, uint32_t) {
  CountSunMapDraw(cmd_list);
  return internal::skipping_casters.load(std::memory_order_relaxed);
}

// The sun's shadow map's casters skipped under Ray-Traced Shadows Only (shown once installed; needs InstallSunDraws).
inline void InstallShadowsOnly() {
  internal::shadows_only_installed = true;
  reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnBindTargets);
  reshade::register_event<reshade::addon_event::draw>(OnCasterDraw);
  reshade::register_event<reshade::addon_event::draw_indexed>(OnCasterDrawIndexed);
  reshade::register_event<reshade::addon_event::draw_or_dispatch_indirect>(OnCasterDrawIndirect);
}

// The scene's shaders (`shaders`) and the game's ambient occlusion passes (none: the trace at the sun draws), the
// addon's, kept while installed (after the ambient occlusion pass's own hooks: its result is multiplied after); the
// Light Bounce's trace through rays.
inline void Install(std::span<const SceneShader> shaders, std::span<const ao_pass::AmbientOcclusionDraw> ambient_draws,
                    const Host& host = TW_HOST) {
  InstallScene(shaders, host);
  // Far trees face the sun too, under their own row (Capture).
  internal::sprite_shadows_installed = std::ranges::any_of(shaders, [](const SceneShader& shader) { return shader.sun_facing && !shader.far_tree; });
  internal::far_tree_shadows_installed = std::ranges::any_of(shaders, &SceneShader::far_tree);
  light_bounce::SetRayTracedTrace(&TraceLightBounce, &ResolvedBounce);
#if defined(RENODX_TW_TRACED_GI_FORM)
  internal::resolved_bounce_shown = true;  // its applies are built with LIGHT_BOUNCE_RESOLVED (light_bounce_apply.hlsli)
#endif
  for (const auto& draw : ambient_draws) {
    renodx::utils::command_action::Register(
        OnAmbientOcclusionDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW},
        &draw);
    for (const uint32_t blur : draw.blurs) {
      if (blur == 0u) continue;
      renodx::utils::command_action::Register(
          OnAmbientBlurDraw, {.shader_hash = blur, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
    }
  }
}

// The sun light draws (the addon's, kept while installed): before the screen-space shadows (their occlusion reads this
// frame's trace), the AO filter and the Light Bounce.
// `ambient_cube`: the first float of the lighting buffer's ambient cube (six colours: +x, -x, +y, -y, +z, -z; the paths'
// sky), 0 none. `sun_colour`: the first float of its sun colour where the game's sun light shaders light the G-buffer's
// diffuse colour by it as Attila's (x N.L x the shadow, x 0.004 with the ambient's scale switch, else x the includer's
// TW_RT_SUN_LIGHT_SCALE: rt_sun.cs_5_0.hlsl), the
// paths' sun light of no view with Path-Traced Ambient (RT_PATH_SUN_LIGHT), 0 none (they keep the light learned from the
// screen).
inline void InstallSunDraws(std::span<const light_bounce::SunDraw> sun_draws, UINT ambient_cube = 0, UINT sun_colour = 0) {
  internal::ambient_cube = ambient_cube;
  internal::sun_colour = sun_colour;
  for (const auto& draw : sun_draws) {
    internal::runtime.sun_draw_shaders.insert(draw.shader_hash);
    renodx::utils::command_action::Register(
        OnSunDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
#if defined(RENODX_TW_TRACED_GI_FORM)
    renodx::utils::command_action::Register(
        OnMultiBounceDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
#endif
    if (ambient_cube != 0) {
      renodx::utils::command_action::Register(
          OnPathAmbientDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW},
          &draw);
    }
  }
}

inline void Uninstall() {
  light_bounce::SetRayTracedTrace(nullptr);
#if defined(RENODX_TW_TRACED_GI_FORM)
  renodx::utils::command_action::Unregister(OnTorchAmbientDraw);
#endif
  renodx::utils::command_action::Unregister(OnAmbientOcclusionDraw);
  renodx::utils::command_action::Unregister(OnAmbientBlurDraw);
  renodx::utils::command_action::Unregister(OnSunDraw);
  renodx::utils::command_action::Unregister(OnSunDebugAmbient);
  if (internal::ambient_cube != 0) renodx::utils::command_action::Unregister(OnPathAmbientDraw);
#if defined(RENODX_TW_TRACED_GI_FORM)
  renodx::utils::command_action::Unregister(OnMultiBounceDraw);
#endif
  if (std::exchange(internal::fog_shadows_installed, false)) renodx::utils::command_action::Unregister(OnFogDraw);
  if (std::exchange(internal::sky_cover_installed, false)) {
    renodx::utils::command_action::Unregister(OnSkyDomeDraw);
    renodx::utils::command_action::Unregister(OnSkyCloudDraw);
  }
  if (std::exchange(internal::smoke_light_installed, false)) renodx::utils::command_action::Unregister(OnSmokeLightDraw);
  if (std::exchange(internal::smoke_shadows_installed, false)) {
    renodx::utils::command_action::Unregister(OnParticleDraw);
    if (!internal::clip_captures) reshade::unregister_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  }
  if (std::exchange(internal::shadow_readers_installed, false)) {
    renodx::utils::command_action::Unregister(OnShadowReaderDraw);
    renodx::utils::command_action::Unregister(OnMainViewShadowReaderDraw);
  }
  if (std::exchange(internal::shadows_only_installed, false)) {
    reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnBindTargets);
    reshade::unregister_event<reshade::addon_event::draw>(OnCasterDraw);
    reshade::unregister_event<reshade::addon_event::draw_indexed>(OnCasterDrawIndexed);
    reshade::unregister_event<reshade::addon_event::draw_or_dispatch_indirect>(OnCasterDrawIndirect);
  }
  if (std::exchange(internal::point_lights_installed, false)) {
    renodx::utils::command_action::Unregister(OnPointLightDraw);
    if (internal::light_constants_slot == internal::NO_LIGHT_CONSTANTS) {
      reshade::unregister_event<reshade::addon_event::init_pipeline>(internal::OnInitInputLayout);
      reshade::unregister_event<reshade::addon_event::destroy_pipeline>(internal::OnDestroyInputLayout);
    } else {
      reshade::unregister_event<reshade::addon_event::map_buffer_region>(internal::OnMapLightConstants);
      reshade::unregister_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapLightConstants);
      reshade::unregister_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateLightConstants);
      internal::light_uploads_watched.store(false, std::memory_order_relaxed);
    }
    reshade::unregister_event<reshade::addon_event::destroy_device>(internal::OnDestroyPointLightDevice);
  }
  internal::linear_falloff_shaders.clear();
  if (std::exchange(internal::point_shadow_lights_installed, false)) {
    renodx::utils::command_action::Unregister(OnPointShadowLightDraw);
    internal::point_shadow_objects = {};
  }
  renodx::utils::command_action::Unregister(OnCutOutShadowDraw);
  UninstallScene();
}

// The strength of the smoke's map (smoke_map.hpp) under these settings, and the particles streamed for it: without the rays'
// sun the map's own row, `strength`; with it the rays bring the smoke, but at Smoke Shadow Quality's Shadow Map it does in their
// place: one read a pixel at any number of particles [NVIDIA: Particle Shadow Mapping, Bavoil and Jansen, GDC 2013].
// Either way torches that shade by rays pay for the smoke before them: its cards go to the helper for those rays alone.
inline float SmokeMapStrength(Settings* settings, float strength) {
  settings->smoke_cards = (settings->sun_shadows ? settings->smoke_shadows : strength > 0.f)
                          && ((settings->torch_di && settings->local_lights) || internal::SmokeInPaths(*settings))
                          && std::ranges::any_of(internal::smoke_vertex_shaders, &SmokeVertexShader::cards);
  if (settings->sun_shadows) {
    const bool from_map = settings->smoke_shadows && settings->smoke_quality == 0;
    settings->smoke_shadows = settings->smoke_shadows && !from_map;
    strength = (from_map ? 1.f : 0.f);
  }
  settings->stream_particles = strength > 0.f;
  return strength;
}

// Smoke BLAS Fast Build (Experimental, off; helper113, Settings::smoke_fast_build): every game's graphics page makes the row
// (graphics_page::Apply), next to Ray-Traced Smoke Shadow Quality, shown where Smoke Shadows are installed.
inline renodx::utils::settings::Setting* SmokeFastBuildRow(Sliders* sliders, const feature_settings::AaSliders* aa) {
  return new renodx::utils::settings::Setting{
      .key = "RayTracedSmokeFastBuild",
      .binding = &sliders->smoke_fast_build,
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 0.f,
      .label = "Faster Smoke Shadow Build (Experimental)",
      .section = feature_settings::AA_SECTION,
      .tooltip = "Smoke Shadows' particles are made ready for the rays faster each frame (about 0.6 ms in thick smoke).\n"
                 "The shadows stay the same.",
      .labels = {"Off", "On"},
      .is_enabled =
          [sliders, aa] {
            return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f && sliders->smoke_shadows != 0.f && sliders->smoke_quality != 0.f;
          },
      .is_visible = [] { return internal::smoke_shadows_installed; },
  };
}

// The settings after the anti-aliasing's (`ambient_alone`: the Ray-Traced Ambient Occlusion row's text says that it takes
// the game's and GT-VBAO's place, Attila's).
// `reflection_pass`: the game's reflection pass reads the ray-traced reflections (Attila, Thrones, Warhammer,
// Warhammer II); the others get no reflection settings. The Debug View's rows and the profile's button follow it or, shown
// once it has run, the game's tone mapper hook calling OnTonemapDrawn.
// `light_bounce_strength`: the Light Bounce's (Lighting), for a note when the effects that replace its trace are on
// without it (null: none). `ambient_range_default`: Ray-Traced AO Range's (a host's own: the former overlay's 2 m in
// Tales of Arise and Expeditions).
inline void AppendSettings(std::vector<renodx::utils::settings::Setting*>* settings, Sliders* sliders,
                           const feature_settings::AaSliders* aa,
                           bool ambient_alone = false, bool reflection_pass = false,
                           const std::string& section = feature_settings::AA_SECTION,
                           const float* light_bounce_strength = nullptr, float ambient_range_default = AMBIENT_RANGE_DEFAULT) {
  // These rows saved at an old default (a preset saves every row, hidden ones too), cleared once in every add-on with
  // them under a revision of their own (as graphics_page.hpp's GraphicsPageRevision; before settings::Use). 1: Balanced
  // ReSTIR Light Basic (R-1817); a preset saved at Basic or Raytraced keeps its row (only Off was the old default). Then
  // Ray-Traced Shadow Softness at 0.5 or 0.8 and Reflection Reuse at Own ReSTIR (their own revisions).
  graphics_page::ClearSavedRows(1, {"RayTracedReuseBalanced"}, "RayTracingRowsRevision", [](const std::string& preset) {
    float value = 0.f;
    return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedReuseBalanced", value) && value != 0.f;
  });
  graphics_page::ClearSavedSunSoftness();
  graphics_page::ClearSavedOwnReflections();
  graphics_page::ClearGoneStep("RayTracedReuseBalanced", 0.f);    // Off; no quality level holds a 0, so none turns into Custom by this
  graphics_page::ClearGoneStep("RayTracedReflectionReuse", 2.f);  // Own ReSTIR
  // 2: Ray-Traced AO Range at NVIDIA's 50 m (R-2000, R-2171): a preset saved at the old default 6 m is cleared, another
  // value kept; not where the host has its own default (6 m was never its default there).
  if (ambient_range_default == AMBIENT_RANGE_DEFAULT) {
    graphics_page::ClearSavedRows(2, {"RayTracedAORange"}, "RayTracingRowsRevision", [](const std::string& preset) {
      float value = 0.f;
      return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedAORange", value) && value != 6.f;
    });
  }
  // 3: Balanced ReSTIR Light Ray Traced (R-2614): a preset saved at the old default Basic is cleared, Off and Ray Traced kept.
  graphics_page::ClearSavedRows(3, {"RayTracedReuseBalanced"}, "RayTracingRowsRevision", [](const std::string& preset) {
    float value = 0.f;
    return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedReuseBalanced", value) && value != 1.f;
  });
  // 4: gone, now ReflectionReuseRevision (ClearSavedOwnReflections). Test builds saved it: the next one here is 5.
  // Ray-Traced Smoke Shadow Quality at the smoke's shadow map: a preset saved at an old default (the rows' Medium, the RT/PT
  // preset's Ultra) is cleared once, another value kept.
  if constexpr (graphics_page::SMOKE_MAP_BY_DEFAULT) {
    graphics_page::ClearSavedRows(1, {"RayTracedSmokeQuality"}, "SmokeQualityRevision", [](const std::string& preset) {
      float value = 0.f;
      return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedSmokeQuality", value) && value != 1.f && value != 3.f;
    });
    // 2: High, the RT/PT preset's in Attila v2.5 to v2.5.7.
    graphics_page::ClearSavedRows(2, {"RayTracedSmokeQuality"}, "SmokeQualityRevision", [](const std::string& preset) {
      float value = 0.f;
      return reshade::get_config_value(nullptr, preset.c_str(), "RayTracedSmokeQuality", value) && value != 2.f;
    });
  }
  // Rows saved at the default Attila's released versions had (up to v2.5.7), each cleared once, another value kept.
  struct OldDefault {
    const char* key;
    float value;
  };
  constexpr std::array OLD_DEFAULTS = {
      OldDefault{.key = "RayTracedLightBounceRays", .value = 4.f},
      OldDefault{.key = "RayTracedLightBounceResolution", .value = 1.f},
      OldDefault{.key = "RayTracedLightBounceRange", .value = 10.f},  // Attila 64 has no such row any more: its place counts the revisions
      OldDefault{.key = "PathTracingBounces", .value = 2.f},
      OldDefault{.key = "RayTracedSheetsUnselfed", .value = 0.f},  // the row is gone (R-3599): its place counts the revisions
  };
  for (int revision = 0; const OldDefault& row : OLD_DEFAULTS) {
    ++revision;
    graphics_page::ClearSavedRows(revision, {row.key}, "ReleasedDefaultsRevision", [&row](const std::string& preset) {
      float value = 0.f;
      return reshade::get_config_value(nullptr, preset.c_str(), row.key, value) && value != row.value;
    });
  }
  const auto dlaa_on = [aa] { return feature_settings::Upscaling(*aa); };
  // Ray-Traced AO NVIDIA Reach is read by NRD's and AMD's own ambient occlusion alone (the helper's `ao_nrd_range`): with Ray
  // Reconstruction, Half Resolution (NVIDIA) or Faster AO the rays take the Range.
  const auto nvidia_reach_read = [sliders, aa] {
    return ray_regeneration::Chosen(sliders->denoiser, sliders->denoiser_fsr) != ray_regeneration::DENOISER_BUILT_IN && sliders->ambient_quarter != 2.f && sliders->faster_ao == 0.f
           && !feature_settings::AaSettings(*aa).ray_reconstruction;
  };
  // The rows of ReSTIR GI's sharing: not read while Ray Reconstruction takes the bounce's own paths.
  const auto samples_shared = [sliders, aa] {
    if (!feature_settings::Upscaling(*aa) || sliders->light_bounce != 2.f) return false;
    const Settings asked = SettingsOf(*sliders, *aa, 1.f);
    return internal::SharesSamples(asked, asked.ray_reconstruction && !dlaa_bridge::bridge.rr_refused, asked.unified);
  };
  // Turned on: the Light Bounce (Lighting) on with them when it was off (they trace its light: without it they did
  // nothing, ATN 2026-10-28).
  const auto light_bounce_on = [light_bounce_strength] {
    if (light_bounce_strength == nullptr || *light_bounce_strength > 0.f) return;
    if (const auto* setting = renodx::utils::settings::FindSetting("RayTracedLightBounce"); setting != nullptr && setting->GetValue() != 0.f) {
      renodx::utils::settings::UpdateSettings({{"light_bounce_strength", 1.f}});
    }
  };
  const auto leaves_in_scene = [] {
    return internal::host.scene_draw != nullptr || std::ranges::any_of(internal::scene_shaders, [](const SceneShader& shader) { return shader.foliage; });
  };
  // Swaying copies exist only for recorded foliage with wind (`.still`: the campaign's trees, placed as they stand).
  const auto sway_in_scene = [] {
    return std::ranges::any_of(internal::scene_shaders,
                               [](const SceneShader& shader) { return shader.foliage && !shader.rows_shader.empty() && !shader.still; });
  };
  // Grass placed by its instance rows (Attila).
  const auto grass_placed = [] {
    return std::ranges::any_of(internal::scene_shaders, [](const SceneShader& shader) { return shader.grass && !shader.rows_shader.empty(); });
  };
  settings->insert(settings->end(), {
      new renodx::utils::settings::Setting{
          .key = "RayTracedSunShadows",
          .binding = &sliders->sun_shadows,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Ray-Traced Shadows (Experimental)",
          .section = section,
          .tooltip = "Every shadow from rays: the sun's (terrain, buildings, trees, units, grass, banners) and the torches' and\n"
                     "fires'. Replaces the game's shadow maps and Screen-Space Shadows.\n"
                     "Needs DLAA or an upscaler and renodx-tw-dlaa64.exe.",
          .labels = {"Off", "On"},
          .is_enabled = dlaa_on,
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedShadowSoftness",
          .binding = &sliders->sun_softness,
          .default_value = graphics_page::SUN_SOFTNESS_DEFAULT,
          .label = "Ray-Traced Shadow Softness",
          .section = section,
          .tooltip = "How soft ray-traced shadows get away from what casts them. 0: sharp; 0.27: the real sun.",
          .min = 0.f,
          .max = 3.f,
          .format = "%.2f",
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedLightSoftness",
          .binding = &sliders->light_softness,
          .default_value = graphics_page::LIGHT_SOFTNESS_DEFAULT,
          .label = "Torch and Fire Shadow Softness",
          .section = section,
          .tooltip = "How big torches and fires are for their soft shadows. 0: sharp.\n"
#if defined(RT_LIGHT_LIST)
                     "With Torch Light at Real their highlights on smooth things grow with it.",
#else
                     "Needs DLSS Ray Reconstruction (NVIDIA only), or Global Illumination at ReSTIR PT.",
#endif
          .min = 0.f,
          .max = 1.f,
          .format = "%.2f m",
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f; },
          .is_visible = [] { return internal::point_lights_installed; },
      },
#if !defined(RT_LIGHT_LIST)  // else every torch, by Path-Traced Torch Light (graphics_page.hpp)
      new renodx::utils::settings::Setting{
          .key = "RayTracedLightImportance",
          .binding = &sliders->light_importance,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Importance-Sampled Torch Shadows (Experimental)",
          .section = section,
          .tooltip = "Two torch / fire shadow rays a pixel, picked by how much light they give (as ReSTIR DI picks lights):\n"
                     "faster with many fires; dim fires' shadows follow moving units slower.",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f; },
          .is_visible = [] { return internal::point_lights_installed; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedLightSteady",
          .binding = &sliders->light_steady,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Steady Torch Shadows (Experimental)",
          .section = section,
          .tooltip = "Torch and fire shadows that don't flicker: every fire traced every frame, with sharp edges.\n"
                     "Heavier with many fires. Overrides Importance-Sampled Torch Shadows and Torch and Fire Shadow Softness.",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f; },
          .is_visible = [] { return internal::point_lights_installed; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedLightCount",
          .binding = &sliders->light_count,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Torch and Fire Shadow Lights (Experimental)",
          .section = section,
          .tooltip = "How many torches and fires cast ray-traced shadows, the nearest and brightest first. More: heavier in big fires.",
          .labels = {"32", "64", "128"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f; },
          .is_visible = [] { return internal::point_lights_installed; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedLightRange",
          .binding = &sliders->light_range,
          .default_value = 0.f,
          .label = "Torch and Fire Shadow Range (Experimental)",
          .section = section,
          .tooltip = "Only torches and fires this close to the camera cast ray-traced shadows; the count goes to\n"
                     "the nearer ones. 0 m: any distance.",
          .min = 0.f,
          .max = 500.f,
          .format = "%.0f m",
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f; },
          .is_visible = [] { return internal::point_lights_installed; },
      },
#endif
      new renodx::utils::settings::Setting{
          .key = "RayTracedGamePointShadows",
          .binding = &sliders->game_point_shadows,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Rays Replace Point Light Shadows (Experimental)",
          .section = section,
          .tooltip = "Where the game casts its own torch and fire shadows (cutscenes with Cutscene Point Light Shadows),\n"
                     "the ray-traced ones take their place.",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f; },
          .is_visible = [] { return internal::point_shadow_lights_installed; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedLightGlow",
          .binding = &sliders->light_glow,
          .default_value = 1.f,
          .label = "Torch and Fire Light in Fog and Smoke",
          .section = section,
          .tooltip = "Torches and fires light the fog around them (with Fog Shadows on: their shafts and\n"
                     "shadows in it) and the smoke and dust near them. 0: off.",
          .min = 0.f,
          .max = 2.f,
          .format = "%.2f",
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f; },
          // Its readers: the fog shadows' (RT_FOG_LIGHTS) and the lit particles' b9.y, bound only by the shadow readers' hook (Attila's vfx00 / vfx01).
          .is_visible = [] { return internal::point_lights_installed && (internal::fog_shadows_installed || internal::shadow_readers_installed); },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedSmokeLight",
          .binding = &sliders->smoke_light,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = SMOKE_LIGHT_DEFAULT,
          .label = "Smoke Light",
          .section = section,
          .tooltip = "How finely torches light smoke and dust, with their shadows.\n"
                     "Simple: only the 32 brightest torches, no shadows.\n"
                     "Ultra needs up to 1.2 GB of video memory at 4K.",
          .labels = {"Simple", "Auto", "Low", "Medium", "High", "Ultra"},
          // Its step is the light cells' of real torches in fog and smoke too.
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f && sliders->light_glow > 0.f; },
          .is_visible = [] { return internal::smoke_light_installed; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracingOutputResolution",
          .binding = &sliders->output_rays,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Rays a Pixel (Use higher for lower scalings)",
          .section = section,
          .tooltip = "More rays for every rendered pixel, each from its own spot of it: less noise, finer shadow edges.\n"
                     "The cost grows with the rays. Match Output: as many rays on screen as at 100% (up to 8 a pixel,\n"
                     "1 at 100%). 2 to 8 rays also work at 100%. The rendered image stays at the upscaler's size.",
          .labels = {"1", "Match Output", "2", "3", "4", "5", "6", "7", "8"},
          .is_enabled = [aa] { return feature_settings::Upscaling(*aa); },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracingRaysShadows",
          .binding = &sliders->rays_shadows,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Rays a Pixel: Shadows",
          .section = section,
#if defined(RT_LIGHT_LIST)
          .tooltip = "The sun's shadows take the extra rays with Ray Reconstruction or at Softness 0.",
#else
          .tooltip = "The torches' and fires' shadows take the extra rays, the sun's too\n"
                     "with Ray Reconstruction or at Softness 0.",
#endif
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->output_rays != 0.f; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracingRaysAmbient",
          .binding = &sliders->rays_ambient,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Rays a Pixel: Ray-Traced AO",
          .section = section,
          .tooltip = "Ray-Traced AO takes the extra rays (up to 16 a pixel).",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->output_rays != 0.f; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracingRaysReflections",
          .binding = &sliders->rays_reflections,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Rays a Pixel: Reflections",
          .section = section,
          .tooltip = "Ray-traced reflections take the extra rays (up to 16 a pixel).",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->output_rays != 0.f; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracingRaysPaths",
          .binding = &sliders->rays_paths,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Rays a Pixel: Global Illumination",
          .section = section,
          .tooltip = RAYS_A_PIXEL_GI_TOOLTIP,
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->output_rays != 0.f; },
      },
      // This row and Far Tree Shadows: off here, on where the game's are tested (graphics_page.hpp Apply).
      new renodx::utils::settings::Setting{
          .key = "RayTracedSpriteShadows",
          .binding = &sliders->sprite_shadows,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Sprite Soldier Shadows",
          .section = section,
          .tooltip = "The flat far soldiers cast ray-traced shadows too.",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f; },
          .is_visible = [] { return internal::sprite_shadows_installed; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedFarTreeShadows",
          .binding = &sliders->far_tree_shadows,
#ifdef TWATTILA_HIT_MATERIALS
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Far Trees in Ray Tracing",
          .section = section,
          .tooltip = "Sun Only: distant trees cast ray-traced sun shadows.",
          .labels = (FarTreesAtEveryRay() ? std::vector<std::string>{"Off", "Sun Only", "Every Ray"} : std::vector<std::string>{"Off", "Sun Only"}),
          .is_enabled = [sliders, aa] {
            return feature_settings::Upscaling(*aa)
                   && (sliders->sun_shadows != 0.f || sliders->ambient_occlusion != 0.f || sliders->light_bounce != 0.f || sliders->reflections != 0.f);
          },
#else
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Far Tree Shadows",
          .section = section,
          .tooltip = "The flat far trees cast ray-traced shadows too.",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f; },
#endif
          .is_visible = [] { return internal::far_tree_shadows_installed; },
      },
      new renodx::utils::settings::Setting{
          .key = internal::LOG_DETAILS_KEY,
          .binding = &sliders->debug_log,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Log Details",
          .section = section,
          .tooltip = "Ray tracing's numbers in the logs every 10 s, for bug reports. With it on when a battle starts,\n"
                     "also where a GPU reset stopped. Off: nothing of this runs.",
          .labels = {"Off", "On"},
      },
#ifdef TWATTILA_HIT_MATERIALS
      new renodx::utils::settings::Setting{
          .key = "RayTracedLeafLight",
          .binding = &sliders->leaf_light,
          .default_value = graphics_page::LEAF_LIGHT_PRESET,
          .label = "Light Through Leaves",
          .section = section,
          .tooltip = "Lets sunlight and firelight glow through leaves and grass from behind. Higher is brighter.",
          .min = 0.f,
          .max = 100.f,
          .format = "%.0f%%",
          .is_enabled = [] { return rt_material::surfaces.row != 0.f; },
      },
#else
      new renodx::utils::settings::Setting{
          .key = "RayTracedLeafLight",
          .binding = &sliders->leaf_light,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Light Through Leaves",
          .section = section,
          .tooltip = "Leaves, cloth and sails let some sunlight through ray-traced shadows (where they reach past the game's).",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f; },
          // Hidden: leaves block the sun's rays. Kept for the light a leaf lets through where a ray meets it (R-2749).
          .is_visible = [] { return false; },
      },
#endif
      new renodx::utils::settings::Setting{
          .key = "RayTracedColouredShadows",
          .binding = &sliders->coloured_shadows,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Coloured Shadows",
          .section = section,
          .tooltip = "Some sunlight passes through cloth, sails and banners, in their colour.\nThe colour needs Ray Reconstruction.\n"
                     "With path-traced light it comes through softly instead, always on.",
          .labels = {"Off", "On"},
          // Greyed exactly while paths run (SettingsOf coloured_shadows). A host that passes no strength counts the Light Bounce row as on.
          .is_enabled = [sliders, aa, light_bounce_strength] {
            return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f
                   && !SettingsOf(*sliders, *aa, (light_bounce_strength != nullptr) ? *light_bounce_strength : 1.f).path_tracing;
          },
          .is_visible = [] { return internal::ambient_cube != 0 && internal::ThinInScene(); },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedGrassSway",
          .binding = &sliders->grass_sway,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Swaying Grass Shadows",
          .section = section,
          .tooltip = "Ray-traced grass sways with the grass (as much as fits a frame).\n"
                     "Off: still grass in the ray tracing, faster and less VRAM.",
          .labels = {"Off", "On"},
          .is_enabled = dlaa_on,
          .is_visible = grass_placed,
      },
#if defined(RENODX_TW_TRACED_GI_FORM)
      new renodx::utils::settings::Setting{
          .key = "RayTracedGrassEveryRay",
          .binding = &sliders->grass_every_ray,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Grass in Ray Tracing (Experimental)",
          .section = section,
          .tooltip = "Every Ray: grass also blocks torch and fire light and Ray-Traced Ambient Occlusion at any distance.\n"
                     "Sun and Contact: only sunlight and close shade, faster. Bounced light and reflections still pass grass.\n"
                     "Every Ray needs an NVIDIA RTX card and Swaying Grass Shadows for the whole view (Swaying Shadows Range 0 m).",
          .labels = {"Sun and Contact", "Every Ray"},
          .is_enabled = [sliders, dlaa_on] { return dlaa_on() && sliders->grass_sway != 0.f && sliders->sway_range <= 0.f; },
          .is_visible = grass_placed,
      },
#endif
      new renodx::utils::settings::Setting{
          .key = "RayTracedSwayRange",
          .binding = &sliders->sway_range,
          .default_value = 0.f,
          .label = "Swaying Shadows Range (Experimental)",
          .section = section,
          .tooltip = "Trees and grass sway in the ray tracing only this close to the camera;\n"
                     "farther ones stay still: faster. 0 m: everywhere.",
          .min = 0.f,
          .max = 300.f,
          .format = "%.0f m",
          .is_enabled = dlaa_on,
          .is_visible = sway_in_scene,
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedOffScreenSway",
          .binding = &sliders->sway_off_screen,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Off-Screen Sway (Experimental)",
          .section = section,
          .tooltip = "Off: trees and grass away from the view stay still in the ray tracing: faster.",
          .labels = {"Off", "On"},
          .is_enabled = dlaa_on,
          .is_visible = sway_in_scene,
      },
#if defined(RENODX_TW_TRACED_GI_FORM)
      new renodx::utils::settings::Setting{
          .key = "RayTracedTreeSway",
          .binding = &sliders->trees_sway,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = graphics_page::TREES_SWAY_DEFAULT,
          .label = "Swaying Trees at Any Distance (Experimental)",
          .section = section,
          .tooltip = "Every tree you see sways in the ray tracing too, however far: its shadows fit it.\n"
                     "Swaying Shadows Range and Off-Screen Sway then count for grass only.",
          .labels = {"Off", "On"},
          .is_enabled = dlaa_on,
          .is_visible = sway_in_scene,
      },
#endif
#if !defined(RENODX_TW_TRACED_GI_FORM)
      new renodx::utils::settings::Setting{
          .key = "RayTracedGrassShadowRange",
          .binding = &sliders->grass_shadow_range,
          .default_value = 0.f,
          .label = "Grass Shadow Range (Experimental)",
          .section = section,
          .tooltip = "Past this distance grass casts no ray-traced shadows (on itself or the ground):\n"
                     "faster over fields. 0 m: everywhere.",
          .min = 0.f,
          .max = 200.f,
          .format = "%.0f m",
          .is_enabled = dlaa_on,
          .is_visible = internal::GrassInScene,
      },
#endif
      new renodx::utils::settings::Setting{
          .key = "RayTracedGrassRange",
          .binding = &sliders->grass_range,
          .default_value = 0.f,
          .label = "Grass Ray Tracing Range (Experimental)",
          .section = section,
          .tooltip = "Grass farther than this is left out of the ray tracing (its shadows there are tiny):\n"
                     "faster in large fields. 0 m: all grass.",
          .min = 0.f,
          .max = 200.f,
          .format = "%.0f m",
          .is_enabled = dlaa_on,
          // The helper leaves out grass past the range: placed grass's instances, compact grass's clusters (WH3), grass
          // captured as drawn its triangles (Rome II, WH1, WH2).
          .is_visible = internal::GrassInScene,
      },
#if defined(RENODX_TW_TRACED_GI_FORM)  // the other games: with their ports
      new renodx::utils::settings::Setting{
          .key = "RayTracedGrassFade",
          .binding = &sliders->grass_fade,
          .default_value = 0.f,
          .label = "Grass Fades Out (Experimental)",
          .section = section,
          .tooltip = "Grass thins out over this last part of Grass Ray Tracing Range, so its shadows don't stop at a line.\n"
                     "0 %: the grass ends at a sharp line.",
          .min = 0.f,
          .max = 50.f,
          .format = "%.0f %%",
          .is_enabled = dlaa_on,
          .is_visible = [sliders] { return sliders->grass_range > 0.f && internal::GrassInScene(); },
      },
#endif
      new renodx::utils::settings::Setting{
          .key = "RayTracedUnitsRange",
          .binding = &sliders->units_range,
          .default_value = 0.f,
          .label = "Units Ray Tracing Range (Experimental)",
          .section = section,
          .tooltip = "Soldiers and horses farther than this are left out of the ray tracing (their shadows there are a few pixels):\n"
                     "faster in big battles. 0 m: all units.",
          .min = 0.f,
          .max = 500.f,
          .format = "%.0f m",
          .is_enabled = dlaa_on,
          // The helper leaves out the instances of units' compact draws (a scene table's skinned soldiers and horses, or
          // a scene_draw host's characters: Host::characters_dynamic; Rome Remastered marks every scene draw dynamic).
          .is_visible = [] {
            return internal::host.characters_dynamic || std::ranges::any_of(internal::scene_shaders, [](const SceneShader& shader) {
              return shader.dynamic && !shader.grass && !shader.thin && !shader.tessellated && !shader.sun_facing && !shader.foliage;
            });
          },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedBatchedUnits",
          .binding = &sliders->batched_units,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Batched Unit Capture",
          .section = section,
          .tooltip = "Soldiers' and horses' shapes for the ray tracing gathered in one pass after they are drawn:\n"
                     "the same shadows, less graphics card time in battles.",
          .is_enabled = dlaa_on,
          // Its scene shaders' batch versions, and the host's flush before the game writes their bones again (offered:
          // Host::unit_flush_offered where the host sets it).
          .is_visible = [] {
            if (!internal::BatchInScene()) return false;
            if (internal::host.unit_flush_offered != nullptr) return internal::host.unit_flush_offered();
            return internal::host.flushes_unit_captures != nullptr && internal::host.flushes_unit_captures();
          },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedAmbientOcclusion",
          .binding = &sliders->ambient_occlusion,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Ray-Traced Ambient Occlusion (Experimental)",
          .section = section,
          .tooltip = ambient_alone ? "Darker crevices and contact shade from rays, in place of the game's ambient occlusion and\n"
                                     "GT-VBAO. Needs DLAA or an upscaler and renodx-tw-dlaa64.exe."
                                   : "Darker crevices and contact shade from rays. Keep the game's ambient occlusion on.\n"
                                     "Needs DLAA or an upscaler and renodx-tw-dlaa64.exe.",
          .labels = {"Off", "On"},
          .is_enabled = dlaa_on,
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedAONvidiaReach",
          .binding = &sliders->ambient_nrd_range,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Ray-Traced AO NVIDIA Reach",
          .section = section,
          .tooltip = "With NRD, rays look as far as NVIDIA's do: 3 m plus a tenth of the distance. Off: the Range below.\n"
                     "Not with Ray Reconstruction, Half Resolution or Faster AO: the Range counts there.",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa, nvidia_reach_read] {
            return feature_settings::Upscaling(*aa) && sliders->ambient_occlusion != 0.f && nvidia_reach_read();
          },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedAORange",
          .binding = &sliders->ambient_range,
          .default_value = ambient_range_default,
          .label = "Ray-Traced AO Range",
          .section = section,
          .tooltip = "How far its rays look for something in the way. Greyed while NVIDIA Reach sets it.",
          .min = 0.5f,
          // NVIDIA's slider's top, the helper's clamp (older helpers: 100 m) [NV: RTXPT 1.9.0 IntroSample/IntroSampleUI.cpp:405].
          .max = 200.f,
          .format = "%.1f m",
          .is_enabled = [sliders, aa, nvidia_reach_read] {
            return feature_settings::Upscaling(*aa) && sliders->ambient_occlusion != 0.f && (sliders->ambient_nrd_range == 0.f || !nvidia_reach_read());
          },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedAORays",
          .binding = &sliders->ambient_rays,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = AMBIENT_RAYS_DEFAULT,
          .label = "Ray-Traced AO Rays",
          .section = section,
          .tooltip = "More rays: less noise. Heavier.",
          .min = 1.f,
          .max = 8.f,
          .format = "%d",
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->ambient_occlusion != 0.f; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedAOQuarter",
          .binding = &sliders->ambient_quarter,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
#if defined(RENODX_TW_TRACED_GI_FORM)
          // The place, not the slider's value: `parse` gives that. A saved Quarter (1) and a saved Half Resolution (2, held at the last place)
          // both start at Half Resolution.
          .default_value = 1.f,
          .label = "Ray-Traced AO Rate",
          .section = section,
          .tooltip = "Half Resolution (NVIDIA): one pixel of each 2 x 2 is traced, cleaned over neighbours and frames.\n"
                     "With AMD Ray Regeneration: every second pixel.",
          .labels = {"Every pixel", "Half Resolution (NVIDIA)"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->ambient_occlusion != 0.f; },
          .parse = [](float place) { return (place != 0.f) ? 2.f : 0.f; },
#else
          .default_value = AMBIENT_RATE_DEFAULT,
          .label = "Ray-Traced AO Rate",
          .section = section,
          .tooltip = "Quarter: one pixel of each 2 x 2 is traced each frame, in turn. Faster, a little softer at edges.\n"
                     "Half Resolution (NVIDIA): one ray for every 2 x 2 pixels, cleaned over neighbours and frames.",
          .labels = {"Every pixel", "Quarter", "Half Resolution (NVIDIA)"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->ambient_occlusion != 0.f; },
#endif
      },
#if defined(RENODX_TW_TRACED_GI_FORM)
      new renodx::utils::settings::Setting{
          .key = "RayTracedAOForm",
          .binding = &sliders->ambient_form,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 1.f,
          .label = "Ambient Occlusion Darkens",
          .section = section,
          .tooltip = "For GT-VBAO and RTAO.\n"
                     "NVIDIA's: only light from the sky.\n"
                     "Game's Look: torch light and reflections too, as the game's own ambient occlusion does.",
          .labels = {"Game's Look", "NVIDIA's"},
      },
#endif
      new renodx::utils::settings::Setting{
          .key = "RayTracedLeafMicromaps",
          .binding = &sliders->micromaps,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "Leaf Micromaps (Experimental)",
          .section = section,
          .tooltip = "Faster ray-traced shadows through leaves: their cut-outs are baked once (NVIDIA Opacity Micro-Map SDK).",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] {
            return feature_settings::Upscaling(*aa)
                   && (sliders->sun_shadows != 0.f || sliders->ambient_occlusion != 0.f || sliders->light_bounce != 0.f || sliders->reflections != 0.f);
          },
          .is_visible = leaves_in_scene,
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedGpuMicromaps",
          .binding = &sliders->gpu_micromaps,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "GPU Micromap Baking",
          .section = section,
          .tooltip = "Leaf Micromaps baked on the GPU (NVIDIA's way in game) instead of CPU threads:\n"
                     "frees the CPU, and new grass's and leaves' shadows settle sooner.",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->micromaps != 0.f; },
          .is_visible = leaves_in_scene,
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedFastLeafShadows",
          .binding = &sliders->fast_leaves,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Fast Leaf Shadows (Experimental)",
          .section = section,
          .tooltip = "Leaves and grass with Leaf Micromaps skip their alpha tests:\n"
                     "faster shadows under trees and in fields, but coarser and darker.",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->micromaps != 0.f; },
          .is_visible = leaves_in_scene,
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedFogShadows",
          .binding = &sliders->fog_shadows,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Ray-Traced Fog Shadows (Experimental)",
          .section = section,
          .tooltip = "Light shafts: the fog loses the sun's glow where it lies in the shadow of buildings, trees and hills.",
          .labels = {"Off", "On"},
          .is_enabled = dlaa_on,
          .is_visible = [] { return internal::fog_shadows_installed; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedFogLight",
          .binding = &sliders->fog_light,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Fog Light",
          .section = section,
          .tooltip = "How torches and the sun light the fog. Fog: finer shafts and every torch near you, costs more.",
          .labels = {"Simple", "Fog"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->fog_shadows != 0.f; },
          .is_visible = [sliders] { return internal::fog_shadows_installed && internal::host.fog_march && sliders->fog_shadows != 0.f; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedSmokeShadows",
          .binding = &sliders->smoke_shadows,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Ray-Traced Smoke Shadows (Experimental)",
          .section = section,
          .tooltip = "Smoke and dust dim the ray-traced sunlight they drift through (with Ray-Traced Shadows).\n"
                     "Also dims Path-Traced Torch Light behind smoke (64-bit Attila).",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f; },
          .is_visible = [] { return internal::smoke_shadows_installed; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedSmokeQuality",
          .binding = &sliders->smoke_quality,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = (graphics_page::SMOKE_MAP_BY_DEFAULT ? 0.f : 1.f),
          .label = "Ray-Traced Smoke Shadow Quality",
          .section = section,
          .tooltip = "Shadow Map: NVIDIA's shadow map of the smoke. Fast at any amount of smoke, a little coarser close to it, none past 1 km.\n"
                     "Rays: exact, but slower in thick smoke. Higher: more of the smoke casts a shadow. Maximum: rays in the fog too.",
          .labels = {"Shadow Map", "Rays: Medium", "Rays: High", "Rays: Ultra", "Rays: Extreme", "Rays: Maximum"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f && sliders->smoke_shadows != 0.f; },
          .is_visible = [] { return internal::smoke_shadows_installed; },
      },
      // One tracer for the Light Bounce (ATN: Path Tracing and the rays could both be on, only one ran).
      new renodx::utils::settings::Setting{
          .key = "RayTracedLightBounce",
          .binding = &sliders->light_bounce,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Ray-Traced Light Bounce (Experimental)",
          .section = section,
          .tooltip = "What finds the Light Bounce's light in place of its screen-space search:\n"
#if defined(RENODX_TW_TRACED_GI_FORM)
                     "Rays: one ray a pixel, lit where it lands, also off screen; the sky where it meets nothing.\n"
#else
                     "Rays: one bounce through the scene, nothing guessed behind what the camera sees.\n"
#endif
                     "Path Tracing: light bouncing several times, also from what is off screen. Heavy.\n"
                     "Turns the Light Bounce on. Needs DLAA or an upscaler and renodx-tw-dlaa64.exe.",
          .labels = {"Off", "Rays", "Path Tracing"},
          .is_enabled = dlaa_on,
          .on_change = light_bounce_on,
      },
#if !defined(RENODX_TW_TRACED_GI_FORM)
      new renodx::utils::settings::Setting{
          .key = "RayTracedPathAmbient",
          .binding = &sliders->path_ambient,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Path-Traced Ambient (Experimental)",
          .section = section,
          .tooltip = "With Path Tracing: the paths bring the sky's light too, in place of the game's ambient light and the\n"
                     "ray-traced AO (less noise, faster). Small contact shadows follow the Light Bounce's resolution.",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && PathsTraced(*sliders); },
          .is_visible = [] { return internal::ambient_cube != 0; },
      },
#endif
#if !defined(RENODX_TW_TRACED_GI_FORM)
      new renodx::utils::settings::Setting{
          .key = "RayTracedPathKeptCube",
          .binding = &sliders->path_kept_cube,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Path-Traced AO: Steady Bounce Light (Experimental)",
          .section = section,
          .tooltip = "Light bouncing off walls and ground follows the game's sky, not the view Path-Traced AO started in.\n"
                     "For a Path-Traced AO that stays too dark until turned off and on.",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && PathsTraced(*sliders) && sliders->path_ambient != 0.f; },
          .is_visible = [] { return internal::ambient_cube != 0; },
      },
#endif
      new renodx::utils::settings::Setting{
          .key = "RayTracedPathSer",
          .binding = &sliders->path_ser,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Path Tracing SER (Experimental)",
          .section = section,
          .tooltip = "Shader execution reordering for Path Tracing (RTX 40 / 50 series, Intel Arc B-Series).\n"
                     "Faster in forests, about the same elsewhere.",
          .labels = {"Off", "On"},
          // Every kind of the helper's paths has sorted builds, ReSTIR PT's start too.
          .is_enabled = [sliders, aa] {
            return PathsTraced(*sliders) && feature_settings::Upscaling(*aa);
          },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedSharc",
          .binding = &sliders->sharc,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = SHARC_DEFAULT,
          .label = "SHaRC Radiance Cache",
          .section = section,
          .tooltip = SHARC_READY ? "With Path Tracing: NVIDIA's SHaRC for the light of what the screen does not show,\n"
                                   "in the reflections too (more bounces off-screen, paths end sooner)."
                                 : "Being rebuilt, off for now.",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return SHARC_READY && feature_settings::Upscaling(*aa) && PathsTraced(*sliders); },
      },
      // Three of NVIDIA's programs, each with all of its numbers (dlaa_helper/rt_d3d12.hpp, RT_RESTIR_SHARC_FORM_SHIFT). Equally calm: the grain
      // of 16 frames on NVIDIA's balls at 4K without a denoiser is 10.4, 10.3 and 10.4 %. How fast each follows a light that changes is not measured.
      new renodx::utils::settings::Setting{
          .key = "RayTracedSharcForm",
          .binding = &sliders->sharc_form,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Radiance Cache Form",
          .section = section,
          .tooltip = "Which of NVIDIA's own setups the radiance cache uses. Each averages light over a number of frames:\n"
                     "RTX Remix 100, SHaRC Guide 32, RTX Path Tracing 10. Fewer are meant to follow changing light faster.\n"
                     "All three were equally calm in a test room with steady light.",
          .labels = {"RTX Remix", "SHaRC Guide", "RTX Path Tracing"},
          .is_enabled = [sliders, aa] { return SHARC_READY && feature_settings::Upscaling(*aa) && PathsTraced(*sliders) && sliders->sharc != 0.f; },
      },
      // SHaRC's sceneScale: 50 by default, RTX Remix's [NV: dxvk-remix rtx_spatially_hashed_radiance_cache.h:113] and the SDK guide's
      // start (SHARC AGENTS.md:312); 35 RTXPT's [NV: RTXPT Rtxpt\Sharc\SharcIntegration.h:46]; 40 kept as an option (ATN 12-12).
      new renodx::utils::settings::Setting{
          .key = "RayTracedSharcDetail",
          .binding = &sliders->sharc_detail,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 2.f,
          .label = "Radiance Cache Detail (Experimental)",
          .section = section,
          .tooltip = "Size of the radiance cache's cells. Higher: smaller cells, finer bounce light,\n"
                     "slower to fill. 50: RTX Remix's, 35: NVIDIA's path tracer's.",
          .labels = {"35", "40", "50"},
          .is_enabled = [sliders, aa] { return SHARC_READY && feature_settings::Upscaling(*aa) && PathsTraced(*sliders) && sliders->sharc != 0.f && sliders->sharc_form == 0.f; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedSharcDepth",
          .binding = &sliders->sharc_depth,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Radiance Cache Depth (Experimental)",
          .section = section,
          .tooltip = "How far back along each path SHaRC passes the light it learns. 2: NVIDIA's default. 3: NVIDIA's path tracer's;\n"
                     "in tests the same at first, mixed once settled, slightly heavier.",
          .labels = {"2", "3"},
          .is_enabled = [sliders, aa] { return SHARC_READY && feature_settings::Upscaling(*aa) && PathsTraced(*sliders) && sliders->sharc != 0.f && sliders->sharc_form == 0.f; },
      },
      // NRD-Sample's, on there; the SDK's guide, RTXPT and RTX Remix keep a leaf's own side [NV: SHARC AGENTS.md:502; RTXPT 303b408
      // PathTracerSHaRC.hlsli:223; dxvk-remix a437ee8 sharc_integrator_utilities.slangh:251, :292].
      new renodx::utils::settings::Setting{
          .key = "RayTracedSharcLeaves",
          .binding = &sliders->sharc_leaves,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "Leaves Share Cells (Experimental)",
          .section = section,
          .tooltip = "Leaves in one cell of the radiance cache share their light, as in NVIDIA's NRD sample.\n"
                     "Calmer, less exact between a leaf's two sides.",
          .labels = {"Off", "On"},
          .is_enabled = [sliders, aa] { return SHARC_READY && feature_settings::Upscaling(*aa) && PathsTraced(*sliders) && sliders->sharc != 0.f && sliders->sharc_form == 0.f; },
      },
      // RTX Remix's three, its default Ultra too [NV: dxvk-remix rtx_spatially_hashed_radiance_cache.h:49, .cpp:104-131].
      new renodx::utils::settings::Setting{
          .key = "RayTracedSharcUpdates",
          .binding = &sliders->sharc_updates,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 2.f,
          .label = "Radiance Cache Updates",
          .section = section,
          .tooltip = "How many light paths teach the radiance cache each frame, as in RTX Remix.\n"
                     "Fewer: a little faster, bounced light follows changes later.\n"
                     "Medium is faster again, and its changes show one frame later.",
          .labels = {"Medium", "High", "Ultra"},
          .is_enabled = [sliders, aa] { return SHARC_READY && feature_settings::Upscaling(*aa) && PathsTraced(*sliders) && sliders->sharc != 0.f && sliders->sharc_form == 0.f; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedReuseBalanced",
          .binding = &sliders->reuse_balanced,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 2.f,
          .label = "Balanced ReSTIR Light",
          .section = section,
          .tooltip = "How the bounce light shared between pixels is checked, as NVIDIA does it.\n"
                     "Ray Traced: rays check each share (default).\n"
                     "Basic: faster, a little dark right beside objects.\n"
                     "Not used with Ray Reconstruction.",
          .labels = {"", "Basic", "Ray Traced"},  // the saved numbers, 1 and 2
          .min = 1.f,
          .is_enabled = samples_shared,
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedLightBounceRays",
          .binding = &sliders->light_bounce_rays,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = LIGHT_BOUNCE_RAYS_DEFAULT,
          .label = "Ray-Traced Light Bounce Rays",
          .section = section,
          .tooltip = LIGHT_BOUNCE_RAYS_TOOLTIP,
          .min = 1.f,
          .max = 16.f,
          .format = "%d",
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->light_bounce != 0.f; },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedLightBounceResolution",
          .binding = &sliders->light_bounce_resolution,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = LIGHT_BOUNCE_RESOLUTION_DEFAULT,
          .label = "Ray-Traced Light Bounce Resolution",
          .section = section,
          .tooltip = "Its own resolution (the screen-space Light Bounce's settings no longer apply to it).\n"
                     "Full: sharpest, about 4x Half's cost.\n"
                     "Full is used while Ray Reconstruction is on.",
          .labels = {"Full", "Half", "Quarter"},
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->light_bounce != 0.f; },
      },
#if !defined(RENODX_TW_TRACED_GI_FORM)  // Attila 64's: graphics_page.hpp PathTracedUnifiedRange, one row for both forms
      new renodx::utils::settings::Setting{
          .key = "RayTracedLightBounceRange",
          .binding = &sliders->light_bounce_range,
          .default_value = LIGHT_BOUNCE_RANGE_DEFAULT,
          .label = "Ray-Traced Light Bounce Range",
          .section = section,
          .tooltip = "How far its rays look for light.",
          .min = 1.f,
          .max = LIGHT_BOUNCE_RANGE_MAX,
          .format = "%.0f m",
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->light_bounce != 0.f; },
      },
#endif
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = "Light Bounce (Lighting) is off: the Ray-Traced Light Bounce does nothing without it.",
          .section = section,
          .tint = 0xFF5050,
          .is_visible = [sliders, light_bounce_strength] {
            return light_bounce_strength != nullptr && *light_bounce_strength <= 0.f && sliders->light_bounce != 0.f;
          },
      },
      new renodx::utils::settings::Setting{
          .key = "PathTracingBounces",
          .binding = &sliders->path_bounces,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = PATH_BOUNCES_DEFAULT,
          .label = "Path Tracing Bounces",
          .section = section,
          .tooltip = "How many more surfaces a light path follows where the camera sees nothing (behind you, behind walls).\n"
                     "What is on screen already carries every bounce, so there is little to see: at 2, a little more light\n"
                     "under roofs and in closed-in places.\n"
                     "0: the light ends at the first surface, fastest.\n"
                     "3 and 4: slower, and seen at most with the Radiance Cache off, which holds these bounces already.",
          .min = 0.f,
          .max = 4.f,
          .format = "%d",
          .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->light_bounce == 2.f; },
      },
  });
  if (reflection_pass) {
    settings->insert(settings->end(), {
        new renodx::utils::settings::Setting{
            .key = "RayTracedReflections",
            .binding = &sliders->reflections,
            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
            .default_value = 0.f,
            .label = "Ray-Traced Reflections (Experimental)",
            .section = section,
#if defined(RENODX_TW_TRACED_GI_FORM)
            .tooltip = "Reflections from rays on every surface that reflects: what is off screen or hidden shows too.\n"
                       "Heavier in wet or night scenes.",
#else
            .tooltip = "Reflections on armour, metal and water from rays: what is off screen or hidden shows too.\n"
                       "Needs DLAA or an upscaler, renodx-tw-dlaa64.exe and in-game Screen Space Reflections on.",
#endif
            .labels = {"Off", "On"},
            .is_enabled = dlaa_on,
        },
        new renodx::utils::settings::Setting{
            .key = "RayTracedReflectionMaterial",
            .binding = &sliders->reflection_material,
            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
            .default_value = 0.f,
            .label = "Shine on Rough Surfaces",
            .section = section,
            .tooltip = "NVIDIA: dull things shine as real materials do, darker than in the game.\n"
                       "Game's Look: the game's own brightness.",
            .labels = {"NVIDIA", "Game's Look"},
            .is_enabled = [sliders, aa] {
#if defined(RENODX_TW_TRACED_GI_FORM)
              if (ssr_nvidia::Reflects()) return true;  // the screen's reflections take it too
#endif
              return feature_settings::Upscaling(*aa) && sliders->reflections != 0.f;
            },
            .is_visible = internal::WholeReflections,
        },
        new renodx::utils::settings::Setting{
            .key = "RayTracedReflectionLimit",
            .binding = &sliders->reflection_limit,
            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
            .default_value = 0.f,
            .label = "Reflections on Rough Surfaces",
            .section = section,
            .tooltip = "Which surfaces get a reflection ray of their own. Every Surface is NVIDIA's.\n"
                       "The others show the sky there, dimmed by what stands around them: fewer rays, less exact.",
            .labels = {"Every Surface", "Medium Rough", "Smooth Only"},
            .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->reflections != 0.f; },
            .is_visible = [] { return !internal::host.ground_colour.empty(); },
        },
        new renodx::utils::settings::Setting{
            .key = "RayTracedReflectionLimitTest",
            .binding = &sliders->reflection_limit_test,
            .default_value = 0.f,
            .label = "Reflection Ray Limit (Test)",
            .section = section,
            .tooltip = "From this roughness on a surface gets no reflection ray of its own: the sky, dimmed by what stands around it.\n"
                       "0: every surface gets one.",
            .min = 0.f,
            .max = 1.f,
            .format = "%.2f",
            .is_enabled = [sliders, aa] {
              return feature_settings::Upscaling(*aa) && sliders->reflections != 0.f && !SettingsOf(*sliders, *aa, 1.f).reflections_unified;
            },
            .is_visible = [] { return !internal::host.ground_colour.empty(); },
        },
        new renodx::utils::settings::Setting{
            .key = "RayTracedReflectionFaint",
            .binding = &sliders->reflection_faint,
            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
            .default_value = 0.f,
            .label = "Skip Faint Reflections (Test)",
            .section = section,
            .tooltip = "No reflection ray where a surface reflects next to nothing: faster, that little shine is lost.",
            .labels = {"Off", "RTX Remix's Rule", "NRD Sample's Rule"},
            // The unified paths bring the shine without the marks (dlaa_helper/rt_path.hlsli ReflectPixel).
            .is_enabled = [sliders, aa] {
              return feature_settings::Upscaling(*aa) && sliders->reflections != 0.f && sliders->reflection_material == 0.f
                     && !SettingsOf(*sliders, *aa, 1.f).reflections_unified;
            },
            .is_visible = internal::WholeReflections,
        },
        new renodx::utils::settings::Setting{
            .key = "RayTracedReflectionSamples",
            .binding = &sliders->reflection_samples,
            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
            .default_value = 1.f,
            .label = "Ray-Traced Reflection Samples",
            .section = section,
#if defined(RENODX_TW_TRACED_GI_FORM)
            .tooltip = "More rays per pixel smooth rough metal and armour.\n"
                       "Mirrors and calm water take one ray. Heavier.",
#else
            .tooltip = "More rays per pixel smooth rough metal and armour, and water while Softer Water Reflections is on.\n"
                       "Mirrors take one ray. Heavier.",
#endif
            .min = 1.f,
            .max = 8.f,
            .format = "%d",
            .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->reflections != 0.f; },
        },
        new renodx::utils::settings::Setting{
            .key = "RayTracedReflectionReuse",
            .binding = &sliders->reflection_reuse,
            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
            .default_value = 0.f,
            .label = "Reflection Reuse (Experimental)",
            .section = section,
            .tooltip = "Less noise on rough reflections, from the path-traced Light Bounce's samples.\nFrom ReSTIR GI needs Path Tracing.",
            .labels = {"Off", "From ReSTIR GI"},
            .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->reflections != 0.f; },
            .is_visible = [] { return !internal::WholeReflections(); },
        },
        new renodx::utils::settings::Setting{
            .key = "RayTracedWaterReflections",
            .binding = &sliders->water_reflections,
            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
            .default_value = 1.f,
            .label = "Ray-Traced Water Reflections (Experimental)",
            .section = section,
            .tooltip = "Rivers and lakes reflect what the rays find, also off screen. Off: screen-space reflections there.",
            .labels = {"Off", "On"},
            .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->reflections != 0.f; },
            .is_visible = [] { return internal::water_pass; },
        },
        new renodx::utils::settings::Setting{
            .key = "RayTracedWaterSteady",
            .binding = &sliders->water_steady,
            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
            .default_value = 1.f,
            .label = "Steadier Water Reflections",
            .section = section,
            .tooltip = "Fewer flickering dots in calm water's reflections: each pixel stays within what the water around it shows.",
            .labels = {"Off", "On"},
            .is_enabled = [sliders, aa] {
              return feature_settings::Upscaling(*aa) && sliders->reflections != 0.f && sliders->water_reflections != 0.f;
            },
            .is_visible = [] { return internal::water_pass; },
        },
#if !defined(RENODX_TW_TRACED_GI_FORM)
        new renodx::utils::settings::Setting{
            .key = "RayTracedWaterSoft",
            .binding = &sliders->water_soft,
            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
            .default_value = 1.f,
            .label = "Softer Water Reflections",
            .section = section,
            .tooltip = "Calmer water reflections, a little softer. Samples and the other reflection settings then work on water too.\n"
                       "Heavier.",
            .labels = {"Off", "On"},
            .is_enabled = [sliders, aa] {
              return feature_settings::Upscaling(*aa) && sliders->reflections != 0.f && sliders->water_reflections != 0.f;
            },
            .is_visible = [] { return internal::water_pass; },
        },
#endif
        new renodx::utils::settings::Setting{
            .key = "RayTracedFarWater",
            .binding = &sliders->far_water,
            .value_type = renodx::utils::settings::SettingValueType::INTEGER,
            .default_value = 0.f,
            .label = "Far Water (Experimental)",
            .section = section,
            .tooltip = "How rivers reflect when you look low over them.\n"
                       "From Waves: no specks far away, soft up close, the sun's path up to the horizon.\n"
                       "Flatter Waves: a calm mirror far away, sharper up close.\n"
                       "Heavier.",
            .labels = {"Off", "From Waves", "Flatter Waves"},
            .is_enabled = [sliders, aa] {
              return feature_settings::Upscaling(*aa) && sliders->reflections != 0.f && sliders->water_reflections != 0.f;
            },
            .is_visible = [] { return internal::water_lobe_written != nullptr; },
        },
        new renodx::utils::settings::Setting{
            .key = "RayTracedReflectionGraze",
            .binding = &sliders->reflection_graze,
            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
            .default_value = 0.f,
            .label = "Grazing-Angle Reflections (Experimental)",
            .section = section,
            .tooltip = "Surfaces seen almost edge-on, like far water, reflect at a slightly steeper angle.\n"
                       "Try it if far water looks dark or sparkly.",
            .labels = {"Off", "On"},
            .is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa) && sliders->reflections != 0.f; },
            .is_visible = [] { return !internal::WholeReflections(); },
        },
#if !defined(RENODX_TW_TRACED_GI_FORM)
        new renodx::utils::settings::Setting{
            .key = "RayTracedSpecularOcclusion",
            .binding = &sliders->specular_occlusion,
            .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
            .default_value = 0.f,
            .label = "Ray-Traced Specular Occlusion (Experimental)",
            .section = section,
            .tooltip = "The sky's reflection dimmed where something blocks it. Works with another ray-traced effect on.\n"
                       "Needs DLAA or an upscaler, renodx-tw-dlaa64.exe and in-game Screen Space Reflections on.",
            .labels = {"Off", "On"},
            // Greyed exactly where SettingsOf drops it. A host that passes no strength counts the Light Bounce row as on
            // (its Global Illumination strength unknown here).
            .is_enabled = [sliders, aa, light_bounce_strength] {
              return RaysBesideSpecularOcclusion(
                  SettingsOf(*sliders, *aa, (light_bounce_strength != nullptr) ? *light_bounce_strength : 1.f));
            },
            // The whole reflections' rays bring what the occlusion stands for.
            .is_visible = [sliders] { return !internal::WholeReflections() || sliders->reflections == 0.f; },
        },
#endif
    });
  }
  settings->insert(settings->end(), {
      new renodx::utils::settings::Setting{
          .key = "RayTracedDebugView",
          .binding = &sliders->debug_view,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Ray Tracing Debug View",
          .section = section,
          .tooltip = "A ray-traced effect's raw result as the picture (All: every one tiled), to check they work.\n"
                     "Screen-Space AO: the game's or GT-VBAO's. Magenta: it made nothing (off or not traced).\n"
                     "Light Cache (with SHaRC Radiance Cache), NVIDIA's own checks. Cells: each in its colour.\n"
                     "Places: green is in use, 10-20 % is good. Searches: blue is best, yellow and red are slow or not kept.\n"
                     "Light Bounce Rays: green is one ray, red two or more. Light: what the cells hold.",
          .labels = {"Off", "Sun Shadows", "Ambient Occlusion", "Light Bounce", "Reflections", "Specular Occlusion",
                     "Point Light Shadows", "Fog Shadows", "Screen-Space AO", "All", "Light Cache Cells",
                     "Light Cache Places", "Light Cache Searches", "Light Bounce Rays", "Light Cache Light"},
          .is_enabled = dlaa_on,
          .is_visible = [] { return internal::debug_view_drawn.load(); },
      },
      new renodx::utils::settings::Setting{
          .key = "RayTracedSceneTest",
          .binding = &sliders->scene_test,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Ray Tracing Scene (Test)",
          .section = section,
          .tooltip = "While the Debug View is on: one part of the scene alone, to find what breaks an effect.",
          .labels = {"Everything", "Terrain Only", "Objects and Trees Only", "No Leaves", "Nothing Kept Off-Screen"},
          .is_enabled = dlaa_on,
          .is_visible = [sliders] { return internal::debug_view_drawn.load() && sliders->debug_view != 0.f; },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "Record Ray Tracing Profile (30 s)",
          .section = section,
          .tooltip = "30 s of every frame's ray tracing costs into tw_rt_profile.csv and tw_rt_profile_helper.csv\n"
                     "(next to the game's exe). Turn the effects on, press, then move the camera over the map.",
          .is_enabled = dlaa_on,
          .on_change = [] { StartProfile(); },
          .is_visible = [reflection_pass] { return reflection_pass || internal::debug_view_drawn.load(); },
      },
      // G-1 (d_r1994 9): anti_aliasing::ArmGuidesCheck.
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "Check AO Guides (One Frame)",
          .section = section,
          .tooltip = "Checks one frame: do the rays read the same surface directions as Ray Reconstruction?\n"
                     "The result goes to the log.",
          .is_enabled = dlaa_on,
          .on_change = anti_aliasing::ArmGuidesCheck,
          // Only a host that writes the guides at the trace (Host::trace_guides) has them to check.
          .is_visible = [reflection_pass] {
            return internal::host.trace_guides != nullptr && (reflection_pass || internal::debug_view_drawn.load());
          },
      },
  });
}

// After the tone mapper (the addon's tone mapper hook, after the anti-aliasing's): the Debug View over its output.
inline void OnTonemapDrawn(reshade::api::command_list* cmd_list) {
  internal::debug_view_drawn = true;
  auto* native = internal::NativeContext(cmd_list);
  if (native == nullptr) return;
  ComPtr<ID3D11RenderTargetView> target_view;
  native->OMGetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  if (!target_view) return;
  ComPtr<ID3D11Resource> resource;
  target_view->GetResource(resource.GetAddressOf());
  if (ComPtr<ID3D11Texture2D> target; SUCCEEDED(resource.As(&target))) DrawDebugView(native, target.Get());
}

}  // namespace twattila::rt_scene
