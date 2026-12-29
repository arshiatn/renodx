/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_4.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <future>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <gtl/phmap.hpp>
#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/command_action_fast.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/hash.hpp"
#include "../../utils/path.hpp"
#include "../../utils/platform.hpp"
#include "../../utils/settings.hpp"
#include "../../utils/shader.hpp"
#include "../../utils/state.hpp"
#include "./bound_slots.hpp"
#include "./camera_cut.hpp"
#include "./cloth_table.hpp"
#include "./device_end.hpp"
#include "./dlaa_bridge.hpp"
#include "./dxbc.hpp"
#include "./frame_history.hpp"
#include "./frame_trace.hpp"
#include "./grass_picture.hpp"
#include "./ground_pieces.hpp"
#include "./hit_texture_writes.hpp"
#include "./kept_casters.hpp"
#include "./kept_lights.hpp"
#include "./light_stacks.hpp"
#if defined(RENODX_TW_TRACED_GI_FORM)
#include "./material_id.hpp"
#endif
#include "./middle_grey.hpp"
#include "./nvapi.hpp"
#include "./object_places.hpp"
#include "./output_bindings.hpp"
#include "./pass_dump.hpp"
#include "./pixel_coverage.hpp"
#include "./ray_regeneration.hpp"
#include "./rays_preset.hpp"
#include "./reflex.hpp"
#include "./rt_light_table.hpp"
#include "./rt_material_forms.h"
#ifdef TWATTILA_HIT_MATERIALS
#include "./rt_material_table.hpp"
#include "./rt_water.hpp"
#include "./see_through_capture.hpp"
#endif
#include "./soldier_reach.hpp"
#include "./torch_pair.hpp"
#include "./tree_species.hpp"
#include "./unreal_meshes.hpp"
#include "./vertex_fetch.hpp"

// Ray tracing through the DLAA helper, the part any D3D11 game can use (rt_scene.hpp adds the Total War games' passes and
// settings; Ryse, Expeditions and Shogun 2 use this alone): DXR runs in the 64-bit helper (dlaa_bridge.h v4-v8,
// dlaa_helper/rt_d3d12.hpp), which keeps the scene and traces it. The scene is the game's own geometry as its main view
// draws it: each draw of a scene shader not yet in it (and every dynamic draw each frame, up to MAX_DYNAMIC_VERTICES:
// the helper builds them into that frame's scene only; bridge v16: indexed ones as their meshes' vertices once each, the
// helper given each mesh's cluster set once) is drawn once more into a stream-output buffer, through its
// capture version (the game's code giving the world position: the TW games' rt_capture_*.vs) or the game's own shader
// (its SV_Position, made world positions with the frame's camera), keyed by its buffers, ranges, textures and constant
// buffers (but the camera's); the helper keeps a BLAS per key and builds the frame's TLAS from what it drew. The trace
// (Trace, at a pass with the main view's depth and camera bound): the captures into the shared vertex texture
// (rt_vertices), each pixel's world position (rt_positions, with the camera's position), the request; back come the
// sun's and the ambient visibility, and on request the Light Bounce's light (path traced with bridge v8), reflections and
// specular occlusion. The sun's direction: the game's (WriteSun, or rt_sun from a lighting buffer). The game's view
// (camera, render size, guides) comes from the addon's anti-aliasing through a Host. D3D11.
namespace twattila::rt_scene {

using Microsoft::WRL::ComPtr;

// A local light a light draw had: world position, reach (metres); its colour (rgb). `shadows_only`: its colour only ranks
// it and weighs its rays (dlaa_bridge.h RT_LIGHT_SHADOW_ONLY), the paths, the fog and the glow take none of its light (a spot
// light, lit all around there; its cone is its shader's).
// `falloff`: the drawing shader's over the distance (dlaa_bridge::RT_LIGHT_*), which the paths, the fog and the glow follow.
struct LocalLight {
  std::array<float, 4> light = {};
  std::array<float, 4> colour = {};
  bool shadows_only = false;
  uint8_t falloff = dlaa_bridge::RT_LIGHT_SMOOTH;
  bool main_view = true;  // drawn in the main view (other views' torches are not kept: kept_lights.hpp)
};

// The Light Bounce Rays rows' tooltip and the Rays a Pixel Global Illumination rows' (rt_scene.hpp's and Shogun 2's): with its samples
// shared (no Ray Reconstruction) path tracing takes one path a texel whatever they ask; under Ray Reconstruction nothing is shared and
// they count (dlaa_helper rt_d3d12.hpp PathConstants' samples [NV: RTXPT Rtxpt\SampleUI.h:164 ActualSamplesPerPixel]).
constexpr const char* LIGHT_BOUNCE_RAYS_TOOLTIP =
    "More rays: less noise. Heavier.\n"
    "With path tracing they count while Ray Reconstruction is on: else, and with ReSTIR PT, it traces one ray (NVIDIA's way).";
constexpr const char* RAYS_A_PIXEL_GI_TOOLTIP =
    "Global Illumination takes the extra rays (up to 16 a pixel). The heaviest.\n"
    "Path tracing without Ray Reconstruction, and ReSTIR PT, keep one ray (NVIDIA's way).";

// Ray-Traced Smoke Shadow Quality's highest step, Rays: Maximum (Settings::smoke_quality).
constexpr uint32_t SMOKE_QUALITY_MAXIMUM = 5;
constexpr uint32_t DEBUG_VIEW_ALL = 9;  // Settings.debug_view

struct Settings {
  bool sun_shadows = false;
  bool ambient_occlusion = false;
  float ambient_range = 2.f;  // metres
  bool ambient_nrd_range = false;  // NRD's AO reaches as NVIDIA's (dlaa_bridge.h RT_SCENE_AO_NRD_RANGE), not `ambient_range`
  uint32_t ambient_rays = 2;
  bool ambient_quarter = false;  // a quarter of the rays (one pixel of each 2 x 2 traced a frame, in turn)
  // Half Resolution (NVIDIA) (R-1994): RTXPT's RT AO form (dlaa_bridge.h RT_SCENE_AO_HALF), from the G-buffer normal
  // (Host::trace_guides writes the guides before the request) [NV: RTXPT 1.9.0 Shaders/IntroSample/RTAOTrace.hlsl:66].
  bool ambient_half = false;
#if defined(RENODX_TW_TRACED_GI_FORM)
  // Our AO (the rays' or GT-VBAO) on the sky's light alone (rt_scene.hpp OnTorchAmbientDraw, BindAmbientOnEnvironment).
  bool ambient_indirect_alone = false;
#endif
  bool ambient_alone = true;     // The sun draws' combine (rt_ambient_combine): the rays in place of the game's AO, not on top
  float sun_softness = graphics_page::SUN_SOFTNESS_DEFAULT;  // the sun's angular radius in degrees (0: hard shadows)
  float light_size = 0.f;     // the local lights' radius (metres) for soft shadows under Ray Reconstruction (bridge v18)
  // Rays a pixel toward the sun and each light (bridge v18): below 100% render scale with Ray Tracing at Output
  // Resolution the output pixels a render pixel stands for (the ambient's and the reflections' rays likewise).
  uint32_t shadow_rays = 1;
  float light_glow = 1.f;  // torch and fire light in fog (RT_FOG_LIGHTS) and on the particles near them (b9's y)
  // Smoke Light: the step of the store of torch light in space the smoke reads (dlaa_bridge.h RT_VOLUME_LOW to _ULTRA, Auto's already
  // the helper's answer); 0: none, the brightest torches of the frame (rt_smoke_light.hlsli).
  uint32_t smoke_light = 0;
  // For the smoke that reflections and the paths meet, from addon.cpp: Stronger Torch Light on Smoke, VFX Brightness of smoke and flames.
  bool strong_smoke_torches = false;
  float smoke_brightness = 1.f;
  // The Light Bounce's light found with rays (light_bounce.hpp's trace replaced; it needs the Light Bounce on).
  bool light_bounce = false;
  uint32_t light_bounce_rays = 4;
  float light_bounce_range = 10.f;  // metres
  float bounce_camera_range = 0.f;  // metres (dlaa_bridge.h rt_bounce_camera_range); 0: none
  float light_bounce_resolution = 1.f;  // its texels at 1 / 2^this of the render size
  // Path tracing (bridge v8, dlaa_helper/rt_path.hlsli): the ray-traced Light Bounce's rays become paths going on past
  // what the screen sees (`path_bounces` surfaces past the first), shaded from a world radiance cache and the game's
  // lighting learned from the screen; the reflections' paths too.
  bool path_tracing = false;
  uint32_t path_bounces = 2;
  // Attila 64's Rays step: one path a texel lit where it lands, nothing shared (rt_scene.hpp PathsTraced).
  bool path_one_ray = false;
  // Path-Traced Ambient (with path_tracing): the paths bring the sky's light, the sun light draws lose the game's
  // ambient cube (rt_scene.hpp OnPathAmbientDraw), the ray-traced AO is off.
  bool path_ambient = false;
  bool path_kept_cube = false;  // dlaa_bridge.h RT_PATH_KEPT_CUBE
  bool sky_picture = false;     // Sky Light at NVIDIA's: its sky is the game's own sky cube (dlaa_bridge.h RT_RESTIR_SKY_FORM_SHIFT 2)
  // Its sky from the game's environment maps as the game's light probes see them, where its Global Illumination is on
  // (Warhammer III's rt_sun; the sun draws' SunDraw::environment_slot).
  bool path_probe_sky = false;
  // Ray-traced reflections and specular occlusion (bridge v8; the game's reflection pass reads them: Reflections()).
  bool reflections = false;
  bool specular_occlusion = false;
  // The water's reflections from its own depth and normal (the reflection pass's; else it keeps the screen-space march).
  bool water_reflections = false;
  uint32_t reflection_samples = 1;
  // Reflection Reuse (bridge v19, with path tracing): the reflections' rougher lobes resample ReSTIR GI's reservoirs.
  bool reflection_reuse = false;
  // Steadier Water Reflections (RT_REFLECTIONS_STEADY): a mirror's within the range its neighbours show.
  bool water_steady = false;
  // Softer Water Reflections: the water's guide roughness at least WATER_SOFT_ROUGHNESS (the anti-aliasing's
  // guides, Configure), its reflections' history from its own positions (RT_REFLECTIONS_WATER_POSITIONS).
  bool water_soft = false;
  // Far Water From Waves (Experimental): a river's rays and guides by the mean and the spread of its waves in the pixel (water_builds.hpp).
  bool far_water = false;
  bool flat_water = false;  // with it: Flatter Waves (water_effects.hpp PatchFlatWaves)
  // RT_REFLECTIONS_SQUARED_LOBE.
  bool reflection_squared_lobe = false;
  // The screen-space reflections of this frame read the G-buffer's roughness as it is (ssr_nvidia.hpp): with
  // reflection_squared_lobe the guides hold that roughness without the rays' reflections too, as they do for torch_real.
  bool screen_chain = false;
  // RT_REFLECTIONS_FOG (the host writes the fog: rt_leg_fog.hlsli; or OnFogDraw: rt_battle_fog.hlsli, on the Light Bounce's paths too)
  bool reflection_fog = false;
  bool reflection_graze = false;  // Grazing-Angle Reflections (Experimental): dlaa_bridge.h RT_REFLECTION_GRAZE
  bool reflection_material = true;  // Shine on Rough Surfaces: NVIDIA's (dlaa_bridge.h RT_REFLECTION_MATERIAL), else the game's look
  uint32_t reflection_limit = 0;    // dlaa_bridge.h RT_REFLECTION_LIMIT_SHIFT's number, 0 where the paths bring the shine
  uint32_t reflection_faint = 0;    // Skip Faint Reflections (Test), with NVIDIA's shine: anti_aliasing.hpp SHINE_MARKS_NVIDIA, _FAINT, _SHARE
  // The local lights' shadows (bridge v9): of the lights the game's light draws had (AddLocalLight) the last frame's
  // nearest and brightest go with the trace; their lit bits and positions for the light draws: BindLocalLights. At most
  // `light_count` of them (v31: up to RT_ALL_LIGHTS, each 8 x 8 tile its own RT_MAX_LIGHTS), those within `light_range`
  // metres of the camera (0: any distance). Without `torches_on_surfaces` none of them, for fog, smoke and the paths alone.
  bool local_lights = false;
  bool torches_on_surfaces = true;
  uint32_t light_count = dlaa_bridge::RT_MAX_LIGHTS;
  float light_range = 0.f;
  bool all_lights = false;  // light_count is 128 and the helper gets the whole list too (RT_LIGHT_LIST's builds)
  // The light draws' torches are read: with `local_lights`, and for the paths alone where the rays trace no torch shadows (the light
  // draws then keep the look they have, and the helper gets the whole list): their row, or ReSTIR PT (bounce_pt_full).
  bool lights_collected = false;
  // Coloured Shadows (bridge v19): a share of the sun's light passes cloth and sails, in their colour (the sun light draws'
  // t50: Occlusion).
  bool coloured_shadows = false;
  // And the game's sun draws light both sides of the cloth on screen (screen_space_shadows::SheetsSplit; dlaa_bridge.h RT_SCENE_SUN_SHEETS).
  bool sun_through_sheets = false;
  // Placed grass (Attila) sways within its share (its swaying copies traced; off: all of it placed still).
  bool grass_sway = true;
  // Grass in Ray Tracing: Every Ray (Attila 64), as asked; GrassInEveryRay says what the helper gets.
  bool grass_every_ray = false;
  // Swaying Shadows Range (Experimental): swaying placed instances keep their swaying copies within these metres of the
  // camera (0: everywhere), placed still past them; Off-Screen Sway (Experimental) off: also only near the view.
  float sway_range = 0.f;
  bool sway_off_screen = true;
  // Swaying Trees at Any Distance (Experimental): both rows above count for the grass alone.
  bool trees_sway = false;
  // Fast Leaf Shadows (Experimental, with Leaf Micromaps): micromapped leaves without alpha tests (2-state); Grass Shadow
  // Range (Experimental): pixels farther than these metres trace without grass (0: every pixel with it); Grass Ray Tracing
  // Range (Experimental): grass farther than these metres is out of the scene (0: all of it in).
  bool fast_leaves = false;
  float grass_shadow_range = 0.f;
  float grass_range = 0.f;
  float grass_fade = 0.f;  // Grass Fades Out: the last share of that range over which it thins out (dlaa_bridge.h rt_grass_fade)
  // Units Ray Tracing Range (Experimental; older helpers ignore it): units farther than these metres are out of the scene
  // (0: all in).
  float units_range = 0.f;
  // Batched Unit Capture (on by default; SceneShader::batch_compute, Host::flushes_unit_captures): units' compact draws streamed
  // as their mesh once and a point an instance, their positions made by one compute pass (FlushBatch) instead of a stream
  // output of every corner at each draw. The same positions.
  bool batched_units = false;
  // Smoke BLAS Fast Build (Experimental, with Smoke Shadows; helper113, bridge RT_SCENE_SMOKE_FAST_BUILD): the smoke's BLAS
  // built faster each frame, its particles met in another order, which the light does not follow (R-854).
  bool smoke_fast_build = false;
  // TLAS Build: Fast Build (bridge RT_SCENE_TLAS_FAST_BUILD): the scene's TLAS built PREFER_FAST_BUILD, not PREFER_FAST_TRACE.
  bool tlas_fast_build = false;
  // River Mirror in Rays (Experimental; bridge RT_SCENE_RIVER_REAL_WATER): battle rivers and lakes at a ray's hit mirror as
  // real water, not as the game's material.
  bool river_real_water = false;
  // Path Tracing SER (Experimental): the paths' rays with DXR 1.2's shader execution reordering.
  bool path_ser = false;
  // SHaRC Radiance Cache (with Path Tracing): NVIDIA's SHaRC for what the screen does not know.
  bool sharc = false;
  // Radiance Cache Form (with SHaRC; bridge RT_RESTIR_SHARC_FORM_SHIFT): 0 RTX Remix's, RT_SHARC_FORM_GUIDE, RT_SHARC_FORM_RTXPT.
  uint32_t sharc_form = 0;
  // Radiance Cache Depth 3 (Experimental, with SHaRC; bridge RT_RESTIR_SHARC_DEPTH_3): SHaRC's update at propagation depth 3
  // with cache resampling from depth 2, RTXPT 1.9.0's pair [NV: RTXPT Rtxpt\Shaders\Bindings\SharcBindings.hlsli:23-26];
  // off: SHaRC's default depth 2 [NV: SHARC include\SharcCommon.h:94-99].
  bool sharc_depth_3 = false;
  // Radiance Cache Detail (Experimental): SHaRC's scene scale, its voxels' 1 / size (bridge rt_sharc_scene_scale).
  float sharc_scene_scale = dlaa_bridge::RT_SHARC_SCENE_SCALE;
  // Leaves Share Cells (Experimental, with SHaRC; bridge RT_RESTIR_SHARC_LEAVES_ONE_CELL).
  bool sharc_leaves = false;
  // Radiance Cache Updates (with SHaRC; bridge RT_RESTIR_SHARC_RECORDS_*): the surfaces its update adds a frame, 32,768 or 65,536; 0: a path a
  // 4 x 4 block.
  uint32_t sharc_records = 0;
  // Balanced ReSTIR Light (with Path Tracing): ReSTIR GI by RTXDI's own passes (dlaa_helper/rt_gi_bridge.hlsli) with its bias correction
  // 1 Basic, RTXDI GI's default [NV: RTXDI-Library ReSTIRGI.cpp:38], or 2 Ray Traced (RT_PATH_REUSE_BALANCED_RAYTRACED). Basic is what an
  // add-on without the row traces with.
  uint32_t reuse_balanced = 1;
  // Importance-Sampled Torch Shadows (Experimental): two shadow rays a pixel toward the local lights, picked by their light.
  bool light_importance = false;
  // Steady Torch Shadows (Experimental): every light a pixel reaches traced every frame, with sharp edges.
  bool light_steady = false;
  // Torch Light in Path-Traced GI (bridge RT_PATH_TORCH_LIGHT, with lights_collected): the torches' and fires' light on
  // the screen's surfaces a path meets too, not only on those nobody saw. 64-bit Attila: on by default.
  bool path_torch_light = false;
  // Short Ray Light Fix (bridge RT_PATH_SHORT_RANGE, with Path Tracing): a path's first surface nearer than 0.3 m lit by the
  // paths, not the screen. Experimental, off.
  bool path_short_range = false;
  // Path-Traced Torch Light (bridge RT_DI_LIGHTS, with Ray Reconstruction or ReSTIR PT's NRD, and the lights traced; Host::torch_di_ask's
  // hosts): the torches' and fires' direct light from RTXDI's sampled rays where many overlap. Experimental, off.
  bool torch_di = false;
  bool keep_last_scene = true;  // Keep Last Frame's Scene (bridge RT_SCENE_KEEP_LAST)
  uint32_t torch_quality = 0;  // Torch Light Quality, the bridge's number (RT_DI_TORCH_QUALITY_SHIFT)
  uint32_t torch_lists = 0;    // Torch Lists (RT_DI_TORCH_LISTS_SHIFT); not sent with ReSTIR PT, whose torches RTXDI picks
  // Torch Light "Real" (dlaa_bridge.h RT_LIGHT_REAL; torch_falloff.hlsli): every torch a sphere light as RTX Remix makes one, its
  // light without an end, so with all_lights. `torch_brightness`: on each torch's colour, 1 as Remix ships
  // [NV: dxvk-remix rtx_light_utils.cpp:181 lightConversionIntensityFactor]. In effect: TorchReal.
  bool torch_real = false;
  float torch_brightness = 1.f;
  // Path-Traced (ReSTIR PT) (R-2411; bridge RT_DI_UNIFIED, RT_RESTIR_UNIFIED, with Path Tracing and Ray Reconstruction or NRD): the
  // unified mode, NVIDIA's ReSTIR PT for the light, the torches and the sky. `unified_quality`, `unified_range`: the bridge's
  // values (RT_RESTIR_UNIFIED_QUALITY_SHIFT, _RANGE_SHIFT).
  bool unified = false;
  uint32_t unified_quality = 0;
  uint32_t unified_range = 0;
  bool no_caustics = false;  // RT_RESTIR_NO_CAUSTICS, for ReSTIR PT's paths
  bool water_bent = false;   // RT_RESTIR_WATER_BENT and RT_REFLECTION_WATER_BENT
  bool pt_fallback = false;  // RT_RESTIR_PT_FALLBACK, for ReSTIR PT
  // With `unified`, Ray Reconstruction or NRD, and the whole reflections: shine, mirrors and water in ReSTIR PT's paths too (dlaa_bridge.h
  // RT_SHINE_IN_PATHS) [NV: RTXDI FullSample LightingPasses/PT/GenerateInitialSamples.hlsl:26-83: one path for matte and shine].
  bool reflections_unified = false;
  // The Light Bounce alone by ReSTIR PT, everything else the hybrid's (bridge RT_RESTIR_PT_BOUNCE), with the two values above.
  // `bounce_pt_full`: the helper has not refused it (internal::bounce_pt_full): only then its rows, its resolution and its torches.
  bool bounce_pt = false;
  bool bounce_pt_full = false;
  // Fog shadows (bridge v11): the games' fog loses the sun's light where the camera's ray runs through shadow
  // (BindFogShadows for their fog pass).
  bool fog_shadows = false;
  bool fog_light = false;  // Fog Light at Fog: NVIDIA's fog march in the older pass's place (dlaa_bridge.h RT_DI_LIGHT_VOLUME)
  // Fog shadows as the only ray-traced effect pay for nothing else (Warhammer III; false: as before): no Ray Reconstruction (no
  // ray-traced light on surfaces to denoise: DLSS's own model, rt_scene.hpp Configure) and the terrain's count a frame late
  // (Settings::terrain_count_later's way: the fog's shadow of a hill a frame or two short after a camera cut, never a wait).
  bool cheap_fog_alone = false;
  // Leaf micromaps: the helper bakes new leaves' opacity micromaps (NVIDIA's OMM SDK): fewer alpha tests per ray.
  bool micromaps = false;
  // GPU Micromap Baking: on the GPU (the SDK's GPU baker), not the helper's CPU threads.
  bool gpu_micromaps = false;
  // Smoke shadows: the lit particles drawn since the last trace (InstallSmokeShadows' shaders: smoke and dust) dim the
  // ray-traced sun, a frame late (CaptureParticles, rt_smoke).
  bool smoke_shadows = false;
  bool smoke_cards = false;  // the smoke's cards for the rays that do not go to the sun (SmokeMapStrength)
  // Ray-Traced Smoke Shadow Quality: 0, Shadow Map: no smoke in the rays, its shadow read from the smoke's map (rt_scene.hpp
  // SmokeMapStrength); from 1, Rays: Medium, the smoke's room (MAX_SMOKE_QUADS); 4 and 5, Extreme and Maximum: twice and four
  // times Ultra's particles too, and at Maximum the fog's smoke by rays. A ray counts every particle it meets (R-854).
  uint32_t smoke_quality = 1;
  bool nrd = false;            // Ray Tracing Denoiser: NRD without Ray Reconstruction (dlaa_bridge.h RT_NRD)
  bool nrd_exact = false;      // NRD Exact Light, where NRD alone cleans the light (dlaa_bridge.h RT_SCENE_NRD_EXACT)
  bool ray_regeneration = false;  // AMD FSR Ray Regeneration on an AMD card, whatever the helper answers (dlaa_bridge.h RT_SCENE_RAY_REGENERATION)
  // Faster AO (Experimental, R-1820): off (the default), NRD's AO reads each AO ray's hit distance (bridge
  // RT_SCENE_AO_HIT_DISTANCE) [NV: NRD.hlsli:55-58, README.md:333-373]; on, the share of rays that escape
  // [OURS: faster (up to 4 ms in forests), slightly darker; ATN 12-11 16:49].
  bool faster_ao = false;
  bool ray_reconstruction = false;  // Ray Reconstruction is the chosen upscaler (NrdAsked before a set's first answer)
  bool guides_rewritten = false;  // its colour guides hold more than the surfaces' colours after it ran (anti_aliasing.hpp LastGuidesAsked)
  bool preset_paths = false;        // dlaa_bridge.h RT_RESTIR_PRESET_PATHS: where Ray Reconstruction gets the picture before the tone mapper
  bool start_past = false;     // dlaa_bridge.h RT_START_PAST
  uint32_t smooth_edges = 0;     // Smooth Shadow Edges: dlaa_bridge.h RT_SMOOTH_EDGES_VALUE
  // The lit particles streamed out with no ray tracing (smoke_map.hpp: any GPU, no helper).
  bool stream_particles = false;
  // The game's sun shadow map gets no casters (InstallShadowsOnly; with the ray-traced sun shadows): the rays alone cast.
  bool shadows_only = false;
  // The Debug View (DrawDebugView): 0 off, 1 sun shadows, 2 ambient occlusion, 3 Light Bounce, 4 reflections, 5 specular
  // occlusion, 6 point light shadows, 7 fog shadows, 8 the game's AO pass (screen space; a host's hook keeps it), 9 all
  // eight tiled (DEBUG_VIEW_ALL), then the light cache's pictures (dlaa_helper/rt_sharc_bits.h SHARC_VIEW_CELLS and on).
  uint32_t debug_view = 0;
  // Its scene test (with the Debug View on): 0 everything, 1 the terrain alone, 2 objects and trees alone, 3 no leaves,
  // 4 none kept off-screen.
  uint32_t scene_test = 0;
  // Log Details: the numbers in the log every 10 s, the clocks and GPU timing queries behind them.
  bool debug_log = false;
  // Sprite Soldier Shadows: the flat far soldiers in the scene (SceneShader::sun_facing).
  bool sprite_shadows = false;
  // Its Every Ray: every other ray meets them too, turned to it (RT_SCENE_SPRITES_EVERY_RAY; SceneShader::standing_cards).
  bool sprite_every_ray = false;
  bool far_tree_shadows = false;
  // Far Trees in Ray Tracing at Every Ray: the far cards' trees read from the player's packs and handed to the helper (tree_species.hpp), which
  // places them where every ray meets them. Beside far_tree_shadows: a tree without baked cards stays the sun's.
  bool far_tree_species = false;
  bool terrain_outside_view = false;
  // The tessellated draws' triangle count read when the GPU has it, a frame or more late, in place of waiting for it at the trace.
  bool terrain_count_later = false;
  // The indirect draws' numbers (CaptureIndirect: the game's GPU-culled grass) from an earlier frame's copy, read without a
  // wait, in place of this frame's read with one (Warhammer III: 1.2 ms a frame where its GPU grass is drawn).
  bool indirect_counts_later = false;
  // Casters out of the view from the shadow maps' draws (SceneShader::cascade_keep).
  bool casters_out_of_view = false;
  bool one_at_a_place = false;  // dlaa_bridge.h RT_ONE_AT_A_PLACE
  // Keep Buildings and Trees Out of View (Host::keep_placed; R-2508): what was seen stays in the rays until the scene ends, with
  // no cascade_keep of its own; the helper judges it by its box and its own motion (dlaa_bridge.h RT_SCENE_OWN_MOTION).
  bool keep_seen_casters = false;

  bool operator==(const Settings&) const = default;
};

// Softer Water Reflections' least roughness on water (Attila's guides give it 0.03, Warhammer III's 0.01): past the helper's
// mirrors (ReflectPixel: under 0.05, one ray, no history, no filter), so Samples, the history and the 3 x 3 filter take it.
constexpr float WATER_SOFT_ROUGHNESS = 0.06f;
// The helper keeps a lobe guide's values below the lobes' least linear roughness, sqrt(0.0064), as written
// (rr_specular.hlsli ReflectRoughnessOf): water's raw roughness must stay below it, or the helper decodes it as a lobe's.
static_assert(WATER_SOFT_ROUGHNESS < 0.08f);
// With Settings::reflection_squared_lobe: as wide as WATER_SOFT_ROUGHNESS traces with the default lobe (alpha 0.0072), told as it is
// traced. 0.06 squared (0.0036) is too narrow for the 3 x 3 filter.
constexpr float WATER_SOFT_ROUGHNESS_SQUARED = 22.f / 255.f;

// Radiance Cache Detail's choice (0, 1, 2) as SHaRC's scene scale: 35 (RTXPT's), 40, 50 (RTX Remix's and the guide's). The order is
// every game's saved choices'.
inline float SharcSceneScale(float detail) {
  return std::array{35.f, 40.f, dlaa_bridge::RT_SHARC_SCENE_SCALE}[std::clamp(static_cast<size_t>(detail), size_t{0}, size_t{2})];
}

// A ray-traced effect on besides Specular Occlusion (Path-Traced Ambient and the paths come with the Light Bounce, smoke
// shadows with the sun's). Specular Occlusion counts as on only with one (rt_scene.hpp SettingsOf): alone it would run
// the whole scene capture, the helper's scene build and Ray Reconstruction for one small pass.
inline bool RaysBesideSpecularOcclusion(const Settings& settings) {
  return settings.sun_shadows || settings.ambient_occlusion || settings.light_bounce || settings.reflections || settings.local_lights
         || settings.fog_shadows;
}

// Whether the ray-traced Light Bounce takes a texel a render pixel whatever its own resolution says: while Ray
// Reconstruction is requested, as it wants an independent sample in each pixel [NV: DLSS-RR Integration Guide 3.5,
// "Sampling and Noise"]. `ray_reconstruction_requested`: the request, not the evaluated state [OURS: a refusal, the
// first frame or a device reset would re-make its targets]; a refusal, which lasts, is out of it in Attila 64 (rt_scene.hpp
// Configure). ATN's look compare (a look key, no page row; read once):
// ReShade.ini [Total War] LightBounceResolutionUnderRR=1 keeps Half / Quarter.
inline bool RayTracedLightBouncePerPixel(bool ray_reconstruction_requested) {
  static const bool keep_resolution_under_rr = [] {
    int value = 0;
    reshade::get_config_value(nullptr, "Total War", "LightBounceResolutionUnderRR", value);
    return value == 1;
  }();
  return ray_reconstruction_requested && !keep_resolution_under_rr;
}

// A game vertex shader whose main-view draws are in the scene, and its capture version; the terrain's draws are in it
// only in the frames that draw them, dynamic ones (units) are captured every frame, foliage (leaves: their capture
// version also gives the UV) is alpha-tested against its diffuse map's alpha (the pixel shader's t0, or `mask_slot`;
// dlaa_bridge.h RT_*).
// Without a capture version (`capture_shader` empty) the game's own vertex shader is streamed out (its SV_Position, made
// world positions with the frame's camera before the trace; Warhammer III); its foliage also streams out the output
// holding the UV (`uv_semantic`, `uv_semantic_index`: its xy).
// A vertex shader serving materials whose opacity lies in different slots lists them (`pixel_masks`): only its draws with a
// listed pixel shader are in the scene.
// A vertex shader that only gives control points (`tessellated`, 4 a patch): its draw's bound domain shader is streamed out,
// through `tessellated_keep` if given: a geometry shader taking that output, the draw's pixel shader's texture at `pixel_masks`'
// slot at its t0 and the domain shader's b1 at its b1, for the triangles that pixel shader would keep.
struct PixelMask {
  uint32_t pixel_shader = 0;
  UINT slot = 0;
  UINT uv_semantic_index = 0;  // cut_out_masks: the row's uv_semantic_index it needs
  const float* row = nullptr;  // cut_out_masks: only with this row on (null: always)
  // This material's own cut-off (RTXPT: a material's alphaCutoff, OmmBuildQueue.cpp:79-84). Null: SceneShader::mask_limit.
  const MaskLimit* limit = nullptr;
};

// Sprite soldiers: every Total War game's imposter shaders drop below 96 / 255.
inline const MaskLimit SPRITE_SOLDIER_LIMIT = LimitAt(96.f / 255.f);

// A lit particle pixel shader (InstallSmokeShadows). With a quad shader its draw's views and samplers reach the quad shader
// `view_shift` and `sampler_shift` slots higher than the pixel shader binds them: one quad shader for pixel shaders binding
// the same resources at other slots (0: the same slots).
struct SmokePixelShader {
  uint32_t hash = 0;
  UINT view_shift = 0;
  UINT sampler_shift = 0;
  // Where it binds the particles' pictures (g_tex_diffuse) and its emitters' constants (SmokeVertexShader::cards).
  UINT diffuse = 4;
  UINT constants = 6;
};

// A particle vertex shader (InstallSmokeShadows) and how its draws stream their particles out: one a vertex, as it writes
// them (no quad shader: its own code; Attila); or one an instance of a quad (indexed, six indices an instance: the geometry
// shader `quad_shader` makes one record of an instance's first triangle; Pharaoh, Rome II). `indirect`: its indexed indirect
// draws too, one a list of the game's GPU-sorted particles (Warhammer II), its count on the GPU: INDIRECT_PARTICLES
// records emptied for it first, those past its count staying empty (no opacity: no shadow).
struct SmokeVertexShader {
  uint32_t hash = 0;
  std::span<const uint8_t> quad_shader;
  bool indirect = false;
  // Its cb3 is cb_vfx_emitter_constants_common (rt_smoke's and smoke_map_list's diffuse slice 1 / 7 test reads it,
  // smoke_slices.hlsli): Attila's and Thrones' A7F257B5 / A3966664. false: its cb3 is another buffer or none, the slot
  // holding another draw's (fxc /dumpbin: Pharaoh 109B79CE and Troy F5CE48CC cb0 / cb1, Rome II's three cb0, Shogun 2
  // BEA3F2D4 scripted_effect_info_constants_VS, Warhammer I / II cb0-cb2), so the behaviours stay zero and the test sees
  // neither slice (rt_particle_quads_instancing.hlsli leaves the rain and snow sheets out itself, by their pictures).
  bool behaviours_at_cb3 = false;
  // What the game's geometry shader makes a particle's card and picture of is streamed too (ParticleCards): particle_vfx_main's
  // outputs alone, without a quad shader.
  bool cards = false;
};

struct SceneShader {
  uint32_t hash = 0;
  // An instanced Unreal draw (Host::unreal) placed as a draw with a rows version is: its mesh once, in its own space, and a row an
  // instance, read from the buffers this names [NV: dxvk-remix rtx_draw_call_tracker.cpp:84-138: one BLAS a mesh, a row an object].
  const unreal_meshes::Layout* layout = nullptr;
  std::span<const uint8_t> capture_shader;
  // Placed draws (rigid objects and trees: each instance's world rows in their per-instance stream): the game's record
  // version, one point per instance with its rows at TEXCOORD0-2 (object_motion's): the mesh captured once (its first
  // instance; RT_INSTANCED), each draw's instances placed in the helper every frame (bridge v14 placements).
  std::span<const uint8_t> rows_shader;
  // The rows version for a draw whose pixel shader is in Host::faded_pixel_shaders, with Host::faded_row on: it leaves out the instances
  // that shader fades out (rt_place: a translation past MAX_TRANSLATION) and gives the fade in the record's w. A new mesh's first rows go
  // through `rows_shader` (its BLAS's build rows are its first instance's, faded or not).
  std::span<const uint8_t> faded_rows_shader;
  // A far tree's rows version (`far_tree`; Attila's), for a tree whose cards the helper has baked (tree_species.h): the draw is placed by it, as
  // the mesh CardMeshKey names. Any other far tree's cards are captured, for the sun's rays alone.
  std::span<const uint8_t> card_rows_shader;
  // Its vertices blend two sets of instance rows (Warhammer III's trees), and its rows version gives in the record how far the second set
  // lies from the first (x: turned and scaled, the difference's size over the first's scale; y: moved, metres). Log Details reads them:
  // a placed mesh is one instance's shape, right at another's place only where both sets differ alike.
  bool second_rows = false;
  // A placed plant whose vertices blend two sets of instance rows, one along the ground (`rows_shader`'s) and one upright (Attila's trees):
  // its still copy stands by the one set that fits it best, as NVIDIA's forest demo stands its trees upright and tilts only the
  // ground cover (forest_generator.cpp:1017-1048). [OURS] one set for a whole mesh: the game's blend a vertex has no single matrix, and a
  // mesh's instances share one BLAS (D3D12_RAYTRACING_INSTANCE_DESC::Transform). So a trunk's downhill foot can stand a few centimetres over
  // steep ground. Its swaying copies near the camera keep the blend.
  // [OURS] the pick (Runtime::Plant::upright): the demo knows a tree from ground cover by its asset list, a draw of the game's does not say
  // which it is. So the set that holds more than half of what a lean moves: each corner by its triangle's area and its squared distance from
  // the root (by corners alone a tall trunk's many small ones at the foot outweighed its top, metres off).
  // The upright rows; the still copy's captures along the ground [0] and upright [1], each by that one set and without wind (the rest pose:
  // rows x rest pose is the plant at every place); and what the mesh is, a point an index (rt_plant_facts_*, Runtime::Plant).
  std::span<const uint8_t> upright_rows_shader;
  std::array<std::span<const uint8_t>, 2> rest_shaders;
  std::span<const uint8_t> plant_facts_shader;
  // Captured every frame as drawn (as `dynamic`) while this row is on, placed otherwise.
  const float* dynamic_row = nullptr;
  // A mesh the game alpha-tests (its diffuse map noted: internal::CutOutTexture: palm and pine cards, fences) is
  // captured by this version, with the UV, cut out as leaves are but still. A unit (dynamic): its draws whose G-buffer pixel
  // shader clips (cut_out_pixel_shaders: beards, fur, leaves on a tree unit; solid cards in the scene shaded them black).
  std::span<const uint8_t> cut_out_shader;
  // Without a capture version (the game's own vertex shader streamed out): its draws whose pixel shader is in cut_out_masks are
  // cut out by that mask and `uv_semantic`, the others stay solid (a pixel shader's clip nobody read).
  bool clip_cut_outs = false;
  const float* cut_out_row = nullptr;  // clip_cut_outs only with this row on (null: always)
  // Placed, and the game draws it moving (last rows in its vertex shader: a soldier's weapons and armour): its rows every frame, none kept.
  bool moving = false;
  bool terrain = false;
  // Its vertices follow the camera (Attila's ground, lifted by the distance to it), so a capture holds for its frame alone: taken
  // every frame whatever the draw's vertex buffers are. Not `dynamic`, which gives a draw the units' share too.
  bool follows_camera = false;
  bool dynamic = false;
  bool severed = false;  // its capture versions give the game's cut in the corner's fourth number (RT_SEVERED)
  bool foliage = false;
  // A placed plant the wind bends that nothing cuts out (Attila's trunks and branches; with `plant_facts_shader`): swaying copies near the
  // camera as leaves have, solid and without a slice of the atlas; none for a mesh whose facts say that no wind moves it. A mesh bent a
  // vertex is NVIDIA's cluster templates filled each frame (its forest demo's terrain_tessellation_table_dx12.cpp:526-549), as leaves are.
  bool sways = false;
  bool grass = false;  // within the grass's share (half the helper's alpha-tested corners)
  bool rope = false;   // a ribbon the game turns to its camera, a pair of corners at each place of the rope (RT_ROPE)
  bool thin = false;   // cloth and sails (RT_THIN)
  const float* thin_row = nullptr;  // thin only with this row on (Warhammer III's banners among other unit parts)
  // Its draws from a first vertex buffer the processor writes are cloth: Attila's flags are rigid meshes it moves, by the shader the
  // buildings have. Their alpha test stays: NVIDIA asks it first, then the light's share [NV: RTXDI fdbd9b3 RAB_VisibilityTest.hlsli:82-142].
  bool thin_when_written = false;
  // Its still draws are cloth where their picture is (cloth_table.hpp): Attila's awnings, tents and banners have the buildings' shaders. Such a
  // mesh is captured by `cut_out_shader`, whose corners have the picture's coordinates.
  bool cloth_by_picture = false;
  // Its draws with one of these pixel shaders are thin: the ships' sails and pennants among the soldiers' draws (Attila, Thrones).
  std::span<const uint32_t> thin_pixel_shaders;
  bool sun_facing = false;  // sprite soldiers, far trees: never compact (a quad each), their capture version reads rt_sun at sun_slot
  // The capture version's rt_sun slot: past the game vertex shader's own textures, which its capture version reads as bound (Troy's
  // campaign billboards: their shroud at t0).
  UINT sun_slot = 0;
  bool far_tree = false;  // a far tree's billboard (with sun_facing)
  bool standing_cards = false;  // sprite soldiers whose capture keeps RT_STANDING_CARDS' corners (with sun_facing)
  bool still = false;       // placed foliage without wind (the campaign's trees): no swaying copies
  // Its alpha test's cut-off where it isn't 0.5 (Troy's campaign trees: 0.01). 0: 0.5.
  float alpha_cutoff = 0.f;
  bool tessellated = false;
  // Its draws are 3-control-point patches its hull and domain shaders tessellate and displace (Attila's tessellated rigid objects):
  // captured as the triangles they are, without those two shaders (no displacement).
  bool patch_triangles = false;
  // Its draws are points the game's geometry shader turns into cards (the sprite soldiers of Warhammer, Troy, Warhammer II and
  // Pharaoh): streamed out through this geometry shader in place of the game's (the game's vertex shader kept), which gives
  // each point's card as one strip of 4 world positions with their UV (RtWorldUv), so 6 corners a point, a count known as a
  // vertex shader capture's is. A world-space game's only (no clip captures). Empty: none.
  std::span<const uint8_t> capture_geometry_shader;
  bool indirect = false;  // its indirect draws too (the game's GPU-culled grass): CaptureIndirect
  const char* uv_semantic = nullptr;
  UINT uv_semantic_index = 0;
  // The mask's UV as the pixel shader makes it of `uv_semantic`'s (SceneCoverage with Host::mask_uv_scales; null: as it comes), that
  // UV's first component there, and the mask's channel.
  const MaskTransform* mask_transform = nullptr;
  UINT uv_component = 0;
  UINT mask_channel = 3;
  // Its material's own cut-off (SceneCoverage; a table or a constant known on the CPU: LimitAt). Null: alpha_cutoff, or 0.5. It must live
  // as long as the draw.
  const MaskLimit* mask_limit = nullptr;
  UINT mask_slot = 0;
  // The sampler slot its pixel shader reads the mask with (SceneCoverage). None: found in the pixel shader's code (MaskAddressModes).
  std::optional<UINT> mask_sampler;
  std::span<const PixelMask> pixel_masks;
  std::span<const uint8_t> tessellated_keep;
  // A hull shader taking the draw's control points that keeps only the patches out of the view (Settings::terrain_outside_view).
  std::span<const uint8_t> tessellated_outside;
  // A vertex shader of the game's shadow pass: units the main pass culled still cast from behind the camera. Its draws into the
  // cascades (Settings::casters_out_of_view) are streamed out through this geometry shader, with the main view's matrix at its
  // cb0[10-13]; it collapses what the main pass has. Their count stays, so never compact. With a rows_shader: a placed draw
  // instead, by its rows (cb0[10-13] is the main view, all 0 for a new mesh's first rows); the capture and rows shaders read no
  // state but the draw's vertex buffers (the game's shadow pass binds other resources than its main pass). With Host::cascade_world
  // the draw keeps its constants, this reads the world positions the vertex shader writes and streams them out (with a foliage draw's
  // UV in w); a terrain's (`terrain`) under Settings::terrain_outside_view instead.
  std::span<const uint8_t> cascade_keep;
  // The same with the draw's UV passed on (uv_semantic), for a cascade draw cut out by its pixel shader's mask (cut_out_masks).
  std::span<const uint8_t> cascade_keep_uv;
  // Host::cascade_world for this shader alone (its draws' constants stay, cascade_keep takes the main view at its b0), with its
  // capture version (if any) in place of the game's vertex shader; in a clip-space game what it streams out (world positions)
  // goes to the captured buffer's world part, as placed meshes do (Shogun 2's cloth and sprite soldiers out of view).
  bool cascade_world = false;
  // With cascade_keep: the ground, which every square of the game's 2 x 2 sun map draws again. Each square lies within the next, so the
  // farthest square's draws alone are captured. [OURS OP-122: RTX Remix only names shadow passes as a possible source (AntiCullingSystem.md,
  // Future plans), so it has no rule for their squares; each square's draws bring their own instances, so no key finds the repeats.]
  bool cascade_farthest = false;
  // A mesh's identity in place of `hash`: shaders that draw one mesh (the main pass's and the shadow pass's) share its BLAS and its
  // instances (0: its hash).
  uint32_t key_family = 0;
  // Pixel shaders (sorted) with which the game draws it blended, behind the light and without a colour target: Attila's leaves and grass near the
  // camera with Alpha Blend on. Such a draw comes after the frame's trace, so the next one takes it (Capture). Empty: none.
  std::span<const uint32_t> blended_pixel_shaders;
  // In the scene only while this row is on (null: always): a family drawn in no trace (level B) behind an Experimental row.
  const float* held_row = nullptr;
  // A dynamic draw that is no character (a host that captures its houses and props anew each frame too: Divinity: Original Sin EE):
  // not left out by Units Ray Tracing Range, not within the soldiers' share. False: as before.
  bool rigid = false;
  // A dynamic draw captured even when one with its key was this frame: its own transform lies outside the key (Rome
  // Remastered: one object buffer at VS b7 written again for each draw). False: one capture a key a frame.
  bool every_draw = false;
  // A dynamic mesh the game draws in several passes of a frame at the same places (Attila's custom ground tiles: their depth, then their
  // material): in the scene once, as its first pass drew it. Each pass draws the instances of one mesh in the same order.
  bool drawn_in_passes = false;
  // Batched Unit Capture (Settings::batched_units): a compact draw's mesh streamed once (`batch_mesh_shader`: `batch_mesh_texels`
  // TEXCOORDs a vertex) and its instances as points (`batch_rows_shader`: TEXCOORD0-3, as rows_shader's), its corners made from
  // both by `batch_compute` (rt_batch_unit.hlsli: the capture version's own code) at FlushBatch, its VS t0 (the bones) as the draw
  // had it. Empty: captured at its draw.
  std::span<const uint8_t> batch_mesh_shader;
  UINT batch_mesh_texels = 2;
  std::span<const uint8_t> batch_rows_shader;
  std::span<const uint8_t> batch_compute;
};

// The main view's camera as ray tracing needs it (rows acting on column vectors): its view-projection, either without the
// upscaler's jitter, which `jitter_clip` then names (the TW games' shared anti-aliasing), or with it and `jitter_clip` 0
// (every other host; R.U.S.E.: minus D3D9's half pixel, which its matrix holds too), in the positions' unit throughout (clip w
// the view depth, row 3 of length 1: NRD refuses any other, nrd_settings.hpp RigidView); the helper takes the jitter out of NRD's
// matrices either way ("non jittered!", NRDSettings.h:96); its inverse with the jitter, as the depth was drawn, and its
// position. rt_positions unprojects the depth at D3D11's texel centres, so a host gives the inverse of the matrix the depth
// was drawn with: the draws' jitter in it, and a game with other pixel centres moved onto D3D11's (D3D9's lie half a pixel
// left of and above them: R.U.S.E.'s rays started under the ground without it).
struct Camera {
  std::array<float, 16> view_projection = {};
  std::array<float, 16> inverse_view_projection = {};
  std::array<float, 3> position = {};
  // The jitter the depth was drawn with that `view_projection` does not hold, clip x / y per w (0: none, or it holds it;
  // the two together are the jitter).
  std::array<float, 2> jitter_clip = {};
  // Host::clip_relative's: rows 0-2 a clip position's world offset from the camera (made in doubles, no division), row 3
  // the camera's position (w 1).
  std::array<float, 16> relative_inverse = {};
  // The pixels' places as offsets from `position`, which rt_positions adds last [NV: RTXDI FullSample GBufferHelpers.hlsli:101-113]:
  // rows for (clip x, y per w at D3D11's texel centres, 1 - depth, 1) to (the offset, 1) / clip w, made in doubles by the host. None:
  // through `inverse_view_projection`, whose float32 rows cancel far from the world's origin (R.U.S.E., 25 km from it: 0.1 to 4 m).
  std::optional<std::array<float, 16>> pixel_offsets;
};

// Host::clip_relative's rows from `camera`'s own, with its jitter [NV: Streamline sl_matrix_helpers.h:154-170: clip to the camera-centred
// world; frame_history::UploadedRowsFromEye]. A clip position's w' is 1 by itself; divided by, its rounding moves a corner by up to 12 cm at
// 335 m (near plane 0.25 m), this way by 0.06 mm.
inline std::array<float, 16> RelativeInverse(const Camera& camera) {
  std::array<float, 16> relative = {};
  if (const auto inverse = frame_history::Inverse(frame_history::UploadedRowsFromEye(camera))) {
    relative = frame_history::Stored(*inverse);
  }
  std::ranges::copy(camera.position, relative.begin() + 12);
  relative[15] = 1.f;
  return relative;
}

// The game's main view as ray tracing needs it, from the addon's anti-aliasing (the TW games' anti_aliasing.hpp,
// Warhammer III's taa_dlss.hpp, the other games' DLSS addons): the camera when `buffer` holds the main view's (the scene
// shaders' at `camera_slot`), the render size, whether the G-buffer guides were written this frame, and optionally
// whether a static draw's mesh was seen moving lately (it stays out of the scene) and whether a draw is the main view's.
// Games whose scene shaders are too many to list (Ryse) give `scene_draw` instead: every draw is asked whether it is a
// scene draw (an opaque one into the G-buffer), which fills in its shader (its vertex shader's hash: the game's own,
// streamed out; whether skinned: `skinned_vertex_shader`), and `capture_camera` reads the draw's camera from the
// context (`camera` is then not needed). A shader it gives a capture version (SceneShader::capture_shader: in clip space
// with the draw's own constants, as the game's SV_Position and UV) is streamed out through that version (Shogun 2's
// sun-facing cards); none: the game's own, as before.
// Host::unreal: Unreal's instanced draws in their places (unreal_meshes.hpp). Every group of a mesh is one draw that starts at its own
// row of the instance buffers; captured as drawn, a second group with the same count was taken for the first and left out.
struct Unreal {
  uint32_t time_row;  // the View's row with the time (z, w): 132 in 4.21, 136 in 4.23
  std::span<const uint8_t> rest_shader;  // rt_unreal_rest: the mesh in its own space, in metres
  std::span<const uint8_t> rows_shader;  // rt_unreal_rows: its instances
};

struct Host {
  bool (*camera)(ID3D11Buffer* buffer, Camera* camera) = nullptr;
  std::array<UINT, 2> (*render_size)() = nullptr;
  bool (*guides_written)() = nullptr;
  UINT camera_slot = 0;
  bool (*capture_camera)(ID3D11DeviceContext* native, Camera* camera) = nullptr;
  bool (*scene_draw)(ID3D11DeviceContext* native, SceneShader* shader) = nullptr;
  // The alpha test's cut-off of the masked draws SceneCoverage finds whose own it can't tell (no SceneShader::mask_limit: their
  // SceneShader::alpha_cutoff; Tales of Arise: 0.333), and where a mask_limit's constants give none. 0: 0.5.
  float leaf_cutoff = 0.f;
  // SceneCoverage also takes masks read at the UV scaled, turned or moved (MaskTransform; Tales' masked prepass): its constants
  // copied at each draw, the UVs made in rt_vertices (the add-on's rt_vertices built with RT_VERTICES_UV_SCALES). False: such
  // draws stay out of the scene.
  bool mask_uv_scales = false;
  // Whether a vertex shader's code has bone inputs (null: BLENDINDICES in its input signature).
  bool (*skinned_code)(std::span<const uint8_t> code) = nullptr;
  // scene_draw marks only its characters' draws dynamic (skinned; Expeditions: Rome), or the others rigid too: the helper's RT_UNIT draws, which
  // Units Ray Tracing Range leaves out by distance. False: no such row (Rome Remastered marks every draw dynamic).
  bool characters_dynamic = false;
  // With the row Grass in Ray Tracing: the distance from the camera, in the map's units, past which the game draws its grass flat on the
  // ground. The helper leaves out by the view depth, which is never more: nothing that still stands goes.
  float (*grass_end)() = nullptr;
  // Whether a rigid draw's mesh moves, by its bound index buffer and offset and its arguments.
  bool (*moving)(ID3D11Buffer* index_buffer, UINT index_offset, const renodx::utils::command_action::DrawArguments& arguments) = nullptr;
  bool (*moving_indexed)(ID3D11Buffer* index_buffer, UINT index_offset, const renodx::utils::command_action::DrawIndexedArguments& arguments) = nullptr;
  // The records the draw just made took among its frame's soldiers or rigid things (object_motion.hpp TakeBodyRecord: told once), for the
  // helper's list of which body is which (dlaa_bridge.h rt_bodies_texture).
  dlaa_bridge::BodyRecord (*body_record)(ID3D11Buffer* index_buffer, UINT index_offset, const renodx::utils::command_action::DrawArguments& arguments) = nullptr;
  dlaa_bridge::BodyRecord (*body_record_indexed)(ID3D11Buffer* index_buffer, UINT index_offset, const renodx::utils::command_action::DrawIndexedArguments& arguments) = nullptr;
  // How the game's vertex shaders take their object's matrix (object_places.hpp): each still draw's mesh is then captured once and what
  // the game draws is one list of things, a mesh and a matrix each, sent whole with every request [NV: dxvk-remix rtx_scene_manager.cpp:
  // 2750-2771]; a shadow map's draws are things too (SceneShader::cascade_keep, not `dynamic` where it is still). One out of view stays
  // until it is looked at, so the game has to draw all that is in view: its hidden-object culling off while the rays run [NV: RTX Remix,
  // documentation/AntiCullingSystem.md]. Null: a mesh is told by its buffers and stays where it was captured.
  const object_places::Engine* object_engine = nullptr;
  // With it: rt_object_boxes, and clip_relative: one copy's corners are every copy's, a far one's error would stand near the camera.
  std::span<const uint8_t> boxes_shader;
  // Whether that is told now (null: always): the TW games' comes from the anti-aliasing's object motion.
  bool (*moving_known)() = nullptr;
  // Whether a draw is the main view's (null: every draw into its depth is).
  bool (*main_view)(ID3D11DeviceContext* native) = nullptr;
  // The G-buffer guides again from the reflection pass's G-buffer (null: none; the water's reflections need it).
  void (*rewrite_guides)(ID3D11DeviceContext* native) = nullptr;
  // Whether the guides' roughness holds the traced lobe's linear roughness (the hosts whose guides are Attila's
  // aa_rr_guides: the reflections request's RT_REFLECTION_LOBE_GUIDE, R-2033). False: the G-buffer's roughness.
  // [OURS: per host, as the guide's writer is (dlaa_bridge.h RT_REFLECTION_LOBE_GUIDE gives the reason).]
  bool lobe_roughness_guide = false;
  // Whether the reflections' occlusion is NVIDIA's rays round the normal, 50 m far (RT_REFLECTION_OCCLUSION_NORMAL; Attila). False:
  // along the reflection, 10 m, as this game has had it until its own port.
  bool occlusion_round_normal = false;
  // The whole reflections (dlaa_bridge.h RT_REFLECTION_WHOLE), for a game whose reflection pass reads one sky cube and whose blurs
  // after it know the rays' marks: rt_environment_copy's code, the cube into the helper's faces (empty: the split), and whether
  // those blurs' shaders are made on the game's device.
  std::span<const uint8_t> environment_copy;
  bool (*whole_blurs)(ID3D11DeviceContext* native) = nullptr;
  // Settings::ambient_half's G-buffer normal: the guides written at the trace point, from the G-buffer the trace's `depth`
  // belongs to, before the request (null: none; the helper then takes its depth normal, OURS-5: Rome Remastered, whose forward
  // passes make no normal, unless guides_before_trace).
  void (*trace_guides)(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth) = nullptr;
  // The game writes this frame's guides itself before it asks for the trace: guides_written then answers for the trace.
  // R.U.S.E.: last frame's, moved to this frame's places.
  bool guides_before_trace = false;
  // rt_light_copy's code: Reflections' `light_buffer` as R16G16B16A16F into the helper's R11G11B10F light (Warhammer III,
  // Pharaoh). Empty: only an R11G11B10F light buffer is read (copied as it is).
  std::span<const uint8_t> light_copy;
  // rt_fog_numbers' code and the add-on's Fog Strength: the game's battle fog for the helper (rt_battle_fog.hlsli; Attila).
  // Empty: OnFogDraw writes nothing.
  std::span<const uint8_t> fog_numbers;
  const float* fog_strength = nullptr;
  // rt_ground's code: the colour of the ground under the horizon, for the reflections without a ray of their own (Settings::reflection_limit).
  // Empty: the sky there alone, and no such limit.
  std::span<const uint8_t> ground_colour;
  // The game's fog shader reads the fog march (rt_fog.hlsli TWATTILA_FOG_MARCH): the Fog Light row, and b10 at the fog's draws.
  bool fog_march = false;
  // A row (0: off) for placed draws in a clip-space game; off, they are captured every frame. Null: always placed.
  const float* placed_row = nullptr;
  // With placed_row on (or none), and Settings::casters_out_of_view or keep_seen_casters: what was placed stays until the scene
  // ends, within kept_casters.hpp's limits, not RECENT_FRAMES.
  bool keep_placed = false;
  // A host of Unreal's: its instanced meshes placed (SceneShader::layout), judged by keep_seen_casters' rules, and what isn't drawn
  // dropped at a camera cut [NV: dxvk-remix rtx_draw_call_tracker.cpp:549]. Null: no such draws.
  const Unreal* unreal = nullptr;
  // A light draw's colour to light in the rays (the paths): times the game's light shader's own scale of its diffuse.
  float local_light_scale = 1.f;
  // A metre in the campaign map's world units, for the rays' ranges, the camera-distance cut-offs and the lights' radius
  // (frame_history::campaign_frames; 1: as in a battle).
  float campaign_metre = 1.f;
  // The same for the people and animals the campaign map draws, for the search of their last places (object_motion.hpp) and Units Ray
  // Tracing Range (FigureScale): they stand far larger there than its houses and trees, at life size where nothing else is said.
  float campaign_figure_metre = 1.f;
  // The game's input layout back where a feature's draw left its own bound (object_motion.hpp RestoreInputLayout): before a capture,
  // whose vertex shaders read the game's. Null: none does.
  void (*game_input_layout)(ID3D11DeviceContext* native) = nullptr;
  // The game lifts the ground it draws away from the camera and its captures leave that out (Attila's rt_capture_terrain_*):
  // rt_positions tells the helper, whose reference and lab builds look for the captured ground (dlaa_helper/rt_start_place.hlsli).
  bool ground_lifted = false;
  // The campaign map's land lies at or above its sea (y = 0): rt_positions starts the rays of a lower pixel on the water above
  // it. False: dry land lies lower (Pharaoh's western desert, to -2.7; Warhammer III's sunken city, to -6.9).
  bool campaign_sea_level = true;
  // Pixel shaders (sorted) that discard by their instance's fade, and the row (0: off) that leaves such instances out of the
  // rays (SceneShader::faded_rows_shader). Null: no such rule.
  const float* faded_row = nullptr;
  std::span<const uint32_t> faded_pixel_shaders;
  // Pixel shaders (sorted) of the terrain's draws that are the sea's bed (dlaa_bridge.h RT_SEA_FLOOR).
  std::span<const uint32_t> sea_floor_pixel_shaders;
  // The ground's material at the hits (rt_terrain_bake.hpp). At a frame's begin the side of its levels (0: none are asked for); right before
  // the trace request what the frame drew into them, given to rt_material::surfaces. Null: the hits on the ground have no material.
  void (*use_ground)(uint32_t size) = nullptr;
  void (*take_ground)(ID3D11DeviceContext* native) = nullptr;
  // SceneShader::cascade_keep's draws. False: the main view's matrix put in at the shadow vertex shader's cb0[10-13] (Warhammer III), its
  // clip space streamed out. True (Pharaoh: its shadow vertex shaders keep their own view-projection at cb0[9-12] and write each corner's
  // world position to an output): the game's constants stay, the geometry shader takes the main view's matrix at its b0[10-13] and
  // streams out world positions (a foliage draw's UV in w), so the scene stays a world-space one.
  bool cascade_world = false;
  // Without cascade_world: the shadow vertex shader's constant buffer and row that take the main view's matrix (Warhammer III: b0,
  // c10-13; Ryse: PER_FRAME b2's g_VS_ViewProjMatr, c0-3). The buffer's other rows are 0 there.
  UINT cascade_view_slot = 0;
  UINT cascade_view_row = 10;
  // Whether a cascade draw's depth target is the game's per-frame sun shadow map (null: a square array of 4, Warhammer III's cascades;
  // the same shaders may draw a UI's small view). Also the map Ray-Traced Shadows Only skips the casters of (null: the sun draws'
  // last square depth texture).
  bool (*cascade_target)(const D3D11_TEXTURE2D_DESC& desc) = nullptr;
  // A game whose shadow pass comes before its main pass (Shogun 2): its cascade draws test against the last frame's main
  // view (they wait for this frame's otherwise, which never comes first: none captured).
  bool cascade_last_view = false;
  // The main view's depth (and the tone mapper's output the Debug View draws on) at render_size, its own texture below 100%
  // (Rome Remastered, DLSS in its upscaler's place); false: at the bridge's (the display's) size, the render in its corner.
  bool depth_at_render_size = false;
  // The sun draws read their AO texture (SunDraw::ao_slot) as the whole view, whatever its size (view_share.hpp WHOLE_TEXTURES'
  // s_ssao: Attila, Rome II, Thrones of Britannia, whose AO blur draws its whole target): ours there has the render's size.
  // False: as their G-buffer, the render in the corner of a display-size texture.
  bool sun_ao_whole_view = false;
  // The game's rt_vertices built with RT_VERTICES_RELATIVE: clip-space captures go back to the world with the camera's
  // relative_inverse, no division by w (Rome Remastered: near 1 m, far 25 km; the inverse's w row cancels to metres of noise
  // at a kilometre in floats). False: the inverse view-projection.
  bool clip_relative = false;
  // rt_light_table.cs_5_0.hlsl, for a host whose light shaders ask the whole list of torches (RT_LIGHT_LIST). Empty: none does.
  std::span<const uint8_t> light_table_code;
  // rt_positions built with RT_PLACES_FROM_EYE: the pixels' places from this frame's eye (the block's rt_eye), through rows taken
  // from `view_projection` and `jitter_clip` (frame_history::UploadedRowsFromEye). For a host whose rows are, to the bit, those
  // the depth was drawn with, and whose depth is 0 near. Empty: from the map's origin, through inverse_view_projection.
  std::span<const uint8_t> positions_code;
  // rt_smoke_cards.cs_5_0.hlsl, in rt_smoke's place where the stream holds the particles' cards (ParticleCards). Empty: discs.
  std::span<const uint8_t> smoke_cards_code;
  // With them: the surface each opaque draw wrote (object_motion.hpp Target's `drawn_depth`, its word and view depth, and `drawn_face`, its triangle's
  // normal), no target any more. Null, or without a view depth: the places come from the depth alone, and no normal goes to the helper.
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> (*drawn_surface)(ID3D11DeviceContext* native) = nullptr;
  // Whether the host calls FlushUnitCaptures before the game writes the bones its unit draws read again (Attila's PackAnimations
  // hook): Batched Unit Capture makes their corners later than the draw. Null: never batched.
  bool (*flushes_unit_captures)() = nullptr;
  // Whether the host can flush them (Batched Unit Capture's row shown), where that differs from flushes_unit_captures:
  // the 64-bit port's flush is offered by its engine plugin and runs only once asked for while the batch is wanted
  // (rt_scene UnitBatchWanted). Null: flushes_unit_captures serves both (32-bit Attila).
  bool (*unit_flush_offered)() = nullptr;
  // A loading screen lets the scene go at once (its cluster sets and masks with the game's index buffers and textures
  // they hold, the cut-out textures), not RELEASE_FRAMES later inside the next load (the 32-bit games' address space). Each
  // host after its own run (Attila; R.U.S.E. keeps its scene alive between its replays). A bench's RENODX_TW_SCENE_RELEASE=0
  // takes it out.
  bool scene_release = false;
  // The corners and rows are streamed into shared buffers that the helper reads where they lie (rt_pieces.hpp), world positions alone. False: into one
  // buffer, then through rt_vertices into the shared texture.
  bool corner_pieces = false;
  // With it: rt_smoke, and rt_smoke_cards where the host has it, into a shared buffer (RT_SMOKE_PIECE).
  std::span<const uint8_t> smoke_piece_shader;
  std::span<const uint8_t> smoke_cards_piece_shader;
  // Path-Traced Torch Light's ask for this frame (the host's light-draw state, torch_di.hpp AskRefusal: a passing light
  // draw seen, no lowdef draw lately); called under the runtime's lock, so it calls no public function of this file. Null:
  // no such row (the host does not pack the light surface).
  bool (*torch_di_ask)(uint64_t frame, bool torch_real) = nullptr;
  // With `torch_di_ask`: whether the sun may join the torches' memory this frame (torch_di.hpp SunAllowed), and the pass that takes its
  // share of each pixel out of it for the game's sun draws (rt_sun_share.cs); the host's TorchDiLightDraw comes before its first sun draw.
  bool (*torch_sun_ask)(uint64_t frame) = nullptr;
  std::span<const uint8_t> sun_share_code;
  // The torches' request of this frame before its Light Bounce's (torch_pair.hpp), at the sun draw `draw`, whose targets are off already;
  // called under the runtime's lock. false: it did not go out. Null: the torch draws send it alone.
  bool (*torch_di_before_bounce)(ID3D11DeviceContext* native, uint64_t frame, ID3D11Resource* trace_depth, const torch_pair::SunDraw& draw) = nullptr;
  // Before each trace request while a recording is made (dlaa_bridge::RecorderAsked): the light surface from the G-buffer
  // `depth` (the trace's) belongs to, at any row and by day. Null: none.
  void (*record_surface)(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth) = nullptr;
};

namespace internal {

// The sun as one more light of the torches' memory in frames of unified path tracing (dlaa_bridge.h RT_DI_SUN; R-2545) [NV: RTXDI
// FullSample SceneRenderer.cpp:1120-1140, LightingPasses.cpp:680-690]. False until ALL of these are in:
// 1. last frame's scene for the temporal ray (R-2520; K1, K2, K3 and K5 are in): its rows on the card;
// 2. the proof through the real helper (brief A3, C4), with the RT / PT preset's own rows too (the smoke's shadow map, Coloured Shadows):
//    the sun draws' mean light within 0.5 % of the exact rays', the memory given back within 16 MB, the card's idle time from the trace's
//    end to the light request's start read; and where the helper refuses the sun, today's sun whole, its colour too (Occlusion).
// In already: the first surface's sky in the same memory, by the surface's ray and by its map (without it the sun alone costs the memory
// and four passes by day for one light and gives no better picture than the exact ray); the question for all the sun's room before
// anything is made (the helper's trace); the shared textures at the render size (R-2535); with Sky Light at NVIDIA's the game's sky cube
// in the light request too, so that the first surface and the paths have one sky in the frame the game draws its own anew (TakeSkyPicture).
// RENODX_TW_TEST_SUN_IN_MEMORY=1 (a test switch): on without them.
constexpr bool SUN_IN_MEMORY = false;
inline bool SunInMemory() {
  static const bool asked = [] {
    std::array<char, 2> value = {};
    return GetEnvironmentVariableA("RENODX_TW_TEST_SUN_IN_MEMORY", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == '1';
  }();
  return SUN_IN_MEMORY || asked;
}

constexpr UINT MAX_VERTICES = dlaa_bridge::RT_TRANSFER_WIDTH * dlaa_bridge::RT_TRANSFER_HEIGHT;
// What is captured every frame, at most (it was full in a large battle with grass: what did not fit changed every frame,
// grass and units' shadows pulsed, ATN 2026-10-28): units, grass and the rest at most MaxUnitVertices (grass at most
// its share of them), so the terrain keeps the rest. Doubled with the transfer texture (half the soldiers' draws
// were left out: holes in their shadows, ATN 2026-10-28); grass 4M (3.5M drawn in ATN's battle: what fit changed as the
// view did, flickering grass shadows).
// 17M of the 20M texels since swaying trees (MAX_TREE_VERTICES: their leaves where drawn every frame), 29M of 32M since
// city walls were left out in a 4x battle (ATN 2026-10-29). Units (skinned soldiers and horses) take at most three
// quarters of the frame's texels, triangles and clusters: what comes after them (walls and buildings in dynamic buffers,
// the terrain, banners) keeps a quarter. Grass takes half the helper's alpha-tested corners (16M on GPUs over 20 GB, 4x
// the 4M that left ~70M grass vertices a frame out), swaying leaves the rest.
constexpr UINT MAX_DYNAMIC_VERTICES = 29u << 20;
constexpr uint32_t MAX_UNIT_TRIANGLES = dlaa_bridge::RT_DYNAMIC_TRIANGLES / 4 * 3;
constexpr uint32_t MAX_UNIT_CLUSTERS = dlaa_bridge::RT_DYNAMIC_CLUSTERS / 4 * 3;
// A capture holds things of one size (RtCapture::instances) while the frame has fewer captures than this, and while those that sizes alone opened
// leave the last frame's others their room (Runtime::other_captures); what comes then joins one of any sizes, in clusters that may hold two things,
// so that the ground, grass and a new mesh still find a place. 192 is the most that a recorded frame of Attila has beside its ropes and soldiers; a
// game that captures every mesh each frame has more (a recorded city of Divinity: Original Sin 2: 362). Above the 768 that draws with a surface of
// their own may take (rt_material_table.hpp MovingFits), with room for the ropes behind them (58 runs in the largest recorded sea battle).
// [OURS OP-213: how many captures a frame may have]
constexpr size_t THING_CAPTURES = dlaa_bridge::RT_CAPTURES - 192;
// A game streaming out clip-space positions with placed meshes (Warhammer III): their world-space triangles and rows take the
// captured buffer's top, a frame's new meshes at most these, and go right after the clip-space vertices at the trace
// (rt_vertices must not unproject them; a mesh not yet in stays out until a later frame).
constexpr UINT WORLD_TEXELS = 8u << 20;
constexpr UINT WORLD_BASE = MAX_VERTICES - WORLD_TEXELS;
constexpr UINT MAX_TREE_VERTICES = 3u << 20;
// Swaying trunks and branches' texels (SceneShader::sways): a room of their own, so that none stills a leaf or takes a soldier's place (the
// game draws trunks first); a draw past it stands still as a whole. [OURS] NVIDIA's forest demo has fixed rooms too and answers a full one with
// coarser levels (IMPLEMENTATION_NOTES.md:651-656, :964-973); here the game picks the level. The size: about 1.9 times the 1.1M texels that sway
// in the fullest recordings (1.7M with the trunks no wind moves).
constexpr UINT MAX_TRUNK_VERTICES = 2u << 20;
// Host::mask_uv_scales: a frame's masks at a moved UV at most (past them, such draws stay out of that frame's scene).
constexpr UINT MAX_UV_SCALES = 16384;
// As the helper's: meshes unseen this long are released there, and forgotten here.
constexpr uint64_t RELEASE_FRAMES = 3600;
// Presents without a scene draw: a loading screen (Host::scene_release: in front, and SCENE_GONE_MS since the last scene draw
// too: 30 presents are 0.1 s at 300 fps, a 2D panel's moment). The scene it left is forgotten (its buffers' addresses come
// back as other meshes).
constexpr uint64_t SCENE_GONE_FRAMES = 30;
constexpr uint64_t SCENE_GONE_MS = 1000;
// A loading screen's line at most this often (a host whose scene stays without a draw: not a line a second).
constexpr uint64_t RELEASE_LINE_MS = 10000;
// Smoke Shadows: the particles streamed out between traces at most (48 bytes each; a draw holds its whole list, nearly all
// without opacity: 742 of a battle's 47884 had some, and at 65536 a list drawn first took the place of the catapults' smoke
// for good, ATN's debug36; Ray-Traced Smoke Shadow Quality Extreme twice these, Maximum four times: ATN's 2026-11-12 siege filled
// them every frame, burning smoke flickered at Ultra), the quads for those with opacity at most (rt_smoke; High twice these,
// Ultra four times, Extreme 8, Maximum 16), their capture's key.
constexpr UINT MAX_PARTICLES = 1u << 19;
// An indirect particle draw's room (SmokeVertexShader::indirect; Warhammer II's sieges drew about 20000).
constexpr UINT INDIRECT_PARTICLES = 1u << 16;
constexpr UINT MAX_SMOKE_QUADS = 1u << 15;
static_assert(rt_pieces::SMOKE_CORNERS == (MAX_SMOKE_QUADS << (SMOKE_QUALITY_MAXIMUM - 1u)) * 6u);
constexpr float SMOKE_LEAST = 0.05f;  // the opacity over area (m^2) a particle needs for a quad, at the least
constexpr uint64_t SMOKE_KEY = 0x534D4F4B45ull;
// Tessellated draws: their triangles a frame at most (the hull shader decides how many, so past the draw), the draws (a
// count each), their capture's key.
constexpr UINT MAX_TESSELLATED_VERTICES = 6u << 20;
// A GPU that stopped must not hold the game's thread at the terrain's count. Long: traces of 100 ms were seen over a siege's
// forest, and a frame past this one goes without the terrain in its rays.
constexpr auto TERRAIN_COUNT_LIMIT = std::chrono::milliseconds(250);
constexpr size_t MAX_TESSELLATED_DRAWS = 16;
// Settings::terrain_count_later: the frames whose counts may be on their way at once, and the empty vertices one copy puts under a
// frame's tessellated triangles.
constexpr size_t TERRAIN_COUNT_FRAMES = 6;
constexpr UINT TERRAIN_EMPTY_VERTICES = 1u << 19;
// RENODX_TW_SO_CRUMBS: the event queries a ring holds (two a tessellated draw, frames on their way at once).
constexpr size_t TERRAIN_CRUMBS = 256;
constexpr uint64_t TESSELLATED_KEY = 0x54455353ull;
// The frame's sheets of water (rt_water.hpp), by their number in it.
constexpr uint64_t WATER_KEY = 0x5741544552000000ull;
// A placed mesh not seen moving is placed every this many frames, in turn (Capture; the helper keeps its instances).
constexpr uint64_t PLACE_TURNS = 4;
static_assert(kept_casters::UNSEEN_FRAMES == PLACE_TURNS * 2);
// The local lights a frame keeps for the next trace to pick from: all a full POINT_LIGHT_BYTES ring holds (rt_scene.hpp). They
// come sorted by x: a smaller limit drops every light east of a line over the map, those beside the camera too.
constexpr size_t MAX_LOCAL_LIGHTS = 32768;
// Where a placed grass vertex has its place, UV and sway weight (POSITION0, TEXCOORD0 and COLOR0's alpha, all in slot 0).
struct GrassLayout {
  UINT place = 0;
  UINT uv = 0;
  UINT weight = 0;
  bool half_place = false;
  bool half_uv = false;
  std::optional<UINT> second_normal;  // NORMAL1, where it is 4 bytes
};
// A placed grass draw's vertices as the game binds them (PrepareClusterSet); without a layout: not one we can read.
struct GrassVertices {
  ID3D11Buffer* buffer = nullptr;
  UINT stride = 0;
  UINT offset = 0;
  INT base_vertex = 0;
  std::optional<GrassLayout> layout;
  uint64_t mesh_key = 0;  // grass_picture::Mesh::Key
};
// Whether a grass mesh's triangles are in its set once (dlaa_bridge::KeepTrianglesOnce), or why they are as the game has them: no layout
// we can read, a vertex buffer that can change unseen (or a range past its end), bytes that are not the drawn vertices.
enum GrassOnce : uint8_t { ONCE_NOT_YET, ONCE_DONE, ONCE_NO_LAYOUT, ONCE_BUFFER_REFUSED, ONCE_OTHER_BYTES, ONCE_STATES };
// A mesh's cluster set as its worker hands it back.
struct SetMaking {
  dlaa_bridge::ClusterSetData set;
  GrassOnce once = ONCE_NOT_YET;  // ONCE_DONE or ONCE_OTHER_BYTES where it had the vertices' bytes
  uint32_t same_winding = 0;      // KeepTrianglesOnce's
  uint32_t gone = 0;              // the triangles it took out
  std::vector<uint32_t> kept;     // ONCE_DONE: the index list its set was made from
  std::vector<uint32_t> picture;  // the game's list with each blade once, in the game's order (grass_picture::Once; empty: none)
};
// The add-on draws the game's grass from ClusterMesh::picture (KeepGrassPictures, before the first draw).
static bool grass_pictures = false;
// The plants' facts read back a frame at most (Runtime::Plant).
constexpr uint32_t MAX_PLANT_READS = 16;
// The frames a set waits for its first instance's corners (its triangles' order) before it is made in the index order
// (a grass patch's clusters each over the whole patch: a 4K harness field with ATN's settings traced 30 ms, sorted 7.6).
constexpr uint64_t CORNER_FRAMES = 30;
// The game's thread's milliseconds a picture for a new scene's sets, one mesh at least, until the rays are shown (Runtime::sets_wait) [NV: Donut
// 6feeeb6 ApplicationBase.cpp:56, TextureCache.cpp:688-705: the render thread's while a scene loads].
constexpr int64_t SET_MAIN_MS = 20;
// Record Ray Tracing Profile's length.
constexpr uint64_t PROFILE_MS = 30000;
// The helper lets its ray tracing go after this long without a trace request (dlaa_helper/main.cpp IDLE_RELEASE: menus,
// loading screens, the rays off): its next device then is no restart.
constexpr uint64_t HELPER_IDLE_RELEASE_MS = 10000;
// Batched Unit Capture: the streamed meshes' texels, rows' instances and draws a flush holds at most (FlushBatch first when a
// draw finds them full), the corners one turn of its compute makes before they are copied into `captured` (a draw with more is
// captured at its draw).
constexpr UINT BATCH_MESHES = 1u << 21;
constexpr UINT BATCH_MESH_TEXELS = 4;  // SceneShader::batch_mesh_texels at most
constexpr UINT BATCH_ROWS = 1u << 18;
constexpr UINT BATCH_DRAWS = 4096;
constexpr UINT BATCH_OUTPUT_TEXELS = 1u << 22;
// The placed draws' rows and Batched Unit Capture's: four texels a point (rows 0-2, the record).
constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 4> ROWS_OUTPUT = {{
    {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 4},
    {.SemanticName = "TEXCOORD", .SemanticIndex = 1, .ComponentCount = 4},
    {.SemanticName = "TEXCOORD", .SemanticIndex = 2, .ComponentCount = 4},
    {.SemanticName = "TEXCOORD", .SemanticIndex = 3, .ComponentCount = 4},
}};
constexpr UINT ROWS_STRIDE = 64;

// The rest of what the game draws the streamed particles with (SmokeVertexShader::cards; smoke_card.hlsli reads it): three more
// float4 a particle (its picture's cell and size; its turn, the next cell; the cells' mix, its velocity), and of the frame's first
// lit draw, for all of the frame, as ParticleStream::behaviours: the emitters' constants and the pictures.
struct ParticleCards {
  ComPtr<ID3D11Buffer> particles;
  ComPtr<ID3D11ShaderResourceView> srv;  // null: not streamed
  ComPtr<ID3D11Buffer> translation;  // the geometry shader's vs_translation_params
  ComPtr<ID3D11Buffer> legacy;       // the pixel shader's ps_lighting_legacy_params
  ComPtr<ID3D11Buffer> lighting;     // its ps_lighting_params
  ComPtr<ID3D11ShaderResourceView> pictures;  // the game's own; let go once no pass reads it (Update)
  bool ready = false;  // this frame's behaviours and constants copied, one picture array for all of its draws
  bool buffers_told = false;
  bool pictures_told = false;
};

// The lit particles' stream output, made at the first draw from the particle vertex shader's own code, apart from ray
// tracing's objects (smoke_map.hpp reads it with RT off). Three float4 a particle: centre and age, colour and opacity, size
// and scale and emitter; behaviours: their cb_vfx_emitter_constants_common at the frame's first draw.
struct ParticleStream {
  ComPtr<ID3D11Device> device;
  UINT capacity = 0;  // particles (MAX_PARTICLES, by Ray-Traced Smoke Shadow Quality)
  ComPtr<ID3D11Buffer> particles;
  ComPtr<ID3D11ShaderResourceView> srv;
  std::vector<ComPtr<ID3D11GeometryShader>> outputs;  // as smoke_vertex_shaders (null: none)
  ComPtr<ID3D11Buffer> behaviours;
  ComPtr<ID3D11Buffer> empty;  // INDIRECT_PARTICLES empty records (where a vertex shader is indirect)
  ParticleCards cards;
};

// The trace's passes on the game's context before its request, each stamped after it while the cost is timed (Log Details,
// Record Ray Tracing Profile): the captures' world positions (rt_vertices, rt_skies), Smoke Shadows' quads, the pixels'
// positions (rt_positions), the lights' constants.
constexpr std::array<const char*, 4> TRACE_PARTS = {"vertices", "smoke", "positions", "lights"};

// b9 (rt_local_lights.hlsli): the positions, the count, the colours, the real torches' row; and its words' bits for these.
using LightConstants = std::array<std::array<float, 4>, (dlaa_bridge::RT_ALL_LIGHTS * 2) + 2>;
constexpr uint32_t LIGHT_WORDS_REAL = 8u;
constexpr uint32_t LIGHT_WORDS_SHINE = 16u;

struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  // The immediate context Capture last prepared `device` for (no reference: `device` holds it, so a context at this address
  // is that device's).
  ID3D11DeviceContext* context = nullptr;
  std::vector<ComPtr<ID3D11VertexShader>> capture_shaders;  // as the scene shaders
  std::vector<ComPtr<ID3D11VertexShader>> rows_shaders;     // as the scene shaders (placed ones)
  std::vector<ComPtr<ID3D11VertexShader>> cut_out_shaders;  // as the scene shaders (SceneShader::cut_out_shader)
  std::vector<ComPtr<ID3D11GeometryShader>> cut_out_outputs;
  std::array<ComPtr<ID3D11ShaderResourceView>, cloth_table::MASK_COUNT> cloth_masks;  // ClothMask
  std::vector<ComPtr<ID3D11GeometryShader>> rows_outputs;
  std::vector<ComPtr<ID3D11VertexShader>> faded_rows_shaders;  // as the scene shaders (SceneShader::faded_rows_shader)
  std::vector<ComPtr<ID3D11GeometryShader>> faded_rows_outputs;
  struct StreamedShader {
    ComPtr<ID3D11VertexShader> shader;
    ComPtr<ID3D11GeometryShader> output;
  };
  std::vector<StreamedShader> card_rows;  // as the scene shaders (SceneShader::card_rows_shader)
  struct PlantShaders {
    std::array<StreamedShader, 2> rest;
    StreamedShader upright_rows;
    StreamedShader facts;
  };
  std::vector<PlantShaders> plant_shaders;  // as the scene shaders (SceneShader::upright_rows_shader)
  std::vector<ComPtr<ID3D11GeometryShader>> capture_outputs;
  std::vector<ComPtr<ID3D11GeometryShader>> capture_geometry_outputs;  // as the scene shaders (SceneShader::capture_geometry_shader)
  std::unordered_map<uint32_t, ComPtr<ID3D11GeometryShader>> game_outputs;  // the game's own, by their hash
  std::unordered_map<uint32_t, ComPtr<ID3D11GeometryShader>> game_uv_outputs;  // with the UV (their foliage)
  // Host::unreal: its shaders, the rows' constants (b13), a build row of one, and the game's own shaders' UV alone, by their hash.
  struct UnrealObjects {
    ComPtr<ID3D11VertexShader> rest;
    ComPtr<ID3D11GeometryShader> rest_output;
    ComPtr<ID3D11VertexShader> rows;
    ComPtr<ID3D11GeometryShader> rows_output;
    ComPtr<ID3D11Buffer> rows_constants;
    ComPtr<ID3D11Buffer> identity;
    ComPtr<ID3D11Buffer> uv_ranges;
    ComPtr<ID3D11ShaderResourceView> uv_ranges_srv;
    std::unordered_map<uint32_t, ComPtr<ID3D11GeometryShader>> uv_outputs;
    std::array<uint32_t, 4> rows_written = {};  // what rows_constants holds
    bool made = false;
  } unreal;
  std::unordered_map<uint32_t, ComPtr<ID3D11VertexShader>> game_capture_shaders;  // Host::scene_draw's capture versions, by the game's hash
  ComPtr<ID3D11Buffer> cascade_camera;  // SceneShader::cascade_keep's cb0 (Host::cascade_world: its b0): the main view's matrix at [10-13]
  ComPtr<ID3D11Buffer> cascade_no_view;  // All 0: a new mesh's first rows, none left out
  ComPtr<ID3D11Buffer> captured;  // stream output: world positions, three per triangle
  ComPtr<ID3D11ShaderResourceView> captured_srv;
  ComPtr<ID3D11Buffer> captured_uv;  // the game's own shaders' foliage UVs, at their vertices' places
  // Tessellated draws' triangles, one after the other, and each draw's count: copied to `captured` at the trace.
  ComPtr<ID3D11Buffer> tessellated;
  ComPtr<ID3D11HullShader> tessellated_outside;
  std::array<ComPtr<ID3D11Query>, MAX_TESSELLATED_DRAWS> tessellated_queries;
  // Settings::terrain_count_later: a frame's counts until the GPU has them (`draws` 0: free), and vertices with a NaN x (the helper
  // skips such triangles) to lay under a frame's tessellated triangles: fewer written than the last count known, the rest stays empty.
  struct TerrainCount {
    std::array<ComPtr<ID3D11Query>, MAX_TESSELLATED_DRAWS> queries;
    uint32_t draws = 0;
    uint64_t frame = 0;
  };
  std::array<TerrainCount, TERRAIN_COUNT_FRAMES> terrain_counts;
  TerrainCount* terrain_count = nullptr;  // this frame's (null: none was free)
  ComPtr<ID3D11Buffer> tessellated_empty;
  // RENODX_TW_SO_CRUMBS: event queries put around the tessellated draws (device_end::terrain_crumb_put), their crumbs, the
  // next slot and the oldest not yet seen passed (both count up; the slot is the count modulo the ring).
  std::array<ComPtr<ID3D11Query>, TERRAIN_CRUMBS> terrain_crumbs;
  std::array<uint64_t, TERRAIN_CRUMBS> terrain_crumb_ids = {};
  uint64_t terrain_crumb_next = 0;
  uint64_t terrain_crumb_oldest = 0;
  ComPtr<ID3D11Buffer> indirect_probe;  // the indirect draws' numbers of an earlier frame (CaptureIndirect)
  ComPtr<ID3D11Buffer> indirect_probe_source;  // and the game's buffer they are copied from (let go with the scene: ForgetScene)
  ComPtr<ID3D11ShaderResourceView> captured_uv_srv;
  // Host::mask_uv_scales: the frame's masks at a moved UV (Runtime::uv_scales) and each one's MaskTransform::MAX_REGISTERS constants,
  // for rt_vertices.
  ComPtr<ID3D11Buffer> uv_scale_ranges;
  ComPtr<ID3D11ShaderResourceView> uv_scale_ranges_srv;
  ComPtr<ID3D11Buffer> uv_scales;
  ComPtr<ID3D11ShaderResourceView> uv_scales_srv;
  ComPtr<ID3D11ComputeShader> vertices_shader;
  ComPtr<ID3D11ComputeShader> skies_shader;
  // Host::object_engine: the boxes of the frame's new meshes (rt_object_boxes) and their copies on the way back.
  struct BoxRead {
    ComPtr<ID3D11Buffer> staging;
    std::vector<std::array<uint64_t, 3>> meshes;  // geometry, mesh, Tracker::Captured's
  };
  ComPtr<ID3D11ComputeShader> boxes_shader;
  ComPtr<ID3D11Buffer> boxes;
  ComPtr<ID3D11UnorderedAccessView> boxes_uav;
  std::deque<BoxRead> box_reads;
  std::vector<ComPtr<ID3D11Buffer>> spare_boxes;
  ComPtr<ID3D11ComputeShader> debug_shader;  // the Debug View's, into its picture (the tone mapper's output's size)
  ComPtr<ID3D11Texture2D> debug_texture;
  ComPtr<ID3D11UnorderedAccessView> debug_uav;
  ComPtr<ID3D11Resource> debug_ambient_resource;  // the game's AO pass's target (the host's hook), its copy and a view of it
  ComPtr<ID3D11Texture2D> debug_ambient_copy;
  ComPtr<ID3D11ShaderResourceView> debug_ambient;
  ComPtr<ID3D11ComputeShader> positions_shader;
  ComPtr<ID3D11ComputeShader> positions_eye_shader;  // Host::positions_code
  ComPtr<ID3D11ComputeShader> sun_shader;
  ComPtr<ID3D11ComputeShader> occlusion_shader;
  ComPtr<ID3D11VertexShader> fullscreen_shader;
  ComPtr<ID3D11PixelShader> ambient_shader;
  ComPtr<ID3D11Buffer> constants;  // the compute's and the apply's, 96 bytes
  ComPtr<ID3D11Buffer> sun_constants;  // rt_sun's b1: where the draw's sun_direction starts
  ComPtr<ID3D11BlendState> red_only;
  ComPtr<ID3D11ShaderResourceView> traced_ambient;  // the last trace's ambient visibility (TracedAmbient: still the bridge's?)
  ComPtr<ID3D11SamplerState> linear_clamp;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11DepthStencilState> no_depth;
  // Smoke Shadows: rt_smoke's quads from the lit particles (ParticleStream) and its count of those taken.
  ComPtr<ID3D11ComputeShader> smoke_shader;
  ComPtr<ID3D11ComputeShader> smoke_cards_shader;  // Host::smoke_cards_code
  ComPtr<ID3D11ComputeShader> smoke_piece_shader;  // Host::smoke_piece_shader
  ComPtr<ID3D11ComputeShader> smoke_cards_piece_shader;  // Host::smoke_cards_piece_shader
  ComPtr<ID3D11Buffer> smoke_quads;
  ComPtr<ID3D11UnorderedAccessView> smoke_quads_uav;
  ComPtr<ID3D11Buffer> smoke_quads_read;  // that count read back
  bool other_smoke_said = false;          // the log has the particles of the game's other light rule
  bool smoke_read_waiting = false;
  uint32_t smoke_cards_said = 0;  // a bit a state of Settings::smoke_cards that the log has
  float smoke_least = SMOKE_LEAST;  // raised while more want a quad than there is room for
  // The sun's occlusion for the patched sun shaders (the display's size).
  ComPtr<ID3D11Texture2D> occlusion;
  ComPtr<ID3D11ShaderResourceView> occlusion_srv;
  // The sun's share out of the torches' memory for the patched deferred sun shaders, as an occlusion: 1 - K (that size, R16_FLOAT).
  ComPtr<ID3D11ComputeShader> sun_share_shader;  // Host::sun_share_code
  ComPtr<ID3D11Texture2D> sun_occlusion;
  ComPtr<ID3D11ShaderResourceView> sun_occlusion_srv;
  ComPtr<ID3D11UnorderedAccessView> sun_occlusion_uav;
  frame_history::Target resolved_bounce;  // NRD's SH mode's Light Bounce: a value each render pixel (ResolvedBounce)
  ComPtr<ID3D11UnorderedAccessView> occlusion_uav;
  // Tracing at the sun draws: their AO with the traced ambient visibility in its place (the display's size, RGBA16F).
  ComPtr<ID3D11ComputeShader> combine_shader;
  // The traced local lights' positions (RT_MAX_LIGHTS, then their count: rt_local_lights.hlsli's b12).
  ComPtr<ID3D11Buffer> light_constants;
  // b9 for smoke and dust in a frame whose Torch and Fire Shadow Range leaves torches out of light_constants.
  ComPtr<ID3D11Buffer> air_light_constants;
  // The camera and the cells of the frame's store of torch light for smoke, and the fog march's sizes (rt_smoke_light.hlsli and
  // rt_fog.hlsli rt_fog_view, b10).
  ComPtr<ID3D11Buffer> smoke_light_constants;
  // No light, only the real form's mark and `real_light_row` (zeros: not written yet): what the game's light shaders read of
  // a real frame's torch that has no lit bits. RealLightConstants.
  ComPtr<ID3D11Buffer> real_light_constants;
  std::array<float, 4> real_light_row = {};
  light_table::CardTable light_table;  // the whole list's place table (rt_light_table.h)
  ComPtr<ID3D11Buffer> reflection_flags;  // rt_reflection.hlsli's rt_reflection_flags (BindReflections)
  // The game's lighting constants with some of them at 0, made once a frame (rt_scene.hpp LightingWithout).
  struct LightingCopy {
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11Buffer> changed;  // the zeros go in here: a constant buffer takes whole registers alone
    UINT bytes = 0;
    uint64_t frame = UINT64_MAX;
    ComPtr<ID3D11Buffer> source;  // compared only; to the present: Update
  };
  LightingCopy no_ambient_cube;  // Path-Traced Ambient: the sun light draws'
  LightingCopy no_environment;   // what the game draws solid late, where the rays bring its reflection
  ComPtr<ID3D11Buffer> lighting_zeros;
  ComPtr<ID3D11ShaderResourceView> ambient_off;  // Path-Traced Ambient: a texel of 1 (the patched sun shaders' t51)
  ComPtr<ID3D11ShaderResourceView> surface_depth;  // the reflection pass's depth (the water's in it) as depth
  ID3D11Resource* surface_depth_resource = nullptr;  // held by `surface_depth` (null without it)
  ComPtr<ID3D11ComputeShader> environment_copy_shader;  // Host::environment_copy's, made at its first cube
  ComPtr<ID3D11ShaderResourceView> environment;          // the reflection pass's cube (late_light.hpp's mix)
  ComPtr<ID3D11ShaderResourceView> environment_faces;    // the sky's cube as six slices (CopySkyCube)
  ID3D11Resource* environment_resource = nullptr;        // held by `environment_faces` (null without it)
  ComPtr<ID3D11ShaderResourceView> fog_sky_faces;        // the cube the game's fog reads as six slices (OnFogDraw)
  ID3D11Resource* fog_sky_resource = nullptr;            // held by `fog_sky_faces` (null without it)
  uint32_t fog_sky_side = 0;                             // its faces' side
  ComPtr<ID3D11ComputeShader> light_copy_shader;  // Host::light_copy's, made at its first R16G16B16A16F light buffer
  ComPtr<ID3D11ComputeShader> ground_colour_shader;  // Host::ground_colour's, made at the first pass that asks a limit
  ComPtr<ID3D11ComputeShader> fog_numbers_shader;  // Host::fog_numbers', made at its first fog draw
  ComPtr<ID3D11Texture2D> combined;
  ComPtr<ID3D11ShaderResourceView> combined_srv;
  ComPtr<ID3D11UnorderedAccessView> combined_uav;
  ComPtr<ID3D11ShaderResourceView> open_ao;  // 1 x 1, white: the AO of a sun draw with nothing at its ao_slot
  // The cost report's GPU timestamps: a disjoint query and stamps a frame (the trace's start, after each of TRACE_PARTS, the
  // last at its request, then the helper's answer), four frames in turn, read back when done.
  struct Timing {
    ComPtr<ID3D11Query> disjoint;
    std::array<ComPtr<ID3D11Query>, 6> stamps;
    bool pending = false;
    uint64_t frame = 0;  // its (the profile)
  };
  std::array<Timing, 4> timings;
  uint32_t timing_next = 0;
  // Batched Unit Capture (made at its first draw, Capture): the scene shaders' batch versions (as the scene shaders; null: none),
  // the streamed meshes and rows, the flush's draw table, its corners, its constants (rt_batch_unit.hlsli's b3, the game's
  // variant_animation_size at b2).
  struct BatchShaders {
    ComPtr<ID3D11VertexShader> mesh_shader;
    ComPtr<ID3D11GeometryShader> mesh_output;
    ComPtr<ID3D11VertexShader> rows_shader;
    ComPtr<ID3D11GeometryShader> rows_output;
    ComPtr<ID3D11ComputeShader> compute;
  };
  std::vector<BatchShaders> batch_shaders;
  bool batch_tried = false;
  bool batch_made = false;
  ComPtr<ID3D11Buffer> batch_meshes;
  ComPtr<ID3D11ShaderResourceView> batch_meshes_srv;
  ComPtr<ID3D11Buffer> batch_rows;
  ComPtr<ID3D11ShaderResourceView> batch_rows_srv;
  ComPtr<ID3D11Buffer> batch_draws;
  ComPtr<ID3D11ShaderResourceView> batch_draws_srv;
  ComPtr<ID3D11Buffer> batch_output;
  ComPtr<ID3D11UnorderedAccessView> batch_output_uav;
  ComPtr<ID3D11Buffer> batch_run;
  ComPtr<ID3D11Buffer> batch_width;
  // NVIDIA's UAV overlap around a flush's dispatches (they write apart; null: none).
  int(__cdecl* uav_overlap_begin)(IUnknown* context, uint32_t wait_flags) = nullptr;
  int(__cdecl* uav_overlap_end)(IUnknown* context) = nullptr;
};

// What the frame's draws ask of the rays (R-2542: Log Details, Record Ray Tracing Profile): the draws captured every frame and
// the swaying copies of placed leaves and grass (one that is missing stands still); the smoke, made at the trace, is the helper's
// to count.
enum SceneKind : uint8_t { SCENE_SOLDIERS, SCENE_CARDS, SCENE_GRASS, SCENE_TERRAIN, SCENE_REST, SCENE_KINDS };
constexpr std::array<const char*, SCENE_KINDS> SCENE_KIND_NAMES = {"soldiers", "cards", "grass", "terrain", "the rest"};
// Why a draw is not in: the first of its shares that was full (those of SHARE_NAMES first, in its order), a list or the vertex
// texture full, or a limit of its own. SCENE_IN: it is; SCENE_NOT_ASKED: nothing to count (a placed draw without a swaying copy).
enum SceneAnswer : uint8_t {
  MISSING_TEXELS,
  MISSING_TRIANGLES,
  MISSING_CLUSTERS,
  MISSING_GRASS_SHARE,
  MISSING_UNIT_SHARE,
  MISSING_TREE_SHARE,
  MISSING_CAPTURE_LIST,
  MISSING_COMPACT_LIST,
  MISSING_PLACEMENT_LIST,
  MISSING_CORNER_ROOM,
  MISSING_QUERY,
  MISSING_SIZE,
  MISSING_MASK,
  SCENE_IN,
  SCENE_NOT_ASKED,
};
constexpr std::array<const char*, SCENE_IN> MISSING_NAMES = {
    "dynamic texels", "triangles", "clusters", "grass corners", "units' three quarters", "swaying leaves' or trunks' share", "list of captures",
    "list of compact draws", "list of placements", "vertex texture", "no query for a tessellated draw", "too large or no triangle list",
    "no room for its opacity mask"};
// The mesh of a draw: could be compact and has no cluster set yet, has one, or never gets one (sprite soldiers, far trees, index
// buffers the game writes as it likes).
enum SetState : uint8_t { SET_NOT_YET, SET_MADE, SET_NEVER, SET_STATES };
constexpr std::array<const char*, SET_STATES> SET_STATE_NAMES = {"no small form yet", "in its small form", "never small"};
// A small form's texels a triangle, for a mesh without its set (stress_1220's 153 soldier sets: 0.835 in the middle).
constexpr double SMALL_FORM_TEXELS = 0.84;
struct SceneSum {
  uint64_t draws = 0;
  uint64_t triangles = 0;        // a tessellated draw's: none (known once the GPU has made them)
  uint64_t corners = 0;          // as drawn, three a triangle
  uint64_t small_corners = 0;    // in the small form; as drawn where there never is one
  uint64_t guessed_corners = 0;  // of those, by SMALL_FORM_TEXELS
  uint64_t clusters = 0;

  void Add(const SceneSum& other) {
    draws += other.draws;
    triangles += other.triangles;
    corners += other.corners;
    small_corners += other.small_corners;
    guessed_corners += other.guessed_corners;
    clusters += other.clusters;
  }
};
struct SceneCounts {
  std::array<SceneSum, SCENE_KINDS> asked = {};
  std::array<SceneSum, SCENE_KINDS> in = {};
  std::array<std::array<SceneSum, SCENE_KINDS>, SCENE_IN> missing = {};
  std::array<SceneSum, SET_STATES> missing_by_set = {};
  // Static meshes and placements a list or the vertex texture had no room for, apart: they keep their place in the scene or come
  // in a later frame.
  std::array<SceneSum, SCENE_IN> still_missing = {};
  std::array<uint64_t, SET_STATES> set_draws = {};  // of the asked

  void Count(size_t kind, size_t answer, size_t set_state, const SceneSum& sum) {
    asked[kind].Add(sum);
    set_draws[set_state] += sum.draws;
    if (answer == SCENE_IN) {
      in[kind].Add(sum);
    } else {
      missing[answer][kind].Add(sum);
      missing_by_set[set_state].Add(sum);
    }
  }
  void Add(const SceneCounts& other) {
    for (size_t kind = 0; kind < SCENE_KINDS; ++kind) {
      asked[kind].Add(other.asked[kind]);
      in[kind].Add(other.in[kind]);
      for (size_t reason = 0; reason < missing.size(); ++reason) missing[reason][kind].Add(other.missing[reason][kind]);
    }
    for (size_t reason = 0; reason < still_missing.size(); ++reason) still_missing[reason].Add(other.still_missing[reason]);
    for (size_t state = 0; state < SET_STATES; ++state) {
      missing_by_set[state].Add(other.missing_by_set[state]);
      set_draws[state] += other.set_draws[state];
    }
  }
};

// The addon's own ray tracing cost since the last report (Update, every 10 s; ATN 2026-10-28: "RT shadows destroy the
// performance", the helper's GPU time a few milliseconds): its CPU time in Capture and Trace, its GPU passes before the
// request and the game's wait for the helper's answer; the vertices captured every frame and those their shares left out.
struct Costs {
  int64_t capture_ticks = 0;
  int64_t trace_ticks = 0;
  int64_t terrain_wait_ticks = 0;   // of trace_ticks: waiting for the GPU to count the terrain's triangles
  int64_t torch_di_part_ticks = 0;  // Path-Traced Torch Light's own copy, clears and pack (TorchDiLightDraw)
  int64_t di_request_ticks = 0;     // its DI requests (TraceDi)
  uint32_t frames = 0;
  double passes_ms = 0.0;
  double waiting_ms = 0.0;
  std::array<double, TRACE_PARTS.size()> part_ms = {};  // of passes_ms
  uint32_t timed = 0;  // frames whose timestamps came back
  uint64_t dynamic_vertices = 0;
  uint64_t left_out = 0;  // their share full; texels as they would have been captured (three a triangle without a set)
  uint64_t no_room = 0;   // the frame's captures or vertex texture full
  uint64_t mixed_draws = 0;  // past THING_CAPTURES: captured with things of other sizes
  SceneCounts scene;    // Runtime::scene of its counted frames
  uint32_t scene_frames = 0;  // how many those are: Log Details may come on between two reports
  SceneCounts fullest;  // and of the one that asked for the most triangles
  uint64_t fullest_triangles = 0;
  uint64_t compact_draws = 0;
  uint64_t particles = 0;  // Smoke Shadows' streamed out
  uint32_t most_smoke_quads = 0;  // the most rt_smoke wanted for a trace (past its room: some left out)
  // What was left out by vertex shader: its texels by the first of its shares that was full (SHARE_NAMES).
  std::unordered_map<uint32_t, std::array<uint64_t, 5>> left_out_shaders;
};
// Record Ray Tracing Profile (StartProfile): a line a frame into tw_rt_profile.csv next to the exe for PROFILE_MS, the
// helper writing its requests' into tw_rt_profile_helper.csv (RT_PROFILE). A frame's line: its CPU time present to
// present; the addon's on the game's thread (capturing, tracing, of it waiting for the helper's answers); the cluster sets
// made on workers; its scene's counts; the last GPU times that came back (their frame: the addon's passes, the game's
// GPU waiting for the helper). The running totals as at the last line (Costs' since its report, the bridge's, the
// workers') give the frame's share.
struct Profile {
  std::ofstream file;
  std::filesystem::path path;
  uint64_t end_time = 0;  // GetTickCount64's
  uint32_t frames = 0;
  LARGE_INTEGER started = {};
  LARGE_INTEGER presented = {};
  int64_t capture_ticks = 0;
  int64_t trace_ticks = 0;
  int64_t torch_di_part_ticks = 0;
  int64_t di_request_ticks = 0;
  int64_t answer_ticks = 0;
  int64_t present_answer_ticks = 0;
  int64_t set_ticks = 0;
  uint64_t left_out = 0;
  uint64_t no_room = 0;
  uint64_t gpu_frame = 0;
  double passes_ms = 0.0;
  double waiting_ms = 0.0;
  std::array<double, TRACE_PARTS.size()> part_ms = {};
  // The frame's trace's (Trace empties its lists): captures, compact draws, placements, new sets, texels captured, lights.
  std::array<uint64_t, 6> counts = {};
  // The frame's light read-back (rt_scene.hpp OnPointLightDraw): 0 none, 1 the last sorted frame's order taken (the same
  // places), 2 sorted again.
  uint32_t light_order = 0;
};
// The shares a dynamic draw needs room in (Capture): all dynamic draws' texels, the helper's triangles and clusters, the
// grass's corners, the units' three quarters of those.
constexpr std::array<const char*, 5> SHARE_NAMES = {"dynamic texels", "triangles", "clusters", "grass corners", "units' three quarters"};

// Adds its scope's CPU time to `ticks` (the cost report; null: Log Details off, no clock read: a capture runs per draw).
class CpuTime {
 public:
  explicit CpuTime(int64_t* ticks) : ticks_(ticks) {
    if (ticks_ != nullptr) QueryPerformanceCounter(&start_);
  }
  ~CpuTime() {
    if (ticks_ == nullptr) return;
    LARGE_INTEGER end;
    QueryPerformanceCounter(&end);
    *ticks_ += end.QuadPart - start_.QuadPart;
  }
  CpuTime(const CpuTime&) = delete;
  CpuTime& operator=(const CpuTime&) = delete;

 private:
  int64_t* ticks_;
  LARGE_INTEGER start_ = {};
};

// Path-Traced Ambient: the paths' frames with the game's ambient before it goes (the helper learns its sky's scale). 30 kept a battle's very first
// frames: 30 % darker than the same paused view 60 s later (R1's log); what's wrong in them isn't known.
constexpr uint32_t PATH_AMBIENT_FRAMES = 150;

// Frames without the rays after which the game's ambient is its own again: a frame the helper missed now and then keeps
// what stands in for it (no flicker), rays that stay off (the game's MSAA, the helper gone) give it back within half a
// second: the paths' run for Path-Traced Ambient (PathFrames).
constexpr uint64_t AMBIENT_REPLACED_FRAMES = 30;

// The kept Light Bounce (TraceLightBounce `traced_kept`): a missed one keeps the rays' last bounce, and counts as the
// paths' (applied_bounce_frame) within PATHS_KEPT_FRAMES of their last trace, so the next frame's readers keep the
// paths' ambient too. The miss after those is kept uncounted (its own readers took the game's ambient out already),
// then the game's ambient comes back on purpose. Ours: the game's ambient stays out at most PATH_KEEP_LIGHT_FRAMES
// after the paths' last request, while the helper keeps its learned light (past it a reflections request would learn
// the light without the game's ambient): 2 kept frames, 1 - (N / (N + 1))^2 unmoved light where the resolve's history
// holds N frames (torch_pair::SunDraw::history_frames; 9.8% at 19, 7.5% at 25). Under Ray Reconstruction the resolve
// keeps no history (light_bounce.hpp Update): a kept frame is the last raw bounce whole, the same noise to RR twice
// (R-2142's hold line). Under AMBIENT_REPLACED_FRAMES: a kept run never resets PathFrames. A bounce without the
// paths' sky is kept for as many frames (Runtime::bounced_plain).
constexpr uint64_t PATHS_KEPT_FRAMES = dlaa_bridge::PATH_KEEP_LIGHT_FRAMES - 1;

// A held Light Bounce (TraceLightBounce `held`) repeats the frame before: the caller's history, which keeps N / (N + 1)
// (torch_pair::SunDraw::history_frames; 0.95 at 19) of the paths' sky each resolve where nothing clamps it (thin and noisy
// texels). Held only after this many of the caller's resolves (its calls) without the sky: 46 % of it left, 0.95^15, under
// the 0.95 x the rest that the frame's later draws would lack without the hold (ours, one steady texel); the frame after a
// held one is today's. Under Ray Reconstruction (history 0) and where the caller's history forgets the rays' bounce as fast (torch_pair::SunDraw::forgets_rays,
// or it never held it: NRD's SH mode) no sky is left after one resolve: held after that one. A held frame gives RR the frame
// before's raw bounce again: one frame of the same noise (R-2142's hold line).
constexpr uint64_t HeldAfterSkyFrames(float history_frames) { return static_cast<uint64_t>((0.7765f * (history_frames + 0.5f)) + 0.5f); }

// The paths' run at a Light Bounce request: one frame more while they were traced within AMBIENT_REPLACED_FRAMES
// (`bounced_frame`: the last), else none. Path-Traced Ambient waits for PATH_AMBIENT_FRAMES of it: one missed frame no
// longer gives the game's ambient back for those 150 frames (test/tw_path_frames).
inline uint32_t PathFrames(uint32_t path_frames, bool path_tracing, uint64_t bounced_frame, uint64_t frame) {
  return (path_tracing && bounced_frame != UINT64_MAX && bounced_frame + AMBIENT_REPLACED_FRAMES >= frame) ? path_frames + 1 : 0u;
}

// rt_positions.cs's constants: world positions from a depth.
struct PositionConstants {
  std::array<float, 16> inverse_view_projection;
  std::array<float, 4> camera;
  std::array<uint32_t, 4> size;
};
constexpr uint32_t POSITIONS_GROUND_LIFTED = 1;  // size's w: the ground is drawn off the captured one
constexpr uint32_t POSITIONS_FROM_EYE = 2;       // and: the rows are Camera::pixel_offsets

// How long after its first ask Path-Traced (ReSTIR PT) counts as getting ready (the helper makes its pipelines on a thread
// of its own; cold, 6.5 s measured with no game beside it), not as fallen back to ReSTIR GI. Ours: the page's line and one log line read it.
constexpr uint64_t UNIFIED_READY_MS = 120000;
// The Light Bounce requests at every pixel before a refusal counts: the answer read may be an older request's.
constexpr uint32_t BOUNCE_PT_ANSWER_FRAMES = 8;

// MaskSteps as rt_steps.hlsli reads them: each its operation, left step << 8, right step << 16, then a number's bits.
using PackedSteps = std::array<std::array<uint32_t, 2>, MaskSteps::MAX_STEPS>;
inline PackedSteps PackSteps(const MaskSteps& from) {
  PackedSteps packed = {};
  for (size_t index = 0; index < from.steps.size(); ++index) {
    const MaskSteps::Step& step = from.steps[index];
    packed[index] = {static_cast<uint32_t>(step.operation) | (uint32_t{step.left} << 8) | (uint32_t{step.right} << 16), step.number};
  }
  return packed;
}

// An alpha-tested draw's opacity mask as the helper reads it [NV: RTXPT OmmBuildQueue.cpp:76-104: the material's own texture, its
// alphaCutoff and its sampler's address mode].
struct Mask {
  uint32_t word = 0;  // dlaa_bridge RT_MASK_*; 0: none, or no page for its format
  float cutoff = 0.f;
  // Its texture (the page writer holds it while `word`'s id is kept: KeepMasks) and that texture's version at the capture.
  ID3D11Resource* texture = nullptr;
  uint32_t version = 0;
  [[nodiscard]] bool SameCut(const Mask& other) const { return word == other.word && std::bit_cast<uint32_t>(cutoff) == std::bit_cast<uint32_t>(other.cutoff); }
};

// How much of the bare sky is seen past the clouds in the cube the game's reflections read, by the game's own cloud draws (rt_scene.hpp
// OnSkyDomeDraw, OnSkyCloudDraw). The game draws that cube when the weather changes alone, often while a battle loads: not in `objects`,
// which go at the first PrepareDevice and after a while without rays.
struct SkyCover {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11Resource> cube;  // the game's, held: a later texture at its address would pass for it
  uint32_t side = 0;
  uint32_t begun = 0;   // its faces with a dome, a bit each
  uint32_t clouds = 0;  // the cloud draws since the cube was met
  ComPtr<ID3D11ShaderResourceView> seen;  // six slices of R8_UNORM, 1 where no cloud is
  std::array<ComPtr<ID3D11RenderTargetView>, 6> faces;
  ComPtr<ID3D11BlendState> blend;  // what stands there x (1 - the cloud's alpha)
};

// What a frame's draws take of its room, and ask of it.
struct FrameCounts {
  uint32_t dynamic_vertices = 0;
  uint32_t dynamic_triangles = 0;  // captures' and compact draws': the helper's RT_DYNAMIC_*
  uint32_t dynamic_clusters = 0;
  uint32_t unit_vertices = 0;  // of them the units' (skinned soldiers and horses), their triangles and clusters
  uint32_t unit_triangles = 0;
  uint32_t unit_clusters = 0;
  uint32_t unit_corners = 0;      // and their alpha-tested corners (beards, fur), of tree_share
  bool dynamic_left_out = false;  // a moving draw but grass (its share is its own) found no room
  uint32_t grass_vertices = 0;    // and grass's (its swaying copies' with rows: placed grass)
  uint32_t grass_asked = 0;       // the corners that asked for grass_share and tree_share, those left out too
  uint32_t tree_asked = 0;
  uint32_t capture_corners = 0;  // and those in neither share (cards, sprite soldiers, smoke)
  uint32_t tree_vertices = 0;    // swaying leaves' texels and corners (their UVs)
  uint32_t tree_corners = 0;
  uint32_t trunk_vertices = 0;  // swaying trunks' texels (MAX_TRUNK_VERTICES)
  uint32_t sets_on_way = 0;     // draws as triangles though they can be small: no cluster set yet, or no room to send it (not the placed: they stand still till then)
};

struct Runtime : FrameCounts {
  std::shared_mutex mutex;
  Costs costs;  // the render thread's (as `frame`)
  // The frame whose trace request carried RT_DI_LIGHTS (Path-Traced Torch Light: its light draws send the DI request);
  // UINT64_MAX: none. The DI requests' rt_di_ok RT_DI_OK_LIGHTS as last logged (each change logged once).
  uint64_t di_frame = UINT64_MAX;
  bool di_ok = false;
  // The same with RT_DI_SUN, the sun in that memory; and the frame whose DI request went out with it, so objects.sun_occlusion is this
  // frame's.
  uint64_t sun_ask_frame = UINT64_MAX;
  uint64_t sun_share_frame = UINT64_MAX;
  bool sun_ok = false;
  // The frame whose trace request carried RT_DI_UNIFIED (its Light Bounce request asks ReSTIR PT too); UINT64_MAX: none.
  // Whether ReSTIR PT ran at the last answer read (each change logged once), and the tick until which it counts as getting
  // ready (0: not asked; UNIFIED_READY_MS). Whether the log has that it does not run after all.
  uint64_t unified_ask_frame = UINT64_MAX;
  bool unified_runs = false;
  bool unified_no_room = false;  // at that answer: too little free video memory for it
  bool unified_paused = false;   // at that answer: off until the game restarts, after a GPU reset
  bool unified_never = false;    // at that answer: this helper can never run it
  uint64_t unified_ready_tick = 0;
  bool unified_late_logged = false;
  // The frame whose torches NVIDIA's NRD cleans (its trace carried RT_DI_NRD), and the one whose DI request went out (RequestDi).
  uint64_t di_nrd_frame = UINT64_MAX;
  uint64_t di_torch_frame = UINT64_MAX;  // the same, with a torch to light the picture (Trace `last_torch`)
  uint64_t di_requested_frame = UINT64_MAX;
  bool bounce_summed = false;  // the rays' last bounce holds the torches' matte light
  torch_pair::TorchLight torch_light = torch_pair::TorchLight::OWN;  // `torch_light_frame`'s torch draws', after its Light Bounce
  uint64_t torch_light_frame = UINT64_MAX;
  // Settings::bounce_pt: the frame whose trace went with it (UINT64_MAX: none). Its, or the whole mode's with NRD: the tick until which its
  // start is waited for (0: not asked) and the last trace's; its requests at every pixel since what it was asked for changed; what that was
  // (width, height, quality, Ray Reconstruction).
  uint64_t bounce_pt_ask_frame = UINT64_MAX;
  uint64_t bounce_pt_until = 0;
  uint64_t bounce_pt_tick = 0;
  uint32_t bounce_pt_full_asks = 0;
  std::array<uint32_t, 4> bounce_pt_form = {};
  bool bounce_pt_short = false;  // its rows came back for want of room, not by time
  bool bounce_pt_late = false;   // or before its pipelines were there
  // The frame whose DI light does not come after its ask: its light draws keep the game's own light, no mask bound.
  uint64_t lights_back_frame = UINT64_MAX;
  // This frame's trace's depth (Trace's view's resource; the row on, null else): at the ambient occlusion pass the
  // game's own copy of its depth-stencil, whose stencil the light draws' host reuses (TorchDiLightDraw).
  ComPtr<ID3D11Resource> trace_depth;
  Profile profile;
  std::atomic<int64_t> set_ticks = 0;  // the cluster sets' making on workers so far (CPU ticks; the profile)
  Settings settings;
  uint64_t frame = 0;
  // This frame's new captures (consecutive dynamic draws joined) and their draws' keys, the scene meshes it drew; the
  // keys in the scene (the frame they were last drawn).
  std::vector<dlaa_bridge::RtCapture> captures;
  // Flat: its clear keeps its room, so a frame's inserts allocate nothing once a frame as large was seen.
  gtl::flat_hash_set<uint64_t> captured_keys;
  // SceneShader::drawn_in_passes, this frame: how often a mesh was captured, and how often each pass has drawn it.
  gtl::flat_hash_map<uint64_t, uint32_t> pass_mesh_captures;
  gtl::flat_hash_map<uint64_t, uint32_t> pass_mesh_draws;
  // Host::mask_uv_scales: this frame's masks at a moved UV by first captured vertex, as rt_vertices reads them (their constants in
  // DeviceObjects::uv_scales in this order).
  struct UvScale {
    uint32_t first_vertex = 0;
    uint32_t vertices = 0;
    std::array<uint32_t, 2> matrix = {};  // MaskTransform::matrix, 8 bits each: u' and v'
    PackedSteps steps = {};
    UvScale() = default;
    UvScale(const MaskTransform& transform, uint32_t first_vertex, uint32_t vertices)
        : first_vertex(first_vertex), vertices(vertices), steps(PackSteps(transform)) {
      for (size_t entry = 0; entry < transform.matrix.size(); ++entry) matrix[entry / 3] |= uint32_t{transform.matrix[entry]} << (8 * (entry % 3));
      matrix[0] |= static_cast<uint32_t>(transform.steps.size()) << 24;
    }
  };
  std::vector<UvScale> uv_scales;
  // Host::unreal: the same of this frame's still copies with a mask (rt_vertices world_uv_ranges; one whose UV comes as it is has no
  // steps). Their constants lie at the end of DeviceObjects::uv_scales, counted down.
  std::vector<UvScale> world_uvs;
  std::array<float, 16> main_view_projection = {};  // from this frame's main-view captures, for the cascades' (they come later)
  uint64_t main_view_frame = 0;
  // The last frame a scene draw reached Capture or MarkDrawn (main_view_frame only moves with a main-view capture: a known
  // mesh's draw returns before it) and its present's time, the presents in front since without one (Update's loading-screen
  // test: counted to SCENE_GONE_FRAMES; past it once the scene is let go), the last loading screen's line, and (32-bit) the
  // frame of the last release whose line asks for the address space again later (0: none).
  uint64_t scene_frame = 0;
  uint64_t scene_tick = 0;
  uint64_t sceneless_presents = 0;
  uint64_t release_line_tick = 0;
  uint64_t address_space_release = 0;
  uint64_t cascade_camera_frame = 0;
  // SceneShader::cascade_farthest's draws: the farthest square of the sun map with ground (1 to 4, SunMapSquare; 0: none) in the last frame and
  // so far in this one, and that map's width in this frame (0: no ground from it).
  uint32_t last_ground_square = 0;
  uint32_t ground_square = 0;
  UINT ground_map_width = 0;
  std::vector<Mask> masks;  // each capture's opacity mask
  // The captures that this frame's things opened for their size alone (THING_CAPTURES), and how many others the last frame's trace had: these keep
  // their room, an eighth over for a moving camera.
  size_t size_captures = 0;
  size_t other_captures = 0;
  std::vector<uint32_t> capture_rows;  // and where its rows start in the pieces' rows' buffer (dlaa_bridge::RT_NO_ROWS: none)
  uint32_t pieces_emptied = 0;         // rt_pieces PieceTable::Emptied, as the frame's captures know it
  uint32_t captured_vertices = 0;
  uint32_t world_vertices = WORLD_BASE;  // their end in the captured buffer
  uint32_t tessellated_draws = 0;  // this frame's so far (DeviceObjects::tessellated)
  // The buffer the frame's indirect draws read their numbers from (CaptureIndirect): read when a draw needs it, once a frame; a copy
  // read without waiting a frame or more later says which draws were empty.
  std::vector<uint32_t> indirect_arguments;
  ComPtr<ID3D11Buffer> indirect_arguments_buffer;  // to the present (Update)
  uint64_t indirect_arguments_frame = 0;
  std::vector<uint32_t> indirect_probe_values;
  uint64_t indirect_probe_frame = 0;
  bool indirect_probe_pending = false;
  // The room the frame's other captures leave them: they join last, but the ground counts for more than what a full frame
  // drops instead. Last frame's corners, an eighth over for a moving camera; 0 in a game without such draws.
  uint32_t tessellated_reserved = 0;
  // Settings::terrain_count_later: the newest count the GPU gave (the corners the draws wanted to write, and whose frame's), and the
  // corners this frame's draws were given (emptied before the first of them).
  uint64_t terrain_known_corners = 0;
  uint64_t terrain_known_frame = 0;
  uint32_t tessellated_expected = 0;
  // Whether this frame's count is read later (decided at its first tessellated draw): with the row on and a count known from the
  // last TERRAIN_COUNT_FRAMES frames. Else the frame waits for its own, as with the row off: a battle's first frames, the first
  // after a menu or a pause of the terrain's draws had no terrain in the rays or what an old count left room for.
  bool terrain_later = false;
  uint64_t tessellated_room_log_tick = 0;
  uint64_t terrain_count_log_tick = 0;
  // SceneShader::blended_pixel_shaders: the last frame with such draws after its trace, whose lists the present then keeps for the next one,
  // and the room they take of it.
  uint64_t late_frame = UINT64_MAX;
  FrameCounts late_counts;
  // The scene has had such draws: a mesh fewer in this frame's draws may be drawn behind its trace, not gone. The placed meshes of those
  // shaders that the coming trace takes, and that the last one took.
  bool blended_scene = false;
  std::vector<uint64_t> blended_meshes;
  std::vector<uint64_t> blended_meshes_last;
  std::optional<soldier_reach::Room> unit_room;  // the last frame's (UnitRoom)
  // The helper's alpha-tested corners a frame: grass's share, and the swaying leaves' with the soldiers' cut-outs (Update).
  uint32_t grass_share = dlaa_bridge::RT_DYNAMIC_UVS / 4;
  uint32_t tree_share = dlaa_bridge::RT_DYNAMIC_UVS / 4;
  std::vector<uint64_t> drawn;
  bool drawn_full_logged = false;
  // This frame's draws of placed meshes in the scene: their instances' rows in the captured vertices (bridge v14).
  std::vector<dlaa_bridge::RtPlacement> placements;
  // Compact draws (bridge v16, with the helper's Mega Geometry): an indexed dynamic draw's mesh (its index buffer's
  // range; the buffer kept, so its key stays its own) gets a cluster set once its indices are read back (a copy read in
  // a later frame, never waited for); its vertices then stream once each, as points through the remap index buffer (a
  // block's vertices), in place of its triangles, and its set goes with the first trace that draws it (again after the
  // helper's new device or when its full pool dropped sets: CompactState). Until then, and without a set, its triangles
  // are captured.
  struct ClusterMesh {
    ComPtr<ID3D11Buffer> indices;
    ComPtr<ID3D11Buffer> staging;  // its range's copy until read
    uint64_t copied_frame = 0;
    ComPtr<ID3D11Buffer> remap;  // R32_UINT
    std::vector<uint8_t> data;   // its set's
    uint32_t vertices = 0;       // a block's
    uint32_t clusters = 0;
    uint32_t triangles = 0;
    uint64_t used_frame = 0;
    bool failed = false;  // no set: its triangles captured
    // No memory for its copies or its index buffer: the frame it is begun anew from, 60 on, twice as far after each further refusal
    // (3,840 at most) [NV: RTX Remix a437ee8 rtx_geometry_initializer.cpp:192, :218-219]. Its triangles until then.
    uint64_t ask_frame = 0;
    uint32_t refusals = 0;
    bool sent = false;
    std::future<SetMaking> making;  // its set on a worker (PrepareClusterSet)
    ComPtr<ID3D11Buffer> corners;  // its first instance's captured corners, copied at a full capture (the set's order)
    bool unsorted = false;         // its set made without them
    // Its first draw (the first since the game wrote into its range), and the frames from there to its first draw in the small form
    // (Log Details: how long a battle's soldiers take their large one).
    uint64_t first_frame = 0;
    std::optional<uint64_t> small_after;
    // Its range of `indices` in bytes, and the frame the game wrote into that range after it was copied (OnIndexWrite; 0:
    // never): its triangles captured until its set is made again from the new indices.
    uint64_t first_byte = 0;
    uint64_t end_byte = 0;
    uint64_t rewritten_frame = 0;
    // Placed grass only: its vertices' bytes, copied once its indices are read (they and its corners wait here meanwhile), read two
    // frames on or later. The buffer kept and its range watched as the indices' are.
    // [NV: RTX Remix d3d9_rtx.cpp:331-392: the bytes of the bound buffer, smallest index to largest]
    ComPtr<ID3D11Buffer> vertices_held;
    ComPtr<ID3D11Buffer> vertex_staging;
    std::vector<uint32_t> read_indices;
    std::vector<std::array<float, 4>> read_corners;
    GrassLayout grass_layout;
    uint32_t lowest_vertex = 0;
    uint64_t vertices_frame = 0;
    uint64_t first_vertex_byte = 0;
    uint64_t end_vertex_byte = 0;
    bool grass = false;
    GrassOnce once = ONCE_NOT_YET;
    uint32_t same_winding = 0;
    uint32_t gone = 0;
    // R32_UINT: its set's own list, each triangle once, which its still copies are captured with.
    ComPtr<ID3D11Buffer> kept;
    uint32_t kept_count = 0;
    // Its list for the game's own picture (FindGrassPicture), R32_UINT as well.
    ComPtr<ID3D11Buffer> picture;
    uint32_t picture_count = 0;
    uint64_t mesh_key = 0;  // GrassVertices'
    uint32_t mask = 0;  // its last compact draw's mask (RT_MASK_ID; KeepMasks)
  };
  std::unordered_map<uint64_t, ClusterMesh> cluster_meshes;
  // The set that holds a grass mesh's list for the picture, by the mesh alone (a set's key has its mask in it too).
  std::unordered_map<uint64_t, uint64_t> picture_sets;
  // The cluster meshes' keys by the game's index buffer they hold, and grass's by its vertex buffer too (their pointers): OnIndexWrite's lookup.
  std::unordered_map<uint64_t, std::vector<uint64_t>> index_buffer_sets;
  // A plant's mesh (SceneShader::plant_facts_shader), by its geometry: its facts streamed out at its first draw and read back two frames on
  // or later, never waited for. Until then upright, as most trees are; one that turns out to follow the ground is a new mesh then (the set is
  // in its key), its upright copy let go as one no longer drawn.
  struct Plant {
    ComPtr<ID3D11Buffer> staging;  // the facts' copy until read
    uint64_t copied_frame = 0;
    uint64_t used_frame = 0;
    bool read = false;    // or not to be had: it stays upright
    bool upright = true;  // the set it stands by (SceneShader::upright_rows_shader)
    float sway = 0.f;     // its largest sway weight (0: no wind moves it, or not read)
    // Read by the test alone so far (test/tw_plant_rays):
    std::array<float, 3> low = {};  // its box before any rows (y up)
    std::array<float, 3> high = {};
  };
  std::unordered_map<uint64_t, Plant> plants;
  tree_species::Species trees;
  uint32_t plant_reads = 0;
  bool plant_facts_lost_logged = false;
  // This frame's compact draws (consecutive ones of a mesh joined), the sets its trace sends and their bytes, the sets made.
  std::vector<dlaa_bridge::RtCompactDraw> compact;
  std::vector<float> compact_cutoffs;  // as `compact`: their masks'
  // As `placements`, `captures` and `compact`, each as long as its last entry with one: the first of its instances' records
  // (Host::body_record; else RT_NO_BODY), all of the frame `bodies_frame`.
  std::vector<uint32_t> placement_bodies;
  std::vector<uint32_t> capture_bodies;
  std::vector<uint32_t> compact_bodies;
  uint32_t bodies_frame = 0;
  std::vector<uint32_t> compact_rows;  // and as capture_rows: a swaying copy's placed rows, which its still copy is found by
  std::vector<uint64_t> new_sets;
  uint32_t new_set_bytes = 0;
  uint32_t set_builds = 0;
  int64_t set_main_ticks = 0;  // the game's thread's time for the frame's new sets: copies, read-backs, buffers (SetMainTicks)
  int64_t set_main_worst = 0;  // the most of it in a frame since the scene began, while `sets_wait`
  SceneCounts scene;  // this frame's draws, counted while `timed`
  // Since the scene began, counted while `timed`: the first frame with a draw that can be small, the first where each of them was.
  uint64_t first_set_frame = 0;
  uint64_t all_small_frame = 0;
  uint32_t compact_state = 0;  // the helper's CompactState as last seen
  // Batched Unit Capture: the compact draws streamed since the last flush, their meshes' vertices and rows' instances so far,
  // the thread of their draws (the immediate context's) and the flush's draw table (rt_batch_unit.hlsli's t4).
  struct BatchDraw {
    uint32_t mesh_first = 0;  // in the streamed meshes' texels
    uint32_t vertices = 0;
    uint32_t rows_first = 0;
    uint32_t instances = 0;
    uint32_t captured_first = 0;
    size_t shader = 0;  // its place in the scene shaders
    ComPtr<ID3D11ShaderResourceView> animation_map;
    ID3D11Resource* animation_texture = nullptr;  // compared only
    float animation_width = 0.f;
    bool stale = false;  // the game wrote its bones since the draw (OnBatchTextureWritten)
  };
  std::vector<BatchDraw> batch_draws;
  uint32_t batch_mesh_texels = 0;
  uint32_t batch_instances = 0;
  std::thread::id batch_thread;
  std::vector<std::array<uint32_t, 8>> batch_table;
  bool batch_logged = false;
  // Smoke Shadows: the particles streamed out since frame particles_frame began (the lit particles come after its
  // trace: the next one takes them).
  uint32_t particles = 0;
  uint64_t particles_frame = 0;
  ParticleStream particle_stream;
  struct Known {
    uint64_t frame = 0;   // last drawn
    uint64_t before = 0;  // last drawn before that
    // Drawn in frame `now`: the first time in it?
    bool Drawn(uint64_t now) {
      if (frame == now) return false;
      before = frame;
      frame = now;
      return true;
    }
    // A placed mesh's instances over a frame's draws: this frame's so far, those placed, the last frame's; a frame after
    // they changed places all its draws.
    uint64_t counted_frame = 0;
    uint32_t instances = 0;
    uint32_t placed = 0;
    uint32_t last_instances = 0;
    bool all_draws = false;
    // Its instances as the frame's trace went out, and whether the last traced frame drew none after that: its count at
    // the trace is then the frame's whole count.
    uint64_t traced_frame = 0;
    uint32_t traced_instances = 0;
    bool drawn_before_trace = false;
    bool may_blend = false;  // of SceneShader::blended_pixel_shaders, in a scene that has shown such draws
    uint32_t triangles = 0;
    bool placed_mesh = false;
    // A buffer of its draw destroyed since (ForgetGoneBuffers: a later mesh's at the same address has this key too), or its mask written or
    // let go of (KeepMasks): its next draw is captured again, over this one in the helper; `captured_again`: it was, for the next trace (Trace knows it anew then).
    bool gone = false;
    bool captured_again = false;
    // Gone by a write into its vertices or its mask alone, or for a texture of its materials: the same mesh in another shape, which all its
    // things take, the undrawn ones too [NV: dxvk-remix rtx_draw_call_cache.cpp:105-122, rtx_scene_manager.cpp:573-588: one bottom level by its indices, refitted].
    bool reshaped = false;
    uint32_t corners = 0;  // alpha-tested ones
    Mask mask;
    bool grass = false;
    uint64_t set_key = 0;  // its swaying copy's cluster set (cluster_meshes; 0: none)
    // Its last capture that went out: its frame, whether it was to replace this mesh in another shape, and the triangles before it.
    uint32_t captured_frame = 0;
    bool over_old = false;
    uint32_t triangles_before = 0;
#ifdef TWATTILA_HIT_MATERIALS
    rt_material::Surfaces::Held held;  // its materials
    uint64_t values_frame = 0;         // its corners' values were streamed beside a draw in this frame
    bool corners_before = false;       // held.corners before its last capture that went out
#endif
  };
  std::unordered_map<uint64_t, Known> known;
  // A still mesh that waits for room in the helper: it keeps its place while it is drawn [NV: dxvk-remix rtx_blas_build_budget.h:41-46,
  // .cpp:66-141]. `last_frame`: not written by a draw that has a grant. One that can't use it (no page for its mask is ready) then stands
  // behind the others at the next plan, as hers that was not drawn.
  struct Waiting {
    uint64_t first_frame = 0;
    uint64_t last_frame = 0;  // last drawn
    uint32_t triangles = 0;
    uint32_t corners = 0;      // alpha-tested ones
    uint64_t asked_frame = 0;  // captured again, its answer not here yet (0: not asked)
  };
  gtl::flat_hash_map<uint64_t, Waiting> waiting;
  gtl::flat_hash_set<uint64_t> granted;  // by the last plan
  // The meshes of SceneShader::cloth_by_picture: a cloth_table::Mask each, or CLOTH_ASKED while its picture's key is on its way. Beside `known`, whose entry each new capture wipes.
  static constexpr uint32_t CLOTH_ASKED = UINT32_MAX;
  gtl::flat_hash_map<uint64_t, uint32_t> cloth;
  // The still captures of the traces whose answer isn't here yet: the told room is without them [NV: RTXMG streaming.cpp:1206-1210].
  struct SentStills {
    uint32_t frame = 0;
    uint32_t meshes = 0;
    uint64_t triangles = 0;
    uint64_t corners = 0;
  };
  std::vector<SentStills> sent_stills;
  bool waiting_logged = false;
  ground_pieces::Scene ground;  // CaptureGround
  bool ground_lost_logged = false;
  uint32_t room_refused_frame = 0;  // the trace of the newest entry
  uint64_t room_drawn_before = 0;   // what was last drawn before this frame goes with the next trace (0: nothing)
  uint32_t room_cut_frame = 0;      // the last trace that let something go for room
  uint32_t room_cut = 0;            // TraceRequest::room_cut
  // The keys of `known` and `plants` by each vertex, index and constant buffer in them (no reference held: ForgetGoneBuffers).
  std::unordered_map<uint64_t, gtl::flat_hash_set<uint64_t>> mesh_buffers;
  uint32_t kept_frames = 0;  // TraceRequest::kept_frames
  // The frames the longest undrawn known meshes were last drawn in, or earlier (Update's last walk): the placed ones', the others'.
  uint64_t oldest_placed = 0;
  uint64_t oldest_other = 0;
  bool scene_gone = false;   // the next trace's kept_frames is 1
  bool keep_seen = false;    // Settings::keep_seen_casters with a host that keeps
  kept_casters::Kept kept;   // the last walk over the known meshes (Update)
  kept_casters::SceneReturn scene_return;
  size_t kept_cut_most = 0;  // the most meshes a limit let go in one walk since the last report
  // The masks' textures by their address: the version each had at its first capture, and whether the game wrote it after that. Such a mask
  // is alpha-tested alone for the rest of the scene, no micromap baked from it any more [RX dxvk_image.h:158-184,
  // rtx_opacity_micromap_manager.cpp:1518, :1740]; one filled before its first capture (a loading) is not.
  struct MaskWrites {
    uint32_t first_version = 0;
    bool rewritten = false;
  };
  std::unordered_map<ID3D11Resource*, MaskWrites> mask_writes;
  size_t rewritten_masks = 0;
  // A cut-off that lies in the game's constants (MaskLimit::registers), by MaskKey: they are on the GPU alone, so they are copied at the
  // mask's first draw and read two frames on or later, never waited for [OURS OP-239: RTXPT, Falcor 2 and Remix have it on the CPU].
  struct LimitRead {
    ComPtr<ID3D11Resource> texture;  // held: its address is the key's
    ComPtr<ID3D11Buffer> staging;
    uint64_t copied_frame = 0;
    uint64_t used_frame = 0;
    std::optional<CutOff> cut;
  };
  std::unordered_map<uint64_t, LimitRead> limit_reads;
  bool unknown_sampler_logged = false;
  bool border_mask_logged = false;
  // A static draw's short key (its shader, arguments, first vertex buffer and index buffer) and the full key it stood
  // for; ambiguous once it stood for two (instances told apart by their constants): Capture's fast path.
  struct ShortKey {
    uint64_t key = 0;
    bool ambiguous = false;
  };
  std::unordered_map<uint64_t, ShortKey> short_keys;
  // Host::object_engine: the things, by their mesh without its shape; this frame's new meshes' rows, each at its texel after its corners.
  object_places::Tracker things;
  struct BuildRows {
    uint32_t texel = 0;
    object_places::Rows rows = {};
    uint64_t geometry = 0;
    uint64_t mesh = 0;
    uint64_t capture = 0;  // Tracker::Captured's
    uint32_t first_vertex = 0;
    uint32_t vertices = 0;
  };
  std::vector<BuildRows> build_rows;
  std::vector<object_places::Rows> object_rows;
  // The bytes of the game's buffers each thing's mesh was captured from (OnIndexWrite).
  struct BufferRange {
    uintptr_t buffer = 0;
    uint64_t first_byte = 0;
    uint64_t end_byte = 0;
    bool indices = false;
  };
  gtl::flat_hash_map<uint64_t, std::vector<BufferRange>> mesh_ranges;
  object_places::Budget mesh_budget;
  std::chrono::steady_clock::time_point mesh_budget_time;
#ifdef TWATTILA_HIT_MATERIALS
  object_places::Budget values_budget;  // of the meshes that stand and get their corners' values
  std::chrono::steady_clock::time_point values_budget_time;
#endif
  Camera object_camera;  // the main view's in frame object_camera_frame
  uint64_t object_camera_frame = 0;
  uint32_t middles_told = 0;   // Log Details: boxes' middles beside the game's own, once
  bool things_left_out = false;  // said
  // Log Details' ten seconds of them (Update).
  struct ObjectReport {
    uint32_t read = 0;
    uint32_t moved = 0;
    uint32_t changed = 0;
    uint32_t alone = 0;
    uint32_t waited = 0;
    uint32_t shape_beside = 0;  // new shapes at a pivot where two or more stand
    uint32_t other_mesh = 0;    // shadow maps' things at a main view's thing's matrix with another mesh
    uint32_t empty = 0;         // meshes without a corner
    uint32_t emptied = 0;       // meshes taken for a sky (rt_skies): a hut round the camera at its first draw would be one, at all its places
    uint32_t written = 0;       // meshes whose buffers were written again
    object_places::Tracker::Gone gone;  // no_box: the last trace's
    std::unordered_map<uint32_t, uint32_t> not_read;     // draws by vertex shader
    std::unordered_map<uint32_t, uint32_t> after_trace;  // draws by vertex shader that came after the frame's trace
    std::unordered_set<uint64_t> view_places;  // this frame's
    uint64_t view_places_frame = 0;
  };
  ObjectReport object_report;
  // New static meshes captured per vertex shader since the last report (Update: every 10 s), the report's time (ATN
  // 2026-10-28: the helper's 16384 static records filled within a minute, 93 meshes in the scene).
  std::unordered_map<uint32_t, uint32_t> new_static;
  uint64_t new_static_time = 0;
  // The helper's status logged this long after the settings changed (each effect's GPU time as they are tried) or after
  // the helper's first status.
  uint64_t status_log_time = 0;
  // The last status line had no status from the helper: the line again once its first status comes (the 64-bit add-on
  // starts the helper a minute after the first settings, group G 2026-11-28: every log said 'no status' while rays ran).
  bool status_line_without_helper = false;
  // A trace point asked for a trace this session: the status line's reason while the helper has written no status yet
  // (R.U.S.E.'s line ended at ": " when its trace point never ran, 2026-11-16).
  bool trace_asked = false;
  std::unordered_map<uint32_t, std::vector<std::string>> new_static_examples;  // the last three each
  std::unordered_map<uint32_t, uint32_t> dynamic_buffers;  // draws captured every frame for their dynamic vertex buffers
  // The placed draws logged per vertex shader (their instancing and vertex buffers, the first two each; ATN 2026-10-28:
  // no tree shadows).
  std::unordered_map<uint32_t, uint32_t> logged_draws;
  // Log Details: the rows read back (Capture's ROWS_READS) and the draws among them worth a line, for faded draws and second-rows draws.
  std::array<std::array<uint32_t, 2>, 2> rows_reads = {};
  std::unordered_set<uint32_t> maskless_logged;  // vertex shaders whose mask has no page
  std::unordered_set<uint32_t> left_out_logged;  // shaders whose draws the capture can't take, each said once
  std::string grass_line;            // Log Details' last line about the grass meshes (said again when it changes)
  bool grass_layout_logged = false;  // the first read grass layout's formats said
  // OnIndexWrite's lines said (a session): two bits a kind of write (IndexWrite), one without a cluster set marked, one with.
  uint32_t index_writes_logged = 0;
  // The local lights the light draws had this frame and last; those this frame's trace took (their positions also in
  // objects.light_constants, b12) and whether it did.
  std::vector<LocalLight> lights_drawn;
  std::vector<LocalLight> lights_last;
  // The whole list: every torch of the last readback and those that left the view (kept_lights.hpp); the list as sent.
  kept_lights::LightHistory<LocalLight> light_history;
  std::vector<dlaa_bridge::RtLight> listed_lights;
  std::vector<std::array<float, 4>> lights;
  std::vector<std::array<float, 4>> light_colours;
  std::vector<uint8_t> light_kinds;
  // Trace's pick: each candidate's score with its place (kept between frames for its room).
  struct LightRank {
    float score = 0.f;
    uint32_t index = 0;
  };
  std::vector<LightRank> light_ranks;
  std::vector<uint32_t> lights_picked;  // the frame's list: places in lights_last (its room kept, as the workspace's)
  light_stacks::Workspace stack_workspace;
  bool lights_traced = false;
  // The traced frame has torches for the smoke's and the fog's light, whatever Torch and Fire Shadow Range leaves of them, or Smoke
  // Light's store or the fog march (AirKeepsTorches); `air_apart`: the row left some out, so smoke and dust read
  // objects.air_light_constants and the older fog pass `air_brightest` (Shared::rt_air_lights).
  bool air_lights = false;
  bool air_apart = false;
  std::vector<dlaa_bridge::RtLight> air_brightest;
  uint32_t helper_device = 0;             // the helper's ray tracing device (a new one: its scene empty)
  uint64_t wanted_tick = 0;               // when ray tracing was last on (GetTickCount64)
  uint64_t traced_tick = 0;               // when the helper last traced a frame (GetTickCount64)
  // 32-bit, after the helper let its scene go (a long alt-tab, a load over 10 s): the address space logged at the first
  // main-view capture after it (before the scene's new captures), after that frame's trace request, after that frame's
  // present callbacks (OnPresentAddressSpace: the fake fullscreen's apply among them) and at the next present: which step
  // takes room off the largest free block.
  bool address_space_capture = false;
  bool address_space_trace = false;
  uint64_t address_space_present = 0;  // the frame whose Update logs it (0: none)
  // The garbage triangles the helper left out (far off or stretched) as last read, the captures' vertex shaders by key
  // (since the last report) and what was left out since then by vertex shader (Update's report).
  uint32_t helper_left_out = 0;
  std::unordered_map<uint64_t, uint32_t> key_shaders;
  std::unordered_map<uint32_t, uint32_t> left_out_shaders;
  // Without Debug Log the first 10 s with garbage are still said once a start: a scene in other units than metres
  // (R.U.S.E.'s centimetres) went out whole without a sign.
  bool left_out_said = false;
  // Under Ray-Traced Shadows Only, one frame every 10 s: the pixel shaders reading the game's sun shadow map that are
  // not the patched sun draws (forward-lit grass and the like: lit everywhere, the map has no casters).
  uint64_t readers_frame = UINT64_MAX;
  bool timed = false;  // the cost report's clocks and GPU queries run (Log Details, a profile)
  std::unordered_set<uint32_t> sun_draw_shaders;
  std::unordered_set<uint32_t> reader_shaders;  // the forward passes given the rays' shadows (InstallShadowReaders)
  std::unordered_set<uint64_t> shadow_readers;  // pixel shader << 32 | its draw's vertex shader
  uint64_t traced_frame = UINT64_MAX;     // the frame the visibilities are from
  uint64_t opening_frame = UINT64_MAX;    // the frame whose draws were not captured, for the opening helper may still read the pieces
  uint64_t refused_frame = UINT64_MAX;    // the frame whose request the helper refused or was not asked while it opens, or `uncounted_frame`
  bool sets_wait = true;                  // from a new scene to its first traced frame without one: its draws keep the game's light (Trace)
  uint32_t sets_wait_frames = 0;          // its traced frames so far
  bool masks_wait = false;                // hit_textures' MasksOnTheirWay or `sets_wait` at the present: this frame's draws keep the game's light
  uint64_t uncounted_frame = UINT64_MAX;  // the frame the helper traced in such a wait: it knows its scene, its picture is not used
  uint64_t occlusion_frame = UINT64_MAX;  // the frame `occlusion` was made in
  uint64_t sun_frame = UINT64_MAX;        // the frame the sun was written in
  uint64_t sun_drawn_frame = UINT64_MAX;  // the last frame the game drew its sun, also without the bridge (RaysShadowTheSun)
  bool sun_shadowless = false;            // that sun has no shadow map (light_bounce::SunDraw::shadowless, the in-game shadows off)
  uint64_t map_named_frame = UINT64_MAX;  // the frame whose sun draw named another shadow map than the last: its casters were drawn
  uint64_t combined_frame = UINT64_MAX;   // the frame `combined` was made in
  uint64_t ambient_frame = UINT64_MAX;    // the frame an ambient occlusion pass took the traced ambient visibility
  uint64_t trace_left_frame = UINT64_MAX;  // the frame whose ambient occlusion pass left the trace to the first sun draw
  uint64_t debug_ambient_frame = UINT64_MAX;  // the frame the game's AO pass drew into objects.debug_ambient
  float debug_ambient_mapping = 1.f;          // where its sun draws read it (KeepDebugAmbient), against a pixel's share of the picture
  // The frame the sun texture's texels 10 to 13 were written in (OnFogDraw). A whole frame without a fog draw: Trace takes their
  // mark away, so a reader asks the mark, never the age.
  uint64_t fog_numbers_frame = UINT64_MAX;
  uint64_t smoke_light_frame = UINT64_MAX;  // the frame whose trace asked for the store of light for smoke and may count on a part of it
  bool smoke_torches_real = false;          // the torches it asked for were real ones, and the first request since they are or are not
  uint32_t smoke_torches_since = 0;
  uint64_t fog_march_frame = UINT64_MAX;    // the frame whose trace counts and asked for the fog march
  uint64_t bounced_frame = UINT64_MAX;    // the frame the Light Bounce was traced (a texel each `bounce_scale` pixels)
  UINT bounce_scale = 1;
  float bounce_strength = 0.f;            // what its draw puts it on with (torch_pair::SunDraw::strength)
  std::array<UINT, 2> bounce_size = {};   // its texels (a keep needs the same with the same scale: TraceLightBounce)
  bool bounced_plain = false;             // it holds no light that the game draws itself in a missed frame: no paths' sky
  bool bounce_sh_asked = false;           // this frame's request asked RT_SCENE_BOUNCE_SH
  bool bounce_resolved = false;           // the last rays' bounce is in objects.resolved_bounce, not in the caller's `traced`
  uint64_t held_history_frame = UINT64_MAX;  // the frame that shows the caller's history though the bounce is there (TraceLightBounce)
  // The Light Bounce's calls (its caller's resolves) since the last that gave it the paths' sky (traced with
  // RT_PATH_AMBIENT, or kept); none (UINT64_MAX) while the caller's history holds no sky (made again: TraceLightBounce
  // `held`). Calls, not presents: the history only moves at a resolve.
  uint64_t plain_resolves = UINT64_MAX;
  // The Light Bounce's last call, traced or not, and its texels and scale: a held bounce shows that call's history.
  uint64_t bounce_call_frame = UINT64_MAX;
  std::array<UINT, 3> bounce_call_layout = {};
  // The last frame whose Light Bounce took the rays' bounce: traced, or kept (TraceLightBounce, PATHS_KEPT_FRAMES).
  uint64_t applied_bounce_frame = UINT64_MAX;
  uint64_t reflected_frame = UINT64_MAX;  // the frame the reflections were asked for
  bool reflected = false;                 // and whether they were traced
  bool water_traced = false;              // the water's from its own depth and normal (the guides and positions again)
  bool water_traced_logged = false;       // water_traced as last logged (with `reflected`)
  bool reflect_whole = false;             // whether they were asked for whole (Host::environment_copy)
  bool reflect_whole_logged = false;      // as last logged (with `reflected`)
  uint32_t environment_count = 0;         // the cube's copies (Shared::rt_environment_count)
  uint32_t environment_side = 0;          // the last copy's side, and whether it is an HDR picture
  bool environment_hdr = false;
  std::array<uint32_t, 2> sky_cube_refused = {UINT32_MAX, 0};  // the last cube not taken for Sky Light, its side and format, as logged
  uint64_t fog_sky_frame = UINT64_MAX;    // the frame the fog's cube was copied in (CopyFogCube), `fog_sky_size` a side
  uint32_t fog_sky_size = 0;
  uint64_t fog_sky_drawn_frame = UINT64_MAX;  // the last frame whose fog draw read a cube, kept as objects.fog_sky_faces (OnFogDraw)
  bool fog_sky_logged = false;
  SkyCover sky_cover;
  bool sky_cover_logged = false;
  std::chrono::steady_clock::time_point sky_cover_missing = {};  // a battle's fog, and no cover for its sky: since then
  std::string_view whole_missing;         // what the last frame's whole reflections lacked, as logged
  bool light_copy_logged = false;
  bool ground_missing_logged = false;
  bool light_missing_logged = false;
  // Path-Traced Ambient: on once the paths ran PATH_AMBIENT_FRAMES in a row with the game's ambient (the helper learns
  // the scale from its ambient cube to the screen's light meanwhile), the paths' frames so far.
  bool path_ambient_on = false;
  uint32_t path_frames = 0;
  // PathsReplaceAmbientNow's answer: taken at the present (Update), turned on by the Light Bounce's trace for the draws
  // after it unless that bounce is held (TraceLightBounce).
  bool paths_replace = false;

#if defined(RENODX_TW_TRACED_GI_FORM)
  // Our AO on the game's ambient (rt_scene.hpp OnMultiBounceDraw): its t51 texel (0, 1) and the device it was asked of. Not in
  // `objects`: it is drawn with no ray row on too.
  ComPtr<ID3D11ShaderResourceView> ambient_kept;
  ComPtr<ID3D11Device> ambient_kept_device;
  // A torch's draw without AO (rt_scene.hpp OnTorchAmbientDraw), with and without the rays: a texel of 1 and its sampler.
  ComPtr<ID3D11ShaderResourceView> torch_open;
  ComPtr<ID3D11SamplerState> torch_open_sampler;
  ComPtr<ID3D11Device> torch_open_device;
#endif
  ComPtr<ID3D11Buffer> ambient_game_lighting;  // the game's, put back after the draw at ambient_slot
  UINT ambient_slot = 0;
  PositionConstants positions = {};       // the trace's positions pass's (the reflection pass runs it again for the water)
  std::array<float, 4> eye = {};          // the eye those places are from, w 1 (the requests' rt_eye); 0: the map's origin
  bool faces_drawn = false;               // that pass read the drawn faces: a sprite soldier's pixel is marked (RT_SCENE_SPRITES_EVERY_RAY)
  std::array<float, 4> drawn_jitter = {};  // with it, the requests' rt_jitter
  ComPtr<ID3D11ShaderResourceView> game_ao;  // the AO it was made from, null: none bound (compared only; to the present: Update)
  std::array<UINT, 2> traced_size = {};   // the render size traced
  std::array<float, 16> traced_view_projection = {};  // its camera's (the ray-traced Light Bounce's)
  std::array<float, 2> traced_jitter = {};            // its camera's, pixels, x right, y down
  std::array<float, 3> traced_position = {};          // its camera's place
  bool camera_moving = false;                         // it moved at the last trace: every placed mesh is placed every frame
  int logged_bounce = 0;  // the ray-traced Light Bounce's last state, as logged: 0 screen-space, 1 kept, 2 traced
  // The diffuse maps of the meshes the game alpha-tests (InstallCutOuts): each carries this number (CUT_OUT_TEXTURE), so the
  // note goes with its texture (kept by address here, another texture made there was cut out by mistake); how many do.
  uint32_t cut_out_scene = 1;
  size_t cut_out_textures = 0;
  DeviceObjects objects;
  // The depth-stencil view Capture last tested this frame (held to the frame's end, any device's: no other view takes its
  // address) and its texture's description, read once a view (a view's texture never changes); `texture_2d` false: no 2D
  // texture.
  struct DepthSeen {
    ComPtr<ID3D11DepthStencilView> view;
    D3D11_TEXTURE2D_DESC desc = {};
    bool texture_2d = false;
  };
  DepthSeen depth_seen;
  uint64_t last_key = 0;  // the last Capture's scene key (CaptureReplayed's answer)
};

static Runtime runtime;
// Whether the Light Bounce's passes show ResolvedBounce (rt_scene.hpp Install, Attila 64 alone): RT_SCENE_BOUNCE_SH is asked
// only for them.
static bool resolved_bounce_shown = false;
// The addon's (Install), kept while installed.
static std::span<const SceneShader> scene_shaders;
static std::span<const uint32_t> cut_out_pixel_shaders;  // sorted
static uint32_t cut_out_shadow_shader = 0u;                // the shadow pass's that alpha-tests (InstallCutOuts)
static std::span<const PixelMask> cut_out_masks;  // sorted by pixel shader (SceneShader::clip_cut_outs)
static Host host;
// Far Water From Waves (Settings::far_water; its host sets it): the river's waves stand in the bridge's rt_water_lobe for `frame`.
static bool (*water_lobe_written)(uint64_t frame) = nullptr;
// Where the game's lighting buffer holds its sun colour, the paths' sun light with Path-Traced Ambient (rt_scene.hpp
// InstallSunDraws; 0: none).
static UINT sun_colour = 0;
// A WriteSun host gave the sun's light (texel 2) too: the paths' sun light with Path-Traced Ambient, as sun_colour's.
static std::atomic_bool sun_light_written = false;
// The code of the scene shaders without a capture version, as the game made them (every vertex shader with
// host.scene_draw; runtime.mutex), and those with bone inputs (BLENDINDICES: skinned, captured every frame).
static std::unordered_map<uint32_t, std::vector<uint8_t>> game_code;
// game_code's key of each vertex shader object (runtime.mutex). A shader the add-on replaced as the game made it comes to init_pipeline
// with the replacement's bytes, its draws with the game's hash (utils/pipeline.hpp): found by the bound object. Read with host.scene_draw
// alone: only there every new vertex shader is noted, so an address that comes back never names the one before.
static std::unordered_map<uint64_t, uint32_t> vertex_shader_code;
// Smoke Shadows' particle shaders (InstallSmokeShadows; empty: none): the vertex shaders (their code kept) and the lit
// pixel shaders their smoke is drawn with.
static std::span<const SmokeVertexShader> smoke_vertex_shaders;
static std::span<const SmokePixelShader> smoke_pixel_shaders;
static std::unordered_map<uint32_t, bool> skinned_code;
// Each pixel shader's coverage (pixel_coverage.hpp), by the native shader (ReShade's pipeline handle), for SceneCoverage.
// Its own lock, never runtime.mutex: destroy_pipeline (OnDestroyPipeline) also fires inside the D3D11 calls CaptureDraw
// makes under runtime.mutex (D3D11 deletes a released shader at a later draw), and a second lock of runtime.mutex on that
// thread threw (Expeditions' first rays, 2026-11-15).
static std::shared_mutex pixel_coverage_mutex;
static std::unordered_map<uint64_t, PixelCoverage> pixel_coverage;
// The game's input layouts placed grass can be read by, by their handle (OnInitGrassLayout): PrepareClusterSet's.
struct GrassLayouts {
  std::shared_mutex mutex;
  std::unordered_map<uint64_t, GrassLayout> known;
};
static GrassLayouts grass_layouts;
static bool grass_layouts_registered = false;  // a listed shader is placed grass (InstallScene)
// The samplers of each pixel shader (SamplersOf), as pixel_coverage: for MaskAddressModes.
static std::unordered_map<uint64_t, std::vector<std::array<uint8_t, 2>>> pixel_samplers;
static std::atomic_bool bodies_wanted = false;  // the last trace's helper asks which body is which (dlaa_bridge.h RT_DI_OK_BODIES)
static bool clip_captures = false;  // the scene shaders stream out their SV_Position
static bool world_captures = false;  // and some are placed (or SceneShader::cascade_world, or sun cards): those in world space (WORLD_BASE)
// The units' part of a frame's vertices (with a world part the clip-space texels end at WORLD_BASE): a quarter stays for the
// ground and the walls.
inline UINT MaxUnitVertices() { return (world_captures ? WORLD_BASE : MAX_DYNAMIC_VERTICES) / 4 * 3; }
static bool cascade_captures = false;  // some capture the cascades' draws, with the camera of the last main-view draw before them
// Either effect on (else every callback returns at once).
static std::atomic_bool active = false;
// Whether the last captured draw came behind its frame's trace (SceneShader::blended_pixel_shaders) and the next trace's scene has it (see_through.hpp
// asks behind each such draw, under another lock than runtime.mutex).
static std::atomic_bool late_draw_in_rays = false;
// This frame's reflection pass had all the whole reflections need: the next frame's lobe and marks are theirs (rt_scene.hpp SettingsOf
// reads it before Update clears it).
static std::atomic_bool whole_ready = false;
// NVIDIA's Sky Light is asked and the last Light Bounce had no sky cube for it: Game's Look in its place (the page's note).
static std::atomic_bool sky_picture_missing = false;
// The whole list is asked: the light readback turns at the trace too (rt_scene.hpp TurnLightRingBeforeTrace).
static std::atomic_bool all_lights_wanted = false;
// The settings ask for real torches (Update); TorchReal says whether they are.
static std::atomic_bool torch_real_wanted = false;

// The torches' light goes to NVIDIA's NRD (Update: no Ray Reconstruction, the torches asked, and the helper has not said it can not).
static std::atomic_bool torch_pair_wanted = false;

inline bool TorchPairAsked() {
  return torch_pair_wanted.load(std::memory_order_relaxed) && !dlaa_bridge::bridge.reconstructing && dlaa_bridge::bridge.options.torch_di;
}

// A denoiser in the helper takes the torches' raw light: without one their few rays are only noise.
inline bool TorchesDenoised() { return dlaa_bridge::bridge.reconstructing || TorchPairAsked(); }

// Whether the torches are real lights: the settings, their denoiser and the set's textures alone, never one frame's ask, so the
// form does not change with what is in view.
inline bool TorchReal() {
  return torch_real_wanted.load(std::memory_order_relaxed) && TorchesDenoised() && dlaa_bridge::bridge.options.torch_di;
}

// Whether real torches shine by NVIDIA's GGX (tw_point_light.hlsli TwPointLightNvidiaShine). RENODX_TW_TEST_TORCH_SHINE=game (tests; the
// helper reads it too): by the game's lobe.
inline bool TorchShines() {
  static const bool game = [] {
    std::array<char, 8> value = {};
    return GetEnvironmentVariableA("RENODX_TW_TEST_TORCH_SHINE", value.data(), static_cast<DWORD>(value.size())) != 0
           && std::string_view(value.data()) == "game";
  }();
  return !game;
}

// Whether the rays of the Light Bounce (ReSTIR PT's too) or of the reflections meet the smoke (dlaa_helper/rt_smoke_rays.hlsli SmokeAlong).
inline bool SmokeInPaths(const Settings& settings) { return (settings.light_bounce && settings.path_tracing) || settings.reflections; }

// Whether the sun's share is stored for the smoke: with the rays' sun, and without it for the fog before a puff (rt_smoke_fog.hlsli: the fog
// behind it has the rays' shadow then) and for the smoke that such a ray meets, or they would stand in full sun behind a wall [NV: RTX
// Remix's store always runs, dxvk-remix a437ee8 rtx_global_volumetrics.cpp:869-871]. The puffs themselves read it whenever it is there.
inline bool StoresSmokeSun(const Settings& settings) {
  return settings.sun_shadows || settings.fog_shadows || (settings.smoke_cards && SmokeInPaths(settings));
}

// Whether smoke gets the store of torch light in space: the set makes its arrays (Configure) and each trace asks for it. Not
// without the torches. With Torch Light at Real the helper lights it out of the light cells [NV: dxvk-remix a437ee8
// rtx_global_volumetrics.cpp:717-771], and it holds the torches' whole light.
inline bool StoresSmokeLight(const Settings& settings) {
  return settings.smoke_light != 0 && settings.light_glow > 0.f && settings.local_lights;
}
// Whether the fog march adds the torches' light to the fog.
inline bool MarchesTorches(const Settings& settings) {
  return settings.fog_shadows && settings.fog_light && settings.light_glow > 0.f && settings.local_lights;
}
// The air then needs every torch, whatever the surfaces take: the list is kept, b9 written in a frame that draws no torch, and sent.
inline bool AirKeepsTorches(const Settings& settings) { return StoresSmokeLight(settings) || MarchesTorches(settings); }

// The torches' whole list is there for every pick (bridge RT_LIST_WHOLE): ReSTIR PT in the hybrid, `all_lights`, or
// where the rays trace no torch shadows and the paths alone ask the torches. Else it is the smoke's alone (RT_LIST_SMOKE), or none is
// kept.
inline bool ListedWhole(const Settings& settings) {
  return settings.bounce_pt_full || (settings.local_lights ? settings.all_lights : settings.lights_collected);
}

// Whether the torches' picks can come from the tiles' lists: only there does a pixel's count of torches decide between the memory and the game's
// own light, and the trace needs the cloth's marks for it (dlaa_helper rt_lights_pixel.hlsli `sheet`). With the whole list asked too: the
// helper falls back to them in a frame whose whole list or its cells have no room (rt_d3d12.hpp `lights_all`), known there alone.
inline bool TilesPickTorches(const Settings& settings) { return settings.torch_di && settings.local_lights; }

inline float RangeScale() {
  return (frame_history::campaign_frames.load(std::memory_order_relaxed) != 0 ? host.campaign_metre : 1.f);
}
// The same for the soldiers and horses in the rays' scene (Host::campaign_figure_metre): they stand far larger on the map than its
// houses, and how far one's shadow is seen goes by its own size. [OURS OP-494: RTX Remix's cut-off by the camera's distance takes its
// one scene scale (rtx_context.cpp:1577); no NVIDIA program has a world whose things stand at several scales.]
inline float FigureScale() {
  return (frame_history::campaign_frames.load(std::memory_order_relaxed) != 0 ? host.campaign_figure_metre : 1.f);
}

// b9's last row in a real frame (rt_local_lights.hlsli rt_light_real). Under the lock.
inline std::array<float, 4> RealLightRow() {
  return {runtime.settings.torch_brightness, runtime.settings.light_size * RangeScale(), 0.f, 0.f};
}

// b9 for a real torch's draw without lit bits. Under the lock.
inline ID3D11Buffer* RealLightConstants(ID3D11DeviceContext* native) {
  auto& objects = runtime.objects;
  const std::array<float, 4> row = RealLightRow();
  if (std::exchange(objects.real_light_row, row) != row) {
    LightConstants constants = {};
    constants[dlaa_bridge::RT_ALL_LIGHTS][3] = std::bit_cast<float>(LIGHT_WORDS_REAL | (TorchShines() ? LIGHT_WORDS_SHINE : 0u));
    constants.back() = row;
    // At a light draw the game's predicate can be on, and it skips an update too: this one is not asked for again.
    const PredicateOff predicate_off(native);
    native->UpdateSubresource(objects.real_light_constants.Get(), 0, nullptr, constants.data(), 0, 0);
  }
  return objects.real_light_constants.Get();
}
// The light draws' view of the frame, one value set by Update: (runtime.frame << 2) | whether the rays trace the local
// lights (settings.local_lights) << 1 | whether their torches are read (settings.lights_collected; `active` with both). 0 before
// the first Update.
static std::atomic_uint64_t light_frame = 0;
// ReSTIR PT runs at every pixel only: once the helper can not run it, the Light Bounce goes back to its rows and their resolution:
// ReSTIR GI at every pixel is four times the rays and the memory of Half. The whole mode with NRD too. Set by Trace, read by SettingsOf and
// Configure.
// [NV: dxvk-remix a437ee8 rtx_gpu_profile.cpp:224-233: a card with little memory starts one quality step lower. OURS OP-294: by the
// helper's answer while the game runs, for the game's own memory is in no number at the start.]
static std::atomic_bool bounce_pt_full = true;
// A cluster mesh holds one of the game's index buffers (runtime.index_buffer_sets not empty): else OnIndexWrite returns.
static std::atomic_bool index_buffers_held = false;
// Log Details on and no index buffer's Map logged yet (Update): else OnMapIndices returns (a Map a draw in some games).
static std::atomic_bool index_maps_logging = false;
// Log Details' saved row (rt_scene.hpp): OnMapIndices registered only when it was saved on at InstallScene (no callback a
// Map otherwise, for a line said once).
constexpr const char* LOG_DETAILS_KEY = "RayTracedDebugLog";
static bool index_maps_registered = false;
// Batched unit draws wait for their flush (runtime.batch_draws not empty): else FlushUnitCaptures and OnBatchTextureWritten return.
static std::atomic_bool batch_pending = false;
// Update's loading-screen test: the game in front (a test's own answer in its place).
static bool (*game_in_front)() = device_end::GameInFront;
// The address space's chain: set by a present's Update, logged by OnPresentAddressSpace once that present's other
// callbacks ran; whether that callback runs (the host registered it: the chain is armed only then).
static std::atomic_bool address_space_after_present = false;
static std::atomic_bool address_space_callback = false;
// rt_scene::AmbientReplaced's answer (AmbientReplacedNow), stored under runtime.mutex by every writer of what it reads
// (PublishAmbientReplaced): read without the lock (its lock, once a frame at present, was contended).
static std::atomic_bool ambient_replaced = false;

// The frame trace's census (PKG-C G6 + G7, ours: what R15 and a far-cascade skip would save): counted only in a traced
// frame (its callers test frame_trace::Tracing() first), written as MARK lines by Update at that frame's present and
// cleared. Atomics: the push_descriptors and shadow-map draw callbacks may come from any thread.
enum Census : uint8_t {
  CENSUS_CAPTURES,
  CENSUS_SHORT_HITS,
  CENSUS_SHORT_AMBIGUOUS,
  CENSUS_KNOWN,
  CENSUS_NEW_FIRST,
  CENSUS_NEW_AGAIN,
  CENSUS_PLACED,
  CENSUS_PLACED_IN_TURN,
  CENSUS_PLACED_RESTED,
  CENSUS_DYNAMIC,
  CENSUS_DYNAMIC_REDRAWN,
  CENSUS_CASCADE,
  CENSUS_LEFT_OUT,
  CENSUS_DESCRIBED,
  CENSUS_PUSH_SAMPLERS,
  CENSUS_PUSH_VIEWS,
  CENSUS_PUSH_OTHER,
  CENSUS_SUN_DRAWS,
  CENSUS_SUN_QUADRANT_0,
  CENSUS_SUN_QUADRANT_1,
  CENSUS_SUN_QUADRANT_2,
  CENSUS_SUN_QUADRANT_3,
  CENSUS_SUN_SKIPPED,
  CENSUS_SUN_KEPT,
  CENSUS_SUN_CUT_OUT,
  CENSUS_COUNT,
};
static std::array<std::atomic_uint32_t, CENSUS_COUNT> census = {};
// The sun's shadow map bound alone for drawing (OnBindTargets, in a traced frame).
static std::atomic_bool census_sun_map = false;
// Ray-Traced Shadows Only: the draws now go to the sun's shadow map and are skipped (rt_scene OnBindTargets' last bind;
// the render thread's).
static std::atomic_bool skipping_casters = false;
// The push_descriptors census listens while a trace is still to come (Update); false at a traced frame's end: its
// trace started at once (the on-demand marker) and its push_descriptors went uncounted.
static bool census_listening = false;

inline void Count(Census field) {
  census[field].fetch_add(1, std::memory_order_relaxed);
}

inline void OnCensusPushDescriptors(reshade::api::command_list*, reshade::api::shader_stage, reshade::api::pipeline_layout, uint32_t,
                                    const reshade::api::descriptor_table_update& update) {
  if (!frame_trace::Tracing()) return;
  switch (update.type) {
    case reshade::api::descriptor_type::sampler:
      Count(CENSUS_PUSH_SAMPLERS);
      break;
    case reshade::api::descriptor_type::sampler_with_resource_view:
    case reshade::api::descriptor_type::shader_resource_view:
    case reshade::api::descriptor_type::unordered_access_view:
    case reshade::api::descriptor_type::buffer_shader_resource_view:
    case reshade::api::descriptor_type::buffer_unordered_access_view:
      Count(CENSUS_PUSH_VIEWS);
      break;
    default:
      Count(CENSUS_PUSH_OTHER);
      break;
  }
}

// Nothing is captured or asked for on a card that can not trace rays, whatever a game's own Settings ask (Shogun 2, Ryse, R.U.S.E.).
inline bool Enabled() {
  return !dlaa_bridge::RaysRefused() && (RaysBesideSpecularOcclusion(runtime.settings) || runtime.settings.specular_occlusion);
}

// The rays' Light Bounce this frame or the last, traced or kept (applied_bounce_frame): Path-Traced Ambient's window
// (PathsReplaceAmbientNow) and Torch and Fire Light in the Light Bounce's (Trace). Under the lock.
inline bool RaysBounceLately() {
  return runtime.applied_bounce_frame != UINT64_MAX && runtime.applied_bounce_frame + 1 >= runtime.frame;
}

// Path-Traced Ambient takes the game's ambient out (rt_scene OnPathAmbientDraw, ao_skip GameSsaoOut, Ryse's and Shogun 2's
// hosts): the frame's answer from its present (Update: the row, the paths' warm-up, the rays' bounce this frame or the
// last), turned on by the Light Bounce's trace for the draws after it unless held (TraceLightBounce), off where no bounce of the
// rays can be shown after all (KeepGameAmbient). Under the lock.
inline bool PathsReplaceAmbientNow() {
  return runtime.paths_replace;
}

// The rays traced this frame or the last; the last alone not while this frame's picture will wait (masks_wait). Under the lock.
inline bool TracedLately() {
  return runtime.traced_frame == runtime.frame
         || (!runtime.masks_wait && runtime.traced_frame != UINT64_MAX && runtime.traced_frame + 1 >= runtime.frame);
}

// The rays' ambient visibility for this frame's draws: this frame's trace's, or the last's where this frame's failed
// (bridge.rt_ambient keeps it; not one made again since); null: neither, or the row off. Under the lock.
// [OURS: the last frame's AO, not reprojected, stands in for a missed trace. NVIDIA's samples trace in their own frame and
// never miss one; the helper can (busy, a request refused), and the game's AO in between would flicker. Never older than
// one frame: an older trace lies on moved geometry.]
inline ID3D11ShaderResourceView* TracedAmbient() {
  auto* const ambient = dlaa_bridge::bridge.rt_ambient.srv.Get();
  const bool stands = runtime.traced_frame == runtime.frame || (TracedLately() && ambient == runtime.objects.traced_ambient.Get());
  return (runtime.settings.ambient_occlusion && stands) ? ambient : nullptr;
}

// The one question for leaving the game's AO out (its pass writes white: AmbientReplaced; its SSAO chain skipped:
// ao_skip.hpp): the rays have an AO to draw in its place (TracedAmbient), or the paths take the game's ambient out
// (PathsReplaceAmbientNow; the row alone would leave the game's AO out through each warm-up while the game's ambient
// stays, no AO at all for PATH_AMBIENT_FRAMES: test/tw_ao_skip part 5). Under the lock.
inline bool AmbientReplacedNow() {
  return TracedAmbient() != nullptr || PathsReplaceAmbientNow();
}

// ambient_replaced from what AmbientReplacedNow reads, under the lock after each write of it: the settings, the frame
// and paths_replace (Update), traced_frame (Trace), TraceLightBounce's trace and KeepGameAmbient (paths_replace). The bridge's rt_ambient is
// made again after the frame's AO (Prepare, at the anti-aliasing's pass) and let go only with the rows off (Release): the
// next Update publishes it before its reader asks.
inline void PublishAmbientReplaced() {
  ambient_replaced.store(AmbientReplacedNow(), std::memory_order_release);
}

// This frame shows neither a new bounce of the rays nor their last one, which brings the paths' sky: the game's ambient light stays
// for its draws from here on. The next Update asks anew. Under the lock.
inline void KeepGameAmbient() {
  runtime.paths_replace = false;
  PublishAmbientReplaced();
}

// Fog shadows the only ray-traced effect, with Settings::cheap_fog_alone.
inline bool CheapFogAlone(const Settings& settings) {
  return settings.cheap_fog_alone && settings.fog_shadows
         && !(settings.sun_shadows || settings.ambient_occlusion || settings.light_bounce || settings.reflections || settings.specular_occlusion
              || settings.local_lights);
}

// Ray Reconstruction denoises the frame: the last evaluation's answer. Until the first one the choice of it stands for it
// (as Configure: not with the fog's shadows alone).
inline bool ReconstructionExpected(const Settings& settings) {
  return (dlaa_bridge::bridge.reconstruction_answered ? dlaa_bridge::bridge.reconstructing
                                                      : (settings.ray_reconstruction && !CheapFogAlone(settings)));
}

// The Denoiser at NRD is asked (RT_NRD) while Ray Reconstruction denoises nothing: a set's first traced frame under RR
// asks no NRD: its sun is hard, its ambient keeps the built-in history.
inline bool NrdAsked(const Settings& settings) { return settings.nrd && !ReconstructionExpected(settings); }

// Whether this frame's paths can start once more from the solid things the game draws after them (late_light.hpp): never while the
// paths' sky and the game's ambient light would both be on them (a held bounce, TraceLightBounce). Raw under Ray Reconstruction, which
// cleans the finished picture; under every other denoiser the helper gives that layer a REBLUR of its own [NV: RTXPT 303b408
// Sample.cpp:3598-3633]. Not in the frames in which the one hands over to the other: that denoiser would be made for them alone. Under the lock.
inline bool LateBounceNow() {
  const auto& bridge = dlaa_bridge::bridge;
  return runtime.bounced_frame == runtime.frame && runtime.settings.path_tracing && runtime.path_ambient_on == runtime.paths_replace
         && (bridge.reconstructing ? !bridge.nrd_ask_bounce : !ReconstructionExpected(runtime.settings));
}

// Whether this frame's reflections can start once more from the solid things the game draws after them (late_light.hpp): the whole form
// alone, raw under Ray Reconstruction. Every other denoiser cleans the ground's reflections before the game puts them on, and this layer
// has none of its own yet: there the things keep the game's environment. Under the lock.
inline bool LateReflectionNow() {
  const auto& bridge = dlaa_bridge::bridge;
  return runtime.settings.reflections && runtime.reflected_frame == runtime.frame && runtime.reflected && runtime.reflect_whole && bridge.reconstructing
         && !bridge.nrd_ask_reflections && runtime.eye[3] != 0.f;
}

// Whether this frame's path-traced torches can light the solid things the game draws after them (late_light.hpp): once its DI request went
// out, raw under Ray Reconstruction. Under NRD the ground's torches share the paths' denoiser and this layer has none for them yet: there
// the things keep the game's look, which has no torch light on them. Under the lock.
inline bool LateTorchesNow() {
  return runtime.di_frame == runtime.frame && runtime.di_requested_frame == runtime.frame && runtime.di_nrd_frame != runtime.frame
         && dlaa_bridge::bridge.reconstructing;
}

// The sun's soft shadows at Built-in: SIGMA too, without history (the helper decides, rt_d3d12.hpp), so the trace reads the guides for it.
// `reconstructed`: Ray Reconstruction denoises the frame.
inline bool BuiltInSoftSun(const Settings& settings, bool reconstructed) {
  return !settings.nrd && !reconstructed && settings.sun_shadows && settings.sun_softness > 0.01f;
}

// The helper said that the denoiser of the torches' and the paths' light together can not be made. Under the lock.
inline bool PairRefused() {
  return dlaa_bridge::bridge.shared != nullptr && (dlaa_bridge::bridge.shared->rt_nrd_off & dlaa_bridge::RT_NRD_OFF_PAIR) != 0u;
}

// The frame asks the unified mode (ReSTIR PT): Ray Reconstruction denoises it, or without it NVIDIA's NRD [NV: RTXDI FullSample
// SceneRenderer.cpp:890-898, its REBLUR]. Under the lock.
inline bool UnifiedAsked() {
  const auto& bridge = dlaa_bridge::bridge;
  return runtime.settings.unified && runtime.settings.path_tracing
         && (bridge.reconstructing ? !bridge.nrd_ask_bounce : (bridge.nrd_ask_bounce && !PairRefused()));
}

// This battle's Light Bounces ask ReSTIR PT, or will once Ray Reconstruction has answered: said from its first trace on (R-2987), where
// UnifiedAsked has no answer yet and no Light Bounce has asked. Under the lock.
inline bool UnifiedExpected() {
  return runtime.settings.bounce_pt
         || (runtime.settings.unified && runtime.settings.path_tracing && !dlaa_bridge::bridge.reconstruction_answered && ReconstructionExpected(runtime.settings));
}

// This frame's DI request, under the lock: NRD's as its trace's was. `before_bounce`: the Light Bounce's request goes out next.
inline bool RequestDi(ID3D11DeviceContext* native, dlaa_bridge::DiRequest request, bool before_bounce) {
  const CpuTime requested(runtime.timed ? &runtime.costs.di_request_ticks : nullptr);
  if (request.di_flags != 0u && runtime.di_nrd_frame == runtime.frame) {
    request.di_flags |= dlaa_bridge::RT_DI_NRD | (before_bounce ? dlaa_bridge::RT_DI_BEFORE_BOUNCE : 0u);
  }
  runtime.di_requested_frame = runtime.frame;
  return dlaa_bridge::TraceDi(native, request);
}

// The path-traced Light Bounce shares its samples over the frames and between pixels (ReSTIR GI, bridge RT_PATH_REUSE).
// `reconstructed`: Ray Reconstruction denoises it; it then takes every pixel's own paths alone, as RTXPT [NV: RTXPT 1.9.0
// Rtxpt\SampleUI.h:163, :345 DisableReSTIRsWithDLSSRR, on by default], for less noise after it and more of the light in big
// battles (R-2614). ReSTIR PT brings its own reuse (where it can not run the helper leaves the bit out: rt_d3d12.hpp pt_alone), and
// Reflection Reuse reads the shared samples.
// Its three quarters of the pixels (SampleUI.h:165, :231) and its first directions from low-discrepancy numbers (SampleUI.h:241) are
// Settings::preset_paths.
inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {
  return !reconstructed || unified || (settings.reflections && settings.reflection_reuse);
}

// Whether the rays' AO spreads its rays round the G-buffer's normal without NRD: Half Resolution (NVIDIA) and, in 64-bit Attila, Every pixel
// under Ray Reconstruction [NV: RTXPT 1.9.0 RTAOTrace.hlsl:66].
inline bool AoTakesNormal(const Settings& settings, bool reconstructed) {
#if defined(RENODX_TW_TRACED_GI_FORM)
  return settings.ambient_occlusion && (settings.ambient_half || reconstructed);
#else
  (void)reconstructed;
  return settings.ambient_occlusion && settings.ambient_half;
#endif
}

// Whether the trace request reads this frame's G-buffer normal: the AO's rays without NRD (AoTakesNormal),
// and with NRD (`nrd`) the normal its rays are spread around and its denoisers read [NV: NRD-Sample TraceOpaque.cs.hlsl:518, sandbox 515d0d5],
// for the AO, the sun and the path-traced Light Bounce's SH mode; for the sun at Built-in too (BuiltInSoftSun's `reconstructed`).
// AMD FSR Ray Regeneration reads the guides for every signal, the rays' Light Bounce too
// [AMD: ffx_denoiser.h ffxDispatchDescDenoiser: normals, specularAlbedo, diffuseAlbedo].
inline bool TraceReadsNormals(const Settings& settings, bool nrd, bool reconstructed) {
  return AoTakesNormal(settings, reconstructed) || BuiltInSoftSun(settings, reconstructed)
         || (nrd && (settings.ambient_occlusion || settings.sun_shadows || (settings.light_bounce && (settings.path_tracing || settings.ray_regeneration))));
}

// Whether it reads this frame's G-buffer guides, written before it (Host::trace_guides or guides_before_trace; anti_aliasing's
// Settings::trace_guides makes and allows them): for that normal; for the cloth's mark, which the torches picked from the tiles' lists
// (TilesPickTorches) and the sun's light through it read (no decal changes it); and for Coloured Shadows, which look a cloth's colour up in the last frame's guides (rt_sun.hlsli
// ThinColour): in new ones where the last frame's were rewritten for Ray Reconstruction (Settings::guides_rewritten).
inline bool TraceTakesGuides(const Settings& settings, bool nrd, bool reconstructed) {
  return TraceReadsNormals(settings, nrd, reconstructed) || TilesPickTorches(settings) || settings.sun_through_sheets
         || (settings.coloured_shadows && settings.guides_rewritten);
}

// A mesh in the scene drawn this frame (its key), for the helper. Past RT_DRAWN the helper is not told: it takes those
// meshes as not drawn (rt_d3d12.hpp's drawn_frame). runtime.mutex held.
inline void AddDrawn(uint64_t key) {
  if (runtime.drawn.size() < dlaa_bridge::RT_DRAWN) {
    runtime.drawn.push_back(key);
  } else if (!std::exchange(runtime.drawn_full_logged, true)) {
    renodx::utils::log::w(std::format("[Total War] Ray tracing: more than {} meshes drawn in one frame: the shadows of those past it may flicker (said once).",
                                      dlaa_bridge::RT_DRAWN));
  }
}

// The frame's captures come to no trace (refused, or none was asked): no answer comes for those that waited for room.
// Host::object_engine: one over a gone mesh leaves the old shape in the helper, and its things are the new one's: not known any more. A
// reshaped one is still theirs [NV: dxvk-remix rtx_scene_manager.cpp:589-601, a rejected draw leaves the entry there is;
// rtx_accel_manager.cpp:1291-1294, the change is built later], but for one the helper never had [NV: rtx_scene_manager.cpp:1968-1984, a new
// entry goes]. runtime.mutex held.
inline void ForgetLostCaptures() {
  if (!runtime.waiting.empty()) {
    for (const uint64_t key : runtime.captured_keys) {
      if (const auto waiting = runtime.waiting.find(key); waiting != runtime.waiting.end()) {
        waiting->second.asked_frame = 0;
      }
    }
  }
  if (host.object_engine == nullptr) return;
  for (const uint64_t key : runtime.captured_keys) {
    if (const auto known = runtime.known.find(key); known != runtime.known.end() && known->second.gone && (!known->second.reshaped || known->second.triangles == 0)) {
      runtime.known.erase(known);
    }
  }
}

// With the known meshes: no cloth and no piece of ground is known, and nobody waits for room any more [NV: dxvk-remix
// rtx_blas_build_budget.cpp:101-106]. runtime.mutex held.
inline void ForgetWaiting() {
  runtime.ground = {};
  runtime.cloth.clear();
  runtime.waiting.clear();
  runtime.granted.clear();
  runtime.sent_stills.clear();
  runtime.waiting_logged = false;
  runtime.room_refused_frame = 0;
  runtime.room_drawn_before = 0;
  runtime.room_cut_frame = 0;
  runtime.room_cut = 0;
}

// A still mesh that would be captured now: does it wait? As long as one waits for room in the helper, each new one takes its place in the
// list, too, and comes in with a plan's grant [NV: dxvk-remix rtx_blas_build_budget.cpp:66-99 admit: what has no grant asks].
// `frame`: whose trace would take it. runtime.mutex held.
inline bool WaitsForRoom(uint64_t frame, uint64_t key, uint32_t triangles, uint32_t corners) {
  if (runtime.waiting.empty() || runtime.granted.contains(key)) return false;
  auto& mesh = runtime.waiting.try_emplace(key, Runtime::Waiting{.first_frame = frame}).first->second;
  mesh.last_frame = frame;
  mesh.triangles = triangles;
  mesh.corners = corners;
  return true;
}

// The frame's captures and all that goes with them: a trace has sent them, or none will. runtime.mutex held.
inline void ClearCaptures() {
#ifdef TWATTILA_HIT_MATERIALS
  rt_material::surfaces.EndFrame();
#endif
  runtime.size_captures = 0;
  runtime.captures.clear();
  runtime.capture_bodies.clear();
  runtime.captured_keys.clear();
  runtime.build_rows.clear();
  runtime.pass_mesh_captures.clear();
  runtime.pass_mesh_draws.clear();
  runtime.uv_scales.clear();
  runtime.world_uvs.clear();
  runtime.masks.clear();
  runtime.capture_rows.clear();
  runtime.captured_vertices = 0;
  runtime.world_vertices = WORLD_BASE;
  runtime.tessellated_draws = 0;
  runtime.drawn.clear();
  runtime.placements.clear();
  runtime.blended_meshes.clear();
  runtime.placement_bodies.clear();
  runtime.compact.clear();
  runtime.compact_cutoffs.clear();
  runtime.compact_rows.clear();
  runtime.compact_bodies.clear();
  runtime.new_sets.clear();
  runtime.new_set_bytes = 0;
  if (host.corner_pieces) dlaa_bridge::bridge.pieces.Rewind();
}

// Batched unit draws whose corners are made, or never will be.
inline void ClearBatch() {
  runtime.batch_draws.clear();
  runtime.batch_mesh_texels = 0;
  runtime.batch_instances = 0;
  batch_pending.store(false, std::memory_order_relaxed);
}

// Host::corner_pieces: the helper reads the shared pieces right, the corners and rows go there.
inline bool InPieces() { return host.corner_pieces && dlaa_bridge::bridge.pieces.Asked() == rt_pieces::Pieces::Word::GOOD; }
// Whether it does is not known yet: no draw is captured, the scene requests ask.
inline bool PiecesUntold() {
  return host.corner_pieces && dlaa_bridge::bridge.pieces.Asked() != rt_pieces::Pieces::Word::GOOD
         && dlaa_bridge::bridge.pieces.Asked() != rt_pieces::Pieces::Word::REFUSED;
}
// The rows of the shared vertex texture that the set is made with (dlaa_bridge PrepareOptions::vertex_rows): none while the pieces are asked
// for or serve, the smoke's squares alone where the helper does not read a buffer that a shader wrote.
inline uint32_t VertexRows() {
  if (PiecesUntold()) return 0;
  if (!InPieces()) return dlaa_bridge::RT_TRANSFER_HEIGHT;
  return dlaa_bridge::bridge.pieces.SmokeGood() ? 0 : (rt_pieces::SMOKE_CORNERS / dlaa_bridge::RT_TRANSFER_WIDTH);
}
// The buffer that a place of the frame's corners lies in, its corner there (place & RT_PIECE_CORNER): a piece, or the captured one.
inline ID3D11Buffer* CornersBuffer(uint32_t place) {
  return InPieces() ? dlaa_bridge::bridge.pieces.At(place).buffer.Get() : runtime.objects.captured.Get();
}
// The set went in the middle of a frame and the pieces with it (dlaa_bridge.hpp Release): what the frame has streamed lies nowhere any more.
// Before anything looks at the frame's captures. runtime.mutex held.
inline void DropGoneCaptures() {
  const uint32_t emptied = dlaa_bridge::bridge.pieces.Emptied();
  if (std::exchange(runtime.pieces_emptied, emptied) == emptied) return;
  runtime.refused_frame = runtime.frame;  // the rest of the frame alone would be a scene with holes
  ForgetLostCaptures();
  ClearCaptures();
  ClearBatch();
}

// The resources destroyed since the last ForgetGoneBuffers, on any thread. A lock of its own: a final Release under
// runtime.mutex destroys one too (Capture).
struct GoneBuffers {
  std::shared_mutex mutex;
  std::vector<uint64_t> handles;
};
static GoneBuffers gone_buffers;
static std::atomic_bool buffers_gone = false;
// Ray-Traced Shadows Only: the sun draws' shadow map (a square depth texture of theirs, 1024 and up; rt_scene.hpp OnSunDraw), 0: not known.
static std::atomic<uint64_t> shadow_map = 0;

// [OFFICIAL: ReShade examples/09-depth/generic_depth_addon.cpp on_destroy_resource: what is kept by a resource's address goes with it.]
inline void OnDestroyMeshBuffer(reshade::api::device*, reshade::api::resource resource) {
  // The casters of the map the game makes next are drawn until a sun draw has named it.
  uint64_t gone = resource.handle;
  shadow_map.compare_exchange_strong(gone, 0, std::memory_order_relaxed);
  const std::unique_lock lock(gone_buffers.mutex);
  gone_buffers.handles.push_back(resource.handle);
  buffers_gone.store(true, std::memory_order_release);
}

// Before a look-up in runtime.known or runtime.plants (no pointer into them held): the meshes of the buffers destroyed since the
// last one are no longer known. Under the lock.
inline void ForgetGoneBuffers() {
  if (!buffers_gone.load(std::memory_order_acquire)) return;
  std::vector<uint64_t> handles;
  {
    const std::unique_lock lock(gone_buffers.mutex);
    handles.swap(gone_buffers.handles);
    buffers_gone.store(false, std::memory_order_relaxed);
  }
  for (const uint64_t handle : handles) {
    const auto buffer = runtime.mesh_buffers.find(handle);
    if (buffer == runtime.mesh_buffers.end()) continue;
    for (const uint64_t key : buffer->second) {
      runtime.plants.erase(key);
      runtime.waiting.erase(key);
      runtime.granted.erase(key);  // never another mesh's [NV: dxvk-remix rtx_blas_build_budget.h:110, :124]
      runtime.cloth.erase(key);
      if (const auto known = runtime.known.find(key); known != runtime.known.end()) {
        known->second.gone = true;
        known->second.captured_again = false;
        known->second.reshaped = false;
      } else if (runtime.captured_keys.contains(key)) {
        // Captured for the next trace: known once that took it (Trace), and gone then.
        runtime.known[key] = {.frame = runtime.frame, .before = runtime.frame, .gone = true};
      }
    }
    runtime.mesh_buffers.erase(buffer);
  }
}

// On a diffuse map the game alpha-tests: Runtime::cut_out_scene, as the texture's own private data.
constexpr GUID CUT_OUT_TEXTURE = {0x5C1D0E52, 0x8B7A, 0x4C36, {0x9E, 0x41, 0x3B, 0x6F, 0x72, 0x0A, 0xD8, 0x15}};

// Whether the game alpha-tested `texture` (InstallCutOuts' shaders) since the last loading screen. Under the lock.
inline bool CutOutTexture(ID3D11Resource* texture) {
  uint32_t scene = 0;
  UINT bytes = sizeof(scene);
  return SUCCEEDED(texture->GetPrivateData(CUT_OUT_TEXTURE, &bytes, &scene)) && scene == runtime.cut_out_scene;
}

// It did (OnCutOutShadowDraw). Under the lock.
inline void NoteCutOutTexture(ID3D11Resource* texture) {
  if (!CutOutTexture(texture)
      && SUCCEEDED(texture->SetPrivateData(CUT_OUT_TEXTURE, sizeof(runtime.cut_out_scene), &runtime.cut_out_scene))) {
    ++runtime.cut_out_textures;
  }
}

// Whether the frame's rays without colour meet grass (bridge RT_SCENE_GRASS_EVERY_RAY). Only while every blade in view is traced as it
// is drawn: a still copy stands 1 to 10 cm beside the waving blade, and a ray that starts on the drawn one would meet it (3 to 31 % of
// the torches' rays, R-2509). A helper that takes no compact draws (no RTX Mega Geometry on this card) has still copies alone.
inline bool GrassInEveryRay(const Settings& settings) {
  return settings.grass_every_ray && settings.grass_sway && settings.sway_range <= 0.f && dlaa_bridge::CompactState() != 0;
}

// Whether any ray this frame meets grass (the helper's GRASS and GRASS_STILL instance masks: the sun's rays, the AO's and Path-Traced
// AO's short ones, and with GrassInEveryRay the torches', which without Torch and Fire Shadows light neither fog nor smoke, and the
// Specular Occlusion's; the Light Bounce's, the paths' and the reflections' pass it): else grass is not captured
// (nor its indirect draws' numbers read back), the same picture. Units' cut-outs are not grass (SceneShader::grass).
inline bool GrassMet() {
  const Settings& settings = runtime.settings;
  return settings.sun_shadows || settings.ambient_occlusion || settings.path_ambient
         || (GrassInEveryRay(settings) && (settings.local_lights || settings.specular_occlusion));
}

// A scene shader has a batch version (Batched Unit Capture's row shown, its texture-write events registered).
inline bool BatchInScene() {
  return std::ranges::any_of(scene_shaders, [](const SceneShader& shader) { return !shader.batch_compute.empty(); });
}

// The immediate context under ReShade's command list (null: another API, a deferred context). ReShade's command list hands
// out the game's own context, which is no proxy: that answer is kept per thread while the pointer stays (the proxy
// lookup, a failed QueryInterface, was asked again at every captured draw); a proxy is looked up every call.
inline ID3D11DeviceContext* NativeContext(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return nullptr;
  thread_local uint64_t not_proxy = 0;
  const uint64_t current = cmd_list->get_native();
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(current);
  if (current != not_proxy && !renodx::utils::directx::TryNativeFromReShadeProxy(&native)) {
    not_proxy = current;
  }
  return (native != nullptr && native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE) ? native : nullptr;
}

// RENODX_TW_STATE_CHECK=1 (a test hook, off): each binding Capture reads once and hands on, and each cached D3D11 answer,
// compared with a fresh D3D11 call where it is used. Read at the first capture (renodx_test_hooks.txt sets it at the first
// present).
inline bool StateCheck() {
  static const bool check = [] {
    std::array<char, 2> value = {};
    return GetEnvironmentVariableA("RENODX_TW_STATE_CHECK", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == '1';
  }();
  return check;
}

// RENODX_TW_SO_CRUMBS=1 (a test switch, off; R-954, the terrain stream output's GPU hang): event queries before and after
// each tessellated draw, device_end::TerrainCrumbs in a removed device's line. Event queries, not fences: a D3D11 fence's
// Signal submits the batch, and a split batch cured the hang (wh3_batch3 B8b), so fence crumbs could not show it.
inline bool TerrainCrumbsOn() {
  static const bool crumbs = [] {
    std::array<char, 2> value = {};
    const bool on = GetEnvironmentVariableA("RENODX_TW_SO_CRUMBS", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == '1';
    if (on) {
      renodx::utils::log::i("[Total War] Ray tracing: terrain stream-output crumbs on (RENODX_TW_SO_CRUMBS=1).");
    }
    return on;
  }();
  return crumbs;
}

// The crumbs the GPU has passed, oldest first (an event query ends in order), without a flush; the newest passed published.
inline void PollTerrainCrumbs(ID3D11DeviceContext* native) {
  auto& objects = runtime.objects;
  for (; objects.terrain_crumb_oldest != objects.terrain_crumb_next; ++objects.terrain_crumb_oldest) {
    const size_t slot = objects.terrain_crumb_oldest % TERRAIN_CRUMBS;
    if (native->GetData(objects.terrain_crumbs[slot].Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) return;
    device_end::terrain_crumb_passed.store(objects.terrain_crumb_ids[slot], std::memory_order_relaxed);
  }
}

// A StateCheck difference: the first 16 logged, then every 1024th.
inline void StateMismatch(const char* what, uint32_t shader_hash) {
  static std::atomic_uint32_t mismatches = 0;
  const uint32_t count = mismatches.fetch_add(1, std::memory_order_relaxed) + 1;
  if (count > 16 && count % 1024 != 0) return;
  renodx::utils::log::w(std::format("[Total War] State check: {} differs from D3D11's (vs {:08X}; {} so far).", what, shader_hash, count));
}

// Devices destroyed so far (OnDestroyDevice): the per-thread context cache below is valid only while this stays.
static std::atomic_uint64_t destroyed_devices = 0;

// The immediate context's ID3D11DeviceContext1 (the same object: no reference kept), or null where it has none, cached per
// thread for the last context asked while no device was destroyed (its context could not have been replaced at that
// address).
inline ID3D11DeviceContext1* Context1(ID3D11DeviceContext* native, uint32_t shader_hash) {
  struct Cached {
    ID3D11DeviceContext* native = nullptr;
    ID3D11DeviceContext1* context1 = nullptr;
    uint64_t devices = UINT64_MAX;
  };
  thread_local Cached cached;
  const uint64_t devices = destroyed_devices.load(std::memory_order_relaxed);
  if (cached.native == native && cached.devices == devices) {
    if (StateCheck()) {
      ComPtr<ID3D11DeviceContext1> queried;
      native->QueryInterface(IID_PPV_ARGS(queried.GetAddressOf()));
      if (queried.Get() != cached.context1) StateMismatch("the cached ID3D11DeviceContext1", shader_hash);
    }
    return cached.context1;
  }
  ComPtr<ID3D11DeviceContext1> queried;  // null where QueryInterface fails
  native->QueryInterface(IID_PPV_ARGS(queried.GetAddressOf()));
  cached = {.native = native, .context1 = queried.Get(), .devices = devices};
  return cached.context1;
}

// A draw's vertex and index buffers, each read from the context once for all of Capture's parts (nothing between them binds
// any: they only read the context), their references released when Capture returns. More vertex slots are read only when a
// part needs them.
class BoundInput {
 public:
  BoundInput(ID3D11DeviceContext* native, uint32_t shader_hash) : native_(native), shader_hash_(shader_hash) {}
  BoundInput(const BoundInput&) = delete;
  BoundInput& operator=(const BoundInput&) = delete;
  ~BoundInput() {
    if (index_buffer != nullptr) index_buffer->Release();
  }

  void ReadVertexBuffers(UINT slots) {
    if (const UINT reused = std::min(slots, read_slots_); reused != 0 && StateCheck()) {
      BoundSlots<ID3D11Buffer, 4> buffers;
      std::array<UINT, 4> fresh_strides = {};
      std::array<UINT, 4> fresh_offsets = {};
      native_->IAGetVertexBuffers(0, reused, buffers.data(), fresh_strides.data(), fresh_offsets.data());
      bool same = true;
      for (UINT slot = 0; slot < reused; ++slot) {
        same = same && buffers[slot] == vertex_buffers[slot] && fresh_strides[slot] == strides[slot] && fresh_offsets[slot] == offsets[slot];
      }
      if (!same) StateMismatch("a vertex buffer read once", shader_hash_);
    }
    if (slots <= read_slots_) return;
    native_->IAGetVertexBuffers(read_slots_, slots - read_slots_, vertex_buffers.data() + read_slots_, strides.data() + read_slots_,
                                offsets.data() + read_slots_);
    read_slots_ = slots;
  }

  void ReadIndexBuffer() {
    if (!index_read_) {
      native_->IAGetIndexBuffer(&index_buffer, &index_format, &index_offset);
      // The game's behind a soldier's draw: held as the bound one is.
      if (const auto game = vertex_fetch::GameIndexBuffer({.buffer = index_buffer, .format = index_format, .offset = index_offset}); game.buffer != index_buffer) {
        if (game.buffer != nullptr) {
          game.buffer->AddRef();
        }
        index_buffer->Release();
        index_buffer = game.buffer;
        index_format = game.format;
        index_offset = game.offset;
      }
      index_read_ = true;
      return;
    }
    if (!StateCheck()) return;
    ComPtr<ID3D11Buffer> buffer;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    UINT offset = 0;
    native_->IAGetIndexBuffer(buffer.GetAddressOf(), &format, &offset);
    const auto game = vertex_fetch::GameIndexBuffer({.buffer = buffer.Get(), .format = format, .offset = offset});
    if (game.buffer != index_buffer || game.format != index_format || game.offset != index_offset) StateMismatch("the index buffer read once", shader_hash_);
  }

  BoundSlots<ID3D11Buffer, 4> vertex_buffers;
  std::array<UINT, 4> strides = {};
  std::array<UINT, 4> offsets = {};
  ID3D11Buffer* index_buffer = nullptr;
  DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
  UINT index_offset = 0;

 private:
  ID3D11DeviceContext* native_;
  uint32_t shader_hash_;
  UINT read_slots_ = 0;
  bool index_read_ = false;
};

// The buffer the draws are streamed into where no shared piece takes them, and its view.
inline HRESULT MakeCaptured() {
  auto& objects = runtime.objects;
  const D3D11_BUFFER_DESC desc = {.ByteWidth = MAX_VERTICES * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE};
  D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
  view.Buffer.NumElements = MAX_VERTICES;
  const HRESULT made = objects.device->CreateBuffer(&desc, nullptr, objects.captured.GetAddressOf());
  return FAILED(made) ? made : objects.device->CreateShaderResourceView(objects.captured.Get(), &view, objects.captured_srv.GetAddressOf());
}

// The device's shaders and buffers (once); false: not available.
inline bool PrepareDevice(ID3D11Device* device) {
  auto& objects = runtime.objects;
  if (objects.device.Get() == device) return static_cast<bool>(objects.constants);
  objects = {};
  objects.device = device;
  if (host.corner_pieces) dlaa_bridge::bridge.pieces.LeaveOthers(device);
  ClearBatch();
  const D3D11_SO_DECLARATION_ENTRY output = {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 4};
  constexpr UINT STRIDE = 16;
  // The first call that failed, for the warning below.
  HRESULT failure = S_OK;
  std::string failed_object;
  const auto created = [&](HRESULT result, std::string_view object) {
    if (FAILED(result) && SUCCEEDED(failure)) {
      failure = result;
      failed_object = object;
    }
    return SUCCEEDED(result);
  };
  const auto compute = [&](std::span<const uint8_t> code, ComPtr<ID3D11ComputeShader>* shader, std::string_view name) {
    return created(device->CreateComputeShader(code.data(), code.size(), nullptr, shader->GetAddressOf()), name);
  };
  const D3D11_BUFFER_DESC quads_desc = {.ByteWidth = 8, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  const D3D11_BUFFER_DESC quads_read_desc = {.ByteWidth = 8, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  D3D11_UNORDERED_ACCESS_VIEW_DESC quads_view = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
  quads_view.Buffer.NumElements = 2;
  const D3D11_BUFFER_DESC captured_uv_desc = {.ByteWidth = MAX_VERTICES * 8, .Usage = D3D11_USAGE_DEFAULT,
                                              .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE};
  D3D11_SHADER_RESOURCE_VIEW_DESC captured_uv_view = {.Format = DXGI_FORMAT_R32G32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
  captured_uv_view.Buffer.NumElements = MAX_VERTICES;
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 96, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC fog_view_desc = {.ByteWidth = 112, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC sun_desc = {.ByteWidth = 32, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC light_constants_desc = {.ByteWidth = sizeof(LightConstants), .Usage = D3D11_USAGE_DEFAULT,
                                                  .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC reflection_flags_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  D3D11_BLEND_DESC red_only_desc = {};
  red_only_desc.RenderTarget[0] = {.BlendEnable = FALSE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO,
                                   .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ZERO,
                                   .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED};
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .MaxLOD = D3D11_FLOAT32_MAX};
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE};
  const D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = FALSE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO,
                                               .DepthFunc = D3D11_COMPARISON_ALWAYS};
  // The game's own shaders get their stream output at their first capture (game_outputs); so does, in a clip-space game, a
  // SceneShader::cascade_world cascade's capture version: it streams out through its cascade_keep, never by itself, and need not
  // write the TEXCOORD0 asked for here (Shogun 2's RtCascadeLeaf: this failed, and all ray tracing with it).
  bool made = std::ranges::all_of(scene_shaders, [&](const SceneShader& shader) {
    auto& vertex_shader = objects.capture_shaders.emplace_back();
    auto& stream_output = objects.capture_outputs.emplace_back();
    auto& rows_shader = objects.rows_shaders.emplace_back();
    auto& rows_output_shader = objects.rows_outputs.emplace_back();
    auto& cut_out_shader = objects.cut_out_shaders.emplace_back();
    auto& cut_out_output = objects.cut_out_outputs.emplace_back();
    auto& faded_rows_shader = objects.faded_rows_shaders.emplace_back();
    auto& faded_rows_output = objects.faded_rows_outputs.emplace_back();
    auto& card_rows = objects.card_rows.emplace_back();
    auto& geometry_output = objects.capture_geometry_outputs.emplace_back();
    auto& plant_shaders = objects.plant_shaders.emplace_back();
    const auto vertex = [&](std::span<const uint8_t> code, ComPtr<ID3D11VertexShader>* made_shader, std::string_view name) {
      return created(device->CreateVertexShader(code.data(), code.size(), nullptr, made_shader->GetAddressOf()), name);
    };
    const auto streamed = [&](std::span<const uint8_t> code, std::span<const D3D11_SO_DECLARATION_ENTRY> entries, UINT stride,
                              ComPtr<ID3D11GeometryShader>* made_shader, std::string_view name) {
      return created(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), entries.data(), static_cast<UINT>(entries.size()),
                                                                  &stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, made_shader->GetAddressOf()),
                     name);
    };
    const std::span<const D3D11_SO_DECLARATION_ENTRY> corner(&output, 1);
    const bool shader_made =
        (shader.capture_geometry_shader.empty()
         || streamed(shader.capture_geometry_shader, corner, STRIDE, &geometry_output, "the capturing geometry shader"))
        && (shader.faded_rows_shader.empty()
            || (vertex(shader.faded_rows_shader, &faded_rows_shader, "the faded rows' vertex shader")
                && streamed(shader.faded_rows_shader, ROWS_OUTPUT, ROWS_STRIDE, &faded_rows_output, "the faded rows' stream output")))
        && (shader.card_rows_shader.empty()
            || (vertex(shader.card_rows_shader, &card_rows.shader, "the far trees' rows' vertex shader")
                && streamed(shader.card_rows_shader, ROWS_OUTPUT, ROWS_STRIDE, &card_rows.output, "the far trees' rows' stream output")))
        && (shader.upright_rows_shader.empty()
            || (vertex(shader.upright_rows_shader, &plant_shaders.upright_rows.shader, "the upright rows' vertex shader")
                && streamed(shader.upright_rows_shader, ROWS_OUTPUT, ROWS_STRIDE, &plant_shaders.upright_rows.output, "the upright rows' stream output")
                && vertex(shader.rest_shaders[0], &plant_shaders.rest[0].shader, "the rest pose's vertex shader along the ground")
                && streamed(shader.rest_shaders[0], corner, STRIDE, &plant_shaders.rest[0].output, "the rest pose's stream output along the ground")
                && vertex(shader.rest_shaders[1], &plant_shaders.rest[1].shader, "the upright rest pose's vertex shader")
                && streamed(shader.rest_shaders[1], corner, STRIDE, &plant_shaders.rest[1].output, "the upright rest pose's stream output")))
        && (shader.plant_facts_shader.empty()
            || (vertex(shader.plant_facts_shader, &plant_shaders.facts.shader, "the plant facts' vertex shader")
                && streamed(shader.plant_facts_shader, corner, STRIDE, &plant_shaders.facts.output, "the plant facts' stream output")))
        && (shader.cut_out_shader.empty()
            || (vertex(shader.cut_out_shader, &cut_out_shader, "the cut-out vertex shader")
                && streamed(shader.cut_out_shader, corner, STRIDE, &cut_out_output, "the cut-out stream output")))
        && (shader.capture_shader.empty() || (clip_captures && shader.cascade_world)
            || (vertex(shader.capture_shader, &vertex_shader, "the capturing vertex shader")
                && streamed(shader.capture_shader, corner, STRIDE, &stream_output, "the capture's stream output")))
        && (shader.rows_shader.empty()
            || (vertex(shader.rows_shader, &rows_shader, "the rows' vertex shader")
                && streamed(shader.rows_shader, ROWS_OUTPUT, ROWS_STRIDE, &rows_output_shader, "the rows' stream output")));
    if (!shader_made) {
      failed_object += std::format(" of scene shader {:08X}", shader.hash);
    }
    return shader_made;
  });
  const D3D11_BUFFER_DESC boxes_desc = {.ByteWidth = dlaa_bridge::RT_CAPTURES * 32, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC boxes_view = {
      .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = dlaa_bridge::RT_CAPTURES * 2}};
  made = made && (host.corner_pieces || created(MakeCaptured(), "the captured vertices"))
         && (host.smoke_piece_shader.empty() || compute(host.smoke_piece_shader, &objects.smoke_piece_shader, "rt_smoke_piece"))
         && (host.smoke_cards_piece_shader.empty() || compute(host.smoke_cards_piece_shader, &objects.smoke_cards_piece_shader, "rt_smoke_cards_piece"))
         && (!clip_captures
             || (created(device->CreateBuffer(&captured_uv_desc, nullptr, objects.captured_uv.GetAddressOf()), "the captured UVs")
                 && created(device->CreateShaderResourceView(objects.captured_uv.Get(), &captured_uv_view,
                                                             objects.captured_uv_srv.GetAddressOf()),
                            "the captured UVs' view")))
         && compute(__rt_vertices, &objects.vertices_shader, "rt_vertices") && compute(__rt_skies, &objects.skies_shader, "rt_skies")
         && (host.boxes_shader.empty()
             || (compute(host.boxes_shader, &objects.boxes_shader, "rt_object_boxes")
                 && created(device->CreateBuffer(&boxes_desc, nullptr, objects.boxes.GetAddressOf()), "the meshes' boxes")
                 && created(device->CreateUnorderedAccessView(objects.boxes.Get(), &boxes_view, objects.boxes_uav.GetAddressOf()), "the meshes' boxes' view")))
         && compute(__rt_smoke, &objects.smoke_shader, "rt_smoke")
         && (host.smoke_cards_code.empty() || compute(host.smoke_cards_code, &objects.smoke_cards_shader, "rt_smoke_cards"))
         && created(device->CreateBuffer(&quads_desc, nullptr, objects.smoke_quads.GetAddressOf()), "the smoke's count")
         && created(device->CreateUnorderedAccessView(objects.smoke_quads.Get(), &quads_view, objects.smoke_quads_uav.GetAddressOf()),
                    "the smoke's count's view")
         && created(device->CreateBuffer(&quads_read_desc, nullptr, objects.smoke_quads_read.GetAddressOf()), "the smoke's count's copy")
         && compute(__rt_debug, &objects.debug_shader, "rt_debug") && compute(__rt_positions, &objects.positions_shader, "rt_positions")
        && (host.positions_code.empty() || compute(host.positions_code, &objects.positions_eye_shader, "rt_positions_eye"))
         && compute(__rt_sun, &objects.sun_shader, "rt_sun") && compute(__rt_occlusion, &objects.occlusion_shader, "rt_occlusion")
         && (host.sun_share_code.empty() || compute(host.sun_share_code, &objects.sun_share_shader, "rt_sun_share"))
         && compute(__rt_ambient_combine, &objects.combine_shader, "rt_ambient_combine")
         && created(device->CreateBuffer(&light_constants_desc, nullptr, objects.light_constants.GetAddressOf()), "the lights' constants")
         && created(device->CreateBuffer(&light_constants_desc, nullptr, objects.air_light_constants.GetAddressOf()), "the smoke's lights' constants")
         && created(device->CreateBuffer(&fog_view_desc, nullptr, objects.smoke_light_constants.GetAddressOf()), "the smoke and fog light's constants")
         && created(device->CreateBuffer(&light_constants_desc, nullptr, objects.real_light_constants.GetAddressOf()), "the real lights' constants")
         && created(device->CreateBuffer(&reflection_flags_desc, nullptr, objects.reflection_flags.GetAddressOf()), "the reflections' flags")
         && created(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr,
                                               objects.fullscreen_shader.GetAddressOf()),
                    "light_bounce_vs")
         && created(device->CreatePixelShader(__rt_ambient_apply.data(), __rt_ambient_apply.size(), nullptr,
                                              objects.ambient_shader.GetAddressOf()),
                    "rt_ambient_apply")
         && created(device->CreateBlendState(&red_only_desc, objects.red_only.GetAddressOf()), "the red-only blend state")
         && created(device->CreateSamplerState(&sampler_desc, objects.linear_clamp.GetAddressOf()), "the clamping sampler")
         && created(device->CreateRasterizerState(&rasterizer_desc, objects.rasterizer.GetAddressOf()), "the rasterizer state")
         && created(device->CreateDepthStencilState(&depth_desc, objects.no_depth.GetAddressOf()), "the depth state")
         && created(device->CreateBuffer(&constants_desc, nullptr, objects.constants.GetAddressOf()), "the passes' constants")
         && created(device->CreateBuffer(&sun_desc, nullptr, objects.sun_constants.GetAddressOf()), "the sun's constants");
  if (made && host.mask_uv_scales) {
    const D3D11_BUFFER_DESC ranges_desc = {.ByteWidth = MAX_UV_SCALES * sizeof(Runtime::UvScale), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_BUFFER_DESC registers_desc = {.ByteWidth = MAX_UV_SCALES * MaskTransform::MAX_REGISTERS * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    D3D11_SHADER_RESOURCE_VIEW_DESC ranges_view = {.Format = DXGI_FORMAT_R32G32B32A32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
    ranges_view.Buffer.NumElements = MAX_UV_SCALES * (sizeof(Runtime::UvScale) / 16);
    D3D11_SHADER_RESOURCE_VIEW_DESC registers_view = {.Format = DXGI_FORMAT_R32G32B32A32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
    registers_view.Buffer.NumElements = MAX_UV_SCALES * MaskTransform::MAX_REGISTERS;
    if (FAILED(device->CreateBuffer(&ranges_desc, nullptr, objects.uv_scale_ranges.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(objects.uv_scale_ranges.Get(), &ranges_view, objects.uv_scale_ranges_srv.GetAddressOf()))
        || FAILED(device->CreateBuffer(&registers_desc, nullptr, objects.uv_scales.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(objects.uv_scales.Get(), &registers_view, objects.uv_scales_srv.GetAddressOf()))) {
      objects.uv_scales.Reset();  // the masks at a moved UV then stay out of the scene
    }
  }
  if (made && host.unreal != nullptr) {
    auto& unreal = objects.unreal;
    const auto& [time_row, rest_shader, rows_shader] = *host.unreal;
    constexpr D3D11_SO_DECLARATION_ENTRY CORNER = {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 4};
    constexpr UINT CORNER_STRIDE = 16;
    constexpr std::array<float, 16> IDENTITY = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
    const D3D11_BUFFER_DESC rows_constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_BUFFER_DESC identity_desc = {.ByteWidth = sizeof(IDENTITY), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
    const D3D11_SUBRESOURCE_DATA identity_data = {.pSysMem = IDENTITY.data()};
    const D3D11_BUFFER_DESC uv_ranges_desc = {.ByteWidth = dlaa_bridge::RT_CAPTURES * sizeof(Runtime::UvScale), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    D3D11_SHADER_RESOURCE_VIEW_DESC uv_ranges_view = {.Format = DXGI_FORMAT_R32G32B32A32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
    uv_ranges_view.Buffer.NumElements = dlaa_bridge::RT_CAPTURES * (sizeof(Runtime::UvScale) / 16);
    unreal.made =
        created(device->CreateVertexShader(rest_shader.data(), rest_shader.size(), nullptr, unreal.rest.GetAddressOf()), "Unreal's rest pose")
        && created(device->CreateGeometryShaderWithStreamOutput(rest_shader.data(), rest_shader.size(), &CORNER, 1, &CORNER_STRIDE, 1,
                                                                D3D11_SO_NO_RASTERIZED_STREAM, nullptr, unreal.rest_output.GetAddressOf()),
                   "Unreal's rest pose's stream output")
        && created(device->CreateVertexShader(rows_shader.data(), rows_shader.size(), nullptr, unreal.rows.GetAddressOf()), "Unreal's rows")
        && created(device->CreateGeometryShaderWithStreamOutput(rows_shader.data(), rows_shader.size(), ROWS_OUTPUT.data(),
                                                                static_cast<UINT>(ROWS_OUTPUT.size()), &ROWS_STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM,
                                                                nullptr, unreal.rows_output.GetAddressOf()),
                   "Unreal's rows' stream output")
        && created(device->CreateBuffer(&rows_constants_desc, nullptr, unreal.rows_constants.GetAddressOf()), "Unreal's rows' constants")
        && created(device->CreateBuffer(&identity_desc, &identity_data, unreal.identity.GetAddressOf()), "Unreal's build row")
        && created(device->CreateBuffer(&uv_ranges_desc, nullptr, unreal.uv_ranges.GetAddressOf()), "Unreal's masks' places")
        && created(device->CreateShaderResourceView(unreal.uv_ranges.Get(), &uv_ranges_view, unreal.uv_ranges_srv.GetAddressOf()), "Unreal's masks' view");
    if (!unreal.made) {
      renodx::utils::log::w(std::format("[Unreal] Its instanced meshes stay out of the rays: could not create {} (0x{:08X}).", failed_object,
                                        static_cast<uint32_t>(failure)));
    }
  }
  if (std::ranges::any_of(scene_shaders, &SceneShader::tessellated)) {
    const D3D11_BUFFER_DESC tessellated_desc = {.ByteWidth = MAX_TESSELLATED_VERTICES * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
    const D3D11_QUERY_DESC statistics_desc = {.Query = D3D11_QUERY_SO_STATISTICS};
    const auto make_query = [&](ComPtr<ID3D11Query>& query) {
      return created(device->CreateQuery(&statistics_desc, query.GetAddressOf()), "a terrain count's query");
    };
    made = made && created(device->CreateBuffer(&tessellated_desc, nullptr, objects.tessellated.GetAddressOf()), "the terrain's corners")
           && std::ranges::all_of(objects.tessellated_queries, make_query);
    for (auto& count : objects.terrain_counts) {
      made = made && std::ranges::all_of(count.queries, make_query);
    }
    for (const SceneShader& shader : scene_shaders) {
      if (!shader.tessellated_outside.empty()) {
        made = made
               && created(device->CreateHullShader(shader.tessellated_outside.data(), shader.tessellated_outside.size(), nullptr,
                                                   objects.tessellated_outside.GetAddressOf()),
                          "the terrain's hull shader");
      }
    }
  }
  const D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
  const D3D11_QUERY_DESC stamp_desc = {.Query = D3D11_QUERY_TIMESTAMP};
  for (auto& timing : objects.timings) {
    device->CreateQuery(&disjoint_desc, timing.disjoint.GetAddressOf());
    for (auto& stamp : timing.stamps) device->CreateQuery(&stamp_desc, stamp.GetAddressOf());
  }
  if (!made) {
    // The device's reason with it: a removed device fails whatever was made next.
    renodx::utils::log::w(std::format("[Total War] Ray tracing: off, could not create {} (0x{:08X}, device 0x{:08X}).", failed_object,
                                      static_cast<uint32_t>(failure), static_cast<uint32_t>(device->GetDeviceRemovedReason())));
    objects = {};
    objects.device = device;
  }
  return made;
}

// The compute stage's bindings this module uses (t0-t1, u0-u1, b0), kept and put back.
struct ComputeState {
  ComPtr<ID3D11ComputeShader> shader;
  static constexpr UINT SLOTS = 3;  // Dispatch's
  BoundSlots<ID3D11ShaderResourceView, SLOTS> views;
  BoundSlots<ID3D11UnorderedAccessView, SLOTS> uavs;
  ComPtr<ID3D11Buffer> constants;

  explicit ComputeState(ID3D11DeviceContext* native) : native_(native) {
    native->CSGetShader(shader.GetAddressOf(), nullptr, nullptr);
    native->CSGetShaderResources(0, SLOTS, views.data());
    native->CSGetUnorderedAccessViews(0, SLOTS, uavs.data());
    native->CSGetConstantBuffers(0, 1, constants.GetAddressOf());
  }
  ~ComputeState() {
    constexpr std::array<UINT, SLOTS> KEEP_COUNTS = {UINT_MAX, UINT_MAX, UINT_MAX};
    native_->CSSetShader(shader.Get(), nullptr, 0);
    native_->CSSetUnorderedAccessViews(0, SLOTS, uavs.data(), KEEP_COUNTS.data());
    native_->CSSetShaderResources(0, SLOTS, views.data());
    native_->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
  }
  ComputeState(const ComputeState&) = delete;
  ComputeState& operator=(const ComputeState&) = delete;

 private:
  ID3D11DeviceContext* native_;
};

// One dispatch with its views and constants (`constants`: up to 96 bytes). They stay bound after it: the caller keeps the
// game's bindings round it (ComputeState). Only as many of the shader's views as are given are touched: a caller binds what it
// reads behind them itself (rt_vertices' masks from t2 on, the Debug View's results).
template <size_t VIEWS>
void Dispatch(ID3D11DeviceContext* native, ID3D11ComputeShader* shader, ID3D11ShaderResourceView* const (&views)[VIEWS],
              std::array<ID3D11UnorderedAccessView*, ComputeState::SLOTS> uavs, const void* constants, UINT constant_bytes, UINT groups_x,
              UINT groups_y) {
  static_assert(VIEWS <= ComputeState::SLOTS);
  constexpr std::array<ID3D11ShaderResourceView*, VIEWS> NO_VIEWS = {};
  constexpr std::array<UINT, ComputeState::SLOTS> KEEP_COUNTS = {UINT_MAX, UINT_MAX, UINT_MAX};
  std::array<uint8_t, 96> padded = {};
  std::memcpy(padded.data(), constants, std::min<UINT>(constant_bytes, 96));
  native->UpdateSubresource(runtime.objects.constants.Get(), 0, nullptr, padded.data(), 0, 0);
  native->CSSetShader(shader, nullptr, 0);
  native->CSSetShaderResources(0, VIEWS, NO_VIEWS.data());
  native->CSSetUnorderedAccessViews(0, ComputeState::SLOTS, uavs.data(), KEEP_COUNTS.data());
  native->CSSetShaderResources(0, VIEWS, views);
  native->CSSetConstantBuffers(0, 1, runtime.objects.constants.GetAddressOf());
  native->Dispatch(groups_x, groups_y, 1);
}

// A texture as large as the set's inputs for an occlusion of the sun (1 - its visibility), kept while it fits; false: not made.
inline bool MakeOcclusion(DXGI_FORMAT format, ComPtr<ID3D11Texture2D>* texture, ComPtr<ID3D11ShaderResourceView>* srv, ComPtr<ID3D11UnorderedAccessView>* uav) {
  D3D11_TEXTURE2D_DESC current = {};
  if (*texture != nullptr) (*texture)->GetDesc(&current);
  if (current.Width == dlaa_bridge::bridge.input_width && current.Height == dlaa_bridge::bridge.input_height) return true;
  texture->Reset();
  srv->Reset();
  uav->Reset();
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = dlaa_bridge::bridge.input_width,
      .Height = dlaa_bridge::bridge.input_height,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = format,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
  };
  auto* const device = runtime.objects.device.Get();
  if (SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture->GetAddressOf()))
      && SUCCEEDED(device->CreateShaderResourceView(texture->Get(), nullptr, srv->GetAddressOf()))
      && SUCCEEDED(device->CreateUnorderedAccessView(texture->Get(), nullptr, uav->GetAddressOf()))) {
    return true;
  }
  texture->Reset();
  srv->Reset();
  uav->Reset();
  return false;
}

// A mask as its meshes' keys know it: its texture's address, the channel in the bits its alignment leaves free, its cut-off in an address'
// free upper bits, its sampler's address modes (MaskAddressModes): two materials that cut one texture elsewhere are two masks.
// [OURS: by the test's code, not by its constants' values, which only the GPU knows: a texture and a shader make a material.]
inline uint64_t MaskKey(ID3D11Resource* texture, UINT channel, const MaskLimit* limit, uint32_t address_modes) {
  uint64_t key = reinterpret_cast<uintptr_t>(texture) | channel;
  if (limit != nullptr) {
    key ^= uint64_t{limit->key} << 48;
  }
  return (key * 1099511628211ull) ^ address_modes;
}

// A constant buffer register the game's pixel (or vertex) shader has bound (16 bytes of `buffer`); false: none there.
inline bool BoundConstant(ID3D11DeviceContext* native, uint32_t hash, const MaskSteps::Register& constant, ComPtr<ID3D11Buffer>* buffer, D3D11_BOX* bytes) {
  UINT first_constant = 0;
  UINT constant_count = D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT;
  auto* const context1 = Context1(native, hash);
  if (context1 != nullptr && constant.vertex) {
    context1->VSGetConstantBuffers1(constant.slot, 1, buffer->ReleaseAndGetAddressOf(), &first_constant, &constant_count);
  } else if (context1 != nullptr) {
    context1->PSGetConstantBuffers1(constant.slot, 1, buffer->ReleaseAndGetAddressOf(), &first_constant, &constant_count);
  } else if (constant.vertex) {
    native->VSGetConstantBuffers(constant.slot, 1, buffer->ReleaseAndGetAddressOf());
  } else {
    native->PSGetConstantBuffers(constant.slot, 1, buffer->ReleaseAndGetAddressOf());
  }
  if (!*buffer) return false;
  D3D11_BUFFER_DESC desc = {};
  (*buffer)->GetDesc(&desc);
  const UINT at = (first_constant + constant.index) * 16;
  *bytes = {.left = at, .top = 0, .front = 0, .right = at + 16, .bottom = 1, .back = 1};
  return constant.index < constant_count && at + 16 <= desc.ByteWidth;
}

// The address modes (a mask word's bits from RT_MASK_ADDRESS_U_SHIFT on) of the sampler this draw's pixel shader reads its mask with.
// `game_pixel_shader`: the one the game bound; an add-on's own, bound for this draw, reads the same samplers (WH3's motion,
// twwarhammer3/object_motion.hpp). runtime.mutex held.
inline uint32_t MaskAddressModes(ID3D11DeviceContext* native, const SceneShader& shader, UINT mask_slot, uint64_t game_pixel_shader) {
  UINT sampler_slot = mask_slot;  // no code to look in (a replayed D3D9 draw): D3D9's rule, one number for both
  if (shader.mask_sampler) {
    sampler_slot = *shader.mask_sampler;
  } else {
    ComPtr<ID3D11PixelShader> pixel_shader;
    native->PSGetShader(pixel_shader.GetAddressOf(), nullptr, nullptr);
    const std::shared_lock lock(pixel_coverage_mutex);
    auto known = pixel_samplers.find(reinterpret_cast<uint64_t>(pixel_shader.Get()));
    if (known == pixel_samplers.end() && pixel_shader) known = pixel_samplers.find(game_pixel_shader);
    if (known != pixel_samplers.end()) {
      const auto read = std::ranges::find(known->second, mask_slot, [](const auto& pair) -> UINT { return pair[0]; });
      if (read != known->second.end()) sampler_slot = (*read)[1];
    } else if (pixel_shader && !std::exchange(runtime.unknown_sampler_logged, true)) {
      renodx::utils::log::w(std::format("[Total War] Ray tracing: vs {:08X}: its pixel shader was made unseen, its mask's sampler taken from the texture's slot (said once).", shader.hash));
    }
  }
  ComPtr<ID3D11SamplerState> sampler;
  native->PSGetSamplers(sampler_slot, 1, sampler.GetAddressOf());
  D3D11_SAMPLER_DESC desc = {};
  if (sampler) sampler->GetDesc(&desc);
  const bool border_u = desc.AddressU == D3D11_TEXTURE_ADDRESS_BORDER;
  const bool border_v = desc.AddressV == D3D11_TEXTURE_ADDRESS_BORDER;
  if ((border_u || border_v) && desc.BorderColor[shader.mask_channel] != 0.f && !std::exchange(runtime.border_mask_logged, true)) {
    renodx::utils::log::w(std::format("[Total War] Ray tracing: vs {:08X}: its mask's sampler has a border the rays do not know (modes {} and {}, colour {}; said once).",
                                      shader.hash, static_cast<int>(desc.AddressU), static_cast<int>(desc.AddressV), desc.BorderColor[shader.mask_channel]));
  }
  return rt_material::MaterialAddress(desc.AddressU) | (rt_material::MaterialAddress(desc.AddressV) << 2);
}

// Whether the game wrote the mask `texture` after its first capture (Runtime::MaskWrites). runtime.mutex held.
inline bool MaskRewritten(ID3D11Resource* texture) {
  const auto found = runtime.mask_writes.find(texture);
  if (found == runtime.mask_writes.end()) return false;
  auto& writes = found->second;
  if (!writes.rewritten && hit_textures::pages.Version(texture) != writes.first_version) {
    writes.rewritten = true;
    if (runtime.rewritten_masks++ == 0) {
      renodx::utils::log::i("[Total War] Ray tracing: the game wrote a mask after its first capture: such masks are alpha-tested, without micromaps "
                            "(their count: at the next loading screen).");
    }
  }
  return writes.rewritten;
}

// The mask of a draw to capture, read through `view` and cut by its shader's channel at `mask_limit` (null: SceneShader::alpha_cutoff,
// or 0.5): the game's own texture, which the helper holds from its first draw on; kept from here until KeepMasks asks (a texture the
// game lets go of before would be gone). None: its cut-off is not read yet (Runtime::LimitRead); `word` 0: no page for its format, or no
// route on this PC. runtime.mutex held.
inline std::optional<Mask> MaskOf(ID3D11DeviceContext* native, ID3D11ShaderResourceView* view, ID3D11Resource* texture, const SceneShader& shader, const MaskLimit* mask_limit,
                                  uint32_t address_modes) {
  auto& pages = hit_textures::pages;
  const uint32_t id = pages.Use(view, hit_textures::DEFINE_KEEP_TOP | (shader.mask_channel == 0u ? hit_textures::DEFINE_ONE_CHANNEL : 0u));
  if (id == HIT_TEXTURE_NONE || !pages.Keep(id)) return Mask{};
  CutOff cut = {.cutoff = (shader.alpha_cutoff != 0.f ? shader.alpha_cutoff : 0.5f)};
  if (mask_limit != nullptr) {
    const CutOff unknown = {.cutoff = (host.leaf_cutoff != 0.f ? host.leaf_cutoff : 0.5f)};
    if (mask_limit->registers.empty()) {
      cut = CutOffOf(*mask_limit, {}).value_or(unknown);
    } else {
      auto& read = runtime.limit_reads[MaskKey(texture, shader.mask_channel, mask_limit, address_modes)];
      read.texture = texture;
      read.used_frame = runtime.frame;
      if (!read.cut && !read.staging) {
        const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(mask_limit->registers.size() * 16), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
        bool copied = SUCCEEDED(runtime.objects.device->CreateBuffer(&desc, nullptr, read.staging.GetAddressOf()));
        for (size_t index = 0; copied && index < mask_limit->registers.size(); ++index) {
          ComPtr<ID3D11Buffer> buffer;
          D3D11_BOX bytes = {};
          copied = BoundConstant(native, shader.hash, mask_limit->registers[index], &buffer, &bytes);
          if (copied) native->CopySubresourceRegion(read.staging.Get(), 0, static_cast<UINT>(index * 16), 0, 0, buffer.Get(), 0, &bytes);
        }
        read.copied_frame = runtime.frame;
        if (!copied) {
          read.staging.Reset();
          read.cut = unknown;
        }
      }
      if (!read.cut) {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (runtime.frame < read.copied_frame + 2) return {};
        const HRESULT result = native->Map(read.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (result == DXGI_ERROR_WAS_STILL_DRAWING) return {};
        read.cut = unknown;
        if (SUCCEEDED(result)) {
          read.cut = CutOffOf(*mask_limit, {static_cast<const std::array<float, 4>*>(mapped.pData), mask_limit->registers.size()}).value_or(unknown);
          native->Unmap(read.staging.Get(), 0);
        }
        read.staging.Reset();
      }
      cut = *read.cut;
    }
  }
  const uint32_t version = pages.Version(texture);
  runtime.mask_writes.try_emplace(texture, Runtime::MaskWrites{.first_version = version});
  return Mask{.word = id | (shader.mask_channel << dlaa_bridge::RT_MASK_CHANNEL_SHIFT) | (cut.kept_below ? dlaa_bridge::RT_MASK_KEPT_BELOW : 0u)
                      | (address_modes << dlaa_bridge::RT_MASK_ADDRESS_U_SHIFT) | (MaskRewritten(texture) ? dlaa_bridge::RT_MASK_REWRITTEN : 0u),
              .cutoff = cut.cutoff, .texture = texture, .version = version};
}

#ifdef TWATTILA_HIT_MATERIALS
// Which cloth the picture is that the bound pixel shader paints with (cloth_table.hpp). Runtime::CLOTH_ASKED: its key is on its way, or nobody knows
// where this shader has its picture. runtime.mutex held.
inline uint32_t ClothByPicture(ID3D11DeviceContext* native, uint32_t pixel_shader) {
  const auto map = rt_material::FindMap(pixel_shader);
  const uint8_t slot = map ? map->textures[static_cast<size_t>(rt_material::Role::DIFFUSE)] : rt_material::NO_SLOT;
  if (slot == rt_material::NO_SLOT) return Runtime::CLOTH_ASKED;
  ComPtr<ID3D11ShaderResourceView> view;
  native->PSGetShaderResources(slot, 1, view.GetAddressOf());
  if (!view) return Runtime::CLOTH_ASKED;
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
  view->GetDesc(&view_desc);
  ComPtr<ID3D11Resource> resource;
  ComPtr<ID3D11Texture2D> texture;
  view->GetResource(resource.GetAddressOf());
  if (view_desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || FAILED(resource.As(&texture))) return cloth_table::NONE;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  const uint32_t width = hit_textures::Side(desc.Width, view_desc.Texture2D.MostDetailedMip);
  const uint32_t height = hit_textures::Side(desc.Height, view_desc.Texture2D.MostDetailedMip);
  const uint32_t mips = std::min(view_desc.Texture2D.MipLevels, desc.MipLevels - view_desc.Texture2D.MostDetailedMip);
  const DXGI_FORMAT family = hit_textures::FamilyOf(view_desc.Format).typeless;
  if (!cloth_table::Fits(width, height, family, mips)) return cloth_table::NONE;
  auto& pages = hit_textures::pages;
  const uint32_t id = pages.Use(view.Get());
  if (id == HIT_TEXTURE_NONE) return cloth_table::NONE;
  if (!pages.Keep(id)) return Runtime::CLOTH_ASKED;
  const auto key = pages.KeyOf(id);
  return key ? static_cast<uint32_t>(cloth_table::MaskOf(*key, width, height, family, mips)) : Runtime::CLOTH_ASKED;
}
#endif

// The picture of a cloth_table mask as the capture's own (Mask::word: its id alone, no channel and no cut-off), made once a device. `word` 0: no page
// for it on this PC. runtime.mutex held.
inline Mask ClothMask(ID3D11Device* device, uint32_t cloth) {
  auto& picture = runtime.objects.cloth_masks.at(cloth - 1);
  if (!picture) {
    const auto blocks = cloth_table::BlocksOf(cloth);
    const D3D11_TEXTURE2D_DESC desc = {.Width = cloth_table::MASK_SIZE, .Height = cloth_table::MASK_SIZE, .MipLevels = 1, .ArraySize = 1,
                                       .Format = DXGI_FORMAT_BC4_UNORM, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = blocks.data(), .SysMemPitch = cloth_table::MASK_BLOCKS * cloth_table::BLOCK_BYTES};
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, picture.GetAddressOf()))) {
      return {};
    }
  }
  auto& pages = hit_textures::pages;
  const uint32_t id = pages.Use(picture.Get(), hit_textures::DEFINE_KEEP_TOP | hit_textures::DEFINE_ONE_CHANNEL);
  if (id == HIT_TEXTURE_NONE || !pages.Keep(id)) return {};
  ComPtr<ID3D11Resource> texture;
  picture->GetResource(texture.GetAddressOf());
  return {.word = id, .texture = texture.Get(), .version = pages.Version(texture.Get())};
}

// Every 64th frame: each mesh in the rays keeps its mask, drawn, placed or kept out of view, and each cluster set the mask its micromaps are
// of [RX rtx_texture_manager.cpp:1130 retainTexture: each live instance holds its own]. A mesh whose mask the game wrote since its capture,
// or whose id is nobody's any more, is captured again at its next draw. So is one that a texture of its materials is gone for
// (rt_material_table.hpp). runtime.mutex held.
inline void KeepMasks() {
  auto& pages = hit_textures::pages;
  for (auto& seen : std::views::values(runtime.known)) {
#ifdef TWATTILA_HIT_MATERIALS
    bool materials_kept = true;
    for (const uint32_t material : seen.held.materials) materials_kept = rt_material::surfaces.KeepAll(material) && materials_kept;
    if (!materials_kept && !std::exchange(seen.gone, true)) {
      seen.captured_again = false;
      seen.reshaped = true;  // still this mesh: it stands until it is captured again
    }
#endif
    if (seen.mask.word == 0) continue;
    const bool kept = pages.Keep(seen.mask.word & dlaa_bridge::RT_MASK_ID);
    if (seen.gone || (kept && pages.Version(seen.mask.texture) == seen.mask.version)) continue;
    seen.gone = true;
    seen.captured_again = false;
    seen.reshaped = true;  // the same mesh: its things stay, the undrawn ones too
  }
  for (auto& set : std::views::values(runtime.cluster_meshes)) {
    if (set.mask != 0 && !pages.Keep(set.mask)) {
      set.mask = 0;
    }
  }
  // A texture nobody holds any more: another one may get its address.
  std::erase_if(runtime.mask_writes, [&pages](const auto& entry) { return !pages.Holds(entry.first); });
}

// Where the game's thread's time for new cluster sets is added (CpuTime; null: nobody asks). runtime.mutex held.
inline int64_t* SetMainTicks() {
  return (runtime.timed || runtime.sets_wait) ? &runtime.set_main_ticks : nullptr;
}

// A compact draw's mesh (v16) without its cluster set yet: its index range copied for the CPU (new; Capture copies its
// first instance's captured corners after), those copies read (two frames on, never waiting) and its set made on a worker
// from its triangles in order of place (SortTriangles; MakeClusterSet took up to milliseconds a mesh on the game's busy
// thread), at a later draw its set and remap index buffer taken. All of a frame's new meshes at once, however many: rays
// through a mesh without its set cost many times as much [NV: RTX Remix a437ee8 rtx_blas_build_budget.h:41 "Skinned draws do
// not wait"; vk_animated_clusters renderer_raytrace_clusters.cpp:466-471]; only while the rays wait for them, past SET_MAIN_MS the
// others go on in the next picture. `corners_only`: never made without its corners (a draw left out: they come as soon as the
// captured buffer has room for one instance). `grass`: placed grass's vertices
// (null: another mesh), copied and read after the indices, so that its set has each triangle once. runtime.mutex held.
inline void PrepareClusterSet(ID3D11DeviceContext* native, uint64_t set_key, ID3D11Buffer* index_buffer, DXGI_FORMAT format, UINT offset,
                              UINT first_index, UINT index_count, bool corners_only = false, const GrassVertices* grass = nullptr) {
  const CpuTime timed(SetMainTicks());
  const auto [entry, added] = runtime.cluster_meshes.try_emplace(set_key);
  auto& mesh = entry->second;
  mesh.used_frame = runtime.frame;
  if (added) {
    mesh.first_frame = runtime.frame;
  }
  if (mesh.rewritten_frame != 0) {
    // The game wrote into its range after its indices were copied: a new set from the new indices, a frame after the write
    // (a deferred context's write lands when its list runs; this frame's trace still sends the old set its earlier draws
    // used) and once the last making is done. Sent again under its key, the helper's old set gives way.
    if (runtime.frame < mesh.rewritten_frame + 2
        || (mesh.making.valid() && mesh.making.wait_for(std::chrono::seconds(0)) != std::future_status::ready)) {
      return;
    }
    mesh = {.used_frame = runtime.frame, .first_frame = runtime.frame};
  }
  if (mesh.failed || mesh.remap || runtime.frame < mesh.ask_frame) return;
  static const int64_t most_ticks = [] {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    return frequency.QuadPart * SET_MAIN_MS / 1000;
  }();
  if (runtime.sets_wait && runtime.set_main_ticks > most_ticks) return;
  const auto refused = [&mesh] {
    mesh = {.used_frame = runtime.frame, .ask_frame = runtime.frame + (uint64_t{60} << std::min(mesh.refusals, 6u)), .refusals = mesh.refusals + 1,
            .first_frame = mesh.first_frame};
  };
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (mesh.making.valid()) {
    if (mesh.making.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    SetMaking made = mesh.making.get();
    dlaa_bridge::ClusterSetData& set = made.set;
    if (made.once != ONCE_NOT_YET) {
      mesh.once = made.once;
      mesh.same_winding = made.same_winding;
      mesh.gone = made.gone;
    }
    const D3D11_BUFFER_DESC remap_desc = {.ByteWidth = static_cast<UINT>(set.remap.size() * 4), .Usage = D3D11_USAGE_IMMUTABLE,
                                          .BindFlags = D3D11_BIND_INDEX_BUFFER};
    const D3D11_SUBRESOURCE_DATA remap_data = {.pSysMem = set.remap.data()};
    if (set.data.size() > dlaa_bridge::RT_CLUSTER_DATA_BYTES) {
      renodx::utils::log::i(std::format("[Total War] Ray tracing: a mesh of {} triangles is too large for a cluster set ({} bytes, {} at most): captured as triangles.",
                                   set.triangles, set.data.size(), dlaa_bridge::RT_CLUSTER_DATA_BYTES));
    }
    mesh.failed = set.triangles == 0 || set.data.size() > dlaa_bridge::RT_CLUSTER_DATA_BYTES;
    if (mesh.failed) return;
    if (FAILED(device->CreateBuffer(&remap_desc, &remap_data, mesh.remap.GetAddressOf()))) {
      refused();
      return;
    }
    mesh.data = std::move(set.data);
    mesh.vertices = static_cast<uint32_t>(set.remap.size());
    mesh.clusters = set.clusters;
    mesh.triangles = set.triangles;
    if (!made.kept.empty()) {
      const D3D11_BUFFER_DESC kept_desc = {.ByteWidth = static_cast<UINT>(made.kept.size() * 4), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_INDEX_BUFFER};
      const D3D11_SUBRESOURCE_DATA kept_data = {.pSysMem = made.kept.data()};
      if (SUCCEEDED(device->CreateBuffer(&kept_desc, &kept_data, mesh.kept.GetAddressOf()))) {
        mesh.kept_count = static_cast<uint32_t>(made.kept.size());
      }
    }
    if (!made.picture.empty()) {
      const D3D11_BUFFER_DESC picture_desc = {.ByteWidth = static_cast<UINT>(made.picture.size() * 4), .Usage = D3D11_USAGE_IMMUTABLE,
                                              .BindFlags = D3D11_BIND_INDEX_BUFFER};
      const D3D11_SUBRESOURCE_DATA picture_data = {.pSysMem = made.picture.data()};
      if (SUCCEEDED(device->CreateBuffer(&picture_desc, &picture_data, mesh.picture.GetAddressOf()))) {
        mesh.picture_count = static_cast<uint32_t>(made.picture.size());
        runtime.picture_sets.insert_or_assign(mesh.mesh_key, set_key);
      }
    }
    return;
  }
  // Its set on a worker. `vertices`: grass's bytes from vertex `lowest` on, `stride` a vertex (empty: its triangles stay as they are).
  const auto make_set = [&mesh](std::vector<uint32_t> indices, std::vector<std::array<float, 4>> corners, std::vector<uint8_t> vertices, UINT stride) {
    mesh.making = std::async(std::launch::async, [indices = std::move(indices), corners = std::move(corners), vertices = std::move(vertices), stride,
                                                  lowest = mesh.lowest_vertex, layout = mesh.grass_layout]() mutable {
      LARGE_INTEGER started;
      LARGE_INTEGER ended;
      QueryPerformanceCounter(&started);
      SetMaking made;
      // Each index's vertex. Bytes whose UV is not the captured corner's are not what was drawn (a wrong stride, offset, base vertex or
      // format, or written since): the triangles stay as they are then.
      std::vector<dlaa_bridge::VertexContent> content;
      if (!vertices.empty()) {
        const auto read_floats = [](const uint8_t* from, bool half, std::span<float> to) {
          for (size_t axis = 0; axis < to.size(); ++axis) {
            if (half) {
              DirectX::PackedVector::HALF value = 0;
              std::memcpy(&value, from + (axis * sizeof(value)), sizeof(value));
              to[axis] = DirectX::PackedVector::XMConvertHalfToFloat(value);
            } else {
              std::memcpy(&to[axis], from + (axis * sizeof(float)), sizeof(float));
            }
          }
        };
        // rt_capture.hlsli's RtHalfBits with RT_CAPTURE_UV_NEAREST, as the placed grass's captures have it, bit for bit. (Not
        // XMConvertFloatToHalf: its ties go to even and its tiny values stay.)
        const auto half_bits = [](float value) {
          const uint32_t bits = std::bit_cast<uint32_t>(value) + 0x1000u;
          const uint32_t sign = (bits >> 16) & 0x8000u;
          const int exponent = static_cast<int>((bits >> 23) & 0xFFu) - 112;
          if (exponent <= 0) return sign;
          if (exponent >= 31) return sign | 0x7C00u;
          return sign | (static_cast<uint32_t>(exponent) << 10) | ((bits >> 13) & 0x3FFu);
        };
        // -0 as 0.
        const auto content_bits = [](float value) {
          const auto bits = std::bit_cast<uint32_t>(value);
          return (bits == 0x80000000u ? 0u : bits);
        };
        made.once = ONCE_DONE;
        content.reserve(indices.size());
        for (size_t corner = 0; corner < indices.size(); ++corner) {
          const uint8_t* const vertex = vertices.data() + (size_t{indices[corner] - lowest} * stride);
          std::array<float, 3> place = {};
          std::array<float, 2> uv = {};
          read_floats(vertex + layout.place, layout.half_place, place);
          read_floats(vertex + layout.uv, layout.half_uv, uv);
          if ((half_bits(uv[0]) | (half_bits(uv[1]) << 16)) != std::bit_cast<uint32_t>(corners[corner][3])) {
            made.once = ONCE_OTHER_BYTES;
            break;
          }
          content.push_back({content_bits(place[0]), content_bits(place[1]), content_bits(place[2]), content_bits(uv[0]), content_bits(uv[1]),
                             uint32_t{vertex[layout.weight]}});
        }
      }
      if (made.once == ONCE_DONE) {
        if (grass_pictures) {
          made.picture = grass_picture::Once(indices, vertices, lowest, stride, layout.second_normal);
        }
        made.same_winding = dlaa_bridge::KeepTrianglesOnce(&indices, &corners, content);
        made.gone = static_cast<uint32_t>((content.size() - indices.size()) / 3);
      }
      // Its first pose by mesh vertex, read before SortTriangles puts the triangles, not their corners, in another order. None
      // where the captures are clip-space (SV_Position). [OURS OP-244: NVIDIA's samples give the model's resting places, which only
      // the game's own vertex shaders can unpack here; the shape counts, not the place.]
      std::vector<std::array<float, 3>> positions;
      if (!clip_captures && !indices.empty() && corners.size() >= indices.size()) {
        if (const uint32_t highest = std::ranges::max(indices); highest < (1u << 24)) {
          positions.resize(size_t{highest} + 1, std::array<float, 3>{NAN, NAN, NAN});
          for (size_t corner = 0; corner < indices.size(); ++corner) std::copy_n(corners[corner].begin(), 3, positions[indices[corner]].begin());
        }
      }
      dlaa_bridge::SortTriangles(indices, corners);
      made.set = dlaa_bridge::MakeClusterSet(indices, positions);
      if (made.once == ONCE_DONE) {
        made.kept = std::move(indices);
      }
      QueryPerformanceCounter(&ended);
      runtime.set_ticks += ended.QuadPart - started.QuadPart;
      return made;
    });
  };
  if (mesh.vertex_staging) {
    if (runtime.frame < mesh.vertices_frame + 2) return;
    D3D11_MAPPED_SUBRESOURCE mapped_vertices = {};
    const HRESULT read = native->Map(mesh.vertex_staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped_vertices);
    if (read == DXGI_ERROR_WAS_STILL_DRAWING) return;
    ++runtime.set_builds;
    std::vector<uint8_t> vertices;
    if (SUCCEEDED(read)) {
      const auto* bytes = static_cast<const uint8_t*>(mapped_vertices.pData);
      vertices.assign(bytes, bytes + (mesh.end_vertex_byte - mesh.first_vertex_byte));
      native->Unmap(mesh.vertex_staging.Get(), 0);
    } else {
      mesh.once = ONCE_BUFFER_REFUSED;
    }
    mesh.vertex_staging.Reset();
    make_set(std::exchange(mesh.read_indices, {}), std::exchange(mesh.read_corners, {}), std::move(vertices), grass->stride);
    return;
  }
  // The buffer's write watch (OnIndexWrite).
  const auto watch = [set_key](ID3D11Buffer* buffer) {
    if (auto& keys = runtime.index_buffer_sets[reinterpret_cast<uint64_t>(buffer)]; std::ranges::find(keys, set_key) == keys.end()) {
      keys.push_back(set_key);
    }
    index_buffers_held.store(true, std::memory_order_relaxed);
  };
  const UINT index_bytes = (format == DXGI_FORMAT_R16_UINT) ? 2u : 4u;
  if (!mesh.staging) {
    D3D11_BUFFER_DESC desc = {};
    index_buffer->GetDesc(&desc);
    const uint64_t first = uint64_t{offset} + (uint64_t{first_index} * index_bytes);
    const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = index_count * index_bytes, .Usage = D3D11_USAGE_STAGING,
                                            .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    // An index buffer the GPU may write (stream output, UAVs) can change with no write seen: no set.
    mesh.failed = (format != DXGI_FORMAT_R16_UINT && format != DXGI_FORMAT_R32_UINT) || desc.Usage == D3D11_USAGE_DYNAMIC
                  || (desc.BindFlags & (D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_UNORDERED_ACCESS)) != 0
                  || first + staging_desc.ByteWidth > desc.ByteWidth;
    if (mesh.failed) return;
    if (FAILED(device->CreateBuffer(&staging_desc, nullptr, mesh.staging.GetAddressOf()))) {
      refused();
      return;
    }
    mesh.indices = index_buffer;
    mesh.first_byte = first;
    mesh.end_byte = first + staging_desc.ByteWidth;
    watch(index_buffer);
    const D3D11_BOX range = {.left = static_cast<UINT>(first), .top = 0, .front = 0, .right = static_cast<UINT>(first) + staging_desc.ByteWidth,
                             .bottom = 1, .back = 1};
    native->CopySubresourceRegion(mesh.staging.Get(), 0, 0, 0, 0, index_buffer, 0, &range);
    mesh.copied_frame = runtime.frame;
    return;
  }
  if (runtime.frame < mesh.copied_frame + 2) return;
  if (!mesh.corners && (corners_only || runtime.frame < mesh.copied_frame + CORNER_FRAMES)) return;
  // Its corners (copied with its indices or at a later full capture; not yet read back: the next frame).
  std::vector<std::array<float, 4>> corners;
  if (mesh.corners) {
    D3D11_MAPPED_SUBRESOURCE mapped_corners = {};
    const HRESULT read = native->Map(mesh.corners.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped_corners);
    if (read == DXGI_ERROR_WAS_STILL_DRAWING) return;
    if (SUCCEEDED(read)) {
      const auto* first_corner = static_cast<const std::array<float, 4>*>(mapped_corners.pData);
      corners.assign(first_corner, first_corner + index_count);
      native->Unmap(mesh.corners.Get(), 0);
    }
  }
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  const HRESULT result = native->Map(mesh.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
  if (result == DXGI_ERROR_WAS_STILL_DRAWING) return;
  ++runtime.set_builds;
  std::vector<uint32_t> indices(index_count);
  if (SUCCEEDED(result)) {
    if (index_bytes == 2) {
      std::copy_n(static_cast<const uint16_t*>(mapped.pData), index_count, indices.begin());
    } else {
      std::memcpy(indices.data(), mapped.pData, size_t{index_count} * 4);
    }
    native->Unmap(mesh.staging.Get(), 0);
  }
  mesh.staging.Reset();
  mesh.corners.Reset();
  mesh.unsorted = corners.size() < index_count;
  mesh.failed = FAILED(result);
  if (mesh.failed) return;
  if (grass != nullptr) {
    mesh.grass = true;
    if (!grass->layout) {
      mesh.once = ONCE_NO_LAYOUT;
    } else if (mesh.unsorted) {
      mesh.once = ONCE_OTHER_BYTES;  // no corners to hold them against
    } else {
      const auto [lowest, highest] = std::ranges::minmax(indices);
      const GrassLayout& layout = *grass->layout;
      D3D11_BUFFER_DESC desc = {};
      grass->buffer->GetDesc(&desc);
      const int64_t first = int64_t{grass->offset} + ((int64_t{grass->base_vertex} + lowest) * grass->stride);
      const int64_t end = first + ((int64_t{highest} - lowest + 1) * grass->stride);
      const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = static_cast<UINT>(end - first), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      // (Dynamic: never here from Capture, whose placed draws have no dynamic buffer in this slot.)
      if (first < 0 || end > int64_t{desc.ByteWidth} || desc.Usage == D3D11_USAGE_DYNAMIC
          || (desc.BindFlags & (D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_UNORDERED_ACCESS)) != 0
          || std::max({layout.place + (layout.half_place ? 8u : 12u), layout.uv + (layout.half_uv ? 4u : 8u), layout.weight + 1u}) > grass->stride
          || FAILED(device->CreateBuffer(&staging_desc, nullptr, mesh.vertex_staging.GetAddressOf()))) {
        mesh.once = ONCE_BUFFER_REFUSED;
      } else {
        mesh.vertices_held = grass->buffer;
        mesh.first_vertex_byte = static_cast<uint64_t>(first);
        mesh.end_vertex_byte = static_cast<uint64_t>(end);
        mesh.lowest_vertex = lowest;
        mesh.grass_layout = layout;
        mesh.mesh_key = grass->mesh_key;
        mesh.vertices_frame = runtime.frame;
        mesh.read_indices = std::move(indices);
        mesh.read_corners = std::move(corners);
        watch(grass->buffer);
        const D3D11_BOX range = {.left = static_cast<UINT>(first), .top = 0, .front = 0, .right = static_cast<UINT>(end), .bottom = 1, .back = 1};
        native->CopySubresourceRegion(mesh.vertex_staging.Get(), 0, 0, 0, 0, grass->buffer, 0, &range);
        if (!std::exchange(runtime.grass_layout_logged, true)) {
          renodx::utils::log::i(std::format("[Total War] Ray tracing: grass vertices of {} bytes: places as {} at {}, UVs as {} at {}, sway weight at {}.",
                                            grass->stride, layout.half_place ? "halves" : "floats", layout.place, layout.half_uv ? "halves" : "floats", layout.uv,
                                            layout.weight));
        }
        return;
      }
    }
  }
  make_set(std::move(indices), std::move(corners), {}, 0);
}

// Batched Unit Capture: the corners of the batched draws streamed since the last flush made (their SceneShader::batch_compute
// over their meshes and rows, a dispatch a run of draws on one animation texture, under NVIDIA's UAV overlap) and copied to
// their places in `captured`, in turns of BATCH_OUTPUT_TEXELS (not written there directly: D3D11 refuses a buffer that is both
// stream output and UAV, E_INVALIDARG on WARP and NVIDIA). Before the trace, before the game writes their bones again
// (FlushUnitCaptures) and when a draw finds the streamed room full. The game's compute bindings it changes put back.
// runtime.mutex held.
inline void FlushBatch(ID3D11DeviceContext* native) {
  DropGoneCaptures();
  auto& draws = runtime.batch_draws;
  batch_pending.store(false, std::memory_order_relaxed);
  if (draws.empty()) return;
  auto& objects = runtime.objects;
  ComPtr<ID3D11ComputeShader> game_shader;
  BoundSlots<ID3D11ShaderResourceView, 5> game_views;
  ComPtr<ID3D11UnorderedAccessView> game_uav;
  BoundSlots<ID3D11Buffer, 2> game_constants;
  native->CSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
  native->CSGetShaderResources(0, static_cast<UINT>(game_views.size()), game_views.data());
  native->CSGetUnorderedAccessViews(0, 1, game_uav.GetAddressOf());
  native->CSGetConstantBuffers(2, static_cast<UINT>(game_constants.size()), game_constants.data());
  const std::array<ID3D11ShaderResourceView*, 3> batch_views = {objects.batch_meshes_srv.Get(), objects.batch_rows_srv.Get(),
                                                                objects.batch_draws_srv.Get()};
  const std::array<ID3D11Buffer*, 2> batch_constants = {objects.batch_width.Get(), objects.batch_run.Get()};
  auto& table = runtime.batch_table;
  for (size_t first = 0; first < draws.size();) {
    // A turn: the draws whose corners fit the output, in runs of one shader, animation texture and width (a dispatch each).
    table.clear();
    size_t end = first;
    uint32_t texels = 0;
    uint32_t run_first = 0;
    uint32_t run_groups = 0;
    std::vector<std::array<uint32_t, 3>> runs;  // the table's first draw, draws, groups
    for (; end < draws.size() && texels + (draws[end].vertices * draws[end].instances) <= BATCH_OUTPUT_TEXELS; ++end) {
      const auto& draw = draws[end];
      if (end != first && (draw.shader != draws[end - 1].shader || draw.animation_map != draws[end - 1].animation_map
                           || draw.animation_width != draws[end - 1].animation_width)) {
        runs.push_back({run_first, static_cast<uint32_t>(table.size()) - run_first, run_groups});
        run_first = static_cast<uint32_t>(table.size());
        run_groups = 0;
      }
      table.push_back({draw.mesh_first, draw.vertices, draw.rows_first, draw.instances, texels, run_groups, draw.stale ? 1u : 0u, 0u});
      run_groups += ((draw.vertices * draw.instances) + 63) / 64;
      texels += draw.vertices * draw.instances;
    }
    runs.push_back({run_first, static_cast<uint32_t>(table.size()) - run_first, run_groups});
    const D3D11_BOX table_bytes = {.left = 0, .top = 0, .front = 0, .right = static_cast<UINT>(table.size() * sizeof(table[0])), .bottom = 1, .back = 1};
    native->UpdateSubresource(objects.batch_draws.Get(), 0, &table_bytes, table.data(), 0, 0);
    native->CSSetShaderResources(2, static_cast<UINT>(batch_views.size()), batch_views.data());
    native->CSSetUnorderedAccessViews(0, 1, objects.batch_output_uav.GetAddressOf(), nullptr);
    native->CSSetConstantBuffers(2, static_cast<UINT>(batch_constants.size()), batch_constants.data());
    if (objects.uav_overlap_begin != nullptr) objects.uav_overlap_begin(native, 0);
    for (const auto& [run_draw, run_draws, groups] : runs) {
      const auto& draw = draws[first + run_draw];
      const std::array<float, 4> width = {0.f, 0.f, draw.animation_width, 0.f};
      const std::array<uint32_t, 4> run = {run_draw, run_draws, groups, std::bit_cast<uint32_t>(draw.animation_width)};
      native->UpdateSubresource(objects.batch_width.Get(), 0, nullptr, width.data(), 0, 0);
      native->UpdateSubresource(objects.batch_run.Get(), 0, nullptr, run.data(), 0, 0);
      native->CSSetShader(objects.batch_shaders[draw.shader].compute.Get(), nullptr, 0);
      native->CSSetShaderResources(0, 1, draw.animation_map.GetAddressOf());
      native->Dispatch(std::min(groups, 65535u), (groups + 65534) / 65535, 1);
    }
    if (objects.uav_overlap_end != nullptr) objects.uav_overlap_end(native);
    ID3D11UnorderedAccessView* no_uav = nullptr;
    native->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
    // Into their piece or `captured`, a copy a stretch of draws whose places follow each other there.
    if (InPieces()) dlaa_bridge::BeforePieceWrites(native);
    for (size_t copied = first; copied < end;) {
      size_t next = copied + 1;
      while (next < end && draws[next].captured_first == draws[next - 1].captured_first + (draws[next - 1].vertices * draws[next - 1].instances)) ++next;
      const uint32_t from = table[copied - first][4];
      const uint32_t to = table[next - 1 - first][4] + (draws[next - 1].vertices * draws[next - 1].instances);
      const D3D11_BOX stretch = {.left = from * 16, .top = 0, .front = 0, .right = to * 16, .bottom = 1, .back = 1};
      native->CopySubresourceRegion(CornersBuffer(draws[copied].captured_first), 0, (draws[copied].captured_first & dlaa_bridge::RT_PIECE_CORNER) * 16, 0, 0,
                                    objects.batch_output.Get(), 0, &stretch);
      copied = next;
    }
    first = end;
  }
  native->CSSetShader(game_shader.Get(), nullptr, 0);
  native->CSSetShaderResources(0, static_cast<UINT>(game_views.size()), game_views.data());
  constexpr UINT KEEP_COUNT = UINT_MAX;
  native->CSSetUnorderedAccessViews(0, 1, game_uav.GetAddressOf(), &KEEP_COUNT);
  native->CSSetConstantBuffers(2, static_cast<UINT>(game_constants.size()), game_constants.data());
  if (frame_trace::Tracing()) {
    frame_trace::Mark(std::format("ray tracing: {} batched unit draws' corners made", draws.size()));
  }
  if (!runtime.batch_logged) {
    runtime.batch_logged = true;
    renodx::utils::log::i(std::format("[Total War] Ray tracing: Batched Unit Capture applied: {} unit draws' corners made in one pass.", draws.size()));
  }
  ClearBatch();
}

// The cull mode of the rasterizer state bound now (none bound: D3D11's default).
inline D3D11_CULL_MODE BoundCullMode(ID3D11DeviceContext* native) {
  ComPtr<ID3D11RasterizerState> rasterizer;
  native->RSGetState(rasterizer.GetAddressOf());
  if (!rasterizer) return D3D11_CULL_BACK;
  D3D11_RASTERIZER_DESC desc = {};
  rasterizer->GetDesc(&desc);
  return desc.CullMode;
}

// The square of a 2 x 2 sun map (left to right, then down: 1 to 4, near to far) the viewport bound now starts in.
inline uint32_t SunMapSquare(ID3D11DeviceContext* native, UINT width, UINT height) {
  UINT viewport_count = 1;
  D3D11_VIEWPORT viewport = {};
  native->RSGetViewports(&viewport_count, &viewport);
  const bool right = viewport.TopLeftX * 2.f >= static_cast<float>(width);
  const bool lower = viewport.TopLeftY * 2.f >= static_cast<float>(height);
  return 1u + (right ? 1u : 0u) + (lower ? 2u : 0u);
}

// The camera and the depth a scene draw is drawn with; false: neither the main view's (its depth has the display's size, single-sampled)
// nor, for `cascade_draw`, a sun map's. A cascade's draw takes the main view's matrix from this frame's main-view captures: `camera` stays
// as it is. runtime.mutex held.
inline bool ReadDrawView(ID3D11DeviceContext* native, uint32_t shader_hash, bool cascade_draw, Camera* camera, D3D11_TEXTURE2D_DESC* depth_desc) {
  ComPtr<ID3D11DepthStencilView> depth_view;
  native->OMGetRenderTargets(0, nullptr, depth_view.GetAddressOf());
  if (!depth_view) return false;
  if (!cascade_draw) {
    if (host.capture_camera != nullptr) {
      if (!host.capture_camera(native, camera)) return false;
    } else {
      ComPtr<ID3D11Buffer> camera_buffer;
      native->VSGetConstantBuffers(host.camera_slot, 1, camera_buffer.GetAddressOf());
      if (!camera_buffer || !host.camera(camera_buffer.Get(), camera)) return false;
    }
  }
  auto& depth_seen = runtime.depth_seen;
  if (const bool seen = depth_seen.view == depth_view; !seen || StateCheck()) {
    ComPtr<ID3D11Resource> depth_resource;
    depth_view->GetResource(depth_resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> depth_texture;
    D3D11_TEXTURE2D_DESC read_desc = {};
    const bool texture_2d = SUCCEEDED(depth_resource.As(&depth_texture));
    if (texture_2d) {
      depth_texture->GetDesc(&read_desc);
    }
    if (!seen) {
      depth_seen = {.view = depth_view, .desc = read_desc, .texture_2d = texture_2d};
    } else if (texture_2d != depth_seen.texture_2d || std::memcmp(&read_desc, &depth_seen.desc, sizeof(read_desc)) != 0) {
      StateMismatch("the depth's description read once", shader_hash);
    }
  }
  if (!depth_seen.texture_2d) return false;
  *depth_desc = depth_seen.desc;
  if (cascade_draw) {
    return (host.cascade_target != nullptr) ? host.cascade_target(*depth_desc)
                                            : (depth_desc->ArraySize == 4 && depth_desc->Width == depth_desc->Height);
  }
  const std::array<UINT, 2> main_size = host.depth_at_render_size ? host.render_size()
                                                                   : std::array<UINT, 2>{dlaa_bridge::bridge.width, dlaa_bridge::bridge.height};
  return depth_desc->SampleDesc.Count == 1 && depth_desc->Width == main_size[0] && depth_desc->Height == main_size[1];
}

// After a scene draw of the main view: a draw not yet in the scene is drawn once more into the stream-output buffer.
// A cascade's draw before it (OnSceneDraw), and a host's (host.scene_draw: OnAnyDraw): it needs nothing the draw does, and
// a later callback's skip of that draw would drop a post callback.
// `ground` (CaptureGround): ground of which nothing was drawn before in this frame; not 0: a still piece, under this key.
template <typename Context>
void Capture(Context& command, const SceneShader& shader, std::optional<uint64_t> ground = std::nullopt) {
  const bool ground_piece = ground.value_or(0u) != 0u;
  const bool traced = frame_trace::Tracing();
  if (traced) {
    frame_trace::Mark(std::format("ray tracing capture: vs {:08X} ps {:08X}", shader.hash,
                                  renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader,
                                                                             &command.bound_state_cache)));
    Count(CENSUS_CAPTURES);
  }
  auto* native = NativeContext(command.cmd_list);
  if (native == nullptr) return;
  if (host.game_input_layout != nullptr) {
    host.game_input_layout(native);
  }
  const CpuTime timed(runtime.timed ? &runtime.costs.capture_ticks : nullptr);
  // Draws after this frame's trace (past its pass: forward and transparent ones) stay out (Trace and Update run on this
  // thread too), but the leaves and grass near the camera that the game blends (SceneShader::blended_pixel_shaders): they go into the next
  // frame's trace [NV: what is alpha-blended stands in one scene with all else, Godot path tracing render_raytracing.cpp:4099-4103]. For grass
  // there is no other way, it is drawn nowhere before the light. [OURS for the leaves: the sun map's draws of this frame have them too, without
  // the materials of the hits and with another level of detail; one way for both, a frame late, holds the mesh, sway and material of the picture.]
  const bool late = runtime.traced_frame == runtime.frame || runtime.uncounted_frame == runtime.frame;
  late_draw_in_rays.store(false, std::memory_order_relaxed);
  if (late
      && (shader.blended_pixel_shaders.empty()
          || !std::ranges::binary_search(
              shader.blended_pixel_shaders,
              renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache)))) {
    if (host.object_engine != nullptr && runtime.settings.debug_log) {
      const std::unique_lock lock(runtime.mutex);
      ++runtime.object_report.after_trace[shader.hash];
    }
    return;
  }
#ifdef TWATTILA_HIT_MATERIALS
  if (late && see_through_capture::Asked()) {
    const std::unique_lock lock(runtime.mutex);
    see_through_capture::Capture(&command, native, shader.hash, runtime.positions.inverse_view_projection);
  }
#endif
  // Not into the shared pieces: they start again at the front behind the trace, so these corners and rows would lie over those that this frame's
  // later requests still read. They need the second set (rt_pieces.hpp Turn), which is made only while the helper keeps last frame's scene. The
  // layers' own buffers above need none. Nor into a recording, which has no pieces: its play traces what the game traces.
  if (late && (InPieces() || dlaa_bridge::RecorderAsked())) return;
  const uint64_t trace_frame = runtime.frame + (late ? 1u : 0u);  // whose trace takes the draw
  // The Debug View's scene test: a part of the scene alone.
  const uint32_t test = runtime.settings.scene_test;
  if ((test == 1 && !shader.terrain) || (test == 3 && shader.foliage)) return;
  // Objects and trees: the placed rows; a table without rows (WH3's clip-space captures) has no such mark.
  if (test == 2) {
    const bool has_rows = std::ranges::any_of(scene_shaders, [](const SceneShader& entry) { return !entry.rows_shader.empty(); });
    if (has_rows ? shader.rows_shader.empty() : (shader.terrain || (shader.dynamic && !shader.rigid))) return;
  }
  // Placed grass and leaves are drawn twice a frame by one vertex shader, depth prefill (no target 0) then G-buffer. The
  // G-buffer draw alone: with both, the share paid twice, and past it an instance hidden by one (its swaying copy traced)
  // and shown by the other raced in rt_place's dedupe (ATN's LotR grass: shadows flickering near the camera). Cloth and sails
  // too, should the game prefill them: their texels paid twice for one sheet.
  if (shader.grass && !GrassMet()) return;
  if (shader.held_row != nullptr && *shader.held_row == 0.f) return;
  bool thin = shader.thin || (shader.thin_row != nullptr && *shader.thin_row != 0.f)
              || (!shader.thin_pixel_shaders.empty()
                  && std::ranges::find(shader.thin_pixel_shaders,
                                       renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader,
                                                                                  &command.bound_state_cache))
                         != shader.thin_pixel_shaders.end());
  const bool cascade_draw = !shader.cascade_keep.empty();
  if (cascade_draw && !(shader.terrain ? runtime.settings.terrain_outside_view : runtime.settings.casters_out_of_view)) return;
  if (traced && cascade_draw) {
    Count(CENSUS_CASCADE);
  }
  if (!cascade_draw && !late && ((shader.foliage && !shader.rows_shader.empty()) || thin)) {
    ComPtr<ID3D11RenderTargetView> colour_target;
    native->OMGetRenderTargets(1, colour_target.GetAddressOf(), nullptr);
    if (!colour_target) return;
  }
  const auto& arguments = command.arguments;
  constexpr bool INDEXED = std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::DrawIndexedArguments>;
  uint32_t card_species = 0;  // a far tree whose cards the helper has: placed, nothing of the draw but its instances' rows goes
  if constexpr (INDEXED) {
    if (shader.far_tree && runtime.settings.far_tree_species && !cascade_draw) {
      ComPtr<ID3D11ShaderResourceView> picture;
      ComPtr<ID3D11Buffer> vertices;
      ComPtr<ID3D11Buffer> indices;
      tree_species::Species::Draw card = {.first_index = arguments.first_index, .base_vertex = arguments.vertex_offset};
      native->PSGetShaderResources(shader.mask_slot, 1, picture.GetAddressOf());
      native->IAGetVertexBuffers(0, 1, vertices.GetAddressOf(), &card.stride, &card.vertex_offset);
      native->IAGetIndexBuffer(indices.GetAddressOf(), &card.index_format, &card.index_offset);
      card.vertices = vertices.Get();
      card.indices = indices.Get();
      card.picture = hit_textures::pages.Use(picture.Get(), hit_textures::DEFINE_KEEP_TOP);
      if (const auto content = hit_textures::pages.ContentOf(card.picture)) {
        const auto& [hash, view_format, size, mips] = *content;
        card.content = {.hash = hash, .view_format = static_cast<DXGI_FORMAT>(view_format), .size = size, .mips = mips};
      }
      const std::unique_lock lock(runtime.mutex);
      const uint32_t species = runtime.trees.OnDraw(native, card);
      // Asked at every draw: the helper can let a tree's cards go at any time.
      if (!shader.card_rows_shader.empty() && runtime.trees.StateOf(species) == tree_species::STATE_BAKED) {
        card_species = species;
      }
    }
  }
  if (shader.sun_facing && !(shader.far_tree ? runtime.settings.far_tree_shadows : runtime.settings.sprite_shadows)) return;
  // A placed draw (a shader with a record version, v14: rigid objects, tree branches and leaves): its BLAS keyed by its
  // geometry alone and built once from its first instance's triangles, placed every frame it is drawn from its
  // instances' rows (the game's per-instance stream, which it repacks every frame it culls: keyed by that, every draw
  // was a new mesh every frame while the camera moved, ATN 2026-10-28).
  // A draw from a dynamic vertex buffer (rewritten whenever the game likes) is captured every frame, as units are: a mesh
  // with a record version by its first one (by its geometry it was a new mesh again and again; its instances' stream is
  // placed), any other by any (the terrain draws its pieces from a dynamic instance stream refilled in the same places:
  // keyed by it, pieces of earlier views stayed in the scene, black bands, pulsing shadows, ATN 2026-10-28).
  bool dynamic = card_species == 0 && !ground_piece
                 && (shader.dynamic || shader.follows_camera || (shader.dynamic_row != nullptr && *shader.dynamic_row != 0.f)
                     || (host.placed_row != nullptr && *host.placed_row == 0.f && !shader.rows_shader.empty()));
  BoundInput input(native, shader.hash);
  if (StateCheck()) {
    static std::atomic_uint32_t checked = 0;
    if (checked.fetch_add(1, std::memory_order_relaxed) + 1 == 100000) {
      renodx::utils::log::i("[Total War] State check: 100000 captures checked (each difference is logged).");
    }
  }
  // Where its object stands (Host::object_engine). Not an instanced group: its rows are the draw's own (Host::unreal), or it stays as its
  // buffers tell it.
  const bool by_matrix = host.object_engine != nullptr && shader.layout == nullptr && shader.key_family == 0u
                         && (arguments.instance_count <= 1 || host.object_engine->scatter_shader != 0);
  object_places::Object world_object;
  // The main view's camera, read once a frame; null: not known.
  const auto object_camera = [&]() -> const Camera* {
    if (runtime.object_camera_frame != runtime.frame || runtime.frame == 0) {
      if (host.capture_camera == nullptr || !host.capture_camera(native, &runtime.object_camera)) return nullptr;
      runtime.object_camera_frame = runtime.frame;
    }
    return &runtime.object_camera;
  };
  std::optional<uint64_t> own_place;  // captured every frame: its place tells it from its mesh's other objects
  if (by_matrix) {
    bool other_camera = false;
    const object_places::Source* source = object_places::FindShader(shader.hash);
    if (source == nullptr) {
      const std::unique_lock lock(runtime.mutex);
      if (const auto code = game_code.find(shader.hash); code != game_code.end()) {
        source = object_places::AddShader(shader.hash, code->second);
      }
    }
    if (source != nullptr) {
      const auto camera_position = [&](std::array<float, 3>* position) {
        // Captured every frame: only compared within it. A cascade's draw has another camera.
        other_camera = cascade_draw;
        if (dynamic || other_camera) return true;
        const Camera* view = object_camera();
        if (view == nullptr) return false;
        *position = view->position;
        return true;
      };
      world_object = object_places::ReadObject(native, Context1(native, shader.hash), *source, arguments.first_instance,
                                               std::max(arguments.instance_count, 1u), camera_position);
    }
    // An instanced draw of several objects (Unreal joins one mesh's) is each one's draw.
    if (world_object.apart) {
      Context one = command;
      one.arguments.instance_count = 1;
      for (UINT instance = 0; instance < arguments.instance_count; ++instance) {
        one.arguments.first_instance = arguments.first_instance + instance;
        Capture(one, shader);
      }
      return;
    }
    dynamic = dynamic || other_camera || !world_object.read;
    if (world_object.read && shader.mask_transform != nullptr) {
      // Its mask's scale is in the UVs captured with its mesh: a part of its shape.
      for (const MaskTransform::Register& constant : shader.mask_transform->registers) {
        ComPtr<ID3D11Buffer> material;
        D3D11_BOX bytes = {};
        BoundConstant(native, shader.hash, constant, &material, &bytes);
        world_object.place.shape = object_places::MixConstant(world_object.place.shape, material.Get(), bytes.left);
      }
    }
  }
  bool written = false;  // its first vertex buffer is the processor's to write
  if (!dynamic && card_species == 0 && !ground_piece) {
    const UINT slots = ((shader.rows_shader.empty() && shader.layout == nullptr) ? static_cast<UINT>(input.vertex_buffers.size()) : 1u);
    input.ReadVertexBuffers(slots);
    for (UINT slot = 0; slot < slots; ++slot) {
      if (input.vertex_buffers[slot] == nullptr) continue;
      // Of an object's: those its input layout reads, but its number's.
      if (world_object.read && (((world_object.vertex_slots >> slot) & 1) == 0 || slot == world_object.number_slot)) continue;
      D3D11_BUFFER_DESC buffer_desc = {};
      input.vertex_buffers[slot]->GetDesc(&buffer_desc);
      dynamic = dynamic || buffer_desc.Usage == D3D11_USAGE_DYNAMIC;
      written = written || (slot == 0 && buffer_desc.Usage == D3D11_USAGE_DYNAMIC);
      if (traced) {
        Count(CENSUS_DESCRIBED);
      }
    }
    if constexpr (INDEXED) {
      // Mapped indices neither: their writes aren't seen (OnMapIndices).
      if (world_object.read && !dynamic) {
        input.ReadIndexBuffer();
        if (input.index_buffer != nullptr) {
          D3D11_BUFFER_DESC buffer_desc = {};
          input.index_buffer->GetDesc(&buffer_desc);
          dynamic = buffer_desc.Usage == D3D11_USAGE_DYNAMIC;
        }
      }
    }
  }
  if (world_object.read && dynamic) {
    own_place = object_places::PlaceKey(world_object.place);
    world_object.read = false;
  }
  const bool told_by_place = world_object.read || own_place;
  if (!thin && written && !cascade_draw && shader.thin_when_written) {
    // Its G-buffer draw alone, as the cloth above.
    ComPtr<ID3D11RenderTargetView> colour_target;
    native->OMGetRenderTargets(1, colour_target.GetAddressOf(), nullptr);
    if (!colour_target) return;
    thin = true;
  }
  const bool placed = card_species != 0 || ((!shader.rows_shader.empty() || shader.layout != nullptr) && !dynamic);
  // Placed by its rows or not at all: its capture shader isn't the game's, and streamed out every frame is far too much (61 M indices on the replay).
  if (cascade_draw && !shader.rows_shader.empty() && !placed) return;
  const UINT instances = placed ? std::max(arguments.instance_count, 1u) : 1u;
  UINT vertex_count = 0;  // a whole capture's
  if constexpr (INDEXED) {
    vertex_count = arguments.index_count * (placed ? 1u : std::max(arguments.instance_count, 1u));
  } else {
    vertex_count = arguments.vertex_count * (placed ? 1u : std::max(arguments.instance_count, 1u));
  }
  // SceneShader::capture_geometry_shader: points in, two triangles out each.
  const bool geometry_capture = !shader.capture_geometry_shader.empty();
  if (geometry_capture) {
    vertex_count *= 6;
  }
  UINT row_texels = placed ? instances * 4u : (world_object.read ? object_places::ROW_TEXELS : 0u);
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  native->IAGetPrimitiveTopology(&topology);
  D3D11_PRIMITIVE_TOPOLOGY drawn_topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
  if (shader.tessellated) {
    drawn_topology = D3D11_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST;
  } else if (shader.patch_triangles) {
    drawn_topology = D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST;
  } else if (geometry_capture) {
    drawn_topology = D3D11_PRIMITIVE_TOPOLOGY_POINTLIST;
  }
  // A dynamic draw's triangle strip (the ships' rigging, rope.hlsl vs30_main_rigid: DEBUG44's missing rope shadows): stream
  // output writes its triangles as a list, 3 x (count - 2) vertices an instance; one cut by a strip-cut index writes fewer
  // (its range emptied first, below). Never compact: its indices aren't a list's.
  const bool strip = dynamic && !placed && topology == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP && drawn_topology == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
  if (strip) {
    UINT strip_count = 0;
    if constexpr (INDEXED) {
      strip_count = arguments.index_count;
    } else {
      strip_count = arguments.vertex_count;
    }
    vertex_count = (strip_count < 3) ? 0u : (strip_count - 2) * 3 * std::max(arguments.instance_count, 1u);
  }
  // Skinned soldiers and horses. Not the sprite soldiers and far trees: cards, drawn after the soldiers (about 0.5M texels), so
  // from the quarter kept for the others.
  const bool unit = shader.dynamic && !shader.rigid && !shader.grass && !thin && !shader.tessellated && !shader.sun_facing;
  size_t scene_kind = SCENE_REST;
  if (shader.terrain) {
    scene_kind = SCENE_TERRAIN;
  } else if (shader.sun_facing) {
    scene_kind = SCENE_CARDS;
  } else if (shader.grass) {
    scene_kind = SCENE_GRASS;
  } else if (unit) {
    scene_kind = SCENE_SOLDIERS;
  }
  if ((topology != drawn_topology && !strip) || vertex_count == 0 || vertex_count > MAX_VERTICES || (geometry_capture && clip_captures)) {
    if (vertex_count != 0) {
      if (traced) {
        Count(CENSUS_LEFT_OUT);
      }
      const std::unique_lock lock(runtime.mutex);
      if (dynamic && runtime.timed) {
        runtime.scene.Count(scene_kind, MISSING_SIZE, SET_NEVER,
                            {.draws = 1, .triangles = vertex_count / 3, .corners = vertex_count, .small_corners = vertex_count});
      }
      if (runtime.left_out_logged.insert(shader.hash).second) {
        renodx::utils::log::i(std::format("[Total War] Ray tracing: left out: vs {:08X}, topology {}, {} vertices.", shader.hash,
                                          static_cast<int>(topology), vertex_count));
      }
    }
    return;
  }
  // Rigid objects seen moving stay out (a mesh's shadow where it stood); placed ones go where they are drawn, every frame.
  bool moving = !shader.terrain && !dynamic && shader.moving;
  if (!shader.terrain && !dynamic && !moving && card_species == 0) {
    if constexpr (INDEXED) {
      if (host.moving_indexed != nullptr) {
        input.ReadIndexBuffer();
        moving = host.moving_indexed(input.index_buffer, input.index_offset, arguments);
      }
    } else if (host.moving != nullptr) {
      input.ReadIndexBuffer();
      moving = host.moving(input.index_buffer, input.index_offset, arguments);
    }
  }
  if (moving && !placed) return;
  dlaa_bridge::BodyRecord body;
  if ((dynamic || placed) && !cascade_draw && bodies_wanted.load(std::memory_order_relaxed)) {
    if constexpr (INDEXED) {
      if (host.body_record_indexed != nullptr) {
        input.ReadIndexBuffer();
        body = host.body_record_indexed(input.index_buffer, input.index_offset, arguments);
      }
    } else if (host.body_record != nullptr) {
      input.ReadIndexBuffer();
      body = host.body_record(input.index_buffer, input.index_offset, arguments);
    }
  }
  // The fast path (CPU): a static mesh drawn before, known by its short key while that stood for it alone, is only
  // marked drawn (no camera, depth or full identity check). Units, leaves and placed draws take their own paths; so does a piece of
  // ground, whose rows the short key does not know.
  const bool short_path = !dynamic && !shader.foliage && !placed && !by_matrix && !ground_piece;
  uint64_t short_key = 14695981039346656037ull;
  if (short_path) {
    input.ReadVertexBuffers(1);
    input.ReadIndexBuffer();
    const auto mix_short = [&short_key](uint64_t value) { short_key = (short_key ^ value) * 1099511628211ull; };
    mix_short(shader.hash);
    mix_short(shader.key_family);
    if constexpr (INDEXED) {
      for (const uint64_t value : {uint64_t{arguments.index_count}, uint64_t{arguments.instance_count}, uint64_t{arguments.first_index},
                                   uint64_t{static_cast<uint32_t>(arguments.vertex_offset)}, uint64_t{arguments.first_instance}}) {
        mix_short(value);
      }
    } else {
      for (const uint64_t value : {uint64_t{arguments.vertex_count}, uint64_t{arguments.instance_count}, uint64_t{arguments.first_vertex},
                                   uint64_t{arguments.first_instance}}) {
        mix_short(value);
      }
    }
    // All its streams (read above): a second one can hold its object's place.
    for (size_t slot = 0; slot < input.vertex_buffers.size(); ++slot) {
      if (input.vertex_buffers[slot] == nullptr) continue;
      mix_short(reinterpret_cast<uintptr_t>(input.vertex_buffers[slot]));
      mix_short((uint64_t{input.strides[slot]} << 32) | input.offsets[slot]);
    }
    mix_short(reinterpret_cast<uintptr_t>(input.index_buffer));
    mix_short((uint64_t{static_cast<uint32_t>(input.index_format)} << 32) | input.index_offset);
    if (shader.thin_row != nullptr) {
      mix_short(thin ? 1u : 0u);
    }
    const std::unique_lock lock(runtime.mutex);
    runtime.scene_frame = runtime.frame;
    ForgetGoneBuffers();
    if (const auto entry = runtime.short_keys.find(short_key); entry != runtime.short_keys.end()) {
      if (entry->second.ambiguous) {
        if (traced) {
          Count(CENSUS_SHORT_AMBIGUOUS);
        }
      } else if (const auto known = runtime.known.find(entry->second.key); known != runtime.known.end() && !known->second.gone) {
        runtime.last_key = entry->second.key;
        late_draw_in_rays.store(late, std::memory_order_relaxed);
        if (known->second.Drawn(trace_frame)) {
          AddDrawn(entry->second.key);
        }
        if (traced) {
          Count(CENSUS_SHORT_HITS);
        }
        return;
      }
    }
  }
  // A leaf's opacity mask: its pixel shader's diffuse map; a rigid mesh's, when the game's shadow pass alpha-tests it.
  ComPtr<ID3D11ShaderResourceView> mask;
  // A sheet made thin by its pixel shader stays whole (its holes let a sheet's share through) until the hits read its material
  // (R-2386, a torn sail R-2661).
  const bool whole_sheet = thin && !shader.thin && shader.thin_row == nullptr && !shader.thin_when_written;
  if ((shader.foliage || !shader.cut_out_shader.empty()) && !shader.clip_cut_outs && !whole_sheet) native->PSGetShaderResources(shader.mask_slot, 1, mask.GetAddressOf());
  // The mask's texture, read once for every use (no reference kept: the view holds it while `mask` does).
  ID3D11Resource* mask_resource = nullptr;
  const auto read_mask_resource = [&] {
    if (mask_resource == nullptr) {
      ComPtr<ID3D11Resource> resource;
      mask->GetResource(resource.GetAddressOf());
      mask_resource = resource.Get();
    } else if (StateCheck()) {
      ComPtr<ID3D11Resource> resource;
      mask->GetResource(resource.GetAddressOf());
      if (resource.Get() != mask_resource) {
        StateMismatch("the mask's texture read once", shader.hash);
      }
    }
    return mask_resource;
  };
  bool cut_out = false;
  const MaskLimit* mask_limit = shader.mask_limit;
  UINT mask_slot = shader.mask_slot;
  uint32_t mask_modes = 0;
  // A static mesh's mask counts only where the game alpha-tests its texture (CutOutTexture):
  // looked up in the scene's lock below, not a lock of its own (its writer, OnCutOutShadowDraw, is a draw callback on this
  // thread's context too: the same answer); the key takes the mask there, the mask dropped after it when not a cut-out.
  bool cut_out_texture_asked = false;
  if (shader.clip_cut_outs && (shader.cut_out_row == nullptr || *shader.cut_out_row != 0.f)) {
    const uint32_t pixel_shader = renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache);
    const auto found = std::ranges::lower_bound(cut_out_masks, pixel_shader, {}, &PixelMask::pixel_shader);
    if (found != cut_out_masks.end() && found->pixel_shader == pixel_shader && found->uv_semantic_index == shader.uv_semantic_index
        && (found->row == nullptr || *found->row != 0.f)) {
      native->PSGetShaderResources(found->slot, 1, mask.GetAddressOf());
      cut_out = static_cast<bool>(mask);
      mask_slot = found->slot;
      if (found->limit != nullptr) {
        mask_limit = found->limit;
      }
      if (runtime.settings.debug_log) {
        const std::unique_lock lock(runtime.mutex);
        if (runtime.left_out_logged.insert(pixel_shader).second) {
          renodx::utils::log::i(std::format("[Total War] Ray tracing: cut out: vs {:08X} with ps {:08X} by its t{}.", shader.hash, pixel_shader, found->slot));
        }
      }
    }
  } else if (!shader.foliage && mask) {
    if (shader.dynamic) {
      cut_out = std::ranges::binary_search(
          cut_out_pixel_shaders,
          renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache));
      if (!cut_out) {
        mask.Reset();
      }
    } else {
      cut_out_texture_asked = true;
    }
  }
  // The draw's identity: its buffers, ranges, textures and constant buffers (but the camera's at b0); a placed draw's its
  // geometry alone (its ranges, first vertex buffer and index buffer) and its mask (one grass mesh might be drawn with
  // more than one: its BLAS's alpha test is its first capture's).
  std::array<ID3D11Buffer*, 4> constant_buffers = {};
  std::array<ID3D11ShaderResourceView*, 4> textures = {};
  // Their ranges too (D3D11.1: one buffer can hold many draws' constants).
  std::array<UINT, 4> first_constants = {};
  std::array<UINT, 4> constant_counts = {};
  if (!placed && !told_by_place) {
    if (auto* native1 = Context1(native, shader.hash); native1 != nullptr) {
      native1->VSGetConstantBuffers1(1, static_cast<UINT>(constant_buffers.size()), constant_buffers.data(), first_constants.data(),
                                     constant_counts.data());
    } else {
      native->VSGetConstantBuffers(1, static_cast<UINT>(constant_buffers.size()), constant_buffers.data());
    }
    native->VSGetShaderResources(0, static_cast<UINT>(textures.size()), textures.data());
  }
  // Its place in the key tells its copies apart: once a frame, however many passes draw it. Without it, rather an object twice than one of
  // two missing.
  const bool every_draw = !told_by_place && (shader.every_draw || (by_matrix && !cascade_draw));
  const UINT identity_slots = ((placed || ground_piece) ? 1u : static_cast<UINT>(input.vertex_buffers.size()));
  input.ReadVertexBuffers(identity_slots);
  input.ReadIndexBuffer();
  ID3D11Buffer* const index_buffer = input.index_buffer;
  const DXGI_FORMAT index_format = input.index_format;
  const UINT index_offset = input.index_offset;
  uint64_t key = 14695981039346656037ull;
  const auto mix = [&key](uint64_t value) { key = (key ^ value) * 1099511628211ull; };
  mix(shader.key_family != 0u ? shader.key_family : shader.hash);
  // A numbered object: which of a joined draw's instances it is changes with what else is in view.
  const bool numbered = told_by_place && world_object.number_slot != UINT32_MAX && arguments.instance_count <= 1;
  const uint32_t first_instance = ((placed || numbered) ? 0u : arguments.first_instance);
  if constexpr (INDEXED) {
    for (const uint64_t value : {uint64_t{arguments.index_count}, uint64_t{(placed ? 0u : arguments.instance_count)}, uint64_t{arguments.first_index},
                                 uint64_t{static_cast<uint32_t>(arguments.vertex_offset)}, uint64_t{first_instance}}) {
      mix(value);
    }
  } else {
    for (const uint64_t value : {uint64_t{arguments.vertex_count}, uint64_t{(placed ? 0u : arguments.instance_count)}, uint64_t{arguments.first_vertex},
                                 uint64_t{first_instance}}) {
      mix(value);
    }
  }
  for (size_t slot = 0; slot < constant_buffers.size(); ++slot) {
    mix(reinterpret_cast<uintptr_t>(constant_buffers[slot]));
    mix(first_constants[slot]);
  }
  for (auto* texture : textures) mix(reinterpret_cast<uintptr_t>(texture));
  // An object's mesh: its constants tell the object, not the mesh; the textures its vertex shader has.
  if (own_place) mix(*own_place);
  for (uint32_t left = (told_by_place ? world_object.textures : 0u); left != 0; left &= left - 1) {
    ComPtr<ID3D11ShaderResourceView> texture;
    native->VSGetShaderResources(static_cast<UINT>(std::countr_zero(left)), 1, texture.GetAddressOf());
    mix(reinterpret_cast<uintptr_t>(texture.Get()));
  }
  // Slots past the identity's: none (an object's: those its input layout reads, but its number's).
  for (UINT slot = 0; slot < input.vertex_buffers.size(); ++slot) {
    const bool identity_slot = slot < identity_slots
                               && (!told_by_place || (((world_object.vertex_slots >> slot) & 1) != 0 && slot != world_object.number_slot));
    mix(identity_slot ? reinterpret_cast<uintptr_t>(input.vertex_buffers[slot]) : 0u);
    mix(identity_slot ? ((uint64_t{input.strides[slot]} << 32) | input.offsets[slot]) : 0u);
  }
  mix(reinterpret_cast<uintptr_t>(index_buffer));
  mix((uint64_t{static_cast<uint32_t>(index_format)} << 32) | index_offset);
  // Its row switched, it's another mesh: the helper keeps a capture's flags (RT_THIN).
  if (shader.thin_row != nullptr) {
    mix(thin ? 1u : 0u);
  }
  // A dynamic indexed draw can be compact (v16; the terrain's too: a vertex a texel, not three a triangle), so can a placed
  // draw of leaves (its trees sway: their leaves where drawn also captured every frame, in the wind) or trunks (a trunk whose facts are not
  // read yet too: made later, its set would want its corners captured twice): its mesh's key (its index buffer and range) and that buffer.
  // Placed grass always: its set's list of kept triangles is its still copies' too (ClusterMesh::kept), with Swaying Grass Shadows off and a
  // helper without compact draws as well.
  bool compactable = INDEXED
                     && (placed ? ((shader.foliage || shader.sways) && !shader.capture_shader.empty() && !shader.still) : dynamic)
                     && !strip && !shader.sun_facing && !shader.tessellated && !cascade_draw && index_buffer != nullptr
                     && (dlaa_bridge::CompactState() != 0 || (shader.grass && placed));
  uint64_t set_key = 14695981039346656037ull;
  uint64_t mesh_key = 0;  // before the mask goes in
  ComPtr<ID3D11Buffer> compact_indices;
  if constexpr (INDEXED) {
    grass_picture::Mesh drawn_mesh = {.index_buffer = index_buffer, .format = index_format, .index_offset = index_offset, .first_index = arguments.first_index,
                                      .index_count = arguments.index_count};
    // Grass's set hangs on its vertices too (each triangle once): two meshes over one index range are two sets.
    if (shader.grass && placed) {
      drawn_mesh.vertices = input.vertex_buffers[0];
      drawn_mesh.stride = input.strides[0];
      drawn_mesh.offset = input.offsets[0];
      drawn_mesh.base_vertex = arguments.vertex_offset;
    }
    mesh_key = drawn_mesh.Key();
    set_key = mesh_key;
    if (compactable) compact_indices = index_buffer;
  }
  // The Get calls added references; only compared.
  const auto release = [](auto* object) {
    if (object != nullptr) object->Release();
  };
  std::ranges::for_each(constant_buffers, release);
  std::ranges::for_each(textures, release);

  // A mesh in the scene is marked drawn; a placed one (also one captured earlier this frame) is placed where this draw's
  // instances are (their rows only: a placement; marked drawn once placed, so one left out is forgotten and captured
  // again as the helper releases it), one not seen moving only in its turn, every PLACE_TURNS frames (the helper keeps
  // its instances between), every frame while the camera moves: its level of detail changes then, and a mesh placed in its
  // turn dropped the old level up to 3 frames before the new one's turn (ATN: shadows gone and back at each change).
  bool place = false;
  bool new_still = false;  // a still mesh to capture that the helper has not, or has in its shape before
  uint32_t cloth = cloth_table::NONE;  // where a placed mesh's picture is cloth
#ifdef TWATTILA_HIT_MATERIALS
  const rt_material::Surfaces::Streamed* added_values = nullptr;  // of a placed mesh that gets its corners' values beside this draw
#endif
  size_t full_share = SHARE_NAMES.size();  // the first of its shares that is full (none: their count)
  // Compact (v16): its mesh's blocks in place of its triangles, once its set is made and can go with this frame's trace;
  // what it takes of the vertex texture and the helper's frame. A placed draw of leaves sways (`sway`): its blocks besides
  // its rows, within the trees' share.
  bool blocks = false;
  ComPtr<ID3D11Buffer> kept_indices;  // a grass mesh captured whole with each triangle once (ClusterMesh::kept)
  bool compact = false;
  bool sway = false;
  size_t sway_answer = SCENE_NOT_ASKED;
  SetState set_state = SET_NEVER;
  const UINT draw_instances = std::max(arguments.instance_count, 1u);
  UINT block_texels = 0;
  UINT block_triangles = 0;
  UINT block_clusters = 0;
  UINT texels = vertex_count;
  UINT triangles = vertex_count / 3;
  // The triangles of each thing a dynamic draw captures (RtCapture::instances): one instance's. 0: grass, sprite soldiers and far trees (structures
  // or a cut of their own), a range that ends inside a triangle, a thing past 16 bits.
  const UINT thing_triangles = (dynamic && !shader.grass && !shader.sun_facing && !shader.tessellated && vertex_count % (draw_instances * 3) == 0
                                && triangles / draw_instances <= UINT16_MAX)
                                   ? (triangles / draw_instances)
                                   : 0;
  const auto clusters_of = [](UINT count) { return (count + dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES - 1) / dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES; };
  UINT clusters = (thing_triangles != 0) ? (clusters_of(thing_triangles) * draw_instances) : clusters_of(triangles);
  // One section from here to the end. The view's tests below call the host's main_view and camera / capture_camera under it:
  // those take only locks never held while runtime.mutex is taken (as host.camera and host.render_size under Trace's), and
  // the D3D11 calls between are Gets and Releases, no draw (a draw fires D3D11's deferred destroy_pipeline). A final Release
  // here (the held depth view replaced after the game let it go) fires destroy_resource(_view) under runtime.mutex: no
  // destroy handler may take runtime.mutex.
  Runtime::Plant* plant = nullptr;  // under the lock
  // What is kept by `kept_key` goes with the draw's buffers (ForgetGoneBuffers).
  const auto note_buffers = [&](uint64_t kept_key) {
    const auto note = [&](ID3D11Buffer* buffer) {
      if (buffer != nullptr) {
        runtime.mesh_buffers[reinterpret_cast<uintptr_t>(buffer)].insert(kept_key);
      }
    };
    for (UINT slot = 0; slot < identity_slots; ++slot) {
      if (world_object.read && (((world_object.vertex_slots >> slot) & 1) == 0 || slot == world_object.number_slot)) continue;
      note(input.vertex_buffers[slot]);
    }
    note(index_buffer);
    std::ranges::for_each(constant_buffers, note);
  };
  uint64_t geometry = 0;  // a thing's mesh without its shape (Runtime::things)
  const std::unique_lock lock(runtime.mutex);
  // A late draw takes of the next frame's room.
  struct LateCounts {
    explicit LateCounts(bool taken) : taken(taken) { Swap(); }
    ~LateCounts() { Swap(); }
    LateCounts(const LateCounts&) = delete;
    LateCounts& operator=(const LateCounts&) = delete;
    void Swap() const {
      if (!taken) return;
      std::swap(static_cast<FrameCounts&>(runtime), runtime.late_counts);
    }
    bool taken;
  };
  const LateCounts late_counts(late);
  DropGoneCaptures();
  auto& pieces = dlaa_bridge::bridge.pieces;
  const bool in_pieces = InPieces();
#ifdef TWATTILA_HIT_MATERIALS
  // What moves and is captured as drawn (cloth, sails, ropes, what comes from a dynamic vertex buffer): a surface for the rays' hits, one a draw [NV:
  // dxvk-remix rtx_accel_manager.cpp:1080, :1612], or that of the draw before it where nothing differs (Surfaces::MovingGoesOn). Not the cards that
  // the sun's rays alone meet (RT_SUN_ONLY), nor grass: no hit reads theirs. A compact draw brings no surface, so these stay whole captures, but where
  // the frame's shares have no room for one: the blocks take a quarter of its texels and fewer clusters (as many triangles), and a draw past a share
  // is out of every ray.
  const auto* moving_values =
      (rt_material::surfaces.On() && dynamic && !cascade_draw && !shader.sun_facing && !shader.grass) ? rt_material::surfaces.ShadersOf(shader.hash) : nullptr;
  if (moving_values != nullptr
      && (runtime.dynamic_vertices + texels + runtime.tessellated_reserved > MAX_DYNAMIC_VERTICES
          || runtime.dynamic_clusters + clusters + (runtime.tessellated_reserved / 3 / dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES) > dlaa_bridge::RT_DYNAMIC_CLUSTERS
          || (unit && (runtime.unit_vertices + texels > MaxUnitVertices() || runtime.unit_clusters + clusters > MAX_UNIT_CLUSTERS)))) {
    moving_values = nullptr;
  }
  rt_material::Surfaces::Look moving_look;
  bool moving_goes_on = false;
  const uint32_t moving_writer =
      (moving_values != nullptr) ? renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache) : 0u;
  const auto ask_moving_look = [&] {
    moving_look = rt_material::surfaces.LookOf(native, moving_writer, moving_values->layout);
    moving_goes_on = rt_material::surfaces.MovingGoesOn(moving_look, *moving_values, vertex_count, vertex_count / draw_instances, runtime.captures);
  };
  if (moving_values != nullptr) {
    // A look takes places among the textures and materials, which are a captured draw's (hit_texture_pages.hpp Use): asked behind the tests that leave
    // a draw out, but where the lists are full, as only a draw that goes on with the last surface has room then.
    if (rt_material::surfaces.MovingListsFull(runtime.captures.size())) {
      ask_moving_look();
    }
    if (!rt_material::surfaces.MovingFits(moving_writer, *moving_values, vertex_count, draw_instances, runtime.captures.size(), moving_goes_on)) {
      moving_values = nullptr;
    }
  }
  compactable = compactable && moving_values == nullptr;
#endif
  // This draw, or a placed one's swaying copy, in the frame's counts (Runtime::scene).
  const auto count_scene = [&](size_t answer) {
    if (answer == SCENE_NOT_ASKED) return;
    if (set_state == SET_NOT_YET || (set_state == SET_MADE && !blocks)) {
      ++runtime.sets_on_way;
    }
    if (!runtime.timed) return;
    SceneSum sum = {.draws = 1};
    if (!shader.tessellated) {
      sum.triangles = (placed ? block_triangles : triangles);
      sum.corners = uint64_t{vertex_count} * (placed ? draw_instances : 1u);
      sum.clusters = (placed ? block_clusters : clusters);
      sum.small_corners = sum.corners;
      if (set_state == SET_MADE) {
        sum.small_corners = block_texels;
      } else if (set_state == SET_NOT_YET) {
        sum.small_corners = static_cast<uint64_t>(static_cast<double>(sum.triangles) * SMALL_FORM_TEXELS);
        sum.guessed_corners = sum.small_corners;
      }
    }
    runtime.scene.Count(scene_kind, answer, set_state, sum);
  };
  const auto log_facts_lost = [&](const char* what, HRESULT result) {
    if (std::exchange(runtime.plant_facts_lost_logged, true)) return;
    renodx::utils::log::w(std::format("[Total War] Ray tracing: {} a plant's facts failed (vs {:08X}, 0x{:08X}): it stays upright on slopes (said once).",
                                      what, shader.hash, static_cast<uint32_t>(result)));
  };
  runtime.scene_frame = runtime.frame;
  uint64_t pass_mesh = 0;  // the mesh of a draw that comes in several passes (0: none)
  // Not a lock's scope (the lock above holds on): the scene state's names stay in it.
  {
    if (!Enabled() || !dlaa_bridge::bridge.ray_tracing) return;
    if (late) {
      runtime.late_frame = runtime.frame;
      runtime.blended_scene = true;
    }
    ForgetGoneBuffers();
    if constexpr (INDEXED) {
      if (shader.drawn_in_passes && dynamic && !ground) {
        // The same mesh at the same place drawn again in a frame is one instance [REF: RTX Remix, rtx_draw_call_tracker.cpp:237-241].
        // The places stand in a buffer the game writes for the GPU, in other bytes of it for each pass: a pass's n-th draw of a mesh is the
        // n-th captured one [OURS OP-281: the order in place of the transform Remix compares, which is not known here].
        pass_mesh = set_key;
        for (const uint64_t value : {uint64_t{reinterpret_cast<uintptr_t>(input.vertex_buffers[0])}, (uint64_t{input.strides[0]} << 32) | input.offsets[0],
                                     uint64_t{static_cast<uint32_t>(arguments.vertex_offset)}, uint64_t{arguments.instance_count}}) {
          pass_mesh = (pass_mesh ^ value) * 1099511628211ull;
        }
        ComPtr<ID3D11RenderTargetView> colour_target;
        ComPtr<ID3D11DepthStencilView> depth_target;
        native->OMGetRenderTargets(1, colour_target.GetAddressOf(), depth_target.GetAddressOf());
        uint64_t pass_draw = pass_mesh;
        for (const uint64_t value : {uint64_t{reinterpret_cast<uintptr_t>(colour_target.Get())}, uint64_t{reinterpret_cast<uintptr_t>(depth_target.Get())}}) {
          pass_draw = (pass_draw ^ value) * 1099511628211ull;
        }
        const uint32_t drawn_in_pass = ++runtime.pass_mesh_draws[pass_draw];
        if (drawn_in_pass <= runtime.pass_mesh_captures[pass_mesh]) {
          if (traced) {
            Count(CENSUS_DYNAMIC_REDRAWN);
          }
          return;
        }
      }
    }
    if (cut_out_texture_asked) {
      cut_out = CutOutTexture(read_mask_resource());
    }
    if (placed && !shader.upright_rows_shader.empty()) {
      const auto [entry, added] = runtime.plants.try_emplace(key);
      plant = &entry->second;
      if (added) {
        note_buffers(key);
      }
      plant->used_frame = runtime.frame;
      if (plant->staging && runtime.frame >= plant->copied_frame + 2 && runtime.plant_reads < MAX_PLANT_READS) {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (const HRESULT result = native->Map(plant->staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
            result != DXGI_ERROR_WAS_STILL_DRAWING) {
          if (SUCCEEDED(result)) {
            // rt_plant_facts_*: a corner's place in the mesh, and in w the upright set's weight and its sway weight in 4095 steps
            // (4096 x the first + the second).
            const std::span<const std::array<float, 4>> corners(static_cast<const std::array<float, 4>*>(mapped.pData), vertex_count);
            double upright_pull = 0.0;
            double all_pull = 0.0;
            plant->low = {corners[0][0], corners[0][1], corners[0][2]};
            plant->high = plant->low;
            for (size_t first = 0; first + 2 < corners.size(); first += 3) {
              std::array<double, 3> along = {};
              std::array<double, 3> across = {};
              for (size_t axis = 0; axis < along.size(); ++axis) {
                along[axis] = static_cast<double>(corners[first + 1][axis]) - corners[first][axis];
                across[axis] = static_cast<double>(corners[first + 2][axis]) - corners[first][axis];
              }
              const std::array<double, 3> normal = {(along[1] * across[2]) - (along[2] * across[1]), (along[2] * across[0]) - (along[0] * across[2]),
                                                    (along[0] * across[1]) - (along[1] * across[0])};
              const double area = std::sqrt((normal[0] * normal[0]) + (normal[1] * normal[1]) + (normal[2] * normal[2]));  // twice it
              for (const auto& corner : corners.subspan(first, 3)) {
                const auto weights = static_cast<uint32_t>(corner[3]);
                double squared_distance = 0.0;
                for (size_t axis = 0; axis < plant->low.size(); ++axis) {
                  squared_distance += static_cast<double>(corner[axis]) * corner[axis];
                  plant->low[axis] = std::min(plant->low[axis], corner[axis]);
                  plant->high[axis] = std::max(plant->high[axis], corner[axis]);
                }
                upright_pull += area * squared_distance * (static_cast<double>(weights / 4096) / 4095.0);
                all_pull += area * squared_distance;
                plant->sway = std::max(plant->sway, static_cast<float>(weights % 4096) / 4095.f);
              }
            }
            native->Unmap(plant->staging.Get(), 0);
            plant->upright = upright_pull >= 0.5 * all_pull;
          } else {
            log_facts_lost("reading", result);
          }
          plant->staging.Reset();
          plant->read = true;
          ++runtime.plant_reads;
        }
      }
      mix(plant->upright ? 1u : 0u);
    }
    // The mask as kept (a static mesh's only as its cut-out): the key's last value.
    ID3D11ShaderResourceView* const kept_mask = ((cut_out_texture_asked && !cut_out) ? nullptr : mask.Get());
    mix(reinterpret_cast<uintptr_t>(kept_mask));
    if (kept_mask != nullptr) {
      // The set carries the micromaps of the mask it was first drawn with: another texture, channel or cut-off is another set
      // (RTXPT: OmmBakeInputKey.h:22-45; dxvk-remix: OpacityMicromapHashSourceData).
      const auto game_pixel_shader = renodx::utils::state::GetBoundShaderPipeline(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache);
      mask_modes = MaskAddressModes(native, shader, mask_slot, game_pixel_shader.handle);
      const uint64_t mask_key = MaskKey(read_mask_resource(), shader.mask_channel, mask_limit, mask_modes);
      set_key = (set_key ^ mask_key) * 1099511628211ull;
      // One the game wrote since: another set, without micromaps.
      if (compactable && MaskRewritten(read_mask_resource())) {
        set_key = (set_key ^ 1u) * 1099511628211ull;
      }
      // A mesh drawn in both passes (key_family) stays one: its first pass' cut-off counts.
      if (shader.key_family == 0u) {
        mix(mask_key);
      }
    }
    if (card_species != 0) {
      key = tree_species::CardMeshKey(card_species);
    }
    if (ground_piece) {
      key = *ground;  // CaptureGround asks for it: nothing is mixed in behind it
    }
    if (world_object.read) {
      if (!cascade_draw && host.main_view != nullptr && !host.main_view(native)) return;
      // The shadow maps' draws wait for the main view's camera: where all that it draws is known, no capture tells it.
      if (!cascade_draw && runtime.settings.casters_out_of_view && runtime.main_view_frame != runtime.frame) {
        if (const Camera* view = object_camera(); view != nullptr) {
          runtime.main_view_projection = view->view_projection;
          runtime.main_view_frame = runtime.frame;
        }
      }
      if (host.object_engine->by_positions) {
        // The same to the main view and the shadow maps, whose shaders take other streams and hand the cut-off over another way: a mesh is what
        // its first draw captured. [NV: dxvk-remix rtx_draw_call_tracker.cpp:267-272, :365-369: the indices, the position buffer's address
        // (d3d9_rtx.cpp:349-353), the colour texture (rtx_materials.h:2044-2050); the ranges as vk_gltf_renderer gltf_scene.cpp:2791-2857.]
        uint32_t first_corner = 0;
        uint32_t base_vertex = 0;
        if constexpr (INDEXED) {
          first_corner = arguments.first_index;
          base_vertex = static_cast<uint32_t>(arguments.vertex_offset);
        } else {
          first_corner = arguments.first_vertex;
        }
        key = 14695981039346656037ull;
        // A draw without indices: whatever index buffer is still bound is no part of it.
        for (const uint64_t value : {(INDEXED ? uint64_t{reinterpret_cast<uintptr_t>(index_buffer)} : 0ull),
                                     (INDEXED ? ((uint64_t{static_cast<uint32_t>(index_format)} << 32) | index_offset) : 0ull),
                                     uint64_t{first_corner}, uint64_t{vertex_count}, uint64_t{base_vertex},
                                     uint64_t{reinterpret_cast<uintptr_t>(input.vertex_buffers[0])}, (uint64_t{input.strides[0]} << 32) | input.offsets[0],
                                     (kept_mask != nullptr ? MaskKey(read_mask_resource(), shader.mask_channel, nullptr, 0u) : 0ull)}) {
          mix(value);
        }
      }
      // [OURS OP-338: hers captures a mesh in its own space, ours is streamed out in the world and its first copy's matrix taken out: from a
      // tiny one's corners a larger copy would be wrong by as many times theirs.] So what is under a tenth has a mesh for each power of ten.
      constexpr float SMALL = 0.1f;
      const auto& axes = world_object.place.axes;
      const float smallest = std::min({std::hypot(axes[0], axes[3], axes[6]), std::hypot(axes[1], axes[4], axes[7]), std::hypot(axes[2], axes[5], axes[8])});
      if (smallest < SMALL && smallest > 0.f) {
        mix(static_cast<uint64_t>(-std::floor(std::log10(smallest))));
      }
      geometry = key;
      mix(world_object.place.shape);
      const auto drawn = runtime.things.Draw(geometry, key, world_object.place, host.object_engine->other_constants, runtime.frame);
      object_places::Instance& thing = *drawn.thing;
      const auto known_mesh = runtime.known.find(key);
      const bool known = (known_mesh != runtime.known.end() && !known_mesh->second.gone) || runtime.captured_keys.contains(key);
      // Rewritten beside its vertices or in them: the rays have it in its shape before, and there it stays until it is captured [NV:
      // rtx_blas_build_budget.h:51-72, what waits draws its original mesh; rtx_scene_manager.cpp:589-601, a rejected draw leaves its entry].
      const bool own_shape = known_mesh != runtime.known.end() && known_mesh->second.reshaped && known_mesh->second.triangles != 0;
      // Without an inverse its matrix can't be taken out (OP-338).
      if (!known) {
        if (!own_shape) {
          thing.without_frame = runtime.frame;  // until it is captured (Tracker::Captured)
        }
        const float determinant = (axes[0] * ((axes[4] * axes[8]) - (axes[5] * axes[7]))) + (axes[1] * ((axes[5] * axes[6]) - (axes[3] * axes[8])))
                                  + (axes[2] * ((axes[3] * axes[7]) - (axes[4] * axes[6])));
        if (!(std::abs(determinant) > 9.997891e-13f)) {
          thing.alone_frame = runtime.frame;
        }
      }
      // Its key was captured in this frame, and the buffers went or were written since: another mesh's bytes, taken for this frame alone.
      if (runtime.captured_keys.contains(key) && known_mesh != runtime.known.end() && known_mesh->second.gone && !known_mesh->second.captured_again) {
        thing.alone_frame = runtime.frame;
      }
      const bool alone = thing.alone_frame == runtime.frame;
      const bool waits = !alone && !known && runtime.mesh_budget.Full();
      if (runtime.settings.debug_log) {
        using Found = object_places::Tracker::Found;
        auto& report = runtime.object_report;
        ++report.read;
        report.moved += (drawn.found == Found::MOVED ? 1u : 0u);
        report.changed += (drawn.found == Found::CHANGED ? 1u : 0u);
        report.shape_beside += (drawn.shape_beside ? 1u : 0u);
        report.alone += (alone ? 1u : 0u);
        report.waited += (waits ? 1u : 0u);
        if (std::exchange(report.view_places_frame, runtime.frame) != runtime.frame) {
          report.view_places.clear();
        }
        object_places::Place stand = world_object.place;
        stand.shape = 0;
        if (!cascade_draw) {
          report.view_places.insert(object_places::PlaceKey(stand));
        } else if (drawn.found == Found::NEW && report.view_places.contains(object_places::PlaceKey(stand))) {
          ++report.other_mesh;
        }
        constexpr uint32_t MIDDLES_TOLD = 20;
        if (world_object.game_middle && thing.boxed && runtime.middles_told < MIDDLES_TOLD) {
          ++runtime.middles_told;
          const auto& game = *world_object.game_middle;
          renodx::utils::log::i(std::format("[Total War] Ray tracing: a mesh's box from the graphics card: its middle at {:.3f}, {:.3f}, {:.3f} m, the game's own at {:.3f}, {:.3f}, {:.3f} m.",
                                            thing.middle[0], thing.middle[1], thing.middle[2], game[0], game[1], game[2]));
        }
      }
      // [OURS OP-339: her budget (rtx_blas_build_budget.h:51-72) is for replacement meshes, whose original is drawn meanwhile; a new mesh that
      // waits here is missing for some frames, a rewritten one stands in its shape before.]
      if (waits) return;
      if (alone) {
        mix(object_places::PlaceKey(world_object.place));
        dynamic = true;
        world_object.read = false;
        row_texels = 0;
      }
    } else if (by_matrix && !own_place && runtime.settings.debug_log) {
      ++runtime.object_report.not_read[shader.hash];
    }
#ifdef TWATTILA_HIT_MATERIALS
    // Never `thin` in the key: the shadow maps' draws, which bind no picture, are of the same mesh and take its answer.
    if (shader.cloth_by_picture && placed && !dynamic && !thin) {
      const auto [answer, added] = runtime.cloth.try_emplace(key, Runtime::CLOTH_ASKED);
      if (added) {
        note_buffers(key);
      }
      // Asked before its first capture: another distance of a model whose picture is known is cloth from its first frame on. One captured for the next
      // trace already is asked at its next draw.
      if (answer->second == Runtime::CLOTH_ASKED && !cascade_draw && !runtime.captured_keys.contains(key)) {
        answer->second = ClothByPicture(native, renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache));
        if (answer->second != Runtime::CLOTH_ASKED && answer->second != cloth_table::NONE) {
          // In the rays as a solid: captured once more, over the one that stands.
          if (const auto known = runtime.known.find(key); known != runtime.known.end()) {
            known->second.reshaped = !known->second.gone || known->second.reshaped;
            known->second.gone = true;
            known->second.captured_again = false;
          }
          if (runtime.settings.debug_log) {
            renodx::utils::log::i(std::format("[Total War] Ray tracing: cloth by its picture: vs {:08X}, mask {}, {} triangles.", shader.hash, answer->second, vertex_count / 3));
          }
        }
      }
      if (answer->second != Runtime::CLOTH_ASKED && answer->second != cloth_table::NONE) {
        cloth = answer->second;
        cut_out = false;  // these pictures have no holes where a model shows them, and one number a mesh is its mask or its cloth
      }
    }
#endif
    runtime.last_key = key;
    if (short_path) {
      const auto [entry, added] = runtime.short_keys.try_emplace(short_key, Runtime::ShortKey{.key = key});
      if (!added && entry->second.key != key) entry->second.ambiguous = true;
    }
    // Found once for both its uses below (nothing between adds or erases a cluster mesh).
    const auto mesh = (compactable ? runtime.cluster_meshes.find(set_key) : runtime.cluster_meshes.end());
    if (StateCheck() && compactable && runtime.cluster_meshes.find(set_key) != mesh) {
      StateMismatch("the cluster mesh found once", shader.hash);
    }
    if (mesh != runtime.cluster_meshes.end()) {
      mesh->second.used_frame = runtime.frame;
    }
    if (mesh != runtime.cluster_meshes.end() && mesh->second.remap && mesh->second.rewritten_frame == 0) {
      blocks = dlaa_bridge::CompactState() != 0
               && (mesh->second.sent || std::ranges::find(runtime.new_sets, set_key) != runtime.new_sets.end()
                   || (runtime.new_sets.size() < dlaa_bridge::RT_NEW_SETS
                       && runtime.new_set_bytes + ((mesh->second.data.size() + 15) / 16 * 16) <= dlaa_bridge::RT_CLUSTER_DATA_BYTES));
      block_texels = mesh->second.vertices * draw_instances;
      block_triangles = mesh->second.triangles * draw_instances;
      block_clusters = mesh->second.clusters * draw_instances;
      set_state = SET_MADE;
    } else if (compactable
               && !(mesh != runtime.cluster_meshes.end() && (mesh->second.failed || runtime.frame < mesh->second.ask_frame) && mesh->second.rewritten_frame == 0)) {
      set_state = SET_NOT_YET;
    }
    compact = blocks && dynamic;
    if (compact) {
      texels = block_texels;
      triangles = block_triangles;
      clusters = block_clusters;
    }
    if (dynamic) {
      if (shader.grass) {
        runtime.grass_asked += triangles * 3;
      }
      const std::array<bool, SHARE_NAMES.size()> full = {
          runtime.dynamic_vertices + texels + runtime.tessellated_reserved > MAX_DYNAMIC_VERTICES,
          runtime.dynamic_triangles + triangles + (runtime.tessellated_reserved / 3) > dlaa_bridge::RT_DYNAMIC_TRIANGLES,
          runtime.dynamic_clusters + clusters + (runtime.tessellated_reserved / 3 / dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES) > dlaa_bridge::RT_DYNAMIC_CLUSTERS,
          shader.grass && runtime.grass_vertices + (triangles * 3) > runtime.grass_share,
          unit
              && (runtime.unit_vertices + texels > MaxUnitVertices()
                  || runtime.unit_triangles + triangles > MAX_UNIT_TRIANGLES
                  || runtime.unit_clusters + clusters > MAX_UNIT_CLUSTERS),
      };
      full_share = static_cast<size_t>(std::ranges::find(full, true) - full.begin());
    }
    if (traced && dynamic) {
      Count(CENSUS_DYNAMIC);
    }
#ifdef TWATTILA_HIT_MATERIALS
    // Grass and the campaign's plants without their corners' values: captured whole once more, over the one that stands, at the frame's first
    // draw [OURS OP-569: an instance's rows turned their vectors, so those words and the build rows must come from one capture].
    if (const auto known = ((placed && !dynamic && !cascade_draw && rt_material::surfaces.On()) ? runtime.known.find(key) : runtime.known.end());
        known != runtime.known.end() && !known->second.gone && !known->second.held.corners && known->second.frame != trace_frame && !runtime.captured_keys.contains(key)) {
      const auto* const whole = rt_material::surfaces.ShadersOf(shader.hash);
      const uint32_t corners = ((mesh != runtime.cluster_meshes.end() && mesh->second.kept && mesh->second.rewritten_frame == 0) ? mesh->second.kept_count : vertex_count);
      if (whole != nullptr && (cut_out ? whole->cut_out : whole->capture).output && !runtime.values_budget.Full()
          && rt_material::surfaces.WholeFits(*whole, renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache),
                                             corners, runtime.captures.size())
          && (clip_captures ? runtime.world_vertices : runtime.captured_vertices + runtime.tessellated_reserved) + corners + row_texels <= MAX_VERTICES
          && (kept_mask == nullptr ? !shader.foliage
                                   : (runtime.objects.device != nullptr
                                      && MaskOf(native, kept_mask, read_mask_resource(), shader, mask_limit, mask_modes).value_or(Mask{}).word != 0))
          && (host.main_view == nullptr || host.main_view(native))) {
        known->second.gone = true;
        known->second.reshaped = true;
        known->second.captured_again = false;
        runtime.values_budget.taken += corners / 3;
      }
    }
#endif
    // A dynamic draw is never a known mesh: not looked up. A far tree's cards are the helper's own mesh, placed at every draw.
    if (card_species != 0) {
      place = true;
    } else if (const auto known = (dynamic ? runtime.known.end() : runtime.known.find(key)); known != runtime.known.end() && !known->second.gone) {
      if (traced) {
        Count(placed ? CENSUS_PLACED : CENSUS_KNOWN);
      }
      if (!placed) {
        late_draw_in_rays.store(late, std::memory_order_relaxed);
        // A thing's mesh is drawn where Trace places it.
        if (!world_object.read && known->second.Drawn(trace_frame)) {
          AddDrawn(key);
        }
        return;
      }
      Runtime::Known& seen = known->second;
      if (mesh != runtime.cluster_meshes.end()) {
        seen.set_key = set_key;
      }
      if (seen.counted_frame != trace_frame) {
        seen.may_blend = runtime.blended_scene && !shader.blended_pixel_shaders.empty();
        if (seen.may_blend) {
          runtime.blended_meshes.push_back(key);
        }
        seen.drawn_before_trace = seen.traced_frame == seen.counted_frame && seen.traced_instances == seen.instances;
        seen.all_draws = seen.instances != seen.last_instances;
        seen.last_instances = seen.instances;
        seen.instances = 0;
        seen.placed = 0;
        seen.counted_frame = trace_frame;
      }
      seen.instances += instances;
      // Its leaves sway within the trees' share, grass within its own (placed every frame then, hidden where drawn; past it
      // placed still: grass was left out, whole fields without shadows with Grass Always Drawn, ATN 2026-10-29); else not
      // its turn, its instances no more than last frame's (none came into sight), they did not change the frame before.
      if (blocks && (!shader.grass || runtime.settings.grass_sway) && (!shader.sways || (plant != nullptr && plant->read && plant->sway > 0.f))) {
        if (!shader.sways) {
          uint32_t& corners_asked = (shader.grass ? runtime.grass_asked : runtime.tree_asked);
          corners_asked += block_triangles * 3;
        }
        if (shader.grass && runtime.grass_vertices + (block_triangles * 3) > runtime.grass_share) {
          sway_answer = MISSING_GRASS_SHARE;
        } else if (shader.sways ? (runtime.trunk_vertices + block_texels > MAX_TRUNK_VERTICES)
                                : (!shader.grass && (runtime.tree_vertices + block_texels > MAX_TREE_VERTICES
                                                     || runtime.tree_corners + (block_triangles * 3) > runtime.tree_share))) {
          sway_answer = MISSING_TREE_SHARE;
        } else if (runtime.dynamic_vertices + block_texels + runtime.tessellated_reserved > MAX_DYNAMIC_VERTICES) {
          sway_answer = MISSING_TEXELS;
        } else if (runtime.dynamic_triangles + block_triangles + (runtime.tessellated_reserved / 3) > dlaa_bridge::RT_DYNAMIC_TRIANGLES) {
          sway_answer = MISSING_TRIANGLES;
        } else if (runtime.dynamic_clusters + block_clusters + (runtime.tessellated_reserved / 3 / dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES)
                   > dlaa_bridge::RT_DYNAMIC_CLUSTERS) {
          sway_answer = MISSING_CLUSTERS;
        } else {
          sway_answer = SCENE_IN;
        }
      }
      sway = sway_answer == SCENE_IN;
      // One whose cluster set waits for its triangles' order (first captured before the helper took compact draws: its set
      // made unsorted, each cluster over a whole grass patch) is captured once more in full (its corners: PrepareClusterSet).
      const bool corners_wanted = mesh != runtime.cluster_meshes.end() && mesh->second.staging && !mesh->second.corners
                                  && !runtime.captured_keys.contains(key);
      // A grass mesh captured before its doubled triangles were told: once more with each triangle once, standing still for this frame, at
      // the frame's first draw of it. Without room for it its placed copies go on as they are, until a later frame has room.
      const bool once_wanted = mesh != runtime.cluster_meshes.end() && mesh->second.kept && mesh->second.rewritten_frame == 0
                               && seen.triangles * 3 != mesh->second.kept_count && seen.instances == instances && runtime.captures.size() < dlaa_bridge::RT_CAPTURES
                               && (in_pieces ? (runtime.tessellated_reserved + mesh->second.kept_count <= pieces.OwnRoom()
                                                && pieces.Next(mesh->second.kept_count) != rt_pieces::NO_PLACE && pieces.RowsFit(row_texels))
                                             : (clip_captures ? runtime.world_vertices : runtime.captured_vertices + runtime.tessellated_reserved)
                                                       + mesh->second.kept_count + row_texels
                                                   <= MAX_VERTICES)
#ifdef TWATTILA_HIT_MATERIALS
                               && (!rt_material::surfaces.On() || mesh->second.kept_count > dlaa_bridge::RT_VERTEX_VALUES
                                   || rt_material::surfaces.CornersFit(mesh->second.kept_count))
#endif
                               && kept_mask != nullptr && runtime.objects.device != nullptr
                               && MaskOf(native, kept_mask, read_mask_resource(), shader, mask_limit, mask_modes).value_or(Mask{}).word != 0
                               && !WaitsForRoom(trace_frame, key, mesh->second.kept_count / 3, mesh->second.kept_count);
      if (once_wanted) {
        sway = false;
        sway_answer = SCENE_NOT_ASKED;
      }
      bool in_turn = (key + trace_frame) % PLACE_TURNS == 0;
#ifdef TWATTILA_HIT_MATERIALS
      // It stands without its corners' values (the materials came after it): they are streamed beside this draw's rows, and this frame's
      // other draws of it bring their surfaces too.
      if (const auto* const standing = ((rt_material::surfaces.On() && !cascade_draw && !seen.held.corners) ? rt_material::surfaces.ShadersOf(shader.hash) : nullptr);
          standing != nullptr && rt_material::OwnCorners(standing->layout) && !runtime.captured_keys.contains(key) && seen.values_frame != trace_frame
          && seen.triangles * 3 == vertex_count && !runtime.values_budget.Full() && rt_material::surfaces.AddedFit(vertex_count)) {
        const auto& version = (plant != nullptr ? standing->rest[plant->upright ? 1 : 0] : (cut_out ? standing->cut_out : standing->capture));
        added_values = (version.output ? &version : nullptr);
      }
      in_turn = in_turn || added_values != nullptr || seen.values_frame == trace_frame;
#endif
      // An Unreal draw goes in every frame: its fades run by time, not by the camera.
      if (!sway && !moving && !corners_wanted && !once_wanted && shader.layout == nullptr && !seen.all_draws && !runtime.camera_moving && seen.instances <= seen.last_instances
          && !in_turn && !runtime.captured_keys.contains(key)) {
        late_draw_in_rays.store(late, std::memory_order_relaxed);
        // Drawn all the same (RT_DRAWN_PLACED: its kept instances stay; not in the frame that captures its mesh once more, which the helper
        // builds at another place).
        if (seen.Drawn(trace_frame)) {
          AddDrawn(key);
        }
        if (traced) {
          Count(CENSUS_PLACED_RESTED);
        }
        count_scene(sway_answer);
        return;
      }
      if (traced) {
        Count(CENSUS_PLACED_IN_TURN);
      }
      place = !corners_wanted && !once_wanted;
    } else if (!shader.tessellated && !(every_draw && dynamic) && runtime.captured_keys.contains(key)) {
      if (traced) {
        Count(dynamic ? CENSUS_DYNAMIC_REDRAWN : CENSUS_NEW_AGAIN);
      }
      if (!placed) {
        late_draw_in_rays.store(late, std::memory_order_relaxed);
        return;
      }
      place = true;
    } else if (!dynamic) {
      new_still = !shader.tessellated;
      if (traced) {
        Count(CENSUS_NEW_FIRST);
      }
    }
    if (placed && !place && mesh != runtime.cluster_meshes.end() && mesh->second.kept && mesh->second.rewritten_frame == 0) {
      kept_indices = mesh->second.kept;
      vertex_count = mesh->second.kept_count;
      texels = vertex_count;
      triangles = vertex_count / 3;
    }
  }
  if (cut_out_texture_asked && !cut_out) {
    mask.Reset();
  }
  bool foliage = shader.foliage || cut_out;
  // The main view (not the UI's small 3D views, whose models stand elsewhere in the world): its camera and its depth at
  // the display's size, single-sampled.
  if (!cascade_draw && host.main_view != nullptr && !host.main_view(native)) return;
  // By its hash where CaptureDraw made a copy (a list of pixel shaders).
  const size_t listed_index = (shader.pixel_masks.empty() ? static_cast<size_t>(&shader - scene_shaders.data())
                                                         : static_cast<size_t>(std::ranges::find(scene_shaders, shader.hash, &SceneShader::hash) - scene_shaders.begin()));
  // The first instance's corners from `place` on for a mesh whose indices are copied (PrepareClusterSet orders its set's triangles
  // by place).
  const auto copy_corners = [&]([[maybe_unused]] Runtime::ClusterMesh* mesh, [[maybe_unused]] uint32_t place) {
    if constexpr (INDEXED) {
      const CpuTime timed(SetMainTicks());
      const D3D11_BUFFER_DESC corners_desc = {.ByteWidth = arguments.index_count * 16, .Usage = D3D11_USAGE_STAGING,
                                              .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      if (SUCCEEDED(runtime.objects.device->CreateBuffer(&corners_desc, nullptr, mesh->corners.GetAddressOf()))) {
        const UINT first = (place & dlaa_bridge::RT_PIECE_CORNER) * 16;
        const D3D11_BOX range = {.left = first, .top = 0, .front = 0, .right = first + corners_desc.ByteWidth, .bottom = 1, .back = 1};
        native->CopySubresourceRegion(mesh->corners.Get(), 0, 0, 0, 0, CornersBuffer(place), 0, &range);
      }
    }
  };
  // A dynamic draw past a full share: counted, and its mesh's cluster set made all the same, so it comes in by the room its blocks
  // need (about a quarter of its triangles' texels), not its triangles. Its corners: the first instance streamed past the captured
  // vertices, where the next captured draw writes over them after the copy (D3D11's order); nothing is taken of the frame's
  // room. [OURS: NVIDIA has no such state, its skinned meshes are indexed from the start; ours start as streamed triangles.]
  const auto leave_out = [&] {
    if (traced) {
      Count(CENSUS_LEFT_OUT);
    }
    runtime.dynamic_left_out = runtime.dynamic_left_out || full_share != MISSING_GRASS_SHARE;
    runtime.costs.left_out += texels;
    runtime.costs.left_out_shaders[shader.hash][full_share] += texels;
    count_scene(full_share);
    if constexpr (INDEXED) {
      // Nothing more to do for a set that is made or never will be. The objects are this frame's captured draws' to prepare. A
      // clip-space game's sets wait for a full capture as before.
      const auto& objects = runtime.objects;
      if ((in_pieces && dlaa_bridge::Opening())  // its late request may still read the pieces
          || set_state != SET_NOT_YET || clip_captures || geometry_capture || shader.patch_triangles || objects.context != native
          || !objects.constants || listed_index >= objects.capture_shaders.size() || !objects.capture_shaders[listed_index]
          || !objects.capture_outputs[listed_index]) {
        return;
      }
      PrepareClusterSet(native, set_key, compact_indices.Get(), index_format, index_offset, arguments.first_index, arguments.index_count, true);
      auto& mesh = runtime.cluster_meshes.at(set_key);
      const uint32_t corners_place = (in_pieces ? pieces.Next(arguments.index_count) : runtime.captured_vertices);
      const bool corner_room = (in_pieces ? corners_place != rt_pieces::NO_PLACE
                                          : (objects.captured != nullptr && corners_place + arguments.index_count <= MAX_VERTICES));
      if (!mesh.staging || mesh.corners || mesh.rewritten_frame != 0 || !corner_room) return;
      ComPtr<ID3D11VertexShader> game_vertex_shader;
      ComPtr<ID3D11GeometryShader> game_geometry_shader;
      ComPtr<ID3D11PixelShader> game_pixel_shader;
      ComPtr<ID3D11Buffer> game_output;
      native->VSGetShader(game_vertex_shader.GetAddressOf(), nullptr, nullptr);
      native->GSGetShader(game_geometry_shader.GetAddressOf(), nullptr, nullptr);
      native->PSGetShader(game_pixel_shader.GetAddressOf(), nullptr, nullptr);
      native->SOGetTargets(1, game_output.GetAddressOf());
      ID3D11Buffer* const corners_target = CornersBuffer(corners_place);
      const UINT corners_offset = (corners_place & dlaa_bridge::RT_PIECE_CORNER) * 16;
      constexpr UINT APPEND = UINT_MAX;
      if (in_pieces) dlaa_bridge::BeforePieceWrites(native);
      native->PSSetShader(nullptr, nullptr, 0);
      native->VSSetShader(objects.capture_shaders[listed_index].Get(), nullptr, 0);
      native->GSSetShader(objects.capture_outputs[listed_index].Get(), nullptr, 0);
      native->SOSetTargets(1, &corners_target, &corners_offset);
      native->DrawIndexedInstanced(arguments.index_count, 1, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
      native->SOSetTargets(1, game_output.GetAddressOf(), &APPEND);
      native->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
      native->GSSetShader(game_geometry_shader.Get(), nullptr, 0);
      native->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
      copy_corners(&mesh, corners_place);
    }
  };
  // Left out here where the tests below could change nothing more: a draw before it told this frame's main view (and carried
  // the address space's chain on), and no cascade's draw takes this one's camera, so its camera and depth would only be read to
  // be dropped [OURS: the same scene; NVIDIA has no form of an add-on's own capture path]. The count may take in a draw those
  // tests would refuse (the log's, and the wait's for the sets: its set is begun here as well).
  if (full_share < SHARE_NAMES.size() && !cascade_draw && !cascade_captures && host.main_view != nullptr
      && runtime.main_view_frame == runtime.frame && !runtime.address_space_capture) {
    leave_out();
    return;
  }
  Camera camera;
  D3D11_TEXTURE2D_DESC depth_desc = {};
  if (!ReadDrawView(native, shader.hash, cascade_draw, &camera, &depth_desc)) return;

  if (cascade_draw) {
    if (runtime.main_view_frame != runtime.frame && !(host.cascade_last_view && runtime.main_view_frame + 1 == runtime.frame)) return;
    if (shader.cascade_farthest) {
      const uint32_t square = SunMapSquare(native, depth_desc.Width, depth_desc.Height);
      runtime.ground_square = std::max(runtime.ground_square, square);
      runtime.ground_map_width = depth_desc.Width;
      // The first frame with a sun map takes every square: which one is the farthest is known at its end.
      if (square < runtime.last_ground_square) return;
    }
  } else {
    runtime.main_view_projection = camera.view_projection;
    runtime.main_view_frame = runtime.frame;
    // The address space's chain (Runtime::address_space_capture): before this frame's new captures.
    if (runtime.address_space_capture) {
      runtime.address_space_capture = false;
      runtime.address_space_trace = true;
      renodx::utils::log::i("[Total War] Ray tracing: the first main-view capture after it: ", device_end::FreeAddressSpace(), ".");
    }
  }
  if (full_share < SHARE_NAMES.size()) {
    leave_out();
    return;
  }
  // Behind the tests that leave a draw out for good [NV: rtx_blas_build_budget.h:41-46: what is not ready is not planned]; what the frame has
  // no room for comes later and lets the grant lapse.
  if (new_still && WaitsForRoom(trace_frame, key, triangles, (foliage || cloth != cloth_table::NONE) ? vertex_count : 0u)) {
    if (traced) {
      Count(CENSUS_LEFT_OUT);
    }
    // Rewritten: the helper has it in its shape before, and there it stays until it is captured [NV: rtx_blas_build_budget.h:51-72, what waits
    // draws its original mesh]. A thing is placed by Trace.
    const auto known = runtime.known.find(key);
    if (world_object.read || known == runtime.known.end() || !known->second.reshaped || known->second.triangles == 0) return;
    if (!placed) {
      if (known->second.Drawn(trace_frame)) {
        AddDrawn(key);
      }
      return;
    }
    place = true;
  }
  // The device: the objects' while they were prepared for this context (their device reference keeps it this context's).
  if (runtime.objects.context == native) {
    if (StateCheck()) {
      ComPtr<ID3D11Device> context_device;
      native->GetDevice(context_device.GetAddressOf());
      if (context_device != runtime.objects.device) StateMismatch("the prepared device", shader.hash);
    }
    if (!runtime.objects.constants) return;
  } else {
    ComPtr<ID3D11Device> context_device;
    native->GetDevice(context_device.GetAddressOf());
    const bool prepared = PrepareDevice(context_device.Get());
    runtime.objects.context = native;
    if (!prepared) return;
  }
  ID3D11Device* const device = runtime.objects.device.Get();
  if (PiecesUntold()) return;
  // Its late request may still read the pieces.
  if (in_pieces && dlaa_bridge::Opening()) {
    runtime.opening_frame = runtime.frame;
    return;
  }
  // The helper does not read them: the buffer that the shared texture is written from is made only now.
  if (!in_pieces && !runtime.objects.captured && FAILED(MakeCaptured())) {
    renodx::utils::log::w("[Total War] Ray tracing: the captured vertices could not be made: no rays.");
    runtime.objects.constants.Reset();
    return;
  }
  // The opacity mask of what is captured now, or of its swaying copy. No page for its format: a cut-out mesh stays solid (its holes
  // unknown, no ray would meet it), leaves and cards stay out (solid they were black boards). Its cut-off on its way: a still mesh waits
  // for it (solid once, it would stay so).
  Mask opacity;
  if (foliage && mask && (!place || sway)) {
    const std::optional<Mask> answer = MaskOf(native, mask.Get(), read_mask_resource(), shader, mask_limit, mask_modes);
    if (!answer && cut_out && !dynamic && !place) return;
    opacity = answer.value_or(Mask{});
    if (answer && opacity.word != 0 && !shader.plant_facts_shader.empty()) {
      runtime.trees.leaf_cutoff = opacity.cutoff;
    }
    if (answer && opacity.word == 0 && runtime.maskless_logged.insert(shader.hash).second) {
      D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
      mask->GetDesc(&view_desc);
      renodx::utils::log::w(std::format("[Total War] Ray tracing: vs {:08X}: its opacity mask (DXGI format {}) can not reach the helper: {} (said once a shader).",
                                        shader.hash, static_cast<uint32_t>(view_desc.Format), cut_out ? "solid in the rays" : "left out of the rays"));
    }
  }
  if (cloth != cloth_table::NONE && !place) {
    opacity = ClothMask(device, cloth);
    if (opacity.word == 0) {
      cloth = cloth_table::NONE;  // solid, as before
    }
  }
  // A unit stays solid (left out, it would lose its shadow) without room for its corners, or with Leaf Micromaps off (rays that skip alpha
  // tests would pass through it for good). What stands still takes nothing from that room, and is captured once: solid then, it stayed so.
  if (unit && cut_out) {
    runtime.tree_asked += triangles * 3;
  }
  const bool cut_out_room = !(dynamic || sway) || !(shader.dynamic || shader.clip_cut_outs)
                            || (runtime.settings.micromaps && runtime.tree_corners + (triangles * 3) <= runtime.tree_share);
  if (cut_out && (!cut_out_room || ((!place || sway) && opacity.word == 0))) {
    cut_out = false;
    foliage = false;
    if (sway) {
      sway = false;
      sway_answer = MISSING_MASK;
    }
    mask.Reset();
    opacity = {};
    // Log Details, once a vertex shader (its hash's complement: beside the left-out lines' own marks).
    if (runtime.settings.debug_log && !cut_out_room && runtime.left_out_logged.insert(~shader.hash).second) {
      renodx::utils::log::i(std::format("[Total War] Ray tracing: solid, its cut-outs without room: vs {:08X}, {} triangles.", shader.hash, triangles));
    }
  }
  // A mesh without its cluster set (v16): its indices read back for one, its triangles captured meanwhile.
  if constexpr (INDEXED) {
    if (compactable && !blocks && set_state != SET_MADE) {
      GrassVertices grass;
      const bool placed_grass = shader.grass && placed;
      if (placed_grass) {
        grass = {.buffer = input.vertex_buffers[0], .stride = input.strides[0], .offset = input.offsets[0], .base_vertex = arguments.vertex_offset,
                 .mesh_key = mesh_key};
        ComPtr<ID3D11InputLayout> bound_layout;
        native->IAGetInputLayout(bound_layout.GetAddressOf());
        const std::shared_lock layouts_lock(grass_layouts.mutex);
        if (const auto known = grass_layouts.known.find(reinterpret_cast<uint64_t>(vertex_fetch::GameLayout(bound_layout.Get())));
            known != grass_layouts.known.end()) {
          grass.layout = known->second;
        }
      }
      PrepareClusterSet(native, set_key, compact_indices.Get(), index_format, index_offset, arguments.first_index, arguments.index_count, false,
                        (placed_grass && grass.buffer != nullptr) ? &grass : nullptr);
    }
  }
  if (runtime.settings.debug_log && runtime.logged_draws[shader.hash]++ < 2) {
    BoundSlots<ID3D11Buffer, 3> buffers;
    std::array<UINT, 3> buffer_strides = {};
    std::array<UINT, 3> buffer_offsets = {};
    native->IAGetVertexBuffers(0, static_cast<UINT>(buffers.size()), buffers.data(), buffer_strides.data(), buffer_offsets.data());
    std::string described;
    for (size_t slot = 0; slot < buffers.size(); ++slot) {
      if (buffers[slot] == nullptr) continue;
      D3D11_BUFFER_DESC buffer_desc = {};
      buffers[slot]->GetDesc(&buffer_desc);
      described += std::format(", VB{} stride {} offset {} {}", slot, buffer_strides[slot], buffer_offsets[slot],
                               (buffer_desc.Usage == D3D11_USAGE_DYNAMIC ? "dynamic" : "static"));
    }
    // Its opacity mask.
    if (mask) {
      if (ComPtr<ID3D11Texture2D> mask_texture; SUCCEEDED(read_mask_resource()->QueryInterface(IID_PPV_ARGS(mask_texture.GetAddressOf())))) {
        D3D11_TEXTURE2D_DESC mask_desc = {};
        mask_texture->GetDesc(&mask_desc);
        described += std::format(", mask {}x{} format {}", mask_desc.Width, mask_desc.Height, static_cast<int>(mask_desc.Format));
      }
    }
    renodx::utils::log::i(std::format("[Total War] Ray tracing: placed vs {:08X}: {} vertices x {} instances from {}{}{}.", shader.hash,
                                      vertex_count, arguments.instance_count, arguments.first_instance, described,
                                      (moving ? ", moving" : "")));
    if (shader.layout != nullptr) {
      renodx::utils::log::i(std::format("[Unreal] Placed: vs {:08X}, offset c{}, t{}/t{}, object b{}, moves by {}{}.", shader.hash, shader.layout->offset_row,
                                        shader.layout->origin_slot, shader.layout->transform_slot, shader.layout->object_slot,
                                        shader.layout->reads_time ? "time" : ((shader.layout->wind_slot != unreal_meshes::NO_SLOT) ? "wind" : "no"),
                                        shader.layout->plain ? "" : ", other constants too (its still copy knows none of them)"));
    }
  }
  // A dynamic draw right after one of its kind (with its opacity mask, its things as large) joins its capture, the helper takes them as one
  // (the frame's RT_CAPTURES ran out with the terrain, units and grass all captured every frame).
  const bool sea_floor = shader.terrain && !host.sea_floor_pixel_shaders.empty()
                         && std::ranges::binary_search(host.sea_floor_pixel_shaders,
                                                       renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader,
                                                                                                  &command.bound_state_cache));
  const uint32_t flags = (shader.terrain ? dlaa_bridge::RT_TERRAIN : 0u) | (dynamic ? dlaa_bridge::RT_DYNAMIC : 0u)
                         | (sea_floor ? dlaa_bridge::RT_SEA_FLOOR : 0u) | (shader.rope ? dlaa_bridge::RT_ROPE : 0u)
                         | (foliage ? dlaa_bridge::RT_FOLIAGE : 0u) | ((placed || world_object.read) ? dlaa_bridge::RT_INSTANCED : 0u)
                         | ((thin || cloth != cloth_table::NONE) ? dlaa_bridge::RT_THIN : 0u) | ((thin && BoundCullMode(native) != D3D11_CULL_NONE) ? dlaa_bridge::RT_THIN_TWICE : 0u)
                         // Sprite soldiers and far trees let no light through where a path meets them, as grass.
                         | ((shader.grass || shader.sun_facing) ? dlaa_bridge::RT_GRASS : 0u)
                         | (shader.sun_facing ? dlaa_bridge::RT_SUN_ONLY : 0u) | (shader.far_tree ? dlaa_bridge::RT_SCATTERED : 0u)
                         | (shader.standing_cards ? dlaa_bridge::RT_STANDING_CARDS : 0u)
                         // A rigid mesh the game's shadow pass alpha-tests too (a fence, a thatched house): as leaves a house let a
                         // quarter of the sun through.
                         | (cut_out ? dlaa_bridge::RT_SOLID_CUT_OUT : 0u) | (shader.severed ? dlaa_bridge::RT_SEVERED : 0u);
#ifdef TWATTILA_HIT_MATERIALS
  if (moving_values != nullptr && !(cut_out ? moving_values->cut_out : moving_values->capture).output) {
    moving_values = nullptr;
  }
  if (moving_values != nullptr && moving_look.writer == nullptr) {
    ask_moving_look();
  }
  // A rigid object's rows, as a placed capture's: no other's hits read them.
  if (moving_values != nullptr && moving_values->layout == rt_material::Layout::RIGID && moving_values->instances.output) {
    row_texels = draw_instances * 4;
  }
#endif
  // A clip-space game's card with a capture version turned to the sun (Warhammer III's far trees): that version, in world space. The
  // game's own shader turns the card to the camera: its shadow changed with the view, and its place shook with each frame's jitter.
  const bool sun_card = clip_captures && !placed && !cascade_draw && host.scene_draw == nullptr && shader.sun_facing && !shader.capture_shader.empty();
  // Placed meshes, sun cards, and SceneShader::cascade_world's world positions, in a clip-space game: the world part.
  const bool world_part = clip_captures && (placed || sun_card || (cascade_draw && shader.cascade_world));
  uint32_t& next_vertex = (world_part ? runtime.world_vertices : runtime.captured_vertices);
  const UINT end_vertex = ((world_captures && !world_part) ? WORLD_BASE : MAX_VERTICES);
  // A new Unreal mesh: its own space's build row behind its corners (its instances are a placement of the same frame).
  const UINT build_texels = ((shader.layout != nullptr && placed && !place) ? 4u : 0u);
  dlaa_bridge::RtCapture* joined = (runtime.captures.empty() ? nullptr : &runtime.captures.back());
  if (!dynamic || joined == nullptr || joined->flags != flags
      || joined->first_vertex + joined->vertex_count != (in_pieces ? pieces.Next(texels) : next_vertex) || joined->vertex_count % 3 != 0
      || runtime.capture_rows.back() != dlaa_bridge::RT_NO_ROWS || (foliage && !runtime.masks.back().SameCut(opacity))) {
    joined = nullptr;
  }
#ifdef TWATTILA_HIT_MATERIALS
  // It joins the capture whose surface it shares alone (its things are as large then), and what has no surface joins none that has one. What does
  // not go on after all needs rows of its own in the lists.
  if (const auto& surfaces = rt_material::surfaces.capture_surfaces;
      moving_values != nullptr ? !moving_goes_on : (joined != nullptr && surfaces.size() == runtime.captures.size() && surfaces.back() != 0u)) {
    joined = nullptr;
  }
  if (moving_values != nullptr && joined == nullptr
      && !rt_material::surfaces.MovingFits(moving_writer, *moving_values, vertex_count, draw_instances, runtime.captures.size(), false)) {
    moving_values = nullptr;
  }
#endif
  const bool sizes_full = runtime.captures.size() >= THING_CAPTURES
                          || runtime.size_captures + runtime.other_captures + (runtime.other_captures / 8) >= dlaa_bridge::RT_CAPTURES;
  const bool mixed = thing_triangles != 0 && sizes_full && (joined == nullptr || joined->instances != thing_triangles);
  const UINT captured_things = (mixed ? 0u : thing_triangles);
  bool opened_by_size = false;
  if (joined != nullptr && joined->instances != captured_things) {
    joined = nullptr;
    opened_by_size = true;
  }
  // No room for the swaying copy: its placed copies alone.
  if (sway && runtime.compact.size() >= dlaa_bridge::RT_COMPACT_DRAWS) {
    sway_answer = MISSING_COMPACT_LIST;
  } else if (sway && !in_pieces && next_vertex + block_texels + row_texels > end_vertex) {
    sway_answer = MISSING_CORNER_ROOM;
  }
  sway = sway_answer == SCENE_IN;
  size_t room_answer = SCENE_IN;
  if ((place || build_texels != 0) && runtime.placements.size() >= dlaa_bridge::RT_PLACEMENTS) {
    room_answer = MISSING_PLACEMENT_LIST;
  } else if (!place && compact && runtime.compact.size() >= dlaa_bridge::RT_COMPACT_DRAWS) {
    room_answer = MISSING_COMPACT_LIST;
  } else if (!place && !compact && joined == nullptr && runtime.captures.size() >= dlaa_bridge::RT_CAPTURES) {
    room_answer = MISSING_CAPTURE_LIST;
  } else if (!in_pieces
             && (place ? next_vertex + row_texels > end_vertex
                       : next_vertex + texels + build_texels + row_texels + (world_part ? 0u : runtime.tessellated_reserved) > end_vertex)) {
    room_answer = MISSING_CORNER_ROOM;
  } else if (in_pieces && !place && !compact && texels + runtime.tessellated_reserved > pieces.OwnRoom()) {
    room_answer = MISSING_CORNER_ROOM;
  }
#ifdef TWATTILA_HIT_MATERIALS
  // The draw's surface for the rays: its rows version with the instances' values, and a new mesh's capture version with the corners'
  // (rt_material_table.hpp). A mesh in the scene without its corners' values has none; neither has the shadow pass's draw.
  const auto* values = (rt_material::surfaces.On() && placed && !cascade_draw) ? rt_material::surfaces.ShadersOf(shader.hash) : nullptr;
  const rt_material::Surfaces::Streamed* corner_values = nullptr;
  // The added values' draw needs its positions' room behind the rows for as long as it runs; in the pieces behind this draw's own corners.
  const bool added_room = (in_pieces ? pieces.Next((sway ? block_texels : 0u) + vertex_count) != rt_pieces::NO_PLACE
                                     : next_vertex + (sway ? block_texels : 0u) + row_texels + vertex_count <= end_vertex);
  if (!place || room_answer != SCENE_IN || !added_room) {
    added_values = nullptr;
  }
  if (values != nullptr && place) {
    const auto known = runtime.known.find(key);
    // A far tree's cards have their own.
    bool corners = card_species != 0
                   || (known != runtime.known.end() && (known->second.held.corners || known->second.values_frame == trace_frame || added_values != nullptr));
    // Captured for the next trace already: that capture's count, not the mesh's before it.
    if (runtime.captured_keys.contains(key)) {
      const auto index = static_cast<size_t>(std::ranges::find(runtime.captures, key, &dlaa_bridge::RtCapture::key) - runtime.captures.begin());
      const auto& capture_values = rt_material::surfaces.capture_values;
      corners = index < capture_values.size() && capture_values[index] != dlaa_bridge::RT_NO_CORNERS;
    }
    if (!corners) {
      values = nullptr;
    }
  } else if (values != nullptr) {
    corner_values = (plant != nullptr) ? &values->rest[plant->upright ? 1 : 0] : &((cut_out || cloth != cloth_table::NONE) ? values->cut_out : values->capture);
    if (!corner_values->output || vertex_count > dlaa_bridge::RT_VERTEX_VALUES) {
      values = nullptr;
      corner_values = nullptr;
    } else if (room_answer == SCENE_IN && !rt_material::surfaces.CornersFit(vertex_count)) {
      room_answer = MISSING_CORNER_ROOM;
    }
  } else if (moving_values != nullptr) {
    corner_values = &(cut_out ? moving_values->cut_out : moving_values->capture);
  }
#endif
  const auto no_room = [&] {
    if (dynamic) {
      // A soldier the lists or the corners had no place for is left out as one past a share is (Soldiers Out of View).
      runtime.dynamic_left_out = runtime.dynamic_left_out || unit;
      runtime.costs.no_room += texels;
      count_scene(room_answer);
    } else {
      count_scene(sway ? room_answer : sway_answer);
      if (runtime.timed) {
        runtime.scene.still_missing[room_answer].Add({.draws = 1, .triangles = uint64_t{triangles} * instances, .corners = uint64_t{vertex_count} * instances,
                                                      .small_corners = uint64_t{vertex_count} * instances});
      }
    }
  };
  if (room_answer != SCENE_IN) {
    no_room();
    return;
  }
  auto& objects = runtime.objects;
  if (shader.tessellated && (!objects.tessellated || runtime.tessellated_draws == objects.tessellated_queries.size())) {
    count_scene(MISSING_QUERY);
    return;
  }
  // A tessellated draw through the game's own geometry shader isn't the surface: WH3's second pass of the terrain (HS C51FEA61,
  // GS 33D642AB) tessellates coarsely and its GS only emits skirts down from the patches' edges. Streamed out past that GS, its
  // coarse hills lay over the real ones: black patches in every ray.
  if (shader.tessellated && renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::geometry_shader, &command.bound_state_cache) != 0u) return;
  // The capture version (by the shader's place in the list: listed shaders have them, and record versions), else the
  // game's own: its stream output (SV_Position; its foliage's UV into the second buffer) made once from its code (null:
  // it could not be).
  // A SceneShader::cascade_world cascade draw's capture version streams out through its cascade_keep in a world-space game too
  // (clip-space games take that path already).
  // A new Unreal mesh's still copy goes through rt_unreal_rest, in its own space.
  const bool clip_space = build_texels == 0
                          && (shader.capture_shader.empty() || ((clip_captures || (cascade_draw && shader.cascade_world)) && !placed && !sun_card));
  const bool clip_uv = clip_space && foliage && shader.uv_semantic != nullptr;
  // A new Unreal mesh's mask: its UV streamed beside its still copy, packed into it by rt_vertices.
  const bool world_uv = build_texels != 0 && foliage && shader.uv_semantic != nullptr;
  // SceneShader::mask_transform: its constants (16 bytes of a bound buffer each) copied beside its vertices for
  // rt_vertices. Out of this frame's scene when one isn't bound or the frame's room is full.
  struct MaterialRegister {
    ComPtr<ID3D11Buffer> buffer;
    D3D11_BOX bytes = {};
  };
  std::array<MaterialRegister, MaskTransform::MAX_REGISTERS> material_registers;
  const bool uv_scaled = (clip_uv || world_uv) && shader.mask_transform != nullptr;
  if (uv_scaled) {
    if (!objects.uv_scales || runtime.uv_scales.size() + runtime.world_uvs.size() >= MAX_UV_SCALES) return;
    const std::vector<MaskTransform::Register>& asked = shader.mask_transform->registers;
    for (size_t index = 0; index < asked.size(); ++index) {
      if (!BoundConstant(native, shader.hash, asked[index], &material_registers[index].buffer, &material_registers[index].bytes)) return;
    }
  }
  const size_t index = ((placed || !clip_space) ? listed_index : 0u);
  if (shader.layout != nullptr && placed) {
    if (!objects.unreal.made || Context1(native, shader.hash) == nullptr) return;
  } else if ((placed && index >= objects.rows_shaders.size()) || (!clip_space && index >= objects.capture_shaders.size())) {
    return;
  }
  // Leaves wait for their mask (none: not in the scene this frame).
  if (!place && foliage && opacity.word == 0) {
    if (dynamic) {
      count_scene(MISSING_MASK);
    }
    return;
  }
  if (sway && foliage && opacity.word == 0) {
    sway = false;
    sway_answer = MISSING_MASK;
  }
  // Batched Unit Capture: a unit's compact draw streamed as its mesh once and its instances (their corners at FlushBatch), its bones
  // (VS t0) and their texture's width kept with it; the batch's objects made at its first draw. A draw finding the streamed room
  // full flushes it first.
  const UINT block_vertices = block_texels / draw_instances;
  ComPtr<ID3D11ShaderResourceView> animation_map;
  ComPtr<ID3D11Resource> animation_resource;
  float animation_width = 0.f;
  if (compact && !cut_out && runtime.settings.batched_units && !shader.batch_compute.empty() && host.flushes_unit_captures != nullptr
      && host.flushes_unit_captures() && block_texels <= BATCH_OUTPUT_TEXELS && block_vertices * shader.batch_mesh_texels <= BATCH_MESHES
      && draw_instances <= BATCH_ROWS && shader.batch_mesh_texels <= BATCH_MESH_TEXELS) {
    if (!objects.batch_tried) {
      objects.batch_tried = true;
      const auto buffer = [&](UINT bytes, UINT bind, UINT misc, ComPtr<ID3D11Buffer>* made) {
        const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind, .MiscFlags = misc};
        return SUCCEEDED(device->CreateBuffer(&desc, nullptr, made->GetAddressOf()));
      };
      const auto view = [&](ID3D11Buffer* resource, DXGI_FORMAT format, UINT elements, ComPtr<ID3D11ShaderResourceView>* made) {
        D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
        desc.Buffer.NumElements = elements;
        return SUCCEEDED(device->CreateShaderResourceView(resource, &desc, made->GetAddressOf()));
      };
      D3D11_UNORDERED_ACCESS_VIEW_DESC output_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
      output_desc.Buffer = {.FirstElement = 0, .NumElements = BATCH_OUTPUT_TEXELS * 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW};
      objects.batch_made = buffer(BATCH_MESHES * 16, D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE, 0, &objects.batch_meshes)
                           && view(objects.batch_meshes.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT, BATCH_MESHES, &objects.batch_meshes_srv)
                           && buffer(BATCH_ROWS * ROWS_STRIDE, D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE, 0, &objects.batch_rows)
                           && view(objects.batch_rows.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT, BATCH_ROWS * 4, &objects.batch_rows_srv)
                           && buffer(BATCH_DRAWS * 32, D3D11_BIND_SHADER_RESOURCE, 0, &objects.batch_draws)
                           && view(objects.batch_draws.Get(), DXGI_FORMAT_R32G32B32A32_UINT, BATCH_DRAWS * 2, &objects.batch_draws_srv)
                           && buffer(BATCH_OUTPUT_TEXELS * 16, D3D11_BIND_UNORDERED_ACCESS, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, &objects.batch_output)
                           && SUCCEEDED(device->CreateUnorderedAccessView(objects.batch_output.Get(), &output_desc, objects.batch_output_uav.GetAddressOf()))
                           && buffer(16, D3D11_BIND_CONSTANT_BUFFER, 0, &objects.batch_run) && buffer(16, D3D11_BIND_CONSTANT_BUFFER, 0, &objects.batch_width);
      constexpr std::array<D3D11_SO_DECLARATION_ENTRY, BATCH_MESH_TEXELS> MESH_OUTPUT = {{
          {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 4},
          {.SemanticName = "TEXCOORD", .SemanticIndex = 1, .ComponentCount = 4},
          {.SemanticName = "TEXCOORD", .SemanticIndex = 2, .ComponentCount = 4},
          {.SemanticName = "TEXCOORD", .SemanticIndex = 3, .ComponentCount = 4},
      }};
      for (const SceneShader& listed : scene_shaders) {
        auto& batch = objects.batch_shaders.emplace_back();
        const UINT mesh_stride = listed.batch_mesh_texels * 16;
        if (listed.batch_compute.empty() || listed.batch_mesh_texels > BATCH_MESH_TEXELS
            || FAILED(device->CreateVertexShader(listed.batch_mesh_shader.data(), listed.batch_mesh_shader.size(), nullptr, batch.mesh_shader.GetAddressOf()))
            || FAILED(device->CreateGeometryShaderWithStreamOutput(listed.batch_mesh_shader.data(), listed.batch_mesh_shader.size(), MESH_OUTPUT.data(),
                                                                   listed.batch_mesh_texels, &mesh_stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                                   batch.mesh_output.GetAddressOf()))
            || FAILED(device->CreateVertexShader(listed.batch_rows_shader.data(), listed.batch_rows_shader.size(), nullptr, batch.rows_shader.GetAddressOf()))
            || FAILED(device->CreateGeometryShaderWithStreamOutput(listed.batch_rows_shader.data(), listed.batch_rows_shader.size(), ROWS_OUTPUT.data(),
                                                                   static_cast<UINT>(ROWS_OUTPUT.size()), &ROWS_STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                                   batch.rows_output.GetAddressOf()))
            || FAILED(device->CreateComputeShader(listed.batch_compute.data(), listed.batch_compute.size(), nullptr, batch.compute.GetAddressOf()))) {
          batch = {};
        }
      }
      objects.uav_overlap_begin = reinterpret_cast<decltype(objects.uav_overlap_begin)>(nvapi::Function(0xBA08208A));
      objects.uav_overlap_end = reinterpret_cast<decltype(objects.uav_overlap_end)>(nvapi::Function(0x2216A357));
      if (objects.uav_overlap_begin == nullptr || objects.uav_overlap_end == nullptr) {
        objects.uav_overlap_begin = nullptr;
        objects.uav_overlap_end = nullptr;
      }
      renodx::utils::log::i(std::format("[Total War] Ray tracing: Batched Unit Capture's objects {} ({} of its scene shaders batched, UAV overlap {}).",
                                        objects.batch_made ? "made" : "NOT made: its units captured at their draws",
                                        std::ranges::count_if(objects.batch_shaders, [](const auto& batch) { return static_cast<bool>(batch.compute); }),
                                        objects.uav_overlap_begin != nullptr ? "on" : "unavailable"));
    }
    native->VSGetShaderResources(0, 1, animation_map.GetAddressOf());
    if (ComPtr<ID3D11Texture2D> animation_texture; animation_map) {
      animation_map->GetResource(animation_resource.GetAddressOf());
      if (SUCCEEDED(animation_resource.As(&animation_texture))) {
        D3D11_TEXTURE2D_DESC animation_desc = {};
        animation_texture->GetDesc(&animation_desc);
        animation_width = static_cast<float>(animation_desc.Width);
      }
    }
  }
  const bool batched = animation_width != 0.f && objects.batch_made && listed_index < objects.batch_shaders.size()
                       && objects.batch_shaders[listed_index].compute;
  if (batched && (runtime.batch_draws.size() == BATCH_DRAWS || runtime.batch_mesh_texels + (block_vertices * shader.batch_mesh_texels) > BATCH_MESHES
                  || runtime.batch_instances + draw_instances > BATCH_ROWS)) {
    FlushBatch(native);
  }
  ID3D11VertexShader* capture_vertex_shader = nullptr;
  ID3D11GeometryShader* stream_output = nullptr;
  // An object's shadow draw (Host::object_engine): its mesh whole, not only what lies outside the view (its stream output is kept by its
  // hash's complement, beside cascade_keep's).
  const bool whole_caster = cascade_draw && world_object.read;
  // Host::scene_draw's capture version, in clip space as the game's; a SceneShader::cascade_world cascade draw's, into its
  // cascade_keep.
  const bool own_capture = !shader.capture_shader.empty() && !shader.tessellated && (cascade_draw ? shader.cascade_world : host.scene_draw != nullptr);
  const bool cascade_world = cascade_draw && (host.cascade_world || shader.cascade_world);
  // One vertex shader serves pixel shaders that read their masks at different outputs: a stream output for each.
  const uint32_t uv_output = ((clip_uv || world_uv) ? (static_cast<uint32_t>(std::hash<std::string_view>{}(shader.uv_semantic)) + (shader.uv_semantic_index * 4) + shader.uv_component) * 0x9E3779B1u : 0u);
  if (geometry_capture) {
    // The game's vertex shader stays bound (capture_vertex_shader null).
    stream_output = objects.capture_geometry_outputs[listed_index].Get();
    if (stream_output == nullptr) return;
  } else if (!place && clip_space) {
    const uint32_t streamed_shader =
        shader.tessellated ? renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::domain_shader, &command.bound_state_cache)
                           : shader.hash;
    const uint32_t streamed = (whole_caster ? ~streamed_shader : streamed_shader) ^ uv_output;
    const auto [made, first] = (clip_uv ? objects.game_uv_outputs : objects.game_outputs).try_emplace(streamed);
    if (first) {
      auto code = game_code.find(streamed_shader);
      if (code == game_code.end() && !shader.tessellated && host.scene_draw != nullptr) {
        ComPtr<ID3D11VertexShader> bound_shader;
        native->VSGetShader(bound_shader.GetAddressOf(), nullptr, nullptr);
        if (const auto bound = vertex_shader_code.find(reinterpret_cast<uint64_t>(bound_shader.Get())); bound != vertex_shader_code.end()) {
          code = game_code.find(bound->second);
        }
      }
      const std::array<D3D11_SO_DECLARATION_ENTRY, 2> entries = {{
          {.SemanticName = "SV_POSITION", .SemanticIndex = 0, .ComponentCount = 4},
          {.SemanticName = shader.uv_semantic, .SemanticIndex = shader.uv_semantic_index, .StartComponent = static_cast<BYTE>(shader.uv_component),
           .ComponentCount = 2, .OutputSlot = 1},
      }};
      constexpr std::array<UINT, 2> STRIDES = {16, 8};
      const UINT outputs = clip_uv ? 2 : 1;
      std::span<const uint8_t> streamed_code = shader.tessellated_keep;
      if (cascade_draw && !whole_caster) {
        streamed_code = (clip_uv ? shader.cascade_keep_uv : shader.cascade_keep);
      }
      if (own_capture) {
        if (!cascade_draw) streamed_code = shader.capture_shader;
        if (FAILED(device->CreateVertexShader(shader.capture_shader.data(), shader.capture_shader.size(), nullptr,
                                              objects.game_capture_shaders[streamed_shader].ReleaseAndGetAddressOf()))) {
          streamed_code = {};
        }
      }
      if (streamed_code.empty() && code != game_code.end() && !own_capture) streamed_code = code->second;
      if (streamed_code.empty()
          || FAILED(device->CreateGeometryShaderWithStreamOutput(streamed_code.data(), streamed_code.size(), entries.data(), outputs,
                                                                  STRIDES.data(), outputs, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                                  made->second.GetAddressOf()))) {
        renodx::utils::log::w(std::format("[Total War] Ray tracing: no stream output for {} shader {:08X}{}.", shader.tessellated ? "domain" : "vertex", streamed_shader,
                                          clip_uv ? " with its UV" : ""));
      } else if (shader.tessellated) {
        renodx::utils::log::i(std::format("[Total War] Ray tracing: vs {:08X} streamed out through domain shader {:08X}.", shader.hash, streamed_shader));
      }
    }
    if (!made->second) return;
    stream_output = made->second.Get();
    if (own_capture) capture_vertex_shader = objects.game_capture_shaders[streamed_shader].Get();
  } else if (build_texels != 0) {
    capture_vertex_shader = objects.unreal.rest.Get();
    stream_output = objects.unreal.rest_output.Get();
    if (world_uv) {
      const auto [made, first] = objects.unreal.uv_outputs.try_emplace(shader.hash ^ uv_output);
      if (first) {
        const D3D11_SO_DECLARATION_ENTRY entry = {.SemanticName = shader.uv_semantic, .SemanticIndex = shader.uv_semantic_index,
                                                  .StartComponent = static_cast<BYTE>(shader.uv_component), .ComponentCount = 2};
        constexpr UINT UV_STRIDE = 8;
        const auto code = game_code.find(shader.hash);
        if (code == game_code.end()
            || FAILED(device->CreateGeometryShaderWithStreamOutput(code->second.data(), code->second.size(), &entry, 1, &UV_STRIDE, 1,
                                                                   D3D11_SO_NO_RASTERIZED_STREAM, nullptr, made->second.GetAddressOf()))) {
          renodx::utils::log::w(std::format("[Total War] Ray tracing: no stream output for vertex shader {:08X}'s UV alone.", shader.hash));
        }
      }
      if (!made->second) return;
    }
  } else if (!place && plant != nullptr) {
    const auto& rest = objects.plant_shaders[index].rest[plant->upright ? 1 : 0];
    capture_vertex_shader = rest.shader.Get();
    stream_output = rest.output.Get();
  } else if (!place || sway) {
    const bool with_coordinates = cut_out || cloth != cloth_table::NONE;
    capture_vertex_shader = (with_coordinates ? objects.cut_out_shaders : objects.capture_shaders)[index].Get();
    stream_output = (with_coordinates ? objects.cut_out_outputs : objects.capture_outputs)[index].Get();
  }

  // Before anything of the game's is unbound: these returns leave its state alone.
  ID3D11DeviceContext1* native1 = nullptr;
  if (cascade_draw) {
    native1 = Context1(native, shader.hash);
    if (native1 == nullptr) return;
    if (!objects.cascade_camera) {
      // To c35: the flags' time, 0 here (a still sheet casts).
      const D3D11_BUFFER_DESC desc = {.ByteWidth = 36 * 4 * sizeof(float), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      if (FAILED(device->CreateBuffer(&desc, nullptr, objects.cascade_no_view.GetAddressOf()))
          || FAILED(device->CreateBuffer(&desc, nullptr, objects.cascade_camera.GetAddressOf()))) {
        return;
      }
      runtime.cascade_camera_frame = 0;
    }
  }

  // Where its corners and its rows go (a tessellated draw's: Trace). A piece's are taken here, behind the last return but a full one's, so
  // that the next draw's follow them.
  uint32_t corners_vertex = next_vertex;
  uint32_t rows_vertex = next_vertex + (sway ? block_texels : (place ? 0u : (vertex_count + build_texels)));
  if (in_pieces) {
    const bool streams = (!place || sway) && !shader.tessellated;
    rows_vertex = (row_texels != 0) ? pieces.TakeRowTexels(row_texels) : dlaa_bridge::RT_NO_ROWS;
    const bool rows_out = row_texels != 0 && rows_vertex == rt_pieces::NO_PLACE;
    corners_vertex = (streams && !rows_out) ? pieces.TakeCorners(sway ? block_texels : texels) : rt_pieces::NO_PLACE;
    const bool corners_out = streams && corners_vertex == rt_pieces::NO_PLACE;
    if (rows_out || (corners_out && !place)) {
      room_answer = MISSING_CORNER_ROOM;
      no_room();
      return;
    }
    if (corners_out) {
      sway = false;
      sway_answer = MISSING_CORNER_ROOM;
    }
    dlaa_bridge::BeforePieceWrites(native);
  }

#ifdef TWATTILA_HIT_MATERIALS
  rt_material::Surfaces::Draw surface;
  const rt_material::Surfaces::Streamed* instance_values = nullptr;
  uint32_t corners_first = dlaa_bridge::RT_NO_CORNERS;
  if (values != nullptr) {
    dlaa_bridge::BeforeSharedWrites(native);
    if (corner_values != nullptr || added_values != nullptr) {
      corners_first = rt_material::surfaces.TakeCorners(vertex_count);
    }
    if (!values->is_depth_draw) {
      surface = rt_material::surfaces.Take(native, renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache),
                                           values->layout);
    } else if constexpr (INDEXED) {
      // Its material's draw comes later in the frame (FillRock).
      surface = rt_material::surfaces.ReserveRock(rt_terrain::ReadRockKey(native, {.first = arguments.first_index,
                                                                                  .count = arguments.index_count,
                                                                                  .base_vertex = arguments.vertex_offset,
                                                                                  .first_instance = arguments.first_instance,
                                                                                  .instances = arguments.instance_count}),
                                                  key, values->layout);
    }
    const auto& streamed = (plant != nullptr && plant->upright) ? values->upright_rows : values->rows;
    if (surface.number != 0 && streamed.output) {
      if (rt_material::surfaces.InstancesFit(instances)) {
        instance_values = &streamed;
        surface.first_instance = rt_material::surfaces.TakeInstances(instances);
      } else {
        surface = {};
      }
    }
  } else if (moving_values != nullptr) {
    dlaa_bridge::BeforeSharedWrites(native);
    surface = rt_material::surfaces.TakeMoving(moving_look, vertex_count, vertex_count / draw_instances, joined != nullptr);
    if (moving_values->instances.output) {
      instance_values = &moving_values->instances;
      surface.first_instance = rt_material::surfaces.TakeInstances(draw_instances);
    }
    // A strip-cut index in the range streams fewer corners out: a later instance's then stand where an earlier one's are looked for.
    static std::atomic_bool strip_logged = false;
    if (INDEXED && strip && draw_instances > 1 && !strip_logged.exchange(true, std::memory_order_relaxed)) {
      renodx::utils::log::i(std::format("[Total War] Hit materials: vs {:08X} draws {} instances of an indexed strip with {} corners (said once).", shader.hash, draw_instances, vertex_count));
    }
  }
#endif

  // The same draw into the stream output only (not rasterized): a new mesh's triangles (a placed one's first instance's;
  // a compact or swaying draw's blocks), then a placed draw's instances' rows (one point per instance: its first vertex);
  // the game's shaders and outputs put back.
  ComPtr<ID3D11VertexShader> game_vertex_shader;
  ComPtr<ID3D11GeometryShader> game_geometry_shader;
  ComPtr<ID3D11PixelShader> game_pixel_shader;
  ComPtr<ID3D11Buffer> game_output;
  native->VSGetShader(game_vertex_shader.GetAddressOf(), nullptr, nullptr);
  native->GSGetShader(game_geometry_shader.GetAddressOf(), nullptr, nullptr);
  native->PSGetShader(game_pixel_shader.GetAddressOf(), nullptr, nullptr);
  native->SOGetTargets(1, game_output.GetAddressOf());
  native->PSSetShader(nullptr, nullptr, 0);
  // SceneShader::patch_triangles: its patches drawn as a triangle list, no hull or domain shader.
  ComPtr<ID3D11HullShader> patch_hull_shader;
  ComPtr<ID3D11DomainShader> patch_domain_shader;
  if (shader.patch_triangles) {
    native->HSGetShader(patch_hull_shader.GetAddressOf(), nullptr, nullptr);
    native->DSGetShader(patch_domain_shader.GetAddressOf(), nullptr, nullptr);
    native->HSSetShader(nullptr, nullptr, 0);
    native->DSSetShader(nullptr, nullptr, 0);
    native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  }
  ComPtr<ID3D11Buffer> game_camera;
  UINT game_camera_first = 0;
  UINT game_camera_count = 0;
  if (cascade_draw) {
    if (runtime.cascade_camera_frame != runtime.frame) {
      std::array<float, 36 * 4> cascade_constants = {};
      std::ranges::copy(runtime.main_view_projection, cascade_constants.begin() + (host.cascade_view_row * 4));
      native->UpdateSubresource(objects.cascade_camera.Get(), 0, nullptr, cascade_constants.data(), 0, 0);
      runtime.cascade_camera_frame = runtime.frame;
    }
    // Host::cascade_world: the game's shadow vertex shader as bound, the main view's matrix for the geometry shader (the game's b0 there
    // put back too, though its shadow pass draws without one).
    if (cascade_world) {
      native1->GSGetConstantBuffers1(0, 1, game_camera.GetAddressOf(), &game_camera_first, &game_camera_count);
      native->GSSetConstantBuffers(0, 1, objects.cascade_camera.GetAddressOf());
    } else {
      native1->VSGetConstantBuffers1(host.cascade_view_slot, 1, game_camera.GetAddressOf(), &game_camera_first, &game_camera_count);
      native->VSSetConstantBuffers(host.cascade_view_slot, 1, objects.cascade_camera.GetAddressOf());
    }
  }
  if (!place || sway) {
    // A tessellated draw's triangles: how many is known only after it, so into their own buffer, after the frame's others.
    const UINT corners_offset = (corners_vertex & dlaa_bridge::RT_PIECE_CORNER) * 16;
    const std::array<ID3D11Buffer*, 2> targets = {shader.tessellated ? objects.tessellated.Get() : CornersBuffer(corners_vertex), objects.captured_uv.Get()};
    const std::array<UINT, 2> stream_offsets = {shader.tessellated ? (runtime.tessellated_draws == 0 ? 0u : UINT_MAX) : corners_offset, next_vertex * 8};
    // NaN vertices (inactive triangles) to empty a range of the capture with.
    const auto empty_vertices = [&] {
      if (!objects.tessellated_empty) {
        const std::vector<uint32_t> empty(size_t{TERRAIN_EMPTY_VERTICES} * 4, 0x7FC00000u);
        const D3D11_BUFFER_DESC empty_desc = {.ByteWidth = TERRAIN_EMPTY_VERTICES * 16, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
        const D3D11_SUBRESOURCE_DATA empty_data = {.pSysMem = empty.data()};
        device->CreateBuffer(&empty_desc, &empty_data, objects.tessellated_empty.GetAddressOf());
      }
      return objects.tessellated_empty.Get();
    };
    // An indexed strip: a strip-cut index streams out fewer triangles than its range holds, the rest emptied.
    if (INDEXED && strip) {
      native->SOSetTargets(0, nullptr, nullptr);
      if (auto* empty = empty_vertices(); empty != nullptr) {
        for (UINT first = 0; first < vertex_count; first += TERRAIN_EMPTY_VERTICES) {
          const D3D11_BOX emptied = {.left = 0, .top = 0, .front = 0, .right = std::min(TERRAIN_EMPTY_VERTICES, vertex_count - first) * 16, .bottom = 1, .back = 1};
          native->CopySubresourceRegion(targets[0], 0, corners_offset + (first * 16), 0, 0, empty, 0, &emptied);
        }
      }
    }
    if (!batched) {
      if (!clip_space || own_capture) native->VSSetShader(capture_vertex_shader, nullptr, 0);
      native->GSSetShader(stream_output, nullptr, 0);
      native->SOSetTargets(clip_uv ? 2 : 1, targets.data(), stream_offsets.data());
#ifdef TWATTILA_HIT_MATERIALS
      if (corner_values != nullptr) {
        const std::array<ID3D11Buffer*, 2> value_targets = {targets[0],
                                                            moving_values != nullptr ? rt_material::surfaces.MovingValues() : rt_material::surfaces.VertexValues()};
        const std::array<UINT, 2> value_offsets = {
            corners_offset, (moving_values != nullptr ? surface.first_value : corners_first) * dlaa_bridge::RT_VERTEX_VALUE_BYTES};
        native->VSSetShader(corner_values->shader.Get(), nullptr, 0);
        native->GSSetShader(corner_values->output.Get(), nullptr, 0);
        native->SOSetTargets(static_cast<UINT>(value_targets.size()), value_targets.data(), value_offsets.data());
      }
#endif
    }
    // A capture version turned to the sun reads rt_sun (a geometry capture at its geometry shader), the game's view there put back
    // after: the game does not set again what its next draw shares. The game's shadow vertex shader (a cascade draw) turns its cards
    // to the sun itself.
    ComPtr<ID3D11ShaderResourceView> game_sun_slot_view;
    if (shader.sun_facing && !cascade_draw) {
      if (geometry_capture) {
        native->GSGetShaderResources(shader.sun_slot, 1, game_sun_slot_view.GetAddressOf());
        native->GSSetShaderResources(shader.sun_slot, 1, dlaa_bridge::bridge.rt_sun.srv.GetAddressOf());
      } else {
        native->VSGetShaderResources(shader.sun_slot, 1, game_sun_slot_view.GetAddressOf());
        native->VSSetShaderResources(shader.sun_slot, 1, dlaa_bridge::bridge.rt_sun.srv.GetAddressOf());
      }
    }
    ComPtr<ID3D11ShaderResourceView> game_keep_view;
    ComPtr<ID3D11Buffer> game_keep_constants;
    if (!shader.tessellated_keep.empty()) {
      native->GSGetShaderResources(0, 1, game_keep_view.GetAddressOf());
      native->GSGetConstantBuffers(1, 1, game_keep_constants.GetAddressOf());
      ComPtr<ID3D11ShaderResourceView> keep_view;
      ComPtr<ID3D11Buffer> keep_constants;
      native->PSGetShaderResources(shader.mask_slot, 1, keep_view.GetAddressOf());
      native->DSGetConstantBuffers(1, 1, keep_constants.GetAddressOf());
      native->GSSetShaderResources(0, 1, keep_view.GetAddressOf());
      native->GSSetConstantBuffers(1, 1, keep_constants.GetAddressOf());
    }
    // The count read later: this frame's triangles land on empty ones, as many as the last count known and an eighth (the capture's
    // size at the trace, which no longer knows how many were written), and their counts go to a set of queries the GPU has answered.
    if (shader.tessellated && runtime.tessellated_draws == 0) {
      runtime.terrain_later = (runtime.settings.terrain_count_later || CheapFogAlone(runtime.settings)) && runtime.terrain_known_corners != 0
                              && runtime.terrain_known_frame + TERRAIN_COUNT_FRAMES >= runtime.frame;
    }
    if (shader.tessellated && runtime.terrain_later && runtime.tessellated_draws == 0) {
      auto* empty = empty_vertices();
      runtime.tessellated_expected =
          (empty != nullptr) ? static_cast<uint32_t>(std::min<uint64_t>(runtime.terrain_known_corners / 24 * 27, MAX_TESSELLATED_VERTICES)) : 0u;
      native->SOSetTargets(0, nullptr, nullptr);
      for (UINT first = 0; first < runtime.tessellated_expected; first += TERRAIN_EMPTY_VERTICES) {
        const D3D11_BOX emptied = {.left = 0, .top = 0, .front = 0, .right = std::min(TERRAIN_EMPTY_VERTICES, runtime.tessellated_expected - first) * 16, .bottom = 1, .back = 1};
        native->CopySubresourceRegion(objects.tessellated.Get(), 0, first * 16, 0, 0, empty, 0, &emptied);
      }
      native->SOSetTargets(clip_uv ? 2 : 1, targets.data(), stream_offsets.data());
      const auto free_count = std::ranges::find(objects.terrain_counts, 0u, &DeviceObjects::TerrainCount::draws);
      objects.terrain_count = (free_count != objects.terrain_counts.end()) ? &*free_count : nullptr;
      if (objects.terrain_count != nullptr) {
        objects.terrain_count->frame = runtime.frame;
      }
    }
    // Null: counted later, and the GPU still owes every set's answers (this frame's count is then never known; the next known one serves).
    const auto count_query = [&]() -> ID3D11Query* {
      if (!shader.tessellated) return nullptr;
      if (!runtime.terrain_later) return objects.tessellated_queries[runtime.tessellated_draws].Get();
      if (objects.terrain_count == nullptr) return nullptr;
      objects.terrain_count->draws = runtime.tessellated_draws + 1;
      return objects.terrain_count->queries[runtime.tessellated_draws].Get();
    };
    // TerrainCrumbsOn: an event query with this draw's crumb (`after` 1: past the draw), the GPU's progress read first.
    const auto put_crumb = [&](uint64_t after) {
      if (!shader.tessellated || !TerrainCrumbsOn()) return;
      PollTerrainCrumbs(native);
      const size_t slot = objects.terrain_crumb_next % TERRAIN_CRUMBS;
      if (!objects.terrain_crumbs[slot]) {
        const D3D11_QUERY_DESC event_desc = {.Query = D3D11_QUERY_EVENT};
        if (const HRESULT created = device->CreateQuery(&event_desc, objects.terrain_crumbs[slot].GetAddressOf()); FAILED(created)) {
          static std::atomic_bool create_failure_logged = false;
          if (!create_failure_logged.exchange(true, std::memory_order_relaxed)) {
            renodx::utils::log::w(std::format("[Total War] Ray tracing: a terrain crumb's event query failed (0x{:08X}): the crumbs stop at {}.",
                                              static_cast<uint32_t>(created), device_end::TerrainCrumbs()));
          }
          return;
        }
      }
      const uint64_t crumb = (runtime.frame << 8) | (uint64_t{runtime.tessellated_draws} << 1) | after;
      objects.terrain_crumb_ids[slot] = crumb;
      native->End(objects.terrain_crumbs[slot].Get());
      ++objects.terrain_crumb_next;
      // A slot put again before it was seen passed: the oldest still in the ring is the next one.
      if (objects.terrain_crumb_next - objects.terrain_crumb_oldest > TERRAIN_CRUMBS) {
        objects.terrain_crumb_oldest = objects.terrain_crumb_next - TERRAIN_CRUMBS;
      }
      device_end::terrain_crumb_put.store(crumb, std::memory_order_relaxed);
    };
    // The GPU hung here now and then with the terrain's stream output in one batch with the compute before it (tree simulation, WH3's siege:
    // the game's device removed, nvlddmkm 153; the helper idle; none with this Flush, none without the capture). RENODX_TW_SO_FLUSH=0 (a
    // test switch, R-954): left out, to bring the hang back under RENODX_TW_SO_CRUMBS.
    if (shader.tessellated) {
      static const bool terrain_flush = [] {
        std::array<char, 2> value = {};
        const bool off = GetEnvironmentVariableA("RENODX_TW_SO_FLUSH", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == '0';
        if (off) {
          renodx::utils::log::w("[Total War] Ray tracing: the Flush before the terrain's stream output off (RENODX_TW_SO_FLUSH=0, a hang test).");
        }
        return !off;
      }();
      if (terrain_flush) {
        native->Flush();
      }
    }
    put_crumb(0);
    ID3D11Query* draw_query = count_query();
    if (draw_query != nullptr) {
      native->Begin(draw_query);
    }
    if constexpr (INDEXED) {
      if (compact || sway) {
        // Each block's vertices once: points through the mesh's remap indices (the game's index buffer and topology put
        // back).
        native->IASetIndexBuffer(runtime.cluster_meshes.at(set_key).remap.Get(), DXGI_FORMAT_R32_UINT, 0);
        native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
        if (batched) {
          // Batched: the first instance's block vertices, then a point an instance (its first block vertex) for its rows.
          const auto& batch = objects.batch_shaders[listed_index];
          const UINT mesh_offset = runtime.batch_mesh_texels * 16;
          const UINT rows_offset = runtime.batch_instances * ROWS_STRIDE;
          native->VSSetShader(batch.mesh_shader.Get(), nullptr, 0);
          native->GSSetShader(batch.mesh_output.Get(), nullptr, 0);
          native->SOSetTargets(1, objects.batch_meshes.GetAddressOf(), &mesh_offset);
          native->DrawIndexedInstanced(block_vertices, 1, 0, arguments.vertex_offset, arguments.first_instance);
          native->VSSetShader(batch.rows_shader.Get(), nullptr, 0);
          native->GSSetShader(batch.rows_output.Get(), nullptr, 0);
          native->SOSetTargets(1, objects.batch_rows.GetAddressOf(), &rows_offset);
          native->DrawIndexedInstanced(1, draw_instances, 0, arguments.vertex_offset, arguments.first_instance);
        } else {
          native->DrawIndexedInstanced(block_vertices, draw_instances, 0, arguments.vertex_offset, arguments.first_instance);
        }
        native->IASetIndexBuffer(compact_indices.Get(), index_format, index_offset);
        native->IASetPrimitiveTopology(topology);
      } else if (kept_indices) {
        native->IASetIndexBuffer(kept_indices.Get(), DXGI_FORMAT_R32_UINT, 0);
        native->DrawIndexedInstanced(vertex_count, 1, 0, arguments.vertex_offset, arguments.first_instance);
        native->IASetIndexBuffer(compact_indices.Get(), index_format, index_offset);
      } else {
        native->DrawIndexedInstanced(arguments.index_count, placed ? 1u : std::max(arguments.instance_count, 1u), arguments.first_index,
                                     arguments.vertex_offset, arguments.first_instance);
      }
    } else {
      native->DrawInstanced(arguments.vertex_count, placed ? 1u : std::max(arguments.instance_count, 1u), arguments.first_vertex,
                            arguments.first_instance);
    }
    if (draw_query != nullptr) {
      native->End(draw_query);
    }
    put_crumb(1);
    if constexpr (INDEXED) {
      if (shader.tessellated && runtime.settings.terrain_outside_view && objects.tessellated_outside && runtime.tessellated_draws + 1 < objects.tessellated_queries.size()) {
        ComPtr<ID3D11HullShader> game_hull_shader;
        native->HSGetShader(game_hull_shader.GetAddressOf(), nullptr, nullptr);
        native->HSSetShader(objects.tessellated_outside.Get(), nullptr, 0);
        ++runtime.tessellated_draws;
        ID3D11Query* outside_query = count_query();
        put_crumb(0);
        if (outside_query != nullptr) {
          native->Begin(outside_query);
        }
        native->DrawIndexedInstanced(arguments.index_count, std::max(arguments.instance_count, 1u), arguments.first_index, arguments.vertex_offset, arguments.first_instance);
        if (outside_query != nullptr) {
          native->End(outside_query);
        }
        put_crumb(1);
        native->HSSetShader(game_hull_shader.Get(), nullptr, 0);
      }
    }
    if (!shader.tessellated_keep.empty()) {
      native->GSSetShaderResources(0, 1, game_keep_view.GetAddressOf());
      native->GSSetConstantBuffers(1, 1, game_keep_constants.GetAddressOf());
    }
    if (shader.sun_facing && !cascade_draw) {
      if (geometry_capture) {
        native->GSSetShaderResources(shader.sun_slot, 1, game_sun_slot_view.GetAddressOf());
      } else {
        native->VSSetShaderResources(shader.sun_slot, 1, game_sun_slot_view.GetAddressOf());
      }
    }
  }
  if (build_texels != 0) {
    if (world_uv) {
      ID3D11Buffer* uv_target = objects.captured_uv.Get();
      const UINT uv_offset = next_vertex * 8;
      native->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
      native->GSSetShader(objects.unreal.uv_outputs.at(shader.hash ^ uv_output).Get(), nullptr, 0);
      native->SOSetTargets(1, &uv_target, &uv_offset);
      if constexpr (INDEXED) {
        native->DrawIndexedInstanced(arguments.index_count, 1, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
      } else {
        native->DrawInstanced(arguments.vertex_count, 1, arguments.first_vertex, arguments.first_instance);
      }
    }
    native->SOSetTargets(0, nullptr, nullptr);
    native->CopySubresourceRegion(objects.captured.Get(), 0, (next_vertex + vertex_count) * 16, 0, 0, objects.unreal.identity.Get(), 0, nullptr);
  }
  // A placement of a draw whose pixel shader fades its instances out: those rows left out. Not a new mesh's (its build rows), not a cascade's
  // draw (the shadow pass has no such pixel shader: what it draws casts in the game too).
  const uint32_t faded_pixel_shader =
      (place && !cascade_draw && !shader.faded_rows_shader.empty() && host.faded_row != nullptr && *host.faded_row != 0.f)
          ? renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache)
          : 0u;
  const bool faded = faded_pixel_shader != 0u && std::ranges::binary_search(host.faded_pixel_shaders, faded_pixel_shader);
  ID3D11Buffer* const rows_target = (in_pieces ? pieces.Rows().buffer.Get() : objects.captured.Get());
  if (placed) {
    // As points (under the game's triangle list one vertex an instance made no primitive: nothing was streamed, the
    // helper placed every placed mesh by stale texels: giant shapes, long lines, no shadows, ATN 2026-10-28).
    const UINT rows_offset = rows_vertex * 16;
    // A new mesh's first rows go whole: its BLAS's build rows are its first instance's, in the view or not.
    if (cascade_draw && !place) native->VSSetConstantBuffers(host.cascade_view_slot, 1, objects.cascade_no_view.GetAddressOf());
    // An Unreal draw's rows shader reads the game's views and its object's constants at fixed places, put back after it.
    constexpr UINT UNREAL_VIEWS_SLOT = 10;
    constexpr UINT UNREAL_CONSTANTS_SLOT = 12;
    BoundSlots<ID3D11ShaderResourceView, 2> game_row_views;
    BoundSlots<ID3D11Buffer, 2> game_row_constants;
    std::array<UINT, 2> game_row_firsts = {};
    std::array<UINT, 2> game_row_counts = {};
    if (shader.layout != nullptr) {
      auto* context1 = Context1(native, shader.hash);
      native->VSGetShaderResources(UNREAL_VIEWS_SLOT, 2, game_row_views.data());
      context1->VSGetConstantBuffers1(UNREAL_CONSTANTS_SLOT, 2, game_row_constants.data(), game_row_firsts.data(), game_row_counts.data());
      BoundSlots<ID3D11ShaderResourceView, 2> instance_views;
      native->VSGetShaderResources(shader.layout->origin_slot, 2, instance_views.data());  // the transform's is the next one
      ComPtr<ID3D11Buffer> object;
      UINT object_first = 0;
      UINT object_count = 0;
      context1->VSGetConstantBuffers1(shader.layout->object_slot, 1, object.GetAddressOf(), &object_first, &object_count);
      const std::array<uint32_t, 4> rows_constants = {shader.layout->offset_row, (shader.layout->fades ? 1u : 0u)};
      if (rows_constants != objects.unreal.rows_written) {
        native->UpdateSubresource(objects.unreal.rows_constants.Get(), 0, nullptr, rows_constants.data(), 0, 0);
        objects.unreal.rows_written = rows_constants;
      }
      native->VSSetShaderResources(UNREAL_VIEWS_SLOT, 2, instance_views.data());
      context1->VSSetConstantBuffers1(UNREAL_CONSTANTS_SLOT, 1, object.GetAddressOf(), &object_first, &object_count);
      native->VSSetConstantBuffers(UNREAL_CONSTANTS_SLOT + 1, 1, objects.unreal.rows_constants.GetAddressOf());
      native->VSSetShader(objects.unreal.rows.Get(), nullptr, 0);
      native->GSSetShader(objects.unreal.rows_output.Get(), nullptr, 0);
    } else if (card_species != 0) {
      native->VSSetShader(objects.card_rows[index].shader.Get(), nullptr, 0);
      native->GSSetShader(objects.card_rows[index].output.Get(), nullptr, 0);
    } else if (plant != nullptr && plant->upright) {
      native->VSSetShader(objects.plant_shaders[index].upright_rows.shader.Get(), nullptr, 0);
      native->GSSetShader(objects.plant_shaders[index].upright_rows.output.Get(), nullptr, 0);
    } else {
      native->VSSetShader((faded ? objects.faded_rows_shaders : objects.rows_shaders)[index].Get(), nullptr, 0);
      native->GSSetShader((faded ? objects.faded_rows_outputs : objects.rows_outputs)[index].Get(), nullptr, 0);
    }
    native->SOSetTargets(1, &rows_target, &rows_offset);
#ifdef TWATTILA_HIT_MATERIALS
    if (instance_values != nullptr) {
      const std::array<ID3D11Buffer*, 2> value_targets = {rows_target, rt_material::surfaces.InstanceValues()};
      const std::array<UINT, 2> value_offsets = {rows_offset, surface.first_instance * dlaa_bridge::RT_INSTANCE_VALUE_BYTES};
      native->VSSetShader(instance_values->shader.Get(), nullptr, 0);
      native->GSSetShader(instance_values->output.Get(), nullptr, 0);
      native->SOSetTargets(static_cast<UINT>(value_targets.size()), value_targets.data(), value_offsets.data());
    }
    // The Dawnless Days' far trees are cut by their pixel shader where the camera is near: the rows version leaves them out by the same
    // constants, and by none where another pixel shader draws them.
    constexpr UINT CARD_CONSTANTS_SLOT = 13;  // rt_rows_far_tree.vs_4_0.hlsl
    auto* const card_context = (card_species != 0 ? Context1(native, shader.hash) : nullptr);
    ComPtr<ID3D11Buffer> game_card_constants;
    UINT game_card_first = 0;
    UINT game_card_count = 0;
    if (card_context != nullptr) {
      const auto map = rt_material::FindMap(
          renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache));
      ComPtr<ID3D11Buffer> card_constants;
      UINT card_first = 0;
      UINT card_count = 0;
      if (map && (map->form & MATERIAL_CAMERA_CUT) != 0u) {
        card_context->PSGetConstantBuffers1(map->constants[static_cast<size_t>(rt_material::Constant::TREE_TINTS)].slot, 1, card_constants.GetAddressOf(), &card_first,
                                            &card_count);
      }
      card_context->VSGetConstantBuffers1(CARD_CONSTANTS_SLOT, 1, game_card_constants.GetAddressOf(), &game_card_first, &game_card_count);
      card_context->VSSetConstantBuffers1(CARD_CONSTANTS_SLOT, 1, card_constants.GetAddressOf(), &card_first, &card_count);
    }
#endif
    native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    if constexpr (INDEXED) {
      native->DrawIndexedInstanced(1, instances, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
    } else {
      native->DrawInstanced(1, instances, arguments.first_vertex, arguments.first_instance);
    }
    if (shader.layout != nullptr) {
      native->VSSetShaderResources(UNREAL_VIEWS_SLOT, 2, game_row_views.data());
      Context1(native, shader.hash)->VSSetConstantBuffers1(UNREAL_CONSTANTS_SLOT, 2, game_row_constants.data(), game_row_firsts.data(), game_row_counts.data());
    }
#ifdef TWATTILA_HIT_MATERIALS
    if (card_context != nullptr) {
      card_context->VSSetConstantBuffers1(CARD_CONSTANTS_SLOT, 1, game_card_constants.GetAddressOf(), &game_card_first, &game_card_count);
    }
    rt_material::surfaces.WriteConstants(native, surface);
#endif
    // A plant's facts, once a mesh: streamed out past this draw's own texels (the next draw writes over them) and copied for the CPU.
    if (const UINT facts_vertex = rows_vertex + row_texels;
        plant != nullptr && !shader.plant_facts_shader.empty() && !plant->read && !plant->staging
        && (in_pieces ? pieces.RowsFit(vertex_count) : facts_vertex + vertex_count <= end_vertex)) {
      const D3D11_BUFFER_DESC facts_desc = {.ByteWidth = vertex_count * 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      if (const HRESULT result = device->CreateBuffer(&facts_desc, nullptr, plant->staging.GetAddressOf()); SUCCEEDED(result)) {
        const UINT facts_offset = facts_vertex * 16;
        native->VSSetShader(objects.plant_shaders[index].facts.shader.Get(), nullptr, 0);
        native->GSSetShader(objects.plant_shaders[index].facts.output.Get(), nullptr, 0);
        native->SOSetTargets(1, &rows_target, &facts_offset);
        if constexpr (INDEXED) {
          native->DrawIndexedInstanced(vertex_count, 1, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
        } else {
          native->DrawInstanced(vertex_count, 1, arguments.first_vertex, arguments.first_instance);
        }
        native->SOSetTargets(0, nullptr, nullptr);
        const D3D11_BOX range = {.left = facts_offset, .top = 0, .front = 0, .right = facts_offset + facts_desc.ByteWidth, .bottom = 1, .back = 1};
        native->CopySubresourceRegion(plant->staging.Get(), 0, 0, 0, 0, rows_target, 0, &range);
        plant->copied_frame = runtime.frame;
      } else {
        log_facts_lost("the buffer for", result);
        plant->read = true;
      }
    }
#ifdef TWATTILA_HIT_MATERIALS
    // The corners' values of a mesh that stands already, into their own place and without a build [NV: vk_gltf_renderer gltf_scene_vk.cpp:1323-1353,
    // RTX Remix rtx_scene_manager.cpp:737-748], streamed by its capture version once more [OURS OP-567: RTX Remix copies every attribute with the
    // mesh's first build; here that room is what the materials wait for, and the game's packed vertices are read by its vertex shader alone]. The
    // positions land past this draw's own texels, or at the next place of the pieces, not taken: the next draw writes over them. Without a buffer
    // for them Direct3D writes the values neither [REF: D3D11.3 functional spec 14.5, 14.6: an unbound target counts as full, a full one stops all].
    if (added_values != nullptr) {
      const uint32_t positions_place = (in_pieces ? pieces.Next(vertex_count) : (rows_vertex + row_texels));
      const std::array<ID3D11Buffer*, 2> value_targets = {CornersBuffer(positions_place), rt_material::surfaces.VertexValues()};
      const std::array<UINT, 2> value_offsets = {(positions_place & dlaa_bridge::RT_PIECE_CORNER) * 16, corners_first * dlaa_bridge::RT_VERTEX_VALUE_BYTES};
      native->IASetPrimitiveTopology(shader.patch_triangles ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST : topology);
      native->VSSetShader(added_values->shader.Get(), nullptr, 0);
      native->GSSetShader(added_values->output.Get(), nullptr, 0);
      native->SOSetTargets(static_cast<UINT>(value_targets.size()), value_targets.data(), value_offsets.data());
      if constexpr (INDEXED) {
        native->DrawIndexedInstanced(arguments.index_count, 1, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
      } else {
        native->DrawInstanced(arguments.vertex_count, 1, arguments.first_vertex, arguments.first_instance);
      }
      rt_material::surfaces.added_corners.push_back({.key = key, .first_corner = corners_first, .triangles = vertex_count / 3});
      runtime.values_budget.taken += vertex_count / 3;
      runtime.known.at(key).values_frame = trace_frame;
    }
#endif
    native->IASetPrimitiveTopology(topology);
  }
#ifdef TWATTILA_HIT_MATERIALS
  if (moving_values != nullptr) {
    native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    if (instance_values != nullptr) {
      const std::array<ID3D11Buffer*, 2> value_targets = {rows_target, rt_material::surfaces.InstanceValues()};
      const std::array<UINT, 2> value_offsets = {rows_vertex * 16, surface.first_instance * dlaa_bridge::RT_INSTANCE_VALUE_BYTES};
      const size_t without_rows = (row_texels != 0 ? 0 : 1);
      native->VSSetShader(instance_values->shader.Get(), nullptr, 0);
      native->GSSetShader(instance_values->output.Get(), nullptr, 0);
      native->SOSetTargets(static_cast<UINT>(value_targets.size() - without_rows), value_targets.data() + without_rows, value_offsets.data() + without_rows);
      if constexpr (INDEXED) {
        native->DrawIndexedInstanced(1, draw_instances, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
      } else {
        native->DrawInstanced(1, draw_instances, arguments.first_vertex, arguments.first_instance);
      }
    }
    rt_material::surfaces.WriteConstants(native, surface);
    native->IASetPrimitiveTopology(topology);
  }
#endif
  // Log Details: what the rows' records say, read back (a wait each; ROWS_READS draws of a kind a session, ROWS_LINES lines). A faded
  // draw's (w: the fade of 1000): those with an instance left out. A second-rows draw's (SceneShader::second_rows): those whose instances'
  // second rows lie apart from their first, and how far from one instance to the next (alike: one shape fits all its places).
  constexpr uint32_t ROWS_READS = 512;
  constexpr uint32_t ROWS_LINES = 24;
  if (auto& reads = runtime.rows_reads[faded ? 0 : 1];
      (faded || (shader.second_rows && !cascade_draw)) && placed && runtime.settings.debug_log && reads[0] < ROWS_READS) {
    ++reads[0];
    const D3D11_BUFFER_DESC read_desc = {.ByteWidth = instances * 64, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    const D3D11_BOX range = {.left = rows_vertex * 16, .top = 0, .front = 0, .right = (rows_vertex * 16) + (instances * 64), .bottom = 1, .back = 1};
    ComPtr<ID3D11Buffer> read;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    native->SOSetTargets(0, nullptr, nullptr);
    if (SUCCEEDED(device->CreateBuffer(&read_desc, nullptr, read.GetAddressOf()))) {
      native->CopySubresourceRegion(read.Get(), 0, 0, 0, 0, rows_target, 0, &range);
      if (SUCCEEDED(native->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        const std::span<const std::array<float, 16>> rows(static_cast<const std::array<float, 16>*>(mapped.pData), instances);
        const auto left_out = std::ranges::count_if(rows, [](const std::array<float, 16>& row) { return row[3] > 1e29f; });
        const auto range_of = [&rows](size_t component) {
          const auto [least, most] = std::ranges::minmax(rows, {}, [component](const std::array<float, 16>& row) { return row[component]; });
          return std::pair{least[component], most[component]};
        };
        if (faded) {
          if (const auto [least, most] = range_of(15); left_out != 0 && reads[1]++ < ROWS_LINES) {
            renodx::utils::log::i(std::format("[Total War] Ray tracing: faded rows: vs {:08X} with ps {:08X}, {} indices: {} of {} instances left out (fade {:.0f} to {:.0f} of 1000).",
                                              shader.hash, faded_pixel_shader, vertex_count, left_out, instances, least, most));
          }
        } else if (const auto [turn_least, turn_most] = range_of(12); turn_most > 1e-4f || range_of(13).second > 1e-4f) {
          if (reads[1]++ < ROWS_LINES) {
            renodx::utils::log::i(std::format("[Total War] Ray tracing: second rows: vs {:08X}, {} indices, {} instances: turned and scaled apart {:.4f} to {:.4f}, moved apart {:.4f} to {:.4f} m.",
                                              shader.hash, vertex_count, instances, turn_least, turn_most, range_of(13).first, range_of(13).second));
          }
        }
        native->Unmap(read.Get(), 0);
      }
    }
    if (reads[0] == ROWS_READS) {
      renodx::utils::log::i(std::format("[Total War] Ray tracing: {} rows: {} draws read, {} {}.", (faded ? "faded" : "second"), ROWS_READS, reads[1],
                                        (faded ? "with an instance left out" : "with second rows apart from the first")));
    }
  }
  if (cascade_world) {
    if (game_camera_first == 0) {
      native->GSSetConstantBuffers(0, 1, game_camera.GetAddressOf());
    } else {
      native1->GSSetConstantBuffers1(0, 1, game_camera.GetAddressOf(), &game_camera_first, &game_camera_count);
    }
  } else if (cascade_draw) {
    if (game_camera_first == 0) {
      native->VSSetConstantBuffers(host.cascade_view_slot, 1, game_camera.GetAddressOf());
    } else {
      native1->VSSetConstantBuffers1(host.cascade_view_slot, 1, game_camera.GetAddressOf(), &game_camera_first, &game_camera_count);
    }
  }
  ID3D11Buffer* output = game_output.Get();
  constexpr UINT APPEND = UINT_MAX;
  native->SOSetTargets(1, &output, &APPEND);
  native->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
  native->GSSetShader(game_geometry_shader.Get(), nullptr, 0);
  native->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
  if (shader.patch_triangles) {
    native->HSSetShader(patch_hull_shader.Get(), nullptr, 0);
    native->DSSetShader(patch_domain_shader.Get(), nullptr, 0);
    native->IASetPrimitiveTopology(topology);
  }
  if (shader.tessellated) {
    ++runtime.tessellated_draws;
    count_scene(SCENE_IN);
    return;
  }
  // A mesh whose cluster set is on its way (its indices copied): its first instance's corners just captured copied too, at the
  // first full capture since.
  if (const auto mesh = (compactable && !blocks && !place) ? runtime.cluster_meshes.find(set_key) : runtime.cluster_meshes.end();
      mesh != runtime.cluster_meshes.end() && mesh->second.staging && !mesh->second.corners) {
    copy_corners(&mesh->second, corners_vertex);
  }
  // The draw's first record beside the list entry just made for it; another frame's numbers say nothing beside this one's.
  const auto keep_body = [&body](std::vector<uint32_t>* bodies, size_t entries) {
    if (body.first == dlaa_bridge::RT_NO_BODY) return;
    if (std::exchange(runtime.bodies_frame, body.frame) != body.frame) {
      runtime.placement_bodies.clear();
      runtime.capture_bodies.clear();
      runtime.compact_bodies.clear();
    }
    bodies->resize(entries, dlaa_bridge::RT_NO_BODY);
    bodies->back() = body.first;
  };
  // A compact draw's blocks (from `corners_vertex` on): after the last compact draw of its mesh (its blocks right
  // after), more of its instances; its set sent with this frame's trace when the helper lacks it.
  const auto add_blocks = [&] {
    // A placed draw's swaying copy marked, and never joined to another draw's: its own rows alone are hidden for it.
    const uint32_t compact_flags = (flags & (dlaa_bridge::RT_TERRAIN | dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_THIN | dlaa_bridge::RT_THIN_TWICE | dlaa_bridge::RT_GRASS | dlaa_bridge::RT_SOLID_CUT_OUT
                                             | dlaa_bridge::RT_SEVERED | dlaa_bridge::RT_SEA_FLOOR))
                                   | (place ? dlaa_bridge::RT_INSTANCED : 0u) | (unit ? dlaa_bridge::RT_UNIT : 0u);
    // The swaying copy finds itself by its rows (its placement has the records). Two draws are one list entry only if their records
    // follow each other: the helper counts from the first.
    const uint32_t first_body = (place ? dlaa_bridge::RT_NO_BODY : body.first);
    const uint32_t last_body = (runtime.compact_bodies.empty() || runtime.compact_bodies.size() != runtime.compact.size()) ? dlaa_bridge::RT_NO_BODY : runtime.compact_bodies.back();
    if (auto* last = (runtime.compact.empty() ? nullptr : &runtime.compact.back());
        last != nullptr && !place && last->set == set_key && last->flags == compact_flags && last->slice == opacity.word
        && std::bit_cast<uint32_t>(runtime.compact_cutoffs.back()) == std::bit_cast<uint32_t>(opacity.cutoff)
        && last->first_vertex + (last->instances * (block_texels / draw_instances)) == corners_vertex
        && first_body == (last_body == dlaa_bridge::RT_NO_BODY ? last_body : last_body + last->instances)) {
      last->instances += draw_instances;
    } else {
      runtime.compact.push_back({.set = set_key, .first_vertex = corners_vertex, .instances = draw_instances, .flags = compact_flags,
                                 .slice = opacity.word});
      runtime.compact_cutoffs.push_back(opacity.cutoff);
      runtime.compact_rows.push_back((in_pieces && place) ? rows_vertex : dlaa_bridge::RT_NO_ROWS);
      if (!place) {
        keep_body(&runtime.compact_bodies, runtime.compact.size());
      }
    }
    auto& mesh = runtime.cluster_meshes.at(set_key);
    mesh.mask = opacity.word & dlaa_bridge::RT_MASK_ID;
    if (!mesh.sent && std::ranges::find(runtime.new_sets, set_key) == runtime.new_sets.end()) {
      runtime.new_sets.push_back(set_key);
      runtime.new_set_bytes += static_cast<uint32_t>((mesh.data.size() + 15) / 16 * 16);
    }
    if (!mesh.small_after) {
      mesh.small_after = runtime.frame - mesh.first_frame;
    }
    if (runtime.settings.debug_log) {
      runtime.key_shaders[set_key] = shader.hash;
    }
  };
  late_draw_in_rays.store(late, std::memory_order_relaxed);
  if (place) {
    count_scene(sway_answer);
    if (sway) {
      add_blocks();
      next_vertex += block_texels;
      if (shader.grass) {
        runtime.grass_vertices += block_triangles * 3;
      } else if (shader.sways) {
        runtime.trunk_vertices += block_texels;
      } else {
        runtime.tree_vertices += block_texels;
        runtime.tree_corners += block_triangles * 3;
      }
      runtime.dynamic_vertices += block_texels;
      runtime.dynamic_triangles += block_triangles;
      runtime.dynamic_clusters += block_clusters;
    }
    runtime.placements.push_back({.key = key, .first_vertex = rows_vertex, .instances = instances,
                                  .flags = (moving ? dlaa_bridge::RT_PLACE_MOVING : 0u) | (sway ? dlaa_bridge::RT_PLACE_HIDDEN : 0u)
                                           | (cascade_draw ? dlaa_bridge::RT_PLACE_CASCADE : 0u) | (card_species != 0 ? dlaa_bridge::RT_PLACE_CARD : 0u)});
    keep_body(&runtime.placement_bodies, runtime.placements.size());
#ifdef TWATTILA_HIT_MATERIALS
    runtime.placements.back().surface = surface.Word();
#endif
    if (traced && cascade_draw) {
      Count(CENSUS_SUN_KEPT);
    }
    next_vertex += row_texels;
    if (const auto known = runtime.known.find(key); known != runtime.known.end()) {
      known->second.Drawn(trace_frame);
      known->second.placed += instances;
#ifdef TWATTILA_HIT_MATERIALS
      // One captured this frame: Trace holds the material in its new record. A gone one that waits for room is drawn with this draw's.
      if (surface.number != 0 && !runtime.captured_keys.contains(key) && !rt_material::surfaces.Hold(&known->second.held, surface.material)) {
        known->second.reshaped = !known->second.gone || known->second.reshaped;
        known->second.gone = true;
        known->second.captured_again = false;
      }
#endif
    }
    return;
  }
  if (compact) {
    add_blocks();
    if (batched) {
      runtime.batch_draws.push_back({.mesh_first = runtime.batch_mesh_texels, .vertices = block_vertices, .rows_first = runtime.batch_instances,
                                     .instances = draw_instances, .captured_first = corners_vertex, .shader = listed_index, .animation_map = animation_map,
                                     .animation_texture = animation_resource.Get(), .animation_width = animation_width});
      runtime.batch_mesh_texels += block_vertices * shader.batch_mesh_texels;
      runtime.batch_instances += draw_instances;
      runtime.batch_thread = std::this_thread::get_id();
      batch_pending.store(true, std::memory_order_relaxed);
    }
  } else if (joined != nullptr) {
    joined->vertex_count += vertex_count;
  } else {
    runtime.captures.push_back({.key = key, .first_vertex = corners_vertex, .vertex_count = vertex_count, .flags = flags,
                                .instances = ((placed && build_texels == 0) ? instances : captured_things)});
    if (placed) {
      keep_body(&runtime.capture_bodies, runtime.captures.size());
    }
    if (opened_by_size) {
      ++runtime.size_captures;
    }
    runtime.masks.push_back(opacity);
    runtime.capture_rows.push_back(in_pieces ? rows_vertex : dlaa_bridge::RT_NO_ROWS);
#ifdef TWATTILA_HIT_MATERIALS
    if (corners_first != dlaa_bridge::RT_NO_CORNERS || moving_values != nullptr) {
      rt_material::surfaces.capture_surfaces.resize(runtime.captures.size(), 0u);
      rt_material::surfaces.capture_values.resize(runtime.captures.size(), dlaa_bridge::RT_NO_CORNERS);
      rt_material::surfaces.capture_surfaces.back() = moving_values != nullptr ? surface.number : surface.Word();
      rt_material::surfaces.capture_values.back() = moving_values == nullptr ? corners_first : (instance_values != nullptr ? surface.first_instance : dlaa_bridge::RT_NO_CORNERS);
    }
#endif
    if (build_texels != 0) {
      runtime.placements.push_back({.key = key, .first_vertex = rows_vertex, .instances = instances});
      keep_body(&runtime.placement_bodies, runtime.placements.size());
    }
    if (runtime.settings.debug_log) {
      runtime.key_shaders[key] = shader.hash;
    }
  }
  runtime.captured_keys.insert(key);
  if (pass_mesh != 0) {
    ++runtime.pass_mesh_captures[pass_mesh];
  }
  bool over_gone = false;
  if (!dynamic) {
    note_buffers(key);
    const auto known = runtime.known.find(key);
    // Asked now, not after the trace: the buffers may go between the two.
    if (known == runtime.known.end() || known->second.triangles == 0 || (known->second.gone && !known->second.reshaped)) {
      runtime.captures.back().flags |= dlaa_bridge::RT_NEW_MESH;
    }
    if (known != runtime.known.end()) {
      over_gone = known->second.gone && !known->second.reshaped;
      known->second.captured_again = known->second.gone;
    }
    if (const auto waiting = runtime.waiting.find(key); waiting != runtime.waiting.end()) {
      waiting->second.asked_frame = trace_frame;
    }
  }
  if (world_object.read) {
    runtime.build_rows.push_back({.texel = next_vertex + texels, .rows = object_places::PlaceRows(world_object.place), .geometry = geometry, .mesh = key,
                                  .capture = runtime.things.Captured(geometry, key, over_gone, runtime.frame), .first_vertex = next_vertex,
                                  .vertices = vertex_count});
    runtime.mesh_budget.taken += triangles;
    auto& ranges = runtime.mesh_ranges[key];
    ranges.clear();
    for (size_t slot = 0; slot < input.vertex_buffers.size(); ++slot) {
      if (input.vertex_buffers[slot] == nullptr || ((world_object.vertex_slots >> slot) & 1) == 0 || slot == world_object.number_slot) continue;
      const uint64_t stride = input.strides[slot];
      uint64_t first = input.offsets[slot];
      uint64_t vertices = 0;  // 0: to the buffer's end
      if constexpr (INDEXED) {
        first += static_cast<uint64_t>(std::max<int64_t>(arguments.vertex_offset, 0)) * stride;
        vertices = (index_format == DXGI_FORMAT_R16_UINT ? 65536u : 0u);
      } else {
        first += arguments.first_vertex * stride;
        vertices = arguments.vertex_count;
      }
      ranges.push_back({.buffer = reinterpret_cast<uintptr_t>(input.vertex_buffers[slot]), .first_byte = first,
                        .end_byte = (vertices * stride != 0 ? first + (vertices * stride) : UINT64_MAX)});
    }
    if constexpr (INDEXED) {
      const uint64_t index_bytes = (index_format == DXGI_FORMAT_R16_UINT ? 2 : 4);
      const uint64_t first = index_offset + (arguments.first_index * index_bytes);
      ranges.push_back({.buffer = reinterpret_cast<uintptr_t>(index_buffer), .first_byte = first, .end_byte = first + (arguments.index_count * index_bytes), .indices = true});
    }
  }
  if (traced && cascade_draw) {
    Count(CENSUS_SUN_KEPT);
  }
  if (uv_scaled) {
    const size_t block = (world_uv ? (MAX_UV_SCALES - 1 - runtime.world_uvs.size()) : runtime.uv_scales.size());
    for (size_t index = 0; index < shader.mask_transform->registers.size(); ++index) {
      const auto& [buffer, bytes] = material_registers[index];
      const auto to = static_cast<UINT>(((block * MaskTransform::MAX_REGISTERS) + index) * 16);
      native->CopySubresourceRegion(objects.uv_scales.Get(), 0, to, 0, 0, buffer.Get(), 0, &bytes);
    }
  }
  if (world_uv) {
    runtime.world_uvs.emplace_back((uv_scaled ? *shader.mask_transform : MaskTransform{}), next_vertex, vertex_count);
  } else if (uv_scaled) {
    runtime.uv_scales.emplace_back(*shader.mask_transform, next_vertex, texels);
  }
  next_vertex += texels + build_texels + row_texels;
  if (in_pieces && !compact) {
    pieces.TakeOwn(texels);
  }
  if (dynamic) {
    count_scene(SCENE_IN);
    if (mixed && !compact) {
      ++runtime.costs.mixed_draws;
    }
    runtime.dynamic_vertices += texels;
    if (unit) {
      runtime.unit_vertices += texels;
      runtime.unit_triangles += triangles;
      runtime.unit_clusters += clusters;
      if (cut_out) {
        runtime.tree_corners += triangles * 3;
        runtime.unit_corners += triangles * 3;
      }
    }
    if (shader.grass) {
      runtime.grass_vertices += triangles * 3;
    } else if (foliage && !(unit && cut_out)) {
      runtime.capture_corners += triangles * 3;
    }
    runtime.dynamic_triangles += triangles;
    runtime.dynamic_clusters += clusters;
    if (!shader.dynamic && runtime.settings.debug_log) {
      ++runtime.dynamic_buffers[shader.hash];
    }
  } else if (runtime.settings.debug_log) {
    ++runtime.new_static[shader.hash];
    // Its geometry (Update's report: what changed between captures of a mesh that came again).
    uint32_t first = 0;
    int32_t base = 0;
    if constexpr (INDEXED) {
      first = arguments.first_index;
      base = arguments.vertex_offset;
    } else {
      first = arguments.first_vertex;
    }
    auto& examples = runtime.new_static_examples[shader.hash];
    if (examples.size() == 3) examples.erase(examples.begin());
    examples.push_back(std::format("{} vertices at {} / {} x{} from {}, VB0 {:X} +{}, IB {:X} +{}", vertex_count, first, base,
                                   arguments.instance_count, arguments.first_instance, reinterpret_cast<uintptr_t>(input.vertex_buffers[0]),
                                   input.offsets[0], reinterpret_cast<uintptr_t>(index_buffer), index_offset));
  }
}

// A lit particle draw (Smoke Shadows: one of InstallSmokeShadows' vertex shaders with a lit pixel shader, blended over the
// scene, not added to it: smoke and dust, not fire's glow): its particles streamed out for the next trace: centre, colour
// and opacity, size. One a vertex, as the vertex shader writes them; or one an instance of a quad (its quad shader),
// which reads the pixel shader's views and samplers (shifted as its SmokePixelShader says) and the vertex shader's
// constants at their own slots.
template <typename Context>
void CaptureParticles(Context& command) {
  constexpr bool INDIRECT = std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::IndirectArguments>;
  // Through the quad shader (indexed, direct or indirect).
  constexpr bool INDEXED = std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::DrawIndexedArguments> || INDIRECT;
  const auto vertex_shader = std::ranges::find(smoke_vertex_shaders, command.matched_shader_hash, &SmokeVertexShader::hash);
  if (vertex_shader == smoke_vertex_shaders.end()) return;
  UINT particle_count = 0;
  UINT first_vertex = 0;
  if constexpr (std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::DrawArguments>) {
    if (vertex_shader->quad_shader.empty()) {
      particle_count = command.arguments.vertex_count;
      first_vertex = command.arguments.first_vertex;
    }
  } else if constexpr (INDIRECT) {
    if (vertex_shader->indirect && !vertex_shader->quad_shader.empty() && command.arguments.draw_count == 1
        && command.arguments.command == reshade::api::indirect_command::draw_indexed) {
      particle_count = INDIRECT_PARTICLES;
    }
  } else if constexpr (INDEXED) {
    if (!vertex_shader->quad_shader.empty() && command.arguments.index_count == 6) {
      particle_count = command.arguments.instance_count;
    }
  }
  auto* native = NativeContext(command.cmd_list);
  const bool wanted = runtime.settings.stream_particles || (runtime.settings.smoke_shadows && dlaa_bridge::bridge.ray_tracing);
  if (particle_count == 0 || !wanted || native == nullptr) return;
  const uint32_t pixel_shader = renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache);
  const auto lit_shader = std::ranges::find(smoke_pixel_shaders, pixel_shader, &SmokePixelShader::hash);
  if (lit_shader == smoke_pixel_shaders.end()) return;
  ComPtr<ID3D11BlendState> blend;
  std::array<FLOAT, 4> blend_factor = {};
  UINT sample_mask = 0;
  native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &sample_mask);
  D3D11_BLEND_DESC blend_desc = {};
  if (blend) blend->GetDesc(&blend_desc);
  if (blend_desc.RenderTarget[0].BlendEnable == FALSE || blend_desc.RenderTarget[0].DestBlend == D3D11_BLEND_ONE) return;
  const bool first_draw = runtime.particles_frame != runtime.frame;
  if (first_draw) {
    runtime.particles = 0;
    runtime.particles_frame = runtime.frame;
  }
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  auto& stream = runtime.particle_stream;
  const UINT capacity = MAX_PARTICLES << (std::max(runtime.settings.smoke_quality, 3u) - 3u);
  if (stream.device.Get() != device.Get() || stream.capacity != capacity) {
    stream = {.device = device, .capacity = capacity, .outputs = std::vector<ComPtr<ID3D11GeometryShader>>(smoke_vertex_shaders.size())};
    runtime.particles = 0;
    const D3D11_BUFFER_DESC particles_desc = {.ByteWidth = capacity * 48, .Usage = D3D11_USAGE_DEFAULT,
                                              .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE};
    D3D11_SHADER_RESOURCE_VIEW_DESC particles_view = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
    particles_view.Buffer.NumElements = capacity * 3;
    const D3D11_BUFFER_DESC behaviours_desc = {.ByteWidth = 8192, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const std::array<uint32_t, 2048> no_behaviours = {};
    const D3D11_SUBRESOURCE_DATA behaviours_data = {.pSysMem = no_behaviours.data()};
    // TEXCOORD3's w is always 0: the emitter takes its place, the stride and rt_smoke stay. Then the cards' own buffer.
    constexpr UINT PARTICLE_ENTRIES = 4;
    const std::array<D3D11_SO_DECLARATION_ENTRY, 8> entries = {{
        {.SemanticName = "SV_POSITION", .SemanticIndex = 0, .ComponentCount = 4},
        {.SemanticName = "COLOR", .SemanticIndex = 0, .ComponentCount = 4},
        {.SemanticName = "TEXCOORD", .SemanticIndex = 3, .ComponentCount = 3},
        {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 1},
        {.SemanticName = "TEXCOORD", .SemanticIndex = 2, .ComponentCount = 4, .OutputSlot = 1},
        {.SemanticName = "TEXCOORD", .SemanticIndex = 4, .ComponentCount = 2, .OutputSlot = 1},
        {.SemanticName = "TEXCOORD", .SemanticIndex = 6, .ComponentCount = 3, .OutputSlot = 1},
        {.SemanticName = "TEXCOORD", .SemanticIndex = 1, .ComponentCount = 3, .OutputSlot = 1},
    }};
    constexpr UINT STRIDE = 48;
    const bool buffers = SUCCEEDED(device->CreateBuffer(&particles_desc, nullptr, stream.particles.GetAddressOf()))
                         && SUCCEEDED(device->CreateShaderResourceView(stream.particles.Get(), &particles_view, stream.srv.GetAddressOf()))
                         && SUCCEEDED(device->CreateBuffer(&behaviours_desc, &behaviours_data, stream.behaviours.GetAddressOf()));
    if (buffers && std::ranges::any_of(smoke_vertex_shaders, &SmokeVertexShader::indirect)) {
      const std::vector<uint8_t> empty_records(INDIRECT_PARTICLES * STRIDE);
      const D3D11_BUFFER_DESC empty_desc = {.ByteWidth = INDIRECT_PARTICLES * STRIDE, .Usage = D3D11_USAGE_IMMUTABLE,
                                            .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA empty_data = {.pSysMem = empty_records.data()};
      device->CreateBuffer(&empty_desc, &empty_data, stream.empty.GetAddressOf());
    }
    if (buffers && std::ranges::any_of(smoke_vertex_shaders, &SmokeVertexShader::cards)) {
      auto& cards = stream.cards;
      if (FAILED(device->CreateBuffer(&particles_desc, nullptr, cards.particles.GetAddressOf()))
          || FAILED(device->CreateShaderResourceView(cards.particles.Get(), &particles_view, cards.srv.GetAddressOf()))
          || FAILED(device->CreateBuffer(&behaviours_desc, &behaviours_data, cards.translation.GetAddressOf()))
          || FAILED(device->CreateBuffer(&behaviours_desc, &behaviours_data, cards.legacy.GetAddressOf()))
          || FAILED(device->CreateBuffer(&behaviours_desc, &behaviours_data, cards.lighting.GetAddressOf()))) {
        cards = {};
        renodx::utils::log::w("[Total War] Smoke shadows: no memory for the particles' cards: round puffs.");
      }
    }
    // False: a stream into two buffers was refused (a vertex shader the game has not made says nothing about that).
    const auto make_outputs = [&] {
      for (size_t index = 0; index < smoke_vertex_shaders.size(); ++index) {
        const SmokeVertexShader& shader = smoke_vertex_shaders[index];
        std::span<const uint8_t> output_code = shader.quad_shader;
        std::vector<uint8_t> vertex_code;
        if (output_code.empty()) {
          // Its bytes copied under the lock (OnInitPipeline writes game_code on the threads that make shaders); not held over
          // the D3D11 calls (the deferred destroy_pipeline they may fire takes it).
          const std::shared_lock lock(runtime.mutex);
          if (const auto code = game_code.find(shader.hash); code != game_code.end()) {
            vertex_code.assign(code->second.begin(), code->second.end());
            output_code = vertex_code;
          }
        }
        const bool with_cards = shader.cards && stream.cards.srv;
        constexpr std::array<UINT, 2> STRIDES = {STRIDE, STRIDE};
        if (!buffers || output_code.empty()
            || FAILED(device->CreateGeometryShaderWithStreamOutput(output_code.data(), output_code.size(), entries.data(),
                                                                   (with_cards ? static_cast<UINT>(entries.size()) : PARTICLE_ENTRIES), STRIDES.data(),
                                                                   (with_cards ? 2 : 1), D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                                   stream.outputs[index].ReleaseAndGetAddressOf()))) {
          if (with_cards && !output_code.empty()) return false;
          renodx::utils::log::w(std::format("[Total War] Ray tracing: no stream output for the particles' vertex shader {:08X} (Smoke Shadows).",
                                            shader.hash));
        } else if (!shader.quad_shader.empty()) {
          renodx::utils::log::i(std::format("[Total War] Ray tracing: Smoke Shadows: one particle a quad of vertex shader {:08X} (room for {}).",
                                            shader.hash, capacity));
        }
      }
      return true;
    };
    if (!make_outputs()) {
      // All of them again: one made for two buffers writes into neither while the second is not bound [D3D11.3 14.6].
      stream.cards = {};
      renodx::utils::log::w("[Total War] Smoke shadows: the particles' cards could not be streamed: round puffs.");
      make_outputs();
    }
  }
  if (first_draw) {
    stream.cards.ready = false;
    stream.cards.pictures.Reset();
  }
  ID3D11GeometryShader* particle_output = stream.outputs[vertex_shader - smoke_vertex_shaders.begin()].Get();
  const UINT count = std::min(particle_count, capacity - runtime.particles);
  if (particle_output == nullptr || count == 0 || (INDIRECT && !stream.empty)) return;
  // The quad shader reads the vertex shader's constants with their ranges (D3D11.1).
  ID3D11DeviceContext1* const native1 = (INDEXED ? Context1(native, vertex_shader->hash) : nullptr);
  if (INDEXED && native1 == nullptr) return;
  bool behaviours_copied = false;
  if (first_draw && vertex_shader->behaviours_at_cb3) {
    // cb_vfx_emitter_constants_common (the particle vertex shader's cb3): rt_smoke and smoke_map_list tell diffuse slices 1
    // and 7 by it, so it is copied whenever either reads this stream (`wanted`).
    ComPtr<ID3D11Buffer> behaviours;
    native->VSGetConstantBuffers(3, 1, behaviours.GetAddressOf());
    D3D11_BUFFER_DESC behaviours_bound = {};
    if (behaviours) behaviours->GetDesc(&behaviours_bound);
    behaviours_copied = behaviours_bound.ByteWidth >= 8192;
    if (behaviours_copied) {
      const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = 8192, .bottom = 1, .back = 1};
      native->CopySubresourceRegion(stream.behaviours.Get(), 0, 0, 0, 0, behaviours.Get(), 0, &box);
    }
  }
  const bool with_cards = vertex_shader->cards && stream.cards.srv;
  if (with_cards) {
    auto& cards = stream.cards;
    ComPtr<ID3D11ShaderResourceView> pictures;
    native->PSGetShaderResources(lit_shader->diffuse, 1, pictures.GetAddressOf());
    if (first_draw && pictures && behaviours_copied) {  // without its behaviours no card is drawn at all
      // cb_vfx_gs_translation, and of the pixel shader's emitter constants the rows from 1536 and from 2048 on.
      constexpr UINT TABLE = 8192;
      constexpr UINT LEGACY = 1536 * 16;
      constexpr UINT LIGHTING = 2048 * 16;
      ComPtr<ID3D11Buffer> translation;
      ComPtr<ID3D11Buffer> emitters;
      native->GSGetConstantBuffers(2, 1, translation.GetAddressOf());
      native->PSGetConstantBuffers(lit_shader->constants, 1, emitters.GetAddressOf());
      D3D11_BUFFER_DESC translation_bound = {};
      D3D11_BUFFER_DESC emitters_bound = {};
      if (translation) translation->GetDesc(&translation_bound);
      if (emitters) emitters->GetDesc(&emitters_bound);
      if (translation_bound.ByteWidth >= TABLE && emitters_bound.ByteWidth >= LIGHTING + TABLE) {
        const auto copy = [&](ID3D11Buffer* target, ID3D11Buffer* source, UINT first) {
          const D3D11_BOX box = {.left = first, .top = 0, .front = 0, .right = first + TABLE, .bottom = 1, .back = 1};
          native->CopySubresourceRegion(target, 0, 0, 0, 0, source, 0, &box);
        };
        copy(cards.translation.Get(), translation.Get(), 0);
        copy(cards.legacy.Get(), emitters.Get(), LEGACY);
        copy(cards.lighting.Get(), emitters.Get(), LIGHTING);
        cards.pictures = pictures;
        cards.ready = true;
      } else if (!cards.buffers_told) {
        cards.buffers_told = true;
        renodx::utils::log::w(std::format("[Total War] Smoke shadows: the particles' constants are {} and {} bytes (ps {:08X}): round puffs.",
                                          translation_bound.ByteWidth, emitters_bound.ByteWidth, pixel_shader));
      }
    } else if (cards.ready && cards.pictures != pictures) {
      ComPtr<ID3D11Resource> first_pictures;
      ComPtr<ID3D11Resource> own_pictures;
      cards.pictures->GetResource(first_pictures.GetAddressOf());
      if (pictures) pictures->GetResource(own_pictures.GetAddressOf());
      if (first_pictures != own_pictures) {
        if (!cards.pictures_told) {
          cards.pictures_told = true;
          renodx::utils::log::w(std::format("[Total War] Smoke shadows: a lit particle draw with other pictures (ps {:08X}): round puffs.", pixel_shader));
        }
        // Round puffs for all of this frame: left out, the draw would lose its shade in the rays too, which read no picture.
        cards.ready = false;
        cards.pictures.Reset();
      }
    }
  }
  ComPtr<ID3D11GeometryShader> game_geometry_shader;
  ComPtr<ID3D11PixelShader> game_pixel_shader;
  ComPtr<ID3D11Buffer> game_output;
  native->GSGetShader(game_geometry_shader.GetAddressOf(), nullptr, nullptr);
  native->PSGetShader(game_pixel_shader.GetAddressOf(), nullptr, nullptr);
  native->SOGetTargets(1, game_output.GetAddressOf());
  const std::array<ID3D11Buffer*, 2> targets = {stream.particles.Get(), stream.cards.particles.Get()};
  const UINT offset = runtime.particles * 48;
  const std::array<UINT, 2> offsets = {offset, offset};
  if constexpr (INDIRECT) {
    const D3D11_BOX room = {.left = 0, .top = 0, .front = 0, .right = count * 48, .bottom = 1, .back = 1};
    native->CopySubresourceRegion(targets[0], 0, offset, 0, 0, stream.empty.Get(), 0, &room);
  }
  native->GSSetShader(particle_output, nullptr, 0);
  native->PSSetShader(nullptr, nullptr, 0);
  native->SOSetTargets((with_cards ? 2 : 1), targets.data(), offsets.data());
  if constexpr (INDEXED) {
    // The quad shader's inputs at the slots the draw's own shaders have them, the pixel shader's shifted as listed (the
    // game's geometry stage's put back).
    constexpr UINT VIEWS = 16;
    constexpr UINT SAMPLERS = D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT;
    constexpr UINT CONSTANTS = 2;
    BoundSlots<ID3D11ShaderResourceView, VIEWS> game_views;
    BoundSlots<ID3D11SamplerState, SAMPLERS> game_samplers;
    BoundSlots<ID3D11Buffer, CONSTANTS> game_constants;
    std::array<UINT, CONSTANTS> game_first_constants = {};
    std::array<UINT, CONSTANTS> game_constant_counts = {};
    BoundSlots<ID3D11ShaderResourceView, VIEWS> pixel_views;
    BoundSlots<ID3D11SamplerState, SAMPLERS> pixel_samplers;
    BoundSlots<ID3D11Buffer, CONSTANTS> vertex_constants;
    std::array<UINT, CONSTANTS> vertex_first_constants = {};
    std::array<UINT, CONSTANTS> vertex_constant_counts = {};
    native->GSGetShaderResources(0, VIEWS, game_views.data());
    native->GSGetSamplers(0, SAMPLERS, game_samplers.data());
    native1->GSGetConstantBuffers1(0, CONSTANTS, game_constants.data(), game_first_constants.data(), game_constant_counts.data());
    native->PSGetShaderResources(0, VIEWS, pixel_views.data());
    native->PSGetSamplers(0, SAMPLERS, pixel_samplers.data());
    native1->VSGetConstantBuffers1(0, CONSTANTS, vertex_constants.data(), vertex_first_constants.data(), vertex_constant_counts.data());
    native->GSSetShaderResources(lit_shader->view_shift, VIEWS - lit_shader->view_shift, pixel_views.data());
    native->GSSetSamplers(lit_shader->sampler_shift, SAMPLERS - lit_shader->sampler_shift, pixel_samplers.data());
    native1->GSSetConstantBuffers1(0, CONSTANTS, vertex_constants.data(), vertex_first_constants.data(), vertex_constant_counts.data());
    const auto& arguments = command.arguments;
    if constexpr (INDIRECT) {
      native->DrawIndexedInstancedIndirect(reinterpret_cast<ID3D11Buffer*>(arguments.buffer.handle), static_cast<UINT>(arguments.offset));
    } else {
      native->DrawIndexedInstanced(arguments.index_count, count, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
    }
    native->GSSetShaderResources(0, VIEWS, game_views.data());
    native->GSSetSamplers(0, SAMPLERS, game_samplers.data());
    native1->GSSetConstantBuffers1(0, CONSTANTS, game_constants.data(), game_first_constants.data(), game_constant_counts.data());
  } else {
    native->Draw(count, first_vertex);
  }
  ID3D11Buffer* output = game_output.Get();
  constexpr UINT APPEND = UINT_MAX;
  native->SOSetTargets(1, &output, &APPEND);
  native->GSSetShader(game_geometry_shader.Get(), nullptr, 0);
  native->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
  runtime.particles += count;
  runtime.costs.particles += count;
}

// From here on the frame's list of captures takes no new still piece of ground: a battle's first frame can show more of them than the list holds,
// and what moves needs its places (rt_material_table.hpp MovingListsFull stops at the same count).
inline constexpr size_t GROUND_CAPTURES = dlaa_bridge::RT_CAPTURES / 4 * 3;

// A draw of the ground whose tiles the game's engine told before it (ground_pieces.hpp). Each mesh of a tile once a frame: one that follows
// the camera, or that waits for room, is captured as it is drawn, as every ground is without its tiles; one that stands still is captured
// once, by itself, and known from then on as a house is. false: no tiles are told, or not this draw's.
template <typename Context>
bool CaptureGround(Context& command, const SceneShader& shader) {
  auto* native = NativeContext(command.cmd_list);
  if (native == nullptr) return false;
  const auto& arguments = command.arguments;
  const size_t count = std::max(arguments.instance_count, 1u);
  BoundInput input(native, shader.hash);
  input.ReadVertexBuffers(2);
  input.ReadIndexBuffer();
  const bool told = count <= ground_pieces::next_tiles.size() && input.strides[1] == sizeof(ground_pieces::GroundTile::row)
                    && std::ranges::all_of(ground_pieces::next_tiles.first(count), [&](const auto& tile) {
                         return tile.index_count == arguments.index_count && tile.first_index == arguments.first_index;
                       });
  const auto tiles = ground_pieces::next_tiles.first(told ? count : 0);
  ground_pieces::next_tiles = (told ? ground_pieces::next_tiles.subspan(count) : std::span<const ground_pieces::GroundTile>{});

  Camera camera;
  {
    const std::unique_lock lock(runtime.mutex);
    if (!told) {
      // The rest of these tiles are drawn without their numbers: a piece named beside them could be there twice.
      runtime.ground.places.clear();
      if (!std::exchange(runtime.ground_lost_logged, true)) {
        renodx::utils::log::w(std::format("[Total War] Ray tracing: a ground draw (vs {:08X}) is not of the tiles the engine told: that ground is not kept out of view (said once).",
                                          shader.hash));
      }
      return false;
    }
    // Not kept, not in the scene test's picture, or behind the trace: Capture's own rules.
    if (!runtime.keep_seen || runtime.settings.scene_test == 2 || runtime.traced_frame == runtime.frame || runtime.uncounted_frame == runtime.frame) return false;
    if (!Enabled() || !dlaa_bridge::bridge.ray_tracing) return true;
    // Another view's ground has its own camera: it takes no mesh for this frame.
    if (D3D11_TEXTURE2D_DESC depth_desc = {}; (host.main_view != nullptr && !host.main_view(native)) || !ReadDrawView(native, shader.hash, false, &camera, &depth_desc)) return true;
    runtime.scene_frame = runtime.frame;
    ForgetGoneBuffers();
  }
  ComPtr<ID3D11Buffer> constants;
  UINT first_constant = 0;
  UINT constant_count = 0;
  if (auto* native1 = Context1(native, shader.hash); native1 != nullptr) {
    native1->VSGetConstantBuffers1(1, 1, constants.GetAddressOf(), &first_constant, &constant_count);
  } else {
    native->VSGetConstantBuffers(1, 1, constants.GetAddressOf());
  }
  ComPtr<ID3D11ShaderResourceView> heights;
  native->VSGetShaderResources(0, 1, heights.GetAddressOf());
  ComPtr<ID3D11Resource> height_map;
  if (heights) {
    heights->GetResource(height_map.GetAddressOf());
  }

  // Neighbours that are captured as drawn are one draw.
  Context as_drawn = command;
  as_drawn.arguments.instance_count = 0;
  const auto capture_as_drawn = [&] {
    if (as_drawn.arguments.instance_count != 0) {
      Capture(as_drawn, shader, uint64_t{0});
    }
    as_drawn.arguments.instance_count = 0;
  };
  for (uint32_t index = 0; index < tiles.size(); ++index) {
    const ground_pieces::GroundTile& tile = tiles[index];
    const auto mix = [](uint64_t hash, std::initializer_list<uint64_t> values) {
      for (const uint64_t value : values) hash = (hash ^ value) * 1099511628211ull;
      return hash;
    };
    // One mesh of the tile: its other meshes come with the same number and rows, each in a draw of its own.
    const uint64_t part = mix(14695981039346656037ull, {tile.tile, reinterpret_cast<uintptr_t>(input.index_buffer), input.index_offset, static_cast<uint64_t>(input.index_format),
                                                       tile.first_index, tile.index_count});
    // With all that its shape hangs on but the camera [NV: dxvk-remix rtx_draw_call_tracker.cpp:60-73 computeIdentityHash].
    uint64_t key = mix(part, {reinterpret_cast<uintptr_t>(input.vertex_buffers[0]), input.strides[0], input.offsets[0],
                              static_cast<uint32_t>(arguments.vertex_offset), reinterpret_cast<uintptr_t>(constants.Get()), first_constant, constant_count,
                              reinterpret_cast<uintptr_t>(height_map.Get())});
    for (const float value : tile.row) key = mix(key, {std::bit_cast<uint32_t>(value)});
    key |= 1u;  // never 0
    const ground_pieces::Piece piece = {
        .key = key,
        .box = {.low_x = tile.low_x, .low_z = tile.low_z, .high_x = tile.high_x, .high_z = tile.high_z},
        .triangles = tile.index_count / 3,
    };
    bool known = false;
    {
      const std::unique_lock lock(runtime.mutex);
      if (!runtime.ground.Drawn(runtime.frame, tile.tile, part)) continue;
      if (piece.box.Still(camera.position[0], camera.position[2])) {
        if (const auto seen = runtime.known.find(key); seen != runtime.known.end() && !seen->second.gone) {
          known = true;
          if (seen->second.Drawn(runtime.frame)) {
            AddDrawn(key);
          }
        } else if (runtime.captures.size() >= GROUND_CAPTURES) {
          key = 0;  // as it is drawn, with its neighbours in one capture; asked again at its next draw
        }
      } else {
        key = 0;
      }
    }
    if (key != 0 && !known) {
      Context one = command;
      one.arguments.first_instance += index;
      one.arguments.instance_count = 1;
      Capture(one, shader, key);
      const std::unique_lock lock(runtime.mutex);
      known = runtime.captured_keys.contains(key);
    }
    if (known) {
      const std::unique_lock lock(runtime.mutex);
      runtime.ground.places[tile.tile].pieces.push_back(piece);
      continue;
    }
    if (as_drawn.arguments.instance_count != 0 && as_drawn.arguments.first_instance + as_drawn.arguments.instance_count != arguments.first_instance + index) {
      capture_as_drawn();
    }
    if (as_drawn.arguments.instance_count == 0) {
      as_drawn.arguments.first_instance = arguments.first_instance + index;
    }
    ++as_drawn.arguments.instance_count;
  }
  capture_as_drawn();
  return true;
}

// Before a request: each piece of ground out of view is in its scene. Naming it is its draw, so it stays known as long as the helper has
// it. runtime.mutex held.
inline void NameGroundOutOfView(const std::array<float, 3>& eye) {
  runtime.ground.named = 0;
  if (!runtime.keep_seen || runtime.settings.scene_test == 2) return;
  runtime.ground.NameOutOfView(runtime.frame, eye[0], eye[2], [](uint64_t key) {
    if (const auto known = runtime.known.find(key); known != runtime.known.end()) {
      ++runtime.ground.named;
      if (known->second.Drawn(runtime.frame)) {
        AddDrawn(key);
      }
    }
  });
}

// A listed scene shader's draw (its SceneShader the callback's data).
template <typename Context>
void CaptureDraw(Context& command, const void*) {
  const auto& listed = command.template GetCallbackData<SceneShader>();
  if constexpr (std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::DrawIndexedArguments>) {
    if (listed.terrain && !ground_pieces::next_tiles.empty() && CaptureGround(command, listed)) return;
  }
  if (listed.pixel_masks.empty()) {
    Capture(command, listed);
    return;
  }
  const uint32_t pixel_shader =
      renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache);
  const auto material = std::ranges::find(listed.pixel_masks, pixel_shader, &PixelMask::pixel_shader);
  if (material == listed.pixel_masks.end()) {
    const std::unique_lock lock(runtime.mutex);
    if (runtime.left_out_logged.insert(pixel_shader).second) {
      renodx::utils::log::i(std::format("[Total War] Ray tracing: left out: vs {:08X} with ps {:08X}, its opacity not known.", listed.hash, pixel_shader));
    }
    return;
  }
  // A copy with this material's slot (Capture finds its place in the table by its hash).
  SceneShader masked = listed;
  masked.mask_slot = material->slot;
  if (material->limit != nullptr) {
    masked.mask_limit = material->limit;
    masked.alpha_cutoff = 0.f;
  }
  Capture(command, masked);
}

#ifdef TWATTILA_HIT_MATERIALS
// After a rock's material draw (rt_material::ROCK_MATERIALS), its state bound: the surfaces that its captured depth draws reserved get the material.
template <typename Context>
void FillRock(Context& command, const void*) {
  if constexpr (std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::DrawIndexedArguments>) {
    auto* native = NativeContext(command.cmd_list);
    if (native == nullptr) return;
    if (host.game_input_layout != nullptr) {
      host.game_input_layout(native);
    }
    const uint32_t pixel_shader = renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache);
    const auto& arguments = command.arguments;
    const auto rock = rt_terrain::ReadRockKey(native, {.first = arguments.first_index,
                                                       .count = arguments.index_count,
                                                       .base_vertex = arguments.vertex_offset,
                                                       .first_instance = arguments.first_instance,
                                                       .instances = arguments.instance_count});
    const std::unique_lock lock(runtime.mutex);
    if (!rt_material::surfaces.On() || !rt_material::surfaces.HasRock(rock)) return;
    ComPtr<ID3D11VertexShader> game_vertex_shader;
    ComPtr<ID3D11GeometryShader> game_geometry_shader;
    ComPtr<ID3D11PixelShader> game_pixel_shader;
    ComPtr<ID3D11Buffer> game_output;
    D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    native->VSGetShader(game_vertex_shader.GetAddressOf(), nullptr, nullptr);
    native->GSGetShader(game_geometry_shader.GetAddressOf(), nullptr, nullptr);
    native->PSGetShader(game_pixel_shader.GetAddressOf(), nullptr, nullptr);
    native->SOGetTargets(1, game_output.GetAddressOf());
    native->IAGetPrimitiveTopology(&topology);
    native->PSSetShader(nullptr, nullptr, 0);
    native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    dlaa_bridge::BeforeSharedWrites(native);
    uint32_t material = 0;
    const auto meshes = rt_material::surfaces.FillRock(native, pixel_shader, rock, &material);
    constexpr UINT APPEND = UINT_MAX;
    ID3D11Buffer* output = game_output.Get();
    native->SOSetTargets(1, &output, &APPEND);
    native->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
    native->GSSetShader(game_geometry_shader.Get(), nullptr, 0);
    native->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
    native->IASetPrimitiveTopology(topology);
    // As at a placed draw: of a mesh captured this frame Trace holds the material; a gone one that waits for room is drawn with this draw's.
    for (const uint64_t mesh : meshes) {
      const auto known = runtime.known.find(mesh);
      if (known == runtime.known.end() || runtime.captured_keys.contains(mesh) || rt_material::surfaces.Hold(&known->second.held, material)) continue;
      known->second.reshaped = !known->second.gone || known->second.reshaped;
      known->second.gone = true;
      known->second.captured_again = false;
    }
  }
}
#endif

// An indirect draw of a listed shader (SceneShader::indirect): the GPU has made its numbers, the whole buffer read once a frame (a
// wait for the GPU, 1.2 ms on the replay at 4K, so not for a draw that was empty lately: it joins a frame or so late), then it is
// captured as a direct draw with them: compact, by its mesh, in the shares. Streamed without a mesh's cluster sets, a field of grass
// made clusters over the whole field: a trace of 225 ms against 5. Settings::indirect_counts_later: the numbers of the copy an
// earlier frame made (the probe), never a wait: a draw whose count changed is captured with the earlier one for a frame.
template <typename Context>
void CaptureIndirect(Context& command, const void*) {
  const auto& arguments = command.arguments;
  if (arguments.command != reshade::api::indirect_command::draw_indexed) return;
  if (command.template GetCallbackData<SceneShader>().grass && !GrassMet()) return;
  auto* native = NativeContext(command.cmd_list);
  if (native == nullptr || runtime.traced_frame == runtime.frame || runtime.uncounted_frame == runtime.frame) return;
  auto* buffer = reinterpret_cast<ID3D11Buffer*>(arguments.buffer.handle);
  std::array<uint32_t, 5> numbers = {};
  {
    const std::unique_lock lock(runtime.mutex);
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    auto& probe = runtime.objects.indirect_probe;
    if (runtime.indirect_probe_frame != runtime.frame) {
      runtime.indirect_probe_frame = runtime.frame;
      D3D11_BUFFER_DESC probe_desc = {};
      if (probe) probe->GetDesc(&probe_desc);
      if (probe_desc.ByteWidth != desc.ByteWidth || runtime.objects.indirect_probe_source.Get() != buffer) {
        const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
        ComPtr<ID3D11Device> device;
        native->GetDevice(device.GetAddressOf());
        probe.Reset();
        device->CreateBuffer(&staging_desc, nullptr, probe.GetAddressOf());
        runtime.objects.indirect_probe_source = buffer;
        runtime.indirect_probe_values.clear();
        runtime.indirect_probe_pending = false;
      }
      if (probe && runtime.indirect_probe_pending) {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED(native->Map(probe.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
          const auto* values = static_cast<const uint32_t*>(mapped.pData);
          runtime.indirect_probe_values.assign(values, values + (desc.ByteWidth / 4));
          native->Unmap(probe.Get(), 0);
          runtime.indirect_probe_pending = false;
        }
      }
      if (probe && !runtime.indirect_probe_pending) {
        native->CopySubresourceRegion(probe.Get(), 0, 0, 0, 0, buffer, 0, nullptr);
        runtime.indirect_probe_pending = true;
      }
    }
    const auto first = static_cast<size_t>(arguments.offset / 4);
    const bool probed = runtime.objects.indirect_probe_source.Get() == buffer && first + numbers.size() <= runtime.indirect_probe_values.size();
    if (probed && (runtime.indirect_probe_values[first] == 0 || runtime.indirect_probe_values[first + 1] == 0)) return;
    if (runtime.settings.indirect_counts_later) {
      if (!probed) return;
      std::copy_n(runtime.indirect_probe_values.begin() + first, numbers.size(), numbers.begin());
    } else {
      if (runtime.indirect_arguments_frame != runtime.frame || runtime.indirect_arguments_buffer.Get() != buffer) {
        runtime.indirect_arguments = frame_trace::ReadBuffer<uint32_t>(native, buffer, 0, desc.ByteWidth / 4);
        runtime.indirect_arguments_buffer = buffer;
        runtime.indirect_arguments_frame = runtime.frame;
      }
      if (first + numbers.size() > runtime.indirect_arguments.size()) return;
      std::copy_n(runtime.indirect_arguments.begin() + first, numbers.size(), numbers.begin());
    }
  }
  if (numbers[0] == 0 || numbers[1] == 0) return;
  renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawIndexedArguments> direct = {
      .cmd_list = command.cmd_list,
      .arguments = {.index_count = numbers[0], .instance_count = numbers[1], .first_index = numbers[2], .vertex_offset = static_cast<int32_t>(numbers[3]), .first_instance = numbers[4]},
      .callback_data = command.callback_data,
      .bound_state_cache = command.bound_state_cache,
  };
  CaptureDraw(direct, nullptr);
}

// Any draw when the host tells scene draws apart (host.scene_draw).
template <typename Context>
void CaptureAnyDraw(Context& command, const void*) {
  auto* native = NativeContext(command.cmd_list);
  SceneShader shader = {.hash = renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::vertex_shader,
                                                                           &command.bound_state_cache)};
  if (native != nullptr && shader.hash != 0u && host.scene_draw(native, &shader)) Capture(command, shader);
}

// A frame's trace not made, and why (ATN 2026-10-28: every effect magenta in the Debug View, so no trace was made):
// logged when the reason changes, at most once a second (two reasons can alternate frame by frame), a steady one again
// only with Log Details, at most once a minute (the bridge's rule for its ray tracing line).
inline void NotTraced(const std::string& reason) {
  static std::string last;
  static uint64_t logged = 0;
  const uint64_t now = GetTickCount64();
  if (now < logged + 1000) return;
  if (last == reason && (!dlaa_bridge::bridge.details || now < logged + 60000)) return;
  last = reason;
  logged = now;
  renodx::utils::log::i("[Total War] Ray tracing: no trace this frame (", reason, ").");
}

// The smoke over the fog (SetFogSmoke; smoke_map.hpp MakeForFog): its maps into the bridge's textures, for this trace's request.
struct FogSmokeFrame {
  ID3D11ShaderResourceView* particles = nullptr;  // the streamed ones
  ID3D11Buffer* behaviours = nullptr;
  const ParticleCards* cards = nullptr;  // theirs (null: round puffs)
  UINT count = 0;  // 0: no smoke
  std::array<float, 16> inverse_view_projection = {};
  std::array<float, 4> camera = {};
  std::array<float, 4> eye = {};  // Runtime::eye, where the helper's places are from
};
using FogSmoke = void (*)(ID3D11DeviceContext*, const FogSmokeFrame&);
static FogSmoke fog_smoke = nullptr;

// `rows` into the shared vertex texture from `texel` on, which rt_vertices has written up to there.
inline void WriteRows(ID3D11DeviceContext* native, uint32_t texel, std::span<const object_places::Rows> rows) {
  constexpr uint32_t WIDTH = dlaa_bridge::RT_TRANSFER_WIDTH;
  const auto* texels = reinterpret_cast<const std::array<float, 4>*>(rows.data());
  const uint32_t end = texel + (static_cast<uint32_t>(rows.size()) * object_places::ROW_TEXELS);
  while (texel < end) {
    // The rest of a texture row, or whole ones.
    const uint32_t column = texel % WIDTH;
    const uint32_t width = std::min(WIDTH - column, end - texel);
    const uint32_t height = (column == 0 ? std::max((end - texel) / WIDTH, 1u) : 1u);
    const D3D11_BOX box = {.left = column, .top = texel / WIDTH, .front = 0, .right = column + width, .bottom = (texel / WIDTH) + height, .back = 1};
    native->UpdateSubresource(dlaa_bridge::bridge.rt_vertices.texture.Get(), 0, &box, texels, WIDTH * 16, 0);
    texels += size_t{width} * height;
    texel += width * height;
  }
}

// The boxes of the frame's new things' meshes in their own space, asked of the graphics card: the corners it captured are in the clip space
// of this frame's view. [OURS OP-337: hers are made from the processor's copy of the vertices at the draw (d3d9_rtx_geometry.cpp:222-296), which
// D3D11 doesn't give; these come back two or three frames later.]
inline void AskBoxes(ID3D11DeviceContext* native, const Camera& camera) {
  auto& objects = runtime.objects;
  struct BoxConstants {
    std::array<uint32_t, 4> mesh;
    std::array<float, 16> clip_to_own;
  };
  DeviceObjects::BoxRead read;
  for (const Runtime::BuildRows& build : runtime.build_rows) {
    // The rows' inverse times the view's (Host::clip_relative's: an offset from the eye), in doubles: the place leaves a sum of two large numbers.
    const auto at = [&](size_t row, size_t column) { return static_cast<double>(build.rows[(row * 4) + column]); };
    std::array<double, 9> own_from_world = {};
    double determinant = 0.0;
    for (size_t row = 0; row < 3; ++row) {
      for (size_t column = 0; column < 3; ++column) {
        const size_t row1 = (column + 1) % 3;
        const size_t row2 = (column + 2) % 3;
        const size_t column1 = (row + 1) % 3;
        const size_t column2 = (row + 2) % 3;
        own_from_world[(row * 3) + column] = (at(row1, column1) * at(row2, column2)) - (at(row1, column2) * at(row2, column1));
      }
    }
    for (size_t row = 0; row < 3; ++row) determinant += at(row, 0) * own_from_world[row];
    BoxConstants constants = {.mesh = {build.first_vertex, build.vertices, static_cast<uint32_t>(read.meshes.size()), dlaa_bridge::RT_TRANSFER_WIDTH}};
    const auto& world = camera.relative_inverse;
    for (size_t row = 0; row < 3; ++row) {
      std::array<double, 4> sums = {};
      double from_place = 0.0;
      for (size_t axis = 0; axis < 3; ++axis) {
        const double own = own_from_world[(row * 3) + axis] / determinant;
        for (size_t column = 0; column < sums.size(); ++column) sums[column] += own * world[(axis * 4) + column];
        from_place += own * (static_cast<double>(world[12 + axis]) - at(axis, 3));
      }
      std::ranges::transform(sums, constants.clip_to_own.begin() + (row * 4), [](double sum) { return static_cast<float>(sum); });
      constants.clip_to_own[12 + row] = static_cast<float>(from_place);
    }
    Dispatch(native, objects.boxes_shader.Get(), {objects.captured_srv.Get(), dlaa_bridge::bridge.rt_vertices.srv.Get()}, {objects.boxes_uav.Get(), nullptr}, &constants, sizeof(constants), 1, 1);
    read.meshes.push_back({build.geometry, build.mesh, build.capture});
  }
  if (objects.spare_boxes.empty()) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = dlaa_bridge::RT_CAPTURES * 32, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    if (FAILED(objects.device->CreateBuffer(&desc, nullptr, read.staging.GetAddressOf()))) return;  // no box: its things stay
  } else {
    read.staging = std::move(objects.spare_boxes.back());
    objects.spare_boxes.pop_back();
  }
  const D3D11_BOX used = {.left = 0, .top = 0, .front = 0, .right = static_cast<UINT>(read.meshes.size() * 32), .bottom = 1, .back = 1};
  native->CopySubresourceRegion(read.staging.Get(), 0, 0, 0, 0, objects.boxes.Get(), 0, &used);
  objects.box_reads.push_back(std::move(read));
}

// Host::object_engine: the list of things as this frame's scene, after its captures: what went since goes, all that is left is placed
// [NV: dxvk-remix rtx_scene_manager.cpp:2750-2771]. The helper keeps none of its own (RT_PLACE_LISTED).
inline void PlaceObjects(ID3D11DeviceContext* native, const Camera& camera, bool kept_cut) {
  auto& objects = runtime.objects;
  for (const Runtime::BuildRows& build : runtime.build_rows) WriteRows(native, build.texel, {&build.rows, 1});
  runtime.build_rows.clear();
  while (!objects.box_reads.empty()) {
    DeviceObjects::BoxRead& read = objects.box_reads.front();
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    const HRESULT result = native->Map(read.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
    if (result == DXGI_ERROR_WAS_STILL_DRAWING) break;
    if (SUCCEEDED(result)) {
      const auto* corners = static_cast<const std::array<float, 4>*>(mapped.pData);
      for (size_t index = 0; index < read.meshes.size(); ++index) {
        const auto& low = corners[index * 2];
        const auto& high = corners[(index * 2) + 1];
        const object_places::Box box = {.low = {low[0], low[1], low[2]}, .high = {high[0], high[1], high[2]}, .any_corner = low[3] != 0.f};
        runtime.object_report.empty += (box.any_corner ? 0u : 1u);
        runtime.object_report.emptied += (high[3] != 0.f ? 1u : 0u);
        const auto& [geometry, mesh, capture] = read.meshes[index];
        runtime.things.SetBox(geometry, mesh, capture, box);
      }
      native->Unmap(read.staging.Get(), 0);
    }
    objects.spare_boxes.push_back(std::move(read.staging));
    objects.box_reads.pop_front();
  }
  const auto gone = runtime.things.Keep(runtime.frame, kept_cut, object_places::View(camera.view_projection),
                                        [](uint64_t mesh) { return runtime.known.contains(mesh) || runtime.captured_keys.contains(mesh); });
  auto& reported = runtime.object_report.gone;
  reported.in_view += gone.in_view;
  reported.once += gone.once;
  reported.moving += gone.moving;
  reported.mesh += gone.mesh;
  reported.cut += gone.cut;
  reported.most += gone.most;
  reported.no_box = gone.no_box;
  runtime.object_rows.clear();
  const uint32_t first_texel = runtime.captured_vertices;
  uint64_t mesh = 0;
  bool there = false;
  bool placed = false;  // a thing of `mesh` is in the last placement
  uint32_t left_out = 0;
  runtime.things.ForEach([&](const object_places::Instance& thing) {
    if (thing.alone_frame == runtime.frame) return;
    if (thing.without_frame == runtime.frame) return;  // the helper's mesh of its key, if there is one, is a gone one's
    if (thing.mesh != mesh) {
      mesh = thing.mesh;
      placed = false;
      const auto known = runtime.known.find(mesh);
      there = known != runtime.known.end() || runtime.captured_keys.contains(mesh);
      if (known != runtime.known.end()) {
        known->second.Drawn(runtime.frame);
      }
    }
    if (!there) return;
    const uint32_t texel = first_texel + (static_cast<uint32_t>(runtime.object_rows.size()) * object_places::ROW_TEXELS);
    if (texel + object_places::ROW_TEXELS > MAX_VERTICES || (!placed && runtime.placements.size() >= dlaa_bridge::RT_PLACEMENTS)) {
      ++left_out;
      return;
    }
    if (!placed) {
      runtime.placements.push_back({.key = mesh, .first_vertex = texel, .flags = dlaa_bridge::RT_PLACE_LISTED | dlaa_bridge::RT_PLACE_MOVING});
      placed = true;
    }
    ++runtime.placements.back().instances;
    runtime.object_rows.push_back(object_places::PlaceRows(thing.place));
  });
  if (left_out != 0 && !std::exchange(runtime.things_left_out, true)) {
    renodx::utils::log::w(std::format("[Total War] Ray tracing: {} of {} things have no room in a frame's request and cast no shadow (said once).", left_out, runtime.things.Count()));
  }
  WriteRows(native, first_texel, runtime.object_rows);
  runtime.captured_vertices += static_cast<uint32_t>(runtime.object_rows.size()) * object_places::ROW_TEXELS;
}

// This frame's trace from the main view's `depth` and `camera_buffer` (the ambient occlusion pass's, or the first sun
// draw's): the captures, the positions, the request; false: none.
// `depth` null: the bridge's positions (and the camera in the sun texture's texel 1) were written by the addon's own pass
// (Ryse's, from its linear depth).
inline bool Trace(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth, const Camera& camera) {
  auto& objects = runtime.objects;
  // A refused request let the frame's captures go: a second one this frame would send an empty scene.
  if (!Enabled() || runtime.traced_frame == runtime.frame || runtime.refused_frame == runtime.frame) return false;
  // The game's predicate would skip our copies, updates and dispatches too, and none of them is asked for again.
  const PredicateOff predicate_off(native);
  runtime.trace_asked = true;
  runtime.light_history.NoteView(camera.view_projection, runtime.frame);
  const CpuTime timed(runtime.timed ? &runtime.costs.trace_ticks : nullptr);
  if (!dlaa_bridge::bridge.ray_tracing || !objects.constants) {
    NotTraced(dlaa_bridge::bridge.ray_tracing ? "its objects were not made" : "DLAA's bridge has no ray tracing textures");
    return false;
  }
  // While the helper opens, its late request has yet to read the vertices and positions of its own frame: nothing goes over them, and
  // after its answer the game's GPU waits for those reads first (dlaa_bridge.hpp PollOpening).
  if (!dlaa_bridge::PollOpening() || runtime.opening_frame == runtime.frame) {
    NotTraced("the helper is still opening");
    runtime.refused_frame = runtime.frame;
    return false;
  }
  dlaa_bridge::BeforeSharedWrites(native);
  if (depth != nullptr) {
    D3D11_SHADER_RESOURCE_VIEW_DESC depth_desc = {};
    depth->GetDesc(&depth_desc);
    if (depth_desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) {
      NotTraced("the depth is no 2D texture");
      return false;
    }
  }
  const auto render_size = host.render_size();
  // [OURS OP-400: the first 3D frame after a menu has the display's size and gets no rays: at a frame's start nobody knows whether a 3D
  // scene comes, and a menu has no pass that stretches a small picture.] The game's own light, AO and shadows show in it [NV: RTX Remix
  // a437ee8 rtx_context.cpp:634-637: a frame that can not be traced is the game's own]. Not logged: there is one after each menu.
  if (dlaa_bridge::bridge.width != 0 && dlaa_bridge::bridge.input_width < dlaa_bridge::bridge.width
      && render_size == std::array{dlaa_bridge::bridge.width, dlaa_bridge::bridge.height}) {
    return false;
  }
  if (render_size[0] == 0 || render_size[0] > dlaa_bridge::bridge.input_width || render_size[1] > dlaa_bridge::bridge.input_height) {
    NotTraced(std::format("render size {} x {}, the bridge's {} x {}", render_size[0], render_size[1], dlaa_bridge::bridge.input_width,
                          dlaa_bridge::bridge.input_height));
    return false;
  }
  DropGoneCaptures();
  auto& pieces = dlaa_bridge::bridge.pieces;
  const bool in_pieces = InPieces();
  // The last: the pieces are refused, and the set was made without the texture that takes the corners now (VertexRows makes it anew).
  if (runtime.refused_frame == runtime.frame || (!in_pieces && !PiecesUntold() && !dlaa_bridge::bridge.rt_vertices.uav)) {
    NotTraced("the shared buffers for its corners went in the middle of the frame");
    runtime.refused_frame = runtime.frame;
    return false;
  }
  // The tessellated draws' triangles: their counts wait for the GPU to pass those draws, which it mostly has by now (they
  // come early in the frame), then they join the captures. Past the frame's room the last ones stay out.
  if (runtime.tessellated_draws == 0) {
    runtime.tessellated_reserved = 0;
  } else {
    uint64_t triangles = 0;
    uint64_t triangles_needed = 0;
    HRESULT counted = S_OK;
    if (runtime.terrain_later) {
      const CpuTime read(runtime.timed ? &runtime.costs.terrain_wait_ticks : nullptr);
      // The earlier frames' counts the GPU has by now (no wait, no Flush: a present has submitted them); the newest serves.
      for (auto& count : objects.terrain_counts) {
        if (count.draws == 0 || &count == objects.terrain_count) continue;
        uint64_t corners_needed = 0;
        bool ready = true;
        for (uint32_t draw = 0; draw < count.draws && ready; ++draw) {
          D3D11_QUERY_DATA_SO_STATISTICS statistics = {};
          ready = native->GetData(count.queries[draw].Get(), &statistics, sizeof(statistics), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
          corners_needed += statistics.PrimitivesStorageNeeded * 3;
        }
        if (!ready) continue;
        count.draws = 0;
        if (count.frame >= runtime.terrain_known_frame) {
          runtime.terrain_known_frame = count.frame;
          runtime.terrain_known_corners = corners_needed;
        }
      }
      objects.terrain_count = nullptr;
      triangles = runtime.tessellated_expected / 3;
      triangles_needed = runtime.terrain_known_corners / 3;
    } else {
      const CpuTime waited(runtime.timed ? &runtime.costs.terrain_wait_ticks : nullptr);
      // Submits the last End: the reads below don't, and without it they'd never finish.
      native->Flush();
      const auto deadline = std::chrono::steady_clock::now() + TERRAIN_COUNT_LIMIT;
      for (uint32_t draw = 0; draw < runtime.tessellated_draws && counted == S_OK; ++draw) {
        D3D11_QUERY_DATA_SO_STATISTICS statistics = {};
        do {
          counted = native->GetData(objects.tessellated_queries[draw].Get(), &statistics, sizeof(statistics), D3D11_ASYNC_GETDATA_DONOTFLUSH);
        } while (counted == S_FALSE && std::chrono::steady_clock::now() < deadline);
        triangles += statistics.NumPrimitivesWritten;
        triangles_needed += statistics.PrimitivesStorageNeeded;
      }
      // Settings::terrain_count_later switched on starts from this.
      if (counted == S_OK) {
        runtime.terrain_known_corners = triangles_needed * 3;
        runtime.terrain_known_frame = runtime.frame;
      }
    }
    // After the count's wait the GPU is past this frame's tessellated draws, or stopped where a hang holds it; counted a
    // frame later (no wait), it may just not be there yet.
    if (TerrainCrumbsOn()) {
      PollTerrainCrumbs(native);
    }
    if (counted != S_OK) {
      if (const uint64_t tick = GetTickCount64(); runtime.terrain_count_log_tick == 0 || tick >= runtime.terrain_count_log_tick + 10000) {
        runtime.terrain_count_log_tick = tick;
        renodx::utils::log::w(std::format("[Total War] Ray tracing: the GPU gave no terrain count in {} ms (0x{:08X}): a frame's rays without the terrain.",
                                          TERRAIN_COUNT_LIMIT.count(), static_cast<uint32_t>(counted)));
        if (TerrainCrumbsOn()) {
          renodx::utils::log::w(std::format("[Total War] Ray tracing: {}.", device_end::TerrainCrumbs()));
        }
      }
      // Begun again, a query with its answer still open reads that old answer next frame (WARP warp_tests/terrain_wait).
      ComPtr<ID3D11Device> query_device;
      native->GetDevice(query_device.GetAddressOf());
      const D3D11_QUERY_DESC statistics_desc = {.Query = D3D11_QUERY_SO_STATISTICS};
      for (auto& query : objects.tessellated_queries) {
        if (ComPtr<ID3D11Query> fresh; SUCCEEDED(query_device->CreateQuery(&statistics_desc, fresh.GetAddressOf()))) query = fresh;
      }
    } else {
      const UINT room = std::min({in_pieces ? pieces.OwnRoom() : (world_captures ? WORLD_BASE : MAX_VERTICES) - runtime.captured_vertices, MAX_DYNAMIC_VERTICES - std::min(runtime.dynamic_vertices, MAX_DYNAMIC_VERTICES),
                                  (dlaa_bridge::RT_DYNAMIC_TRIANGLES - std::min(runtime.dynamic_triangles, dlaa_bridge::RT_DYNAMIC_TRIANGLES)) * 3,
                                  (dlaa_bridge::RT_DYNAMIC_CLUSTERS - std::min(runtime.dynamic_clusters, dlaa_bridge::RT_DYNAMIC_CLUSTERS)) * dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES * 3});
      UINT corners = static_cast<UINT>(std::min<uint64_t>(triangles * 3, room / 3 * 3));
      uint32_t corners_vertex = runtime.captured_vertices;
      if (in_pieces && corners != 0) {
        corners_vertex = pieces.TakeCorners(corners);
        if (corners_vertex == rt_pieces::NO_PLACE) {
          corners = 0;
        }
      }
      if (corners != 0 && runtime.captures.size() < dlaa_bridge::RT_CAPTURES) {
        const D3D11_BOX written = {.left = 0, .top = 0, .front = 0, .right = corners * 16, .bottom = 1, .back = 1};
        if (in_pieces) dlaa_bridge::BeforePieceWrites(native);
        native->CopySubresourceRegion(CornersBuffer(corners_vertex), 0, (corners_vertex & dlaa_bridge::RT_PIECE_CORNER) * 16, 0, 0, objects.tessellated.Get(), 0,
                                      &written);
        runtime.captures.push_back({.key = TESSELLATED_KEY, .first_vertex = corners_vertex, .vertex_count = corners,
                                    .flags = dlaa_bridge::RT_TERRAIN | dlaa_bridge::RT_DYNAMIC});
        runtime.masks.emplace_back();
        runtime.capture_rows.push_back(dlaa_bridge::RT_NO_ROWS);
        runtime.captured_vertices += corners;
        if (in_pieces) pieces.TakeOwn(corners);
        runtime.dynamic_vertices += corners;
        runtime.dynamic_triangles += corners / 3;
        runtime.dynamic_clusters += ((corners / 3) + dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES - 1) / dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES;
      }
      runtime.tessellated_reserved = static_cast<uint32_t>(std::min<uint64_t>(triangles_needed * 3 / 8 * 9, MAX_TESSELLATED_VERTICES));
      if (const uint64_t tick = GetTickCount64();
          corners / 3 < triangles_needed && (runtime.tessellated_room_log_tick == 0 || (runtime.settings.debug_log && tick >= runtime.tessellated_room_log_tick + 10000))) {
        runtime.tessellated_room_log_tick = tick;
        renodx::utils::log::i(std::format("[Total War] Ray tracing: tessellated triangles without room: {} of {} ({} written, room for {}).", corners / 3, triangles_needed, triangles, room / 3));
      }
    }
  }
#ifdef TWATTILA_HIT_MATERIALS
  // The water drawn behind the last trace, a sheet a draw, each with a surface of its own: without one a hit on it would read as solid ground.
  if (rt_material::surfaces.On() && !rt_material::surfaces.CornersAlone()) {
    const auto draws = rt_water::DrawsFor(runtime.frame);
    for (size_t index = 0; index < draws.size(); ++index) {
      const auto& draw = draws[index];
      const uint32_t triangles = draw.corners / 3;
      const uint32_t clusters = (triangles + dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES - 1) / dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES;
      const UINT room = in_pieces ? pieces.OwnRoom() : ((world_captures ? WORLD_BASE : MAX_VERTICES) - runtime.captured_vertices);
      const bool fits = draw.corners <= room && runtime.captures.size() < dlaa_bridge::RT_CAPTURES && runtime.dynamic_vertices + draw.corners <= MAX_DYNAMIC_VERTICES
                        && runtime.dynamic_triangles + triangles <= dlaa_bridge::RT_DYNAMIC_TRIANGLES && runtime.dynamic_clusters + clusters <= dlaa_bridge::RT_DYNAMIC_CLUSTERS;
      uint32_t corners_vertex = (fits ? runtime.captured_vertices : rt_pieces::NO_PLACE);
      if (fits && in_pieces) {
        corners_vertex = pieces.TakeCorners(draw.corners);
      }
      const uint32_t surface = (corners_vertex != rt_pieces::NO_PLACE)
                                   ? rt_material::surfaces.TakeWater(native, draw.pixel_shader, runtime.settings.river_real_water, draw.corners,
                                                                     rt_water::internal::state.constants.Get(), static_cast<UINT>(index) * dlaa_bridge::RT_SURFACE_CONSTANT_BYTES)
                                   : 0u;
      if (surface == 0) {
        rt_water::internal::SayLeftOut(draw.pixel_shader, "the scene has no room for it");
        continue;
      }
      const D3D11_BOX written = {.left = draw.first_corner * rt_water::CORNER_BYTES, .top = 0, .front = 0,
                                 .right = (draw.first_corner + draw.corners) * rt_water::CORNER_BYTES, .bottom = 1, .back = 1};
      if (in_pieces) {
        dlaa_bridge::BeforePieceWrites(native);
      }
      native->CopySubresourceRegion(CornersBuffer(corners_vertex), 0, (corners_vertex & dlaa_bridge::RT_PIECE_CORNER) * rt_water::CORNER_BYTES, 0, 0,
                                    rt_water::internal::state.corners.Get(), 0, &written);
      runtime.captures.push_back({.key = WATER_KEY + index, .first_vertex = corners_vertex, .vertex_count = draw.corners,
                                  .flags = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_WATER});
      runtime.masks.emplace_back();
      runtime.capture_rows.push_back(dlaa_bridge::RT_NO_ROWS);
      rt_material::surfaces.capture_surfaces.resize(runtime.captures.size(), 0u);
      rt_material::surfaces.capture_values.resize(runtime.captures.size(), dlaa_bridge::RT_NO_CORNERS);
      rt_material::surfaces.capture_surfaces.back() = surface;
      runtime.captured_vertices += draw.corners;
      if (in_pieces) {
        pieces.TakeOwn(draw.corners);
      }
      runtime.dynamic_vertices += draw.corners;
      runtime.dynamic_triangles += triangles;
      runtime.dynamic_clusters += clusters;
    }
  }
#endif
  // Batched Unit Capture: the corners still to make, before rt_vertices reads them.
  FlushBatch(native);
  // The world-space part goes after the clip-space vertices in the vertex texture (rt_vertices); what points at it follows.
  const UINT world_first = runtime.captured_vertices;
  if (runtime.world_vertices != WORLD_BASE) {
    const auto moved = [world_first](uint32_t* first_vertex) {
      if (*first_vertex >= WORLD_BASE) *first_vertex = *first_vertex - WORLD_BASE + world_first;
    };
    for (auto& capture : runtime.captures) moved(&capture.first_vertex);
    for (auto& draw : runtime.compact) moved(&draw.first_vertex);
    for (auto& placement : runtime.placements) moved(&placement.first_vertex);
    for (auto& range : runtime.world_uvs) moved(&range.first_vertex);
    runtime.captured_vertices += runtime.world_vertices - WORLD_BASE;
    runtime.world_vertices = WORLD_BASE;
  }
  // The cost report's timestamps (a set still pending: this frame without).
  auto& timing = objects.timings[objects.timing_next % objects.timings.size()];
  // What stays unseen is dropped where the camera jumped since the last traced frame, RTX Remix's cut: by the way alone, for a quick
  // look back must find its shadows [NV: dxvk-remix rtx_camera.cpp:126-128]. Not camera_cut::Test, which is for the histories.
  // [OURS OP-341: the number, and since the last traced frame, not the last frame: the helper's instances are of that one, so frames it
  // refused add up.]
  constexpr float KEPT_MOVE_LIMIT = 3.f;
  const bool kept_cut = (host.unreal != nullptr || host.object_engine != nullptr)
                        && std::hypot(camera.position[0] - runtime.traced_position[0], camera.position[1] - runtime.traced_position[1],
                                      camera.position[2] - runtime.traced_position[2]) > KEPT_MOVE_LIMIT;
  const bool stamped = runtime.timed && timing.disjoint && timing.stamps.back() && !timing.pending;
  if (stamped) {
    native->Begin(timing.disjoint.Get());
    native->End(timing.stamps[0].Get());
  }
  // After TRACE_PARTS' part (the stamp after it: the next).
  const auto part_done = [&](size_t part) {
    if (stamped) native->End(timing.stamps[part + 1].Get());
  };
  {
    const ComputeState kept(native);
    // The pieces' corners go to the helper as they are: it finds what is not finite, and the skies.
    if (runtime.captured_vertices != 0 && !in_pieces) {
      // Clip-space captures become world positions with the camera they were drawn with (this frame's).
      struct VertexConstants {
        std::array<uint32_t, 4> counts;
        std::array<float, 16> inverse_view_projection;
        std::array<uint32_t, 4> world_part;  // its place in the captured buffer
      };
      const VertexConstants constants = {
          .counts = {runtime.captured_vertices, dlaa_bridge::RT_TRANSFER_WIDTH, clip_captures ? 1u : 0u, world_first},
          .inverse_view_projection = (host.clip_relative ? camera.relative_inverse : camera.inverse_view_projection),
          .world_part = {WORLD_BASE, static_cast<uint32_t>(runtime.uv_scales.size()), static_cast<uint32_t>(runtime.world_uvs.size()), MAX_UV_SCALES - 1},
      };
      const UINT vertex_groups = (runtime.captured_vertices + 255) / 256;
      // Host::mask_uv_scales: the frame's masks at a moved UV at t2 / t3 (the game's views there put back).
      BoundSlots<ID3D11ShaderResourceView, 2> game_views;
      const bool scaled_masks = !runtime.uv_scales.empty() || !runtime.world_uvs.empty();
      if (scaled_masks) {
        if (!runtime.uv_scales.empty()) {
          const D3D11_BOX ranges = {.left = 0, .top = 0, .front = 0, .right = static_cast<UINT>(runtime.uv_scales.size() * sizeof(Runtime::UvScale)), .bottom = 1, .back = 1};
          native->UpdateSubresource(objects.uv_scale_ranges.Get(), 0, &ranges, runtime.uv_scales.data(), 0, 0);
        }
        native->CSGetShaderResources(2, 2, game_views.data());
        const std::array<ID3D11ShaderResourceView*, 2> scale_views = {objects.uv_scale_ranges_srv.Get(), objects.uv_scales_srv.Get()};
        native->CSSetShaderResources(2, 2, scale_views.data());
      }
      // Host::unreal: the still copies' masks at t4.
      ComPtr<ID3D11ShaderResourceView> game_world_view;
      if (!runtime.world_uvs.empty()) {
        const D3D11_BOX ranges = {.left = 0, .top = 0, .front = 0, .right = static_cast<UINT>(runtime.world_uvs.size() * sizeof(Runtime::UvScale)), .bottom = 1, .back = 1};
        native->UpdateSubresource(objects.unreal.uv_ranges.Get(), 0, &ranges, runtime.world_uvs.data(), 0, 0);
        native->CSGetShaderResources(4, 1, game_world_view.GetAddressOf());
        native->CSSetShaderResources(4, 1, objects.unreal.uv_ranges_srv.GetAddressOf());
      }
      Dispatch(native, objects.vertices_shader.Get(), {objects.captured_srv.Get(), objects.captured_uv_srv.Get()},
               {dlaa_bridge::bridge.rt_vertices.uav.Get(), nullptr}, &constants, sizeof(constants), std::min(vertex_groups, 65535u),
               (vertex_groups + 65534) / 65535);
      if (scaled_masks) {
        native->CSSetShaderResources(2, 2, game_views.data());
      }
      if (!runtime.world_uvs.empty()) {
        native->CSSetShaderResources(4, 1, game_world_view.GetAddressOf());
      }
      // Skies (rt_skies): the new static captures that hold the camera and are larger than the view reaches (the farther
      // of its near and far planes' centres; unbounded with an infinite far plane) or centred on it (domes the game
      // keeps around the camera: placed ones followed it, a circle of shadow under the camera, ATN 2026-10-28) go empty.
      const auto& inverse = camera.inverse_view_projection;
      float reach = 0.f;
      for (const float depth : {0.f, 1.f}) {
        const float w = (inverse[14] * depth) + inverse[15];
        if (std::abs(w) < 9.997584e-13f) {
          reach = std::numeric_limits<float>::max();
          break;
        }
        const float x = (((inverse[2] * depth) + inverse[3]) / w) - camera.position[0];
        const float y = (((inverse[6] * depth) + inverse[7]) / w) - camera.position[1];
        const float z = (((inverse[10] * depth) + inverse[11]) / w) - camera.position[2];
        reach = std::max(reach, std::sqrt((x * x) + (y * y) + (z * z)));
      }
      struct SkyConstants {
        std::array<uint32_t, 4> capture;
        std::array<float, 16> inverse_view_projection;
        std::array<float, 4> camera;
      };
      for (const auto& capture : runtime.captures) {
        // Not a world-space part in a clip-space game: rt_skies reads the captured buffer at the capture's place.
        if ((capture.flags & (dlaa_bridge::RT_TERRAIN | dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_FOLIAGE)) != 0 || (world_captures && capture.first_vertex >= world_first)) continue;
        const SkyConstants sky = {
            .capture = {capture.first_vertex, capture.vertex_count, clip_captures ? 1u : 0u, dlaa_bridge::RT_TRANSFER_WIDTH},
            .inverse_view_projection = camera.inverse_view_projection,
            .camera = {camera.position[0], camera.position[1], camera.position[2], reach},
        };
        Dispatch(native, objects.skies_shader.Get(), {objects.captured_srv.Get(), nullptr}, {dlaa_bridge::bridge.rt_vertices.uav.Get(), nullptr},
                 &sky, sizeof(sky), 1, 1);
      }
      if (!runtime.build_rows.empty() && objects.boxes_shader) {
        AskBoxes(native, camera);
      }
    }
    part_done(0);
    // Sprite soldiers' and far trees' captures (RT_SUN_ONLY) last, only the smoke's after them: the helper takes the dynamic captures' tail
    // for the instance that the sun's rays alone meet. One followed by a unit's draw or the terrain's capture (Warhammer III: both, every
    // frame) stayed among the units': its card stood in the ambient's, the lights' and the paths' rays too (a dark wedge at each tree's
    // foot), and which cards did changed with the frame's draw order (ATN's debug9: far tree shadows flicker).
    if (const auto sun_only = [](const dlaa_bridge::RtCapture& capture) { return (capture.flags & dlaa_bridge::RT_SUN_ONLY) != 0u; };
        !std::ranges::is_partitioned(runtime.captures, std::not_fn(sun_only))) {
      const auto order = [&](auto* of_captures) {
        std::remove_pointer_t<decltype(of_captures)> ordered;
        ordered.reserve(of_captures->size());
        for (const bool last : {false, true}) {
          for (size_t index = 0; index < runtime.captures.size(); ++index) {
            if (sun_only(runtime.captures[index]) == last) {
              ordered.push_back((*of_captures)[index]);
            }
          }
        }
        *of_captures = std::move(ordered);
      };
      order(&runtime.masks);
      order(&runtime.capture_rows);
#ifdef TWATTILA_HIT_MATERIALS
      // A new mesh's surface and corner values go with its capture. The lists end with the last capture that has some.
      rt_material::surfaces.capture_surfaces.resize(runtime.captures.size(), 0u);
      rt_material::surfaces.capture_values.resize(runtime.captures.size(), dlaa_bridge::RT_NO_CORNERS);
      order(&rt_material::surfaces.capture_surfaces);
      order(&rt_material::surfaces.capture_values);
#endif
      order(&runtime.captures);  // last: the others go by it
    }
    // For the fog's maps below: the rays' quads take the particles.
    const UINT smoke_particles = (runtime.particles_frame + 1 >= runtime.frame ? runtime.particles : 0);
    // Smoke Shadows: the lit particles streamed out since the last trace, those with opacity as quads facing the sun after
    // the captures (rt_smoke; its second dispatch empties the quads left): a capture whose particles dim the helper's sun rays,
    // or with the smoke's map in their place (RT_SMOKE_NOT_SUN) the torches', the paths' and the reflections' alone.
    // With the game's own picture of each particle, which the helper holds as it holds the masks (0 until it does: discs).
    const bool cards = objects.smoke_cards_shader && runtime.particle_stream.cards.ready;
    const UINT smoke_room = MAX_SMOKE_QUADS << (std::max(runtime.settings.smoke_quality, 1u) - 1u);
    const UINT smoke_quads = std::min(runtime.particles, smoke_room);
    // For the torches alone only while they shade by rays: the last trace asked it (Ray Reconstruction on, a torch in the view).
    const bool cards_for_rays = runtime.settings.smoke_cards && (runtime.di_frame + 1 == runtime.frame || SmokeInPaths(runtime.settings));
    uint32_t picture = HIT_TEXTURE_NONE;
    // Beside the pieces they lie alone from the front, in their own shared buffer or, where the helper does not read one that a shader wrote, in a
    // small shared texture (VertexRows).
    const bool smoke_wanted = (runtime.settings.smoke_shadows || (cards_for_rays && cards)) && smoke_quads != 0 && runtime.particles_frame + 1 >= runtime.frame
                              && runtime.captures.size() < dlaa_bridge::RT_CAPTURES;
    const uint32_t smoke_first = (in_pieces ? 0u : runtime.captured_vertices);
    const bool smoke_in_piece = in_pieces && pieces.SmokeGood();
    ID3D11UnorderedAccessView* const smoke_target = (smoke_wanted && smoke_in_piece) ? pieces.SmokeView(smoke_room * 6) : dlaa_bridge::bridge.rt_vertices.uav.Get();
    if (smoke_wanted && smoke_target != nullptr && smoke_first + (smoke_quads * 6) <= (in_pieces ? rt_pieces::SMOKE_CORNERS : MAX_VERTICES)) {
      if (in_pieces) dlaa_bridge::BeforePieceWrites(native);
      if (cards) {
        picture = hit_textures::pages.Use(runtime.particle_stream.cards.pictures.Get(), hit_textures::DEFINE_KEEP_TOP);
        if (!hit_textures::pages.Keep(picture)) {
          picture = HIT_TEXTURE_NONE;
        }
      }
      const auto smoke_pass = [&](UINT particles, UINT items) {
        const std::array<uint32_t, 6> smoke = {smoke_first, particles, dlaa_bridge::RT_TRANSFER_WIDTH, smoke_quads,
                                               std::bit_cast<uint32_t>(objects.smoke_least * RangeScale() * RangeScale()), picture};
        const auto& shaders = (smoke_in_piece ? std::tie(objects.smoke_piece_shader, objects.smoke_cards_piece_shader) : std::tie(objects.smoke_shader, objects.smoke_cards_shader));
        Dispatch(native, (cards ? std::get<1>(shaders) : std::get<0>(shaders)).Get(),
                 {runtime.particle_stream.srv.Get(), dlaa_bridge::bridge.rt_sun.srv.Get(), (cards ? runtime.particle_stream.cards.srv.Get() : nullptr)},
                 {smoke_target, objects.smoke_quads_uav.Get()}, smoke.data(), sizeof(smoke), (items + 63) / 64, 1);
      };
      constexpr std::array<UINT, 4> NO_QUADS = {};
      // Past the room the smallest shadows give way: the first come took it, and which came first changes each frame (ATN
      // 2026-11-03: 70-84 K wanted a quad under volleys, burning houses' shadows pulsed).
      D3D11_MAPPED_SUBRESOURCE quads_read = {};
      if (objects.smoke_read_waiting && SUCCEEDED(native->Map(objects.smoke_quads_read.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &quads_read))) {
        const uint32_t wanted = static_cast<const uint32_t*>(quads_read.pData)[0];
        // The game's other rule for a lit particle's light: the rays light those by the first (dlaa_helper/rt_smoke_lit.hlsli).
        if (const uint32_t others = static_cast<const uint32_t*>(quads_read.pData)[1]; others != 0 && !std::exchange(objects.other_smoke_said, true)) {
          renodx::utils::log::i(std::format("[Total War] Smoke: {} of {} particles are lit by the game's older rule, in the paths and reflections by its usual one.", others, wanted));
        }
        native->Unmap(objects.smoke_quads_read.Get(), 0);
        objects.smoke_read_waiting = false;
        runtime.costs.most_smoke_quads = std::max(runtime.costs.most_smoke_quads, wanted);
        const float room = static_cast<float>(smoke_room) * 0.875f;
        if (static_cast<float>(wanted) > room) {
          objects.smoke_least *= std::min(std::sqrt(static_cast<float>(wanted) / room), 1.5f);
        } else if (static_cast<float>(wanted) < room * 0.75f) {
          objects.smoke_least = std::max(objects.smoke_least * 0.98f, SMOKE_LEAST);
        }
      }
      native->ClearUnorderedAccessViewUint(objects.smoke_quads_uav.Get(), NO_QUADS.data());
      // The particles' behaviours at b3 for rt_smoke's diffuse slice 1 / 7 test (smoke_slices.hlsli), the cards' own tables behind
      // them (smoke_card.hlsli b4 to b6); the game's put back after both passes (both declare them), as FlushBatch puts back its b2-b3.
      const std::array<ID3D11Buffer*, 4> tables = {runtime.particle_stream.behaviours.Get(), runtime.particle_stream.cards.translation.Get(),
                                                   runtime.particle_stream.cards.legacy.Get(), runtime.particle_stream.cards.lighting.Get()};
      const UINT table_count = (cards ? static_cast<UINT>(tables.size()) : 1u);
      BoundSlots<ID3D11Buffer, 4> game_tables;
      native->CSGetConstantBuffers(3, table_count, game_tables.data());
      native->CSSetConstantBuffers(3, table_count, tables.data());
      smoke_pass(runtime.particles, runtime.particles);
      smoke_pass(0, smoke_quads);
      native->CSSetConstantBuffers(3, table_count, game_tables.data());
      if (!objects.smoke_read_waiting) {
        native->CopyResource(objects.smoke_quads_read.Get(), objects.smoke_quads.Get());
        objects.smoke_read_waiting = true;
      }
      runtime.captures.push_back({.key = SMOKE_KEY, .first_vertex = smoke_first, .vertex_count = smoke_quads * 6,
                                  .flags = dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_SMOKE
                                           | (cards ? dlaa_bridge::RT_SMOKE_CARDS : 0u) | (runtime.settings.smoke_shadows ? 0u : dlaa_bridge::RT_SMOKE_NOT_SUN)});
      runtime.masks.emplace_back();
      runtime.capture_rows.push_back(dlaa_bridge::RT_NO_ROWS);
      runtime.captured_vertices += smoke_quads * 6;
      runtime.dynamic_vertices += smoke_quads * 6;
      runtime.capture_corners += smoke_quads * 6;
      // The smoke's maps (its own, the fog's) read the particles after the trace.
      if (runtime.settings.smoke_shadows) {
        runtime.particles = 0;
      }
    }
    if (cards_for_rays && smoke_quads != 0) {
      const uint32_t state = (!cards ? 0u : (picture == HIT_TEXTURE_NONE ? 1u : 2u));
      if ((objects.smoke_cards_said & (1u << state)) == 0u) {
        objects.smoke_cards_said |= 1u << state;
        constexpr std::array<std::string_view, 3> STATES = {"no cards from this stream", "on, no picture yet: round puffs", "on"};
        renodx::utils::log::i(std::format("[Total War] Smoke on torch light and in the paths and reflections: {}.", STATES[state]));
      }
    }
    if (host.object_engine != nullptr) {
      object_places::TakeReadbacks(native);
      PlaceObjects(native, camera, kept_cut);
    }
    part_done(1);
    // No fog draw in the last frame (another battle's weather, no reader any more): the fog's numbers end here, before the frame's
    // first request, so that no reader has to know their age. Never where the game has other numbers there (Warhammer III).
    if (runtime.fog_numbers_frame != UINT64_MAX && runtime.fog_numbers_frame + 1 < runtime.frame) {
      constexpr std::array<float, 4> NONE = {};
      constexpr D3D11_BOX MARK = {.left = 12, .top = 0, .front = 0, .right = 13, .bottom = 1, .back = 1};
      dlaa_bridge::BeforeSharedWrites(native);
      native->UpdateSubresource(dlaa_bridge::bridge.rt_sun.texture.Get(), 0, &MARK, NONE.data(), 16, 0);
      runtime.fog_numbers_frame = UINT64_MAX;
    }
    runtime.positions = {
        .inverse_view_projection = camera.pixel_offsets.value_or(camera.inverse_view_projection),
        .camera = {camera.position[0], camera.position[1], camera.position[2], 1.f},
        .size = {render_size[0], render_size[1], ((frame_history::campaign_frames.load(std::memory_order_relaxed) != 0 && host.campaign_sea_level) ? 1u : 0u),
                 (camera.pixel_offsets.has_value() ? POSITIONS_FROM_EYE : 0u) | (host.ground_lifted ? POSITIONS_GROUND_LIFTED : 0u)},
    };
    runtime.eye = {};
    runtime.faces_drawn = false;
    if (!host.positions_code.empty() && std::ranges::all_of(camera.position, [](float axis) { return std::isfinite(axis); })) {
      // For the depth from the far plane, z - 1, which float32 holds exactly [NV: the reversed depth of Donut's and RTXPT's
      // views]: clip z near 1 cancels the w row, and its own rounding moves the whole frame by up to a depth step.
      auto rows = frame_history::UploadedRowsFromEye(camera);
      for (size_t column = 0; column < 4; ++column) {
        rows[8 + column] -= rows[12 + column];
      }
      if (const auto inverse = frame_history::Inverse(rows)) {
        runtime.positions.inverse_view_projection = frame_history::Stored(*inverse);
        runtime.eye = runtime.positions.camera;
      }
    }
    if (runtime.eye[3] != 0.f || depth != nullptr) {
      dlaa_bridge::TakePlaces(static_cast<uint32_t>(runtime.frame));
    }
    if (runtime.eye[3] != 0.f) {
      const auto drawn = (host.drawn_surface != nullptr ? host.drawn_surface(native) : std::array<ComPtr<ID3D11ShaderResourceView>, 2>{});
      runtime.faces_drawn = drawn[1] != nullptr;
      // The game's targets off for it, as for WriteMotion's (anti_aliasing.hpp): what it reads may be among them.
      BoundSlots<ID3D11RenderTargetView, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
      ComPtr<ID3D11DepthStencilView> game_depth_target;
      native->OMGetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), game_depth_target.GetAddressOf());
      native->OMSetRenderTargets(0, nullptr, nullptr);
      Dispatch(native, objects.positions_eye_shader.Get(), {depth, drawn[0].Get(), drawn[1].Get()},
               {dlaa_bridge::bridge.rt_positions.uav.Get(), dlaa_bridge::bridge.rt_sun.uav.Get(), dlaa_bridge::bridge.rt_geo_normal.uav.Get()}, &runtime.positions,
               sizeof(runtime.positions), (render_size[0] + 7) / 8, (render_size[1] + 7) / 8);
      native->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), game_depth_target.Get());
    } else if (depth != nullptr) {
      Dispatch(native, objects.positions_shader.Get(), {depth, nullptr},
               {dlaa_bridge::bridge.rt_positions.uav.Get(), dlaa_bridge::bridge.rt_sun.uav.Get()}, &runtime.positions,
               sizeof(runtime.positions), (render_size[0] + 7) / 8, (render_size[1] + 7) / 8);
      // It writes no normals: the last frame's off, the helper takes the neighbours' plane.
      if (dlaa_bridge::bridge.rt_geo_normal.uav) {
        native->ClearUnorderedAccessViewUint(dlaa_bridge::bridge.rt_geo_normal.uav.Get(), std::array<UINT, 4>{}.data());
      }
    }
    // After rt_sun and the eye, which the maps are placed by.
    if (fog_smoke != nullptr && dlaa_bridge::bridge.rt_smoke_map.texture) {
      fog_smoke(native, {.particles = runtime.particle_stream.srv.Get(),
                         .behaviours = runtime.particle_stream.behaviours.Get(),
                         .cards = (runtime.particle_stream.cards.ready ? std::addressof(runtime.particle_stream.cards) : nullptr),
                         .count = smoke_particles,
                         .inverse_view_projection = camera.inverse_view_projection,
                         .camera = runtime.positions.camera,
                         .eye = runtime.eye});
    }
  }
  part_done(2);
  // Path-Traced Torch Light: the helper's RTXDI passes light the listed torches where many overlap (its DI request at
  // the host's first main-view light draw); only with a denoiser for them (TorchesDenoised) and the set's textures, and
  // while the host's light draws allow it.
  bool di_ask = false;
  // Real torches light surfaces that no torch of the view reaches too: the whole list is asked for without one. Every light of
  // this request and b9 take this one form, whatever became of the ask.
  const bool torch_real = TorchReal();
  const float torch_brightness = (torch_real ? runtime.settings.torch_brightness : 1.f);
  // The whole list (`all_lights`), or Smoke Light: every torch (light_history), past the range row and the 128; none with both off. The
  // place table and the request read this one list.
  auto& listed_lights = runtime.listed_lights;
  listed_lights.clear();
  for (const LocalLight& light : runtime.light_history.Lights() | std::views::take(dlaa_bridge::RT_LISTED_LIGHTS)) {
    listed_lights.push_back({.place = {light.light[0], light.light[1], light.light[2]},
                             .reach = light.light[3],
                             .colour = {light.colour[0] * torch_brightness, light.colour[1] * torch_brightness, light.colour[2] * torch_brightness},
                             .kind = static_cast<uint32_t>(light.falloff) | (torch_real ? dlaa_bridge::RT_LIGHT_REAL : 0u)});
  }
  // Without a place table no draw could tell whether the picker lights its torch: the list then goes to nobody but the smoke's store, and
  // both sides take the nearest 128, as without the list's mapping [NV: vk_gltf_renderer ec55fd4 shaders/shaderio.h:349-351: no photon
  // map, the smaller form that needs none; RTXPT LightsBaker.cpp:1047-1061: a pass missing, no light list on either side].
  bool whole_list = ListedWhole(runtime.settings);
  if (whole_list && runtime.settings.local_lights && runtime.settings.torch_di && host.torch_di_ask != nullptr && !listed_lights.empty()
      && dlaa_bridge::bridge.light_data != nullptr && TorchesDenoised() && dlaa_bridge::bridge.options.torch_di
      && !objects.light_table.Make(objects.device.Get(), host.light_table_code)) {
    if (static bool said = false; !std::exchange(said, true)) {
      renodx::utils::log::i("[Total War] No room for the whole list of torches: the nearest 128 alone.");
    }
    whole_list = false;
  }
  const bool listed = whole_list && !listed_lights.empty() && dlaa_bridge::bridge.light_data != nullptr;
  // The local lights: last frame's best within Torch and Fire Shadow Range, by NVIDIA's score [NV: her Godot fork 49a825d,
  // render_raytracing.cpp gather_lights :5443-5530]: luminance x reach^2 / distance^2 (0.1 m at least), a light behind the camera
  // down to BEHIND_CAMERA_PENALTY of it over BEHIND_CAMERA_BUFFER metres [NV: :5258-5267]; it still lights what is in view.
  runtime.lights.clear();
  runtime.light_colours.clear();
  runtime.light_kinds.clear();
  runtime.air_apart = false;
  runtime.air_brightest.clear();
  // Smoke Light's store and the fog march light the air in a frame without one torch drawn too: b9 brings their strength.
  if (runtime.settings.local_lights && dlaa_bridge::bridge.options.light_mask && (!runtime.lights_last.empty() || (torch_real && listed) || AirKeepsTorches(runtime.settings))) {
    const auto distance_squared = [&](const LocalLight& light) {
      const float x = light.light[0] - camera.position[0];
      const float y = light.light[1] - camera.position[1];
      const float z = light.light[2] - camera.position[2];
      return (x * x) + (y * y) + (z * z);
    };
    constexpr float BEHIND_CAMERA_PENALTY = 0.05f;
    constexpr float BEHIND_CAMERA_BUFFER = 20.f;
    const float behind_camera_buffer = BEHIND_CAMERA_BUFFER * RangeScale();
    const float least_distance_squared = 0.01f * RangeScale() * RangeScale();
    // The camera's forward: the clip w's row, whose length is the host's scale of its places (no length, no direction: none is behind).
    const std::array<float, 3> w_row = {camera.view_projection[12], camera.view_projection[13], camera.view_projection[14]};
    const float w_length = std::max(std::hypot(w_row[0], w_row[1], w_row[2]), std::numeric_limits<float>::min());
    const std::array<float, 3> forward = {w_row[0] / w_length, w_row[1] / w_length, w_row[2] / w_length};
    const auto score_of = [&](const LocalLight& light) {
      const float luminance = (light.colour[0] * 0.2126f) + (light.colour[1] * 0.7152f) + (light.colour[2] * 0.0722f);
      const float forward_depth = ((light.light[0] - camera.position[0]) * forward[0]) + ((light.light[1] - camera.position[1]) * forward[1])
                                  + ((light.light[2] - camera.position[2]) * forward[2]);
      const float in_front = std::clamp((forward_depth + behind_camera_buffer) / behind_camera_buffer, 0.f, 1.f);
      return luminance * light.light[3] * light.light[3] * std::lerp(BEHIND_CAMERA_PENALTY, 1.f, in_front)
             / std::max(distance_squared(light), least_distance_squared);
    };
    auto& candidates = runtime.lights_last;
    if (const float range = runtime.settings.light_range * RangeScale(); range > 0.f || !runtime.settings.torches_on_surfaces) {
      const auto past = [&](const LocalLight& light) { return !runtime.settings.torches_on_surfaces || distance_squared(light) > range * range; };
      runtime.air_apart = std::ranges::any_of(candidates, past);
      if (runtime.air_apart) {
        // The row chooses whose shadows the surfaces get; smoke and dust keep every torch's light [NV: RTX Remix's volume picks among all
        // active lights, dxvk-remix a437ee8 rtx_light_manager.cpp:853-874; dx12_forest_ray_tracing 86e32b7 has every light in the grid
        // its fog reads, scene_update_light_grid.comp.hlsl:89, :187]: without the store the frame's brightest that give light (rt_local_lights.hlsli
        // RtLocalLightAt).
        std::array<LocalLight, dlaa_bridge::RT_MAX_LIGHTS> brightest;
        const auto end = std::ranges::partial_sort_copy(candidates | std::views::filter([](const LocalLight& light) { return !light.shadows_only; }),
                                                        brightest, std::ranges::greater{}, score_of, score_of).out;
        LightConstants air = {};
        for (size_t index = 0; index < static_cast<size_t>(end - brightest.begin()); ++index) {
          const LocalLight& light = brightest[index];
          air[index] = light.light;
          air[dlaa_bridge::RT_ALL_LIGHTS + 1 + index] = {light.colour[0], light.colour[1], light.colour[2], static_cast<float>(light.falloff)};
          dlaa_bridge::RtLight& sent = runtime.air_brightest.emplace_back(dlaa_bridge::RtLight{
              .place = {light.light[0], light.light[1], light.light[2]}, .reach = light.light[3], .kind = static_cast<uint32_t>(light.falloff)});
          for (size_t channel = 0; channel < 3; ++channel) sent.colour[channel] = light.colour[channel] * torch_brightness;
        }
        air[dlaa_bridge::RT_ALL_LIGHTS] = {std::bit_cast<float>(static_cast<uint32_t>(end - brightest.begin())), runtime.settings.light_glow};
        native->UpdateSubresource(objects.air_light_constants.Get(), 0, nullptr, air.data(), 0, 0);
        std::erase_if(candidates, past);
      }
    }
    const size_t count = std::min<size_t>({candidates.size(), runtime.settings.light_count, dlaa_bridge::RT_ALL_LIGHTS});
    // Each light scored once, with its place. partial_sort's moves follow its comparisons alone, so the same lights land
    // in the same places, ties and NaN too. lights_last keeps its own order: a trace the helper does not take is not tried
    // again this frame (refused_frame).
    auto& ranks = runtime.light_ranks;
    ranks.resize(candidates.size());
    for (uint32_t index = 0; index < ranks.size(); ++index) {
      ranks[index] = {.score = score_of(candidates[index]), .index = index};
    }
    di_ask = (count != 0 || (torch_real && listed)) && runtime.settings.torch_di && TorchesDenoised() && dlaa_bridge::bridge.options.torch_di
             && host.torch_di_ask != nullptr && host.torch_di_ask(runtime.frame, torch_real);
    // With DI no stack of lights is parted (light_stacks.hpp): the next ones, up to twice the list, fill a left-out one's room.
    const size_t sorted = (di_ask ? std::min(count * 2, ranks.size()) : count);
    std::partial_sort(ranks.begin(), ranks.begin() + static_cast<ptrdiff_t>(sorted), ranks.end(),
                      [](const Runtime::LightRank& a, const Runtime::LightRank& b) { return a.score > b.score; });
    auto& picked = runtime.lights_picked;
    if (di_ask) {
      light_stacks::PickWhole(candidates | std::views::transform(&LocalLight::light),
                              ranks | std::views::take(sorted) | std::views::transform(&Runtime::LightRank::index), count,
                              &runtime.stack_workspace, &picked);
      di_ask = !picked.empty() || (torch_real && listed);  // empty: every stack larger than the list, or no torch in the view
    }
    if (!di_ask || picked.empty()) {
      const auto best = ranks | std::views::take(count) | std::views::transform(&Runtime::LightRank::index);
      picked.assign(best.begin(), best.end());
    }
    // The lights that give light first, each part in its order: the paths and the fog take the list's first 32, where a light for
    // its shadow alone kept a torch out.
    std::ranges::stable_partition(picked, [&](uint32_t index) { return !candidates[index].shadows_only; });
    // RENODX_TW_SQUARED_FALLOFF=1 (a test switch, for A/B runs against the helpers before bridge v32): every light's
    // falloff squared, the linear-falloff shaders' lights too.
    static const bool squared_falloff = [] {
      std::array<char, 2> value = {};
      return GetEnvironmentVariableA("RENODX_TW_SQUARED_FALLOFF", value.data(), static_cast<DWORD>(value.size())) == 1
             && value[0] == '1';
    }();
    // b9 (rt_local_lights.hlsli): positions and reach, the count, the glow (torch and fire light in fog and smoke), the
    // lit mask's first tile row (bridge v31) and what its words are (RT_LIGHT_WORDS_*), the colours with the falloff in w, the
    // real torches' brightness (the game's light shaders take their colour from the game) and radius.
    LightConstants constants = {};
    constants.back() = (torch_real ? RealLightRow() : std::array<float, 4>{});
    for (size_t index = 0; index < picked.size(); ++index) {
      const LocalLight& light = candidates[picked[index]];
      std::array<float, 4> colour = light.colour;
      if (torch_real) {
        for (float& channel : std::span(colour).first<3>()) channel *= torch_brightness;
      }
      if (light.shadows_only) {
        colour = {0.f, 0.f, 0.f, (0.2126f * colour[0]) + (0.7152f * colour[1]) + (0.0722f * colour[2])};
      }
      const uint8_t falloff = (squared_falloff ? dlaa_bridge::RT_LIGHT_SMOOTH : light.falloff);
      runtime.lights.push_back(light.light);
      runtime.light_colours.push_back(colour);
      runtime.light_kinds.push_back(falloff | (torch_real ? dlaa_bridge::RT_LIGHT_REAL : 0u) | (light.shadows_only ? dlaa_bridge::RT_LIGHT_SHADOW_ONLY : 0u));
      constants[index] = light.light;
      constants[dlaa_bridge::RT_ALL_LIGHTS + 1 + index] = {colour[0], colour[1], colour[2], static_cast<float>(falloff)};
    }
    // The whole list: the light shaders find their torch among those the helper gets (listed_lights: the same ones); the helper's
    // marker in the mask says whether its picks were from them (rt_local_lights.hlsli).
    const bool all_ask = di_ask && listed && objects.light_table.Make(objects.device.Get(), host.light_table_code);
    if (all_ask) {
      objects.light_table.Fill(native, listed_lights);
    }
    constants[dlaa_bridge::RT_ALL_LIGHTS] = {std::bit_cast<float>(static_cast<uint32_t>(picked.size())), runtime.settings.light_glow,
                                             std::bit_cast<float>(dlaa_bridge::bridge.rt_light_tile_row), std::bit_cast<float>((di_ask ? 2u : 0u) | (all_ask ? 4u : 0u)
                                                                  | ((torch_real && TorchShines()) ? LIGHT_WORDS_SHINE : 0u)
                                                                  | (torch_real ? LIGHT_WORDS_REAL : 0u))};
    native->UpdateSubresource(objects.light_constants.Get(), 0, nullptr, constants.data(), 0, 0);
  }
  const bool lights = !runtime.lights.empty();
  const bool lights_asked = lights || di_ask;  // real torches out of the view light the picture with no light of the 128
  const bool air_lights = lights_asked || runtime.air_apart || AirKeepsTorches(runtime.settings);
  // The last torch is gone, right behind a frame whose torches NRD cleaned: asked once more without one, before the Light Bounce, so that
  // the helper's light for them is dark in this frame and NRD hears that they changed. The game's torch draws know nothing of it.
  // The whole list may still hold torches out of the view: they light no pixel of it. Not with real ones, which do, nor with one past the range row
  // in the view: the helper would light the picture a second time beside the game's own draw.
  const bool last_torch = !di_ask && !lights && !(listed && (torch_real || runtime.air_apart)) && runtime.di_torch_frame + 1 == runtime.frame
                          && TorchPairAsked() && runtime.settings.local_lights && runtime.settings.torch_di && runtime.settings.light_bounce && runtime.bounce_scale == 1;
  // v16: the cluster sets this frame's compact draws need that the helper lacks.
  std::vector<dlaa_bridge::RtClusterSet> new_sets;
  std::vector<std::span<const uint8_t>> new_set_data;
  for (const uint64_t set_key : runtime.new_sets) {
    const auto& mesh = runtime.cluster_meshes.at(set_key);
    new_sets.push_back({.key = set_key, .vertices = mesh.vertices, .clusters = mesh.clusters, .triangles = mesh.triangles});
    new_set_data.emplace_back(mesh.data);
  }
  // Leaves or grass that the game blends from this frame on (SceneShader::blended_pixel_shaders) are drawn behind this trace and come with the
  // next: all of a mesh gone so, it is told as drawn once more, and the helper keeps its instances.
  for (const uint64_t key : runtime.blended_meshes_last) {
    if (const auto known = runtime.known.find(key); known != runtime.known.end() && !known->second.gone && known->second.frame + 1 == runtime.frame) {
      AddDrawn(key);
    }
  }
  runtime.blended_meshes_last.swap(runtime.blended_meshes);
  // A mesh whose instances this frame all went in: as many as last frame's (its draws after the trace are not in yet), or
  // fewer of a mesh the last frame drew wholly before its trace. Fewer never counted: while the camera zoomed, a level of
  // detail losing its places to the next kept its copies there beside the new ones, twice the grass in the sun's rays
  // until the count stood still (ATN's debug41: blades' shadows dark for half a second after a zoom).
  // Leaves and grass that the game may blend: by the camera instead, however many they are. One that comes nearer than the game's distance for
  // it stands in no list of this frame (last frame it was drawn before the trace, now it is behind this one), and no count tells: others of its
  // mesh come into view in the same frame. The game measures from the camera's place alone, so none crosses while that stands, whatever the zoom,
  // and last frame's draws behind the trace with this frame's before it are all of them, if last frame had a trace. [OURS: a scene with the frame's
  // own blended draws in it, as NVIDIA's Godot path tracing has, knows no such frame; ours come one late (Capture).]
  const bool none_crossed = (runtime.traced_frame + 1 == runtime.frame || runtime.uncounted_frame + 1 == runtime.frame) && camera.position == runtime.traced_position;
  for (dlaa_bridge::RtPlacement& placement : runtime.placements) {
    const auto known = runtime.known.find(placement.key);
    if (known == runtime.known.end() || known->second.counted_frame != runtime.frame) continue;
    Runtime::Known& seen = known->second;
    const bool all_drawn = (seen.may_blend ? none_crossed : (seen.instances >= seen.last_instances || seen.drawn_before_trace));
    if (seen.placed >= seen.instances && all_drawn) {
      placement.flags |= dlaa_bridge::RT_PLACE_WHOLE;
    }
    seen.traced_frame = runtime.frame;
    seen.traced_instances = seen.instances;
  }
  // This frame's guides before the request, at every anti-aliasing method (d_r1994 4.2 step 0).
  const bool nrd = NrdAsked(runtime.settings);
  const bool reconstructed = ReconstructionExpected(runtime.settings);
  const bool built_in_soft_sun = BuiltInSoftSun(runtime.settings, reconstructed);
  const bool torches_from_tiles = TilesPickTorches(runtime.settings);
  if (TraceTakesGuides(runtime.settings, nrd, reconstructed) && host.trace_guides != nullptr && depth != nullptr) {
    host.trace_guides(native, depth);
  }
  if (host.record_surface != nullptr && depth != nullptr) {
    host.record_surface(native, depth);
  }
  pass_dump::TraceFrame(runtime.frame);
  if (runtime.settings.torch_di && depth != nullptr) {
    depth->GetResource(runtime.trace_depth.ReleaseAndGetAddressOf());
  }
  const bool unified_ask = UnifiedAsked();
  // The last Light Bounce request's answer, before this frame's requests: the unified mode's or the Light Bounce's alone.
  const bool pt_ask = unified_ask || runtime.settings.bounce_pt;
  // By the last request too: its answer comes after the row is turned off.
  const char* const pt_name = ((runtime.settings.bounce_pt || runtime.bounce_pt_ask_frame != UINT64_MAX) ? "Light Bounce (ReSTIR PT)" : "Unified Path Tracing (ReSTIR PT)");
  const uint32_t unified_answer = (pt_ask ? std::atomic_ref(dlaa_bridge::bridge.shared->rt_di_ok).load(std::memory_order_acquire) : 0u);
  const bool unified_runs = (unified_answer & dlaa_bridge::RT_DI_OK_UNIFIED_PATHS) != 0u;
  runtime.unified_no_room = (unified_answer & dlaa_bridge::RT_DI_OK_UNIFIED_NO_ROOM) != 0u;
  runtime.unified_paused = (unified_answer & dlaa_bridge::RT_DI_OK_UNIFIED_PAUSED) != 0u;
  runtime.unified_never = (unified_answer & dlaa_bridge::RT_DI_OK_UNIFIED_NEVER) != 0u;
  if (unified_runs != std::exchange(runtime.unified_runs, unified_runs)) {
    renodx::utils::log::i("[Total War] ", pt_name, ": ", (unified_runs ? "running." : "not running."));
    runtime.unified_late_logged = !unified_runs;
  }
  if (!pt_ask) {
    runtime.unified_ready_tick = 0;
    runtime.unified_late_logged = false;
  } else if (unified_runs) {
    runtime.unified_ready_tick = GetTickCount64();
  } else if (runtime.unified_ready_tick == 0) {
    runtime.unified_ready_tick = GetTickCount64() + UNIFIED_READY_MS;
  } else if (!runtime.unified_late_logged && GetTickCount64() >= runtime.unified_ready_tick) {
    renodx::utils::log::w(std::format("[Total War] {}: not running {} s after it was chosen, path tracing goes on without it.", pt_name,
                                      UNIFIED_READY_MS / 1000));
    runtime.unified_late_logged = true;
  }
  // The Light Bounce alone, and the whole mode with NRD. Under Ray Reconstruction every pixel is its own rule (RayTracedLightBouncePerPixel).
  const bool pt_at_every_pixel = runtime.settings.bounce_pt || (unified_ask && !dlaa_bridge::bridge.reconstructing);
  if (!pt_at_every_pixel) {
    runtime.bounce_pt_until = 0;
    bounce_pt_full.store(true, std::memory_order_relaxed);
  } else {
    const uint64_t now = GetTickCount64();
    const std::array<uint32_t, 4> form = {render_size[0], render_size[1], runtime.settings.unified_quality, runtime.settings.ray_reconstruction ? 1u : 0u};
    const bool made = (unified_answer & dlaa_bridge::RT_DI_OK_UNIFIED_MADE) != 0u;
    if (runtime.unified_paused || runtime.unified_never) {  // in every answer until the game restarts, or until a new helper makes them
      runtime.bounce_pt_late = true;
      runtime.bounce_pt_until = now + UNIFIED_READY_MS;
      bounce_pt_full.store(false, std::memory_order_relaxed);
    } else if (runtime.bounce_pt_until == 0 || runtime.scene_gone || runtime.bounce_pt_form != form) {
      // Chosen again, a new scene, or it needs another amount of memory: asked at every pixel once more.
      runtime.bounce_pt_form = form;
      runtime.bounce_pt_full_asks = 0;
      runtime.bounce_pt_until = now + UNIFIED_READY_MS;
      bounce_pt_full.store(true, std::memory_order_relaxed);
    } else if (unified_runs) {  // also later than it was waited for, at a row of Full: its rows and torches with it
      runtime.bounce_pt_until = now + UNIFIED_READY_MS;
      bounce_pt_full.store(true, std::memory_order_relaxed);
    } else if (now - runtime.bounce_pt_tick > 1000) {  // a menu stood between
      runtime.bounce_pt_until = now + UNIFIED_READY_MS;
    } else if ((runtime.bounce_pt_short && !runtime.unified_no_room) || (runtime.bounce_pt_late && made)) {
      // The helper sees room, or its pipelines came after all: asked at every pixel once more.
      runtime.bounce_pt_short = false;
      runtime.bounce_pt_late = false;
      runtime.bounce_pt_full_asks = 0;
      runtime.bounce_pt_until = now + UNIFIED_READY_MS;
      bounce_pt_full.store(true, std::memory_order_relaxed);
    } else if (runtime.bounce_pt_full_asks >= BOUNCE_PT_ANSWER_FRAMES
               && (runtime.unified_no_room || (runtime.settings.bounce_pt && now >= runtime.bounce_pt_until))) {
      // The whole mode not by time: its pipelines may still come, and the helper says when they never will.
      if (bounce_pt_full.exchange(false, std::memory_order_relaxed)) {
        runtime.bounce_pt_short = runtime.unified_no_room;
        runtime.bounce_pt_late = !runtime.unified_no_room && !made;
        const char* const reason = (runtime.unified_no_room ? "too little free video memory" : (runtime.bounce_pt_late ? "its pipelines are not ready yet" : "it does not run"));
        renodx::utils::log::w("[Total War] ", pt_name, ": ", reason, ", the Light Bounce goes on at its own resolution.");
      }
    }
    runtime.bounce_pt_tick = now;
  }
  // The sun in the torches' memory: only where the unified mode ran last (a card without room for it, or one paused after a reset, has a
  // hybrid frame). Where torches of the list are there and did not ask, neither does the sun: b9 would tell the game's light shaders of a
  // mask the helper leaves empty.
  const bool sun_wanted = SunInMemory() && unified_ask && runtime.unified_runs && runtime.settings.sun_shadows
                          && runtime.settings.torch_di && dlaa_bridge::bridge.reconstructing && dlaa_bridge::bridge.options.torch_di
                          && dlaa_bridge::bridge.options.sun_share && host.torch_sun_ask != nullptr && host.torch_sun_ask(runtime.frame);
  const bool sun_ask = sun_wanted && (di_ask || (runtime.lights.empty() && !(torch_real && listed)));
  const bool di_nrd = (di_ask || last_torch) && TorchPairAsked();
  // NRD's Light Bounce below the render size in SH mode, resolved at each pixel's own normal ("must-have" there [NV: NRD
  // README.md:657], at Full its NORMAL mode as the sample's default): the paths' alone, with the G-buffer's normals, while the
  // helper says it could (its answer to the last requests: with rows it could not, the texels' grid and its passes).
  runtime.bounce_sh_asked = resolved_bounce_shown && dlaa_bridge::bridge.nrd_bounce && runtime.settings.path_tracing && runtime.bounce_scale > 1
                            && host.guides_written != nullptr && host.guides_written() && dlaa_bridge::bridge.shared != nullptr
                            && (dlaa_bridge::bridge.shared->rt_nrd_off & dlaa_bridge::RT_NRD_OFF_BOUNCE_SH) == 0;
  std::vector<uint32_t> mask_words(runtime.masks.size());
  std::vector<float> mask_cutoffs(runtime.masks.size());
  std::ranges::transform(runtime.masks, mask_words.begin(), &Mask::word);
  std::ranges::transform(runtime.masks, mask_cutoffs.begin(), &Mask::cutoff);
  // Torch light for smoke into the set's arrays, made for this render size (Configure). In every frame: after the last torch the
  // store's light fades [NV: RTX Remix's volume pass always runs, dxvk-remix a437ee8 rtx_global_volumetrics.cpp:869-871].
  std::array<uint32_t, 3> smoke_light_cells = dlaa_bridge::VolumeCells(std::max(runtime.settings.smoke_light, dlaa_bridge::RT_VOLUME_LOW),
                                                                       render_size[0], render_size[1]);
  const bool smoke_light_ask = StoresSmokeLight(runtime.settings) && runtime.eye[3] != 0.f
                               && objects.smoke_light_constants && dlaa_bridge::bridge.rt_volume_light[0].texture
                               && dlaa_bridge::bridge.light_data != nullptr  // no room for the list: the store would lack torches b9 has
                               && dlaa_bridge::bridge.options.volume_cells == smoke_light_cells;
  // The sun's share at the same points, in every frame with its rays [NV: the same, :869-871]: beside the torches (or in their arrays without
  // them: no room for their list), or in a store of its own, whose cells the set gave it.
  const bool smoke_sun_alone = dlaa_bridge::bridge.options.volume_sun && dlaa_bridge::bridge.rt_volume_light[0].texture;
  if (smoke_sun_alone) {
    D3D11_TEXTURE2D_DESC desc = {};
    dlaa_bridge::bridge.rt_volume_light[0].texture->GetDesc(&desc);
    smoke_light_cells = {desc.Width, desc.Height, desc.ArraySize};
  }
  const bool smoke_sun_ask = StoresSmokeSun(runtime.settings) && runtime.eye[3] != 0.f && objects.smoke_light_constants
                             && dlaa_bridge::bridge.rt_volume_light[0].texture
                             && (smoke_sun_alone || dlaa_bridge::bridge.options.volume_cells == smoke_light_cells);
  const bool fog_march_ask = runtime.settings.fog_shadows && runtime.settings.fog_light && runtime.eye[3] != 0.f && objects.smoke_light_constants
                             && dlaa_bridge::bridge.rt_fog_march.texture;
  const std::array<float, 2> jitter = {camera.jitter_clip[0] * 0.5f * static_cast<float>(render_size[0]),
                                       camera.jitter_clip[1] * -0.5f * static_cast<float>(render_size[1])};
  runtime.drawn_jitter = {};
  if (runtime.eye[3] != 0.f) {
    // Beside the jitter, what its float32 sum moved the rows' translation by (pixels x view depth).
    const auto drawn = frame_history::UploadedRowsFromEye(camera);
    const auto meant = frame_history::RowsFromEye(camera.view_projection, camera.position);
    runtime.drawn_jitter = {jitter[0], jitter[1],
                            static_cast<float>((drawn[3] - meant[3] - (camera.jitter_clip[0] * meant[15])) * render_size[0] * 0.5),
                            static_cast<float>((drawn[7] - meant[7] - (camera.jitter_clip[1] * meant[15])) * render_size[1] * -0.5)};
  }
#ifdef TWATTILA_HIT_MATERIALS
  if (host.take_ground != nullptr) {
    host.take_ground(native);
  }
  // One captured whole later in the frame brings its own.
  std::erase_if(rt_material::surfaces.added_corners, [](const dlaa_bridge::RtAddedCorners& added) { return runtime.captured_keys.contains(added.key); });
#endif
  NameGroundOutOfView(camera.position);
  float grass_range = runtime.settings.grass_range * RangeScale();
  if (GrassInEveryRay(runtime.settings)) {
    // What the game draws flat stays out of the rays that would meet it now. The game counts the map's units, on the campaign map too.
    const float grass_end = host.grass_end();
    grass_range = ((grass_range > 0.f) ? std::min(grass_range, grass_end) : grass_end);
  }
  const dlaa_bridge::TraceRequest request = {
      .flags = (runtime.settings.sun_shadows ? dlaa_bridge::RT_SUN_SHADOWS : 0u)
               | (runtime.settings.ambient_occlusion ? dlaa_bridge::RT_AMBIENT_OCCLUSION : 0u)
               // Half with Quarter's bit: older helpers ignore RT_SCENE_AO_HALF and run Quarter [OURS-11].
               | ((runtime.settings.ambient_quarter || runtime.settings.ambient_half) ? dlaa_bridge::RT_AMBIENT_QUARTER : 0u)
               | ((lights_asked || sun_ask || last_torch) ? dlaa_bridge::RT_LOCAL_LIGHTS : 0u)  // the sun's memory stands on the lights' mask
               | ((runtime.settings.coloured_shadows && dlaa_bridge::bridge.options.tint) ? (dlaa_bridge::RT_LEAF_LIGHT | dlaa_bridge::RT_COLOURED_SHADOWS) : 0u)
               | (runtime.settings.fog_shadows ? dlaa_bridge::RT_FOG_SHADOWS : 0u)
               | ((runtime.settings.fog_shadows && (lights || runtime.air_apart || (fog_march_ask && MarchesTorches(runtime.settings)))
                   && runtime.settings.light_glow > 0.f)
                      ? dlaa_bridge::RT_FOG_LIGHTS
                      : 0u)
               | (runtime.settings.micromaps ? dlaa_bridge::RT_MICROMAPS : 0u)
               | ((runtime.settings.micromaps && runtime.settings.gpu_micromaps) ? dlaa_bridge::RT_GPU_MICROMAPS : 0u)
               | (runtime.settings.sway_off_screen ? 0u : dlaa_bridge::RT_SWAY_IN_VIEW)
               | ((runtime.settings.micromaps && runtime.settings.fast_leaves) ? dlaa_bridge::RT_FAST_LEAVES : 0u)
               | (runtime.settings.light_importance ? dlaa_bridge::RT_LIGHT_IMPORTANCE : 0u)
               | (runtime.settings.light_steady ? dlaa_bridge::RT_LIGHT_STEADY : 0u)
               | (dlaa_bridge::bridge.reconstructing ? dlaa_bridge::RT_RECONSTRUCTED : 0u)
               | (nrd ? dlaa_bridge::RT_NRD : 0u)
               | (runtime.settings.start_past ? dlaa_bridge::RT_START_PAST : 0u)
               | (runtime.settings.one_at_a_place ? dlaa_bridge::RT_ONE_AT_A_PLACE : 0u)
               | (runtime.settings.scene_test == 4 ? dlaa_bridge::RT_NO_KEPT : 0u) | dlaa_bridge::RT_DRAWN_PLACED
               | (runtime.profile.file.is_open() ? dlaa_bridge::RT_PROFILE : 0u)
               | (runtime.settings.debug_log ? dlaa_bridge::RT_DETAILS : 0u)
               | (runtime.settings.smoke_shadows
                      ? (std::array<uint32_t, SMOKE_QUALITY_MAXIMUM + 1>{0u, 1u, 2u, 2u, 2u, 3u}[std::min(runtime.settings.smoke_quality, SMOKE_QUALITY_MAXIMUM)]
                         << dlaa_bridge::RT_SMOKE_QUALITY_SHIFT)
                      : 0u),
      .kept_frames = (runtime.scene_gone ? 1u : runtime.kept_frames),
      .room_cut = runtime.room_cut,
#if defined(RENODX_TW_TRACED_GI_FORM)
      // The paths' first ray ends at the smaller of the bounce's reach and this one (rt_path.hlsli FirstRange): with no AO of its own the
      // request carries the bounce's, or a hidden AO Range would cut the bounce and let the sky in behind it.
      .ambient_range = ((runtime.settings.path_ambient && !runtime.settings.ambient_occlusion) ? runtime.settings.light_bounce_range
                                                                                               : runtime.settings.ambient_range) * RangeScale(),
#else
      .ambient_range = runtime.settings.ambient_range * RangeScale(),
#endif
      .ambient_rays = runtime.settings.ambient_rays,
      // A set's first traced frame under Ray Reconstruction carries neither its bit nor NRD's (NrdAsked): hard shadows there, or the helper
      // would make SIGMA for that one frame (334 MiB at 2160 lines, kept for 120 frames, its pipelines made inside the request).
      .sun_softness = ((reconstructed && !dlaa_bridge::bridge.reconstructing) ? 0.f : runtime.settings.sun_softness),
      .frame = static_cast<uint32_t>(runtime.frame),
      .width = render_size[0],
      .height = render_size[1],
      .captures = runtime.captures,
      .slices = mask_words,
      .cutoffs = mask_cutoffs,
      .capture_rows = runtime.capture_rows,
      .drawn = runtime.drawn,
      .lights = runtime.lights,
      .light_colours = runtime.light_colours,
      .light_kinds = runtime.light_kinds,
      .view_projection = camera.view_projection,
      .jitter = jitter,
      .eye = runtime.eye,
      .drawn_jitter = runtime.drawn_jitter,
      .placements = runtime.placements,
      .compact = runtime.compact,
      .compact_cutoffs = runtime.compact_cutoffs,
      .compact_rows = runtime.compact_rows,
      .new_sets = new_sets,
      .new_set_data = new_set_data,
      .light_size = runtime.settings.light_size * RangeScale(),
      .shadow_rays = runtime.settings.shadow_rays,
      .sway_range = runtime.settings.sway_range * RangeScale() * (runtime.settings.trees_sway ? -1.f : 1.f),
      .grass_shadow_range = runtime.settings.grass_shadow_range * RangeScale(),
      .grass_range = grass_range,
      .grass_fade = ((runtime.settings.grass_range > 0.f) ? runtime.settings.grass_fade : 0.f),  // with the range at 0 its row is hidden
      .units_range = runtime.settings.units_range * FigureScale(),
      // RT_SCENE_GRASS_NEAREST_BLOCKER: helpers from before 12-29 take the first blade without it.
      .scene_flags = (runtime.settings.smoke_fast_build ? dlaa_bridge::RT_SCENE_SMOKE_FAST_BUILD : 0u)
                     | (runtime.settings.tlas_fast_build ? dlaa_bridge::RT_SCENE_TLAS_FAST_BUILD : 0u)
                     | dlaa_bridge::RT_SCENE_GRASS_NEAREST_BLOCKER
                     | (GrassInEveryRay(runtime.settings) ? dlaa_bridge::RT_SCENE_GRASS_EVERY_RAY : 0u)
                     | (runtime.settings.faster_ao ? 0u : dlaa_bridge::RT_SCENE_AO_HIT_DISTANCE)
                     | (runtime.settings.ambient_half ? dlaa_bridge::RT_SCENE_AO_HALF : 0u)
                     | (((runtime.settings.ambient_half || AoTakesNormal(runtime.settings, reconstructed) || nrd || built_in_soft_sun || torches_from_tiles || runtime.settings.sun_through_sheets) && (host.trace_guides != nullptr || host.guides_before_trace) && host.guides_written()) ? dlaa_bridge::RT_SCENE_AO_GUIDES : 0u)
                     // Only where the game's own shadow map casts nothing on the sun draws of this frame (rt_scene.hpp CastersSkipped: a map it knows; none
                     // with the in-game shadows off): in it cloth shadows its own other side whole. [OURS OP-588: that look-up is the game's compiled code
                     // and can not be moved to the sun's side; NVIDIA's path tracers trace every shadow and need no such rule.]
                     | ((runtime.settings.sun_through_sheets && !runtime.masks_wait
                         && ((shadow_map.load(std::memory_order_relaxed) != 0 && runtime.map_named_frame != runtime.frame) || runtime.sun_shadowless)
                         && runtime.occlusion_frame + 1 >= runtime.frame && host.guides_written()) ? dlaa_bridge::RT_SCENE_SUN_SHEETS : 0u)
                     | (runtime.settings.ambient_nrd_range ? dlaa_bridge::RT_SCENE_AO_NRD_RANGE : 0u)
                     | (runtime.bounce_sh_asked ? dlaa_bridge::RT_SCENE_BOUNCE_SH : 0u)
                     | (runtime.settings.river_real_water ? dlaa_bridge::RT_SCENE_RIVER_REAL_WATER : 0u)
                     | (runtime.settings.nrd_exact ? dlaa_bridge::RT_SCENE_NRD_EXACT : 0u)
                     | (runtime.settings.path_tracing ? dlaa_bridge::RT_SCENE_PATHS_FOLLOW : 0u)
                     | ((runtime.settings.sprite_every_ray && runtime.faces_drawn) ? dlaa_bridge::RT_SCENE_SPRITES_EVERY_RAY : 0u)
                     | ((runtime.keep_seen && (host.moving_indexed != nullptr || host.unreal != nullptr || host.object_engine != nullptr)) ? dlaa_bridge::RT_SCENE_OWN_MOTION : 0u)
                     | (kept_cut ? dlaa_bridge::RT_SCENE_CAMERA_CUT : 0u)
                     | (camera_cut::untold_cut.load(std::memory_order_relaxed) ? dlaa_bridge::RT_SCENE_RESET : 0u)
                     | (runtime.settings.far_tree_species ? dlaa_bridge::RT_SCENE_CARDS : 0u)
                     // Whether anything needs it now or not: the helper gives the scene back at once for a row that is off, after 600 frames
                     // for one that nobody asks.
                     | ((runtime.settings.keep_last_scene && host.torch_di_ask != nullptr) ? dlaa_bridge::RT_SCENE_KEEP_LAST : 0u)
                     | (runtime.settings.ray_regeneration ? dlaa_bridge::RT_SCENE_RAY_REGENERATION : 0u),
      .lobe_guide = runtime.settings.ray_regeneration && host.lobe_roughness_guide,
      // At every camera cut the torch light's history, ReSTIR PT's, the denoisers' and SHaRC's cache start again [NV: DLSS Programming Guide
      // 310.9.16 3.13; dxvk-remix rtx_context.cpp:423, :444]; a new battle's scene empties the cache by itself.
      .di_flags = ((di_ask || sun_ask || last_torch) ? (dlaa_bridge::RT_DI_LIGHTS | (runtime.settings.torch_quality << dlaa_bridge::RT_DI_TORCH_QUALITY_SHIFT)
                                                          | ((runtime.settings.unified && (unified_ask || UnifiedExpected()))
                                                                 ? 0u : (runtime.settings.torch_lists << dlaa_bridge::RT_DI_TORCH_LISTS_SHIFT)))
                                                       : 0u) | (sun_ask ? dlaa_bridge::RT_DI_SUN : 0u)
                  | (di_nrd ? dlaa_bridge::RT_DI_NRD : 0u)
                  | (unified_ask ? (dlaa_bridge::RT_DI_UNIFIED | (dlaa_bridge::bridge.reconstructing ? dlaa_bridge::RT_DI_UNIFIED_RR : 0u)) : 0u)
                  | (UnifiedExpected() ? dlaa_bridge::RT_DI_UNIFIED_EXPECTED : 0u)
                  | (smoke_light_ask ? dlaa_bridge::RT_DI_LIGHT_VOLUME_SMOKE : 0u) | (fog_march_ask ? dlaa_bridge::RT_DI_LIGHT_VOLUME : 0u)
                  | (smoke_sun_ask ? dlaa_bridge::RT_DI_LIGHT_VOLUME_SUN : 0u)
                  | (camera_cut::untold_cut.load(std::memory_order_relaxed) ? dlaa_bridge::RT_DI_RESET : 0u),
      .all_lights = listed_lights,
      .lights_for_smoke = !whole_list,
      .middle_grey = middle_grey::latest.load(std::memory_order_relaxed),
      // The march's light cells take Smoke Light's step too, High where that is Simple.
      .volume_quality = (runtime.settings.smoke_light != 0) ? runtime.settings.smoke_light : (fog_march_ask ? dlaa_bridge::RT_VOLUME_HIGH : 0u),
      .air_lights = runtime.air_brightest,
      // rt_smoke_light.hlsli SMOKE_TORCH_LEVEL, or 1 / (4 pi), as the lit particles' own shaders pick it.
      .smoke_torch_light = (runtime.settings.strong_smoke_torches ? 0.886226925f : 0.0795774683f) * runtime.settings.light_glow,
      .smoke_brightness = runtime.settings.smoke_brightness,
      .placement_bodies = runtime.placement_bodies,
      .capture_bodies = runtime.capture_bodies,
      .compact_bodies = runtime.compact_bodies,
      .bodies_frame = runtime.bodies_frame,
#ifdef TWATTILA_HIT_MATERIALS
      .materials = rt_material::surfaces.Request(),
      .smooth_edges = runtime.settings.smooth_edges | (rt_material::surfaces.CornersAlone() ? dlaa_bridge::RT_SMOOTH_EDGES_CORNERS_ALONE : 0u),
#endif
  };
  part_done(3);
  // Before the pages: a tree's pictures made here go with them.
  if (runtime.settings.far_tree_species) {
    runtime.trees.details = runtime.settings.debug_log;
    runtime.trees.Send(runtime.objects.device.Get());
  }
  // The frame's first request that traces: the wait its pages need is the one that request makes anyway.
  hit_textures::pages.Write(native);
  const bool pieces_untold = PiecesUntold();  // before the request, which brings the word
  const bool traced = dlaa_bridge::TraceScene(native, request);
  if (traced && in_pieces) pieces.Turn();
  bodies_wanted.store(traced && dlaa_bridge::bridge.rt_bodies.uav && dlaa_bridge::bridge.shared != nullptr
                          && (std::atomic_ref(dlaa_bridge::bridge.shared->rt_di_ok).load(std::memory_order_acquire) & dlaa_bridge::RT_DI_OK_BODIES) != 0,
                      std::memory_order_relaxed);
  // The first requests of the helper's scene bring the masks: they are traced (the pages and the scene go with them), the game's own
  // light stays on screen, and every history starts at the first frame that counts [NV: PageWriter::MasksOnTheirWay]. A wait that
  // begins inside a frame starts with the next one: this one's AO and sun shadow maps were left out already (TracedLately). Those before
  // the helper's word on the shared pieces hold no draw at all: no wait of a new scene counts them.
  // The same until every mesh of a new scene is in its small form: rays through loose triangles cost many times as much [NV: donut
  // ApplicationBase.cpp:54-68, no RenderScene before everything is ready; RTXPT Sample.cpp:1543-1570, every BLAS before the first
  // picture]. Both at once, as hers: a mesh first drawn while the masks still come is waited for too. Once over it stays over: a new
  // kind of soldier later in the battle takes no rays away.
  const bool masks_wait = hit_textures::pages.MasksOnTheirWay();
  if (traced && runtime.sets_wait && !pieces_untold) {
    ++runtime.sets_wait_frames;
    // Not before the third request [OURS OP-476: her scene is whole from its file]: the first one's draws were captured before its answer told
    // that the helper takes compact draws (rt_compact_ok, there as TraceScene returns), and a battle's first requests can come before its
    // soldiers. Without compact draws (an older card or helper) none is ever on its way: open then. Whatever never gets its set holds
    // the rays back no longer than a mask does [OURS OP-345: its limit; NVIDIA waits without one].
    const bool ready = runtime.sets_wait_frames >= 3 && runtime.sets_on_way == 0 && !masks_wait;
    if (ready || runtime.sets_wait_frames >= hit_textures::PROBE_LISTS) {
      runtime.sets_wait = false;
      LARGE_INTEGER frequency;
      QueryPerformanceFrequency(&frequency);
      renodx::utils::log::i(std::format("[Total War] Ray tracing: the scene's meshes are {} after {} traced pictures: {} small forms, {} draws still as triangles, "
                                        "at most {:.1f} ms a picture on the game's thread to read them.",
                                        ready ? "ready" : "not all ready", runtime.sets_wait_frames,
                                        std::ranges::count_if(std::views::values(runtime.cluster_meshes), [](const auto& mesh) { return mesh.remap != nullptr; }),
                                        runtime.sets_on_way,
                                        static_cast<double>(std::max(runtime.set_main_worst, runtime.set_main_ticks)) * 1000.0 / static_cast<double>(frequency.QuadPart)));
    }
  }
  const bool counts = traced && !pieces_untold && ((!masks_wait && !runtime.sets_wait) || TracedLately());
  // The answer to this frame's request is still on its way: one of the last frames' stands for it, the torches' and the sun's each for itself
  // (dlaa_bridge.h RT_DI_LIGHT_VOLUME_SMOKE, _SUN).
  const auto answered = [&](uint32_t* last_written, uint32_t since) {
    const uint32_t written = std::atomic_ref(*last_written).load(std::memory_order_acquire);
    return written != 0 && request.frame - written <= std::min(dlaa_bridge::RT_VOLUME_ANSWER_FRAMES, request.frame - since);
  };
  // A set from before the torches became real ones, or the game's again, holds the other kind of light (state bit 32).
  if (std::exchange(runtime.smoke_torches_real, torch_real) != torch_real) {
    runtime.smoke_torches_since = request.frame;
  }
  const bool smoke_torches_there = counts && smoke_light_ask && answered(&dlaa_bridge::bridge.shared->rt_volume_frame, runtime.smoke_torches_since);
  const bool smoke_sun_there = counts && smoke_sun_ask && answered(&dlaa_bridge::bridge.shared->rt_volume_sun_frame, 0u);
  // The fog before a puff is lit out of the store where the fog behind it is (rt_smoke_fog.hlsli).
  const bool smoke_fog = runtime.settings.fog_shadows && (smoke_torches_there || smoke_sun_there);
  runtime.smoke_light_frame = ((smoke_torches_there || smoke_sun_there) ? runtime.frame : UINT64_MAX);
  runtime.fog_march_frame = ((counts && fog_march_ask) ? runtime.frame : UINT64_MAX);
  if (smoke_torches_there || smoke_sun_there || (counts && fog_march_ask)) {
    struct FogView {  // rt_smoke_light.hlsli and rt_fog.hlsli rt_fog_view
      std::array<uint32_t, 4> state;
      std::array<float, 4> grid;
      std::array<std::array<float, 4>, 3> rows;
      std::array<uint32_t, 4> cells;
      std::array<uint32_t, 4> size;
    };
    // The marched pixel in its block of 2 x 2, as rt_fog_march.hlsl takes it from the frame.
    FogView view = {.state = {(fog_march_ask ? 1u : 0u) | (smoke_torches_there ? 2u : 0u) | (smoke_sun_there ? 4u : 0u) | (smoke_sun_alone ? 8u : 0u) | (smoke_fog ? 16u : 0u)
                                  | ((smoke_torches_there && torch_real) ? 32u : 0u),
                              (((request.frame & 3u) + 1u) >> 1u) & 1u, request.frame & 1u, request.frame},
                    .size = {render_size[0], render_size[1], (render_size[0] + 1u) / 2u, (render_size[1] + 1u) / 2u}};
    static_assert(sizeof(view) == 112, "objects.smoke_light_constants' bytes");
    if (smoke_torches_there || smoke_sun_there) {
      view.grid = {dlaa_bridge::VolumeNear(request.view_projection.data()), dlaa_bridge::RT_VOLUME_RANGE, static_cast<float>(smoke_light_cells[2]),
                   1.f / static_cast<float>(smoke_light_cells[2])};
      view.cells = {smoke_light_cells[0], smoke_light_cells[1], smoke_light_cells[2], 0u};
      for (size_t row = 0; row < view.rows.size(); ++row) {
        std::copy_n(request.view_projection.begin() + ((row == 2) ? 12 : (row * 4)), 4, view.rows[row].begin());
      }
    }
    native->UpdateSubresource(objects.smoke_light_constants.Get(), 0, nullptr, &view, 0, 0);
  }
  if (traced) {
    camera_cut::untold_cut.store(!counts, std::memory_order_relaxed);
  }
  // The first picture with the rays' light after the wait: the upscaler's history holds the game's own light and starts again [NV: RTX
  // Remix a437ee8 rtx_context.cpp:941, :2024, :2029]. The helper's own reset (main.cpp rays_starting) came with the set's first trace,
  // whose picture was not used. Never is UINT64_MAX: 0 here.
  if (counts && runtime.uncounted_frame + 1 > runtime.traced_frame + 1) {
    dlaa_bridge::bridge.reset_next[dlaa_bridge::EVALUATE] = true;
  }
  const bool di_asked_before = runtime.di_frame + 1 == runtime.frame;
  const bool sun_asked_before = runtime.sun_ask_frame + 1 == runtime.frame;
  runtime.di_frame = ((counts && di_ask) ? runtime.frame : UINT64_MAX);
  runtime.sun_ask_frame = ((counts && sun_ask) ? runtime.frame : UINT64_MAX);
  runtime.di_nrd_frame = ((counts && di_nrd) ? runtime.frame : UINT64_MAX);
  runtime.di_torch_frame = (last_torch ? UINT64_MAX : runtime.di_nrd_frame);
  runtime.unified_ask_frame = ((counts && unified_ask) ? runtime.frame : UINT64_MAX);
  runtime.bounce_pt_ask_frame = ((counts && runtime.settings.bounce_pt) ? runtime.frame : UINT64_MAX);
  // This request's answer came with the last DI request's: whether that one ran the passes (logged at each change). Only where
  // this frame and the last both asked: a trace without torches in view clears the bit.
  if (di_ask && di_asked_before) {
    // The helper may be writing it for this request already (a steady request returns before its answer).
    const bool di_ok = traced
                       && (std::atomic_ref(dlaa_bridge::bridge.shared->rt_di_ok).load(std::memory_order_acquire)
                           & dlaa_bridge::RT_DI_OK_LIGHTS) != 0u;
    if (di_ok != std::exchange(runtime.di_ok, di_ok)) {
      renodx::utils::log::i(std::format("[Total War] Ray tracing: Path-Traced Torch Light {} in the helper.",
                                        (di_ok ? "runs" : "does not run")));
    }
  }
  if (sun_ask && sun_asked_before) {
    const bool sun_ok = traced
                        && (std::atomic_ref(dlaa_bridge::bridge.shared->rt_di_ok).load(std::memory_order_acquire)
                            & dlaa_bridge::RT_DI_OK_SUN) != 0u;
    if (sun_ok != std::exchange(runtime.sun_ok, sun_ok)) {
      renodx::utils::log::i("[Total War] Ray tracing: the sun ", (sun_ok ? "is" : "is not"), " one of Path-Traced Torch Light's lights in the helper.");
    }
  }
  // The address space's chain: a steady request returns before its answer (read at the next request).
  if (std::exchange(runtime.address_space_trace, false)) {
    renodx::utils::log::i(std::format("[Total War] Ray tracing: that frame's trace request returned (traced {}, its answer {}): {}.", traced ? 1 : 0,
                                      dlaa_bridge::bridge.pending ? "read at the next request" : "waited for", device_end::FreeAddressSpace()));
    runtime.address_space_present = runtime.frame + 2;
  }
  if (stamped) {
    native->End(timing.stamps.back().Get());
    native->End(timing.disjoint.Get());
    timing.pending = true;
    timing.frame = runtime.frame;
    ++objects.timing_next;
  }
  if (!counts) {
    runtime.refused_frame = runtime.frame;
    if (traced) {
      NotTraced(pieces_untold ? "the helper tests the shared pieces"
                : masks_wait  ? "the cut-outs' masks are on their way to the helper"
                              : "the meshes' small forms are being made");
    } else if (dlaa_bridge::TraceStarting()) {
      // The wait for the masks begins with the scene: its lists are not used up while the helper makes its programs.
      hit_textures::pages.NewScene();
      // One line for the whole start: each count of its programs would be a reason of its own.
      NotTraced("the helper did not trace: ray tracing starts");
    } else {
      NotTraced("the helper did not trace: " + dlaa_bridge::TraceStatus());
    }
  }
  runtime.lights_traced = counts && lights_asked;
  runtime.air_lights = counts && air_lights;
  if (traced) {
    runtime.scene_gone = false;
    runtime.room_drawn_before = 0;
    Runtime::SentStills stills = {.frame = request.frame};
    for (size_t index = 0; index < runtime.captures.size(); ++index) {
      const auto& capture = runtime.captures[index];
      if ((capture.flags & dlaa_bridge::RT_DYNAMIC) == 0) {
        // Alpha-tested, or cloth by its picture: a sail or a flag without holes has no mask.
        const bool masked = (capture.flags & (dlaa_bridge::RT_FOLIAGE | dlaa_bridge::RT_THIN)) != 0 && runtime.masks[index].word != 0;
        Runtime::Known& seen = runtime.known[capture.key];
        const bool over_old = seen.gone && seen.captured_again && seen.reshaped && seen.triangles != 0;
        const uint32_t triangles_before = seen.triangles;
#ifdef TWATTILA_HIT_MATERIALS
        const bool corners_before = seen.held.corners;
#endif
        // Captured again over a gone one: known anew. Gone after its capture: its next draw is captured again.
        if (seen.gone && seen.captured_again) {
          seen = {};
        }
        seen.frame = runtime.frame;
        seen.captured_frame = request.frame;
        seen.over_old = over_old;
        seen.triangles_before = triangles_before;
        seen.triangles = capture.vertex_count / 3;
        seen.placed_mesh = (capture.flags & dlaa_bridge::RT_INSTANCED) != 0;
        seen.corners = (masked ? capture.vertex_count : 0u);
        ++stills.meshes;
        stills.triangles += seen.triangles;
        stills.corners += seen.corners;
        seen.mask = (masked ? runtime.masks[index] : Mask{});
        seen.grass = (capture.flags & dlaa_bridge::RT_GRASS) != 0;
#ifdef TWATTILA_HIT_MATERIALS
        // A request without one surface brings no materials (Surfaces::Request): the helper took no corners from it.
        seen.held = {.corners = !(request.materials.surfaces.empty() && request.materials.moving_surfaces.empty()) && index < rt_material::surfaces.capture_values.size()
                                && rt_material::surfaces.capture_values[index] != dlaa_bridge::RT_NO_CORNERS};
        seen.corners_before = corners_before;
        if (const uint32_t word = (seen.held.corners ? rt_material::surfaces.capture_surfaces[index] : 0u);
            word != 0u && !rt_material::surfaces.Hold(&seen.held, rt_material::surfaces.MaterialOfWord(word))) {
          seen.reshaped = !seen.gone || seen.reshaped;  // the same mesh, unless its buffers went, too
          seen.gone = true;
          seen.captured_again = false;
        }
#endif
      }
    }
    if (stills.meshes != 0) {
      runtime.sent_stills.push_back(stills);
    }
#ifdef TWATTILA_HIT_MATERIALS
    // A request without one surface has none of them (Surfaces::Request): their next draws bring the values again.
    for (const auto& added : request.materials.added_corners) {
      if (const auto known = runtime.known.find(added.key); known != runtime.known.end()) {
        known->second.held.corners = true;
      }
    }
    // The materials of the other draws of a mesh in the frame it was captured.
    for (const auto& placement : runtime.placements) {
      if (placement.surface == 0u || !runtime.captured_keys.contains(placement.key)) continue;
      if (const auto known = runtime.known.find(placement.key);
          known != runtime.known.end() && !rt_material::surfaces.Hold(&known->second.held, rt_material::surfaces.MaterialOfWord(placement.surface))) {
        known->second.reshaped = !known->second.gone || known->second.reshaped;
        known->second.gone = true;
        known->second.captured_again = false;
      }
    }
#endif
    for (const uint64_t set_key : runtime.new_sets) runtime.cluster_meshes.at(set_key).sent = true;
    if (counts) {
      runtime.traced_frame = runtime.frame;
    } else {
      runtime.uncounted_frame = runtime.frame;
    }
    objects.traced_ambient = ((counts && runtime.settings.ambient_occlusion) ? dlaa_bridge::bridge.rt_ambient.srv.Get() : nullptr);
    PublishAmbientReplaced();
    runtime.traced_size = render_size;
    runtime.traced_view_projection = camera.view_projection;
    runtime.traced_jitter = jitter;
    runtime.camera_moving = camera.position != runtime.traced_position;
    runtime.traced_position = camera.position;
  }
  runtime.costs.compact_draws += runtime.compact.size();
  if (runtime.profile.file.is_open()) {
    runtime.profile.counts = {runtime.captures.size(), runtime.compact.size(), runtime.placements.size(), runtime.new_sets.size(),
                              runtime.captured_vertices, runtime.lights.size()};
  }
  if (!traced) {
    ForgetLostCaptures();
  }
  runtime.other_captures = runtime.captures.size() - runtime.size_captures;
  ClearCaptures();
  return counts;
}

// The same with the camera in `camera_buffer` (host.camera); false: not the main view's.
inline bool Trace(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth, ID3D11Buffer* camera_buffer) {
  if (!Enabled() || runtime.traced_frame == runtime.frame) return false;
  runtime.trace_asked = true;
  Camera camera;
  if (depth == nullptr || camera_buffer == nullptr || !host.camera(camera_buffer, &camera)) {
    NotTraced(depth == nullptr ? "no depth bound at its pass" : "no main camera in its pass's camera buffer");
    return false;
  }
  return Trace(native, depth, camera);
}

// The cube the game's fog reads, the bare sky, from the view its last draw left (OnFogDraw) into slices 6 to 11 of the helper's, `side` a side,
// as it stands now. Under the lock, once the sky's copy has its shader, with the game's compute state kept and the helper's reads waited for
// (BeforeSharedWrites).
inline void CopyFogCube(ID3D11DeviceContext* native, uint32_t side) {
  const auto& objects = runtime.objects;
  if (objects.fog_sky_side != 0 && (objects.fog_sky_side < side || objects.fog_sky_side % side == 0)) {
    const std::array<uint32_t, 4> constants = {side, objects.fog_sky_side, 6, 1};
    Dispatch(native, objects.environment_copy_shader.Get(), {objects.fog_sky_faces.Get()}, {dlaa_bridge::bridge.rt_environment.uav.Get()}, constants.data(),
             sizeof(constants), (side + 7) / 8, (side + 7) / 8);
    runtime.fog_sky_frame = runtime.frame;
    runtime.fog_sky_size = side;
    ++runtime.environment_count;
  } else if (!std::exchange(runtime.fog_sky_logged, true)) {
    renodx::utils::log::w(std::format("[Total War] Fog on Reflected and Bounced Light: off, the fog's cube of {} does not divide into {}.", objects.fog_sky_side, side));
  }
}

// The sky cube the game's sun draw and its reflection pass read (`environment`): its six faces into the helper's, once a frame in every
// frame, as the game does not tell when it writes it. For NVIDIA's Sky Light at the sun's draw, before the paths that need it, else for the
// whole reflections at their pass. The cube the fog reads with it, while the fog is drawn: what stands past the clouds in the one is the
// other (rt_battle_fog.hlsli BATTLE_SKY_OF), so both are of one moment, as NVIDIA's one source is [NV: RTXPT 1.9.0 Sample.cpp:2120,
// EnvMapBaker.cpp:478-508]. The fog's own colour and density stay the last fog draw's (OnFogDraw): the one frame of a new weather still has
// the old one's fog in it. The sky's side; 0: it could not be copied.
inline uint32_t CopySkyCube(ID3D11DeviceContext* native, ID3D11ShaderResourceView* environment) {
  auto& bridge = dlaa_bridge::bridge;
  if (bridge.rt_environment.frame == runtime.frame) return runtime.environment_side;
  auto& objects = runtime.objects;
  ComPtr<ID3D11Resource> cube;
  ComPtr<ID3D11Texture2D> texture;
  D3D11_TEXTURE2D_DESC desc = {};
  D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
  if (environment != nullptr) {
    environment->GetResource(cube.GetAddressOf());
    environment->GetDesc(&view);
    if (view.ViewDimension == D3D11_SRV_DIMENSION_TEXTURECUBE && SUCCEEDED(cube.As(&texture))) texture->GetDesc(&desc);
  }
  const uint32_t side = (texture ? (desc.Width >> view.TextureCube.MostDetailedMip) : 0u);
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (objects.environment_resource != cube.Get()) {
    objects.environment_faces.Reset();
    const D3D11_SHADER_RESOURCE_VIEW_DESC faces = {
        .Format = view.Format,
        .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY,
        .Texture2DArray = {.MostDetailedMip = view.TextureCube.MostDetailedMip, .MipLevels = 1, .ArraySize = 6},
    };
    if (texture) device->CreateShaderResourceView(cube.Get(), &faces, objects.environment_faces.GetAddressOf());
    // Kept only with its view, as `surface_depth_resource`.
    objects.environment_resource = (objects.environment_faces ? cube.Get() : nullptr);
  }
  if (!objects.environment_copy_shader && !host.environment_copy.empty()) {
    device->CreateComputeShader(host.environment_copy.data(), host.environment_copy.size(), nullptr, objects.environment_copy_shader.GetAddressOf());
  }
  if (side == 0 || side > dlaa_bridge::RT_ENVIRONMENT_SIZE || !objects.environment_faces || !objects.environment_copy_shader
      || !bridge.rt_environment.texture) {
    // Once a cube, and not while the helper's textures are still to come.
    if (const std::array<uint32_t, 2> refused = {side, static_cast<uint32_t>(view.Format)};
        runtime.settings.sky_picture && bridge.rt_environment.texture && refused != std::exchange(runtime.sky_cube_refused, refused)) {
      renodx::utils::log::i(std::format("[Total War] Sky Light: the game's sky cube is not taken ({} a side, format {}): Game's Look stays on.", refused[0], refused[1]));
    }
    return 0;
  }
  const ComputeState kept(native);
  // At the lowest Sky setting the fog reads this cube too, clouds and all: the game's fog lies on all of it.
  const auto& cover = runtime.sky_cover;
  const bool covered = cover.cube.Get() == cube.Get() && cover.side == side && cover.begun == 0x3Fu;
  uint32_t seen_kind = (covered ? 2u : 0u);
  if (objects.fog_sky_resource == cube.Get()) {
    seen_kind = 1;
  }
  const std::array<uint32_t, 4> constants = {side, 0, 0, seen_kind};
  dlaa_bridge::BeforeSharedWrites(native);
  Dispatch(native, objects.environment_copy_shader.Get(), {objects.environment_faces.Get(), covered ? cover.seen.Get() : nullptr},
           {bridge.rt_environment.uav.Get()}, constants.data(), sizeof(constants), (side + 7) / 8, (side + 7) / 8);
  const bool fog_drawn = runtime.settings.reflection_fog && runtime.fog_sky_drawn_frame + 1 >= runtime.frame;
  if (fog_drawn && bridge.options.fog_sky && objects.fog_sky_faces) {
    CopyFogCube(native, side);
  }
  if (seen_kind == 0 && fog_drawn && objects.fog_sky_side > 1) {
    const auto now = std::chrono::steady_clock::now();
    if (runtime.sky_cover_missing == std::chrono::steady_clock::time_point{}) {
      runtime.sky_cover_missing = now;
    }
    if (now - runtime.sky_cover_missing >= std::chrono::seconds(60) && !std::exchange(runtime.sky_cover_logged, true)) {
      renodx::utils::log::w("[Total War] Fog on Reflected and Bounced Light: the mirrored sky stays without fog, its clouds' cover is not known.");
    }
  } else {
    runtime.sky_cover_missing = {};
    if (seen_kind == 2 && !std::exchange(runtime.sky_cover_logged, true)) {
      renodx::utils::log::i(std::format("[Total War] Fog on Reflected and Bounced Light: the sky's cube of {} with its clouds' cover: six faces, {} cloud draws.", side, cover.clouds));
    }
  }
  bridge.rt_environment.frame = runtime.frame;
  runtime.environment_side = side;
  runtime.environment_hdr = view.Format == DXGI_FORMAT_R11G11B10_FLOAT || view.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
  ++runtime.environment_count;
  return side;
}

// NVIDIA's Sky Light: the cube the game's sun draw reads (`sky`), for the first request of the frame that needs it [NV: RTXPT 1.9.0
// Sample.cpp:2120], the torches' with the sky in their memory or the paths'. Not on the campaign map: its cube is a picture of another place
// (1024 a side, RGBA16F, its sun elsewhere than the map's). false: Game's Look. Under the lock.
inline bool TakeSkyPicture(ID3D11DeviceContext* native, ID3D11ShaderResourceView* sky) {
  return runtime.settings.sky_picture && runtime.path_ambient_on && frame_history::campaign_frames.load(std::memory_order_relaxed) == 0
         && CopySkyCube(native, sky) != 0 && runtime.environment_hdr;
}

// The Light Bounce's trace through rays (light_bounce.hpp SetRayTracedTrace): its prepared light (its first level's
// top-left `width` x `height`, a texel each `scale` render pixels) to the helper, the bounce into `traced`.
// `traced_kept`: `traced` holds the rays' last bounce (the caller's last trace was theirs, its target not made again
// since). false: not this frame (the screen-space trace then); true untraced: a miss kept that bounce
// (PATHS_KEPT_FRAMES). A miss is no trace this frame (the early return: no rays this frame, the helper gone) or a
// request the helper refused; a steady request returns true before its answer (dlaa_bridge Request), so its refusal
// shows only at the next one.
// `held` (light_bounce.hpp's callers): in, the caller's history holds its traces since its targets were made (false: made
// again, empty); out, this frame shows that history, its last frame's bounce, and the sky goes on screen at the next
// present. Null (the direct callers): never held.
// `draw`: the sun draw this is called at, for the torches whose light NRD cleans with the paths' (torch_pair.hpp) and the sky's cube.
inline bool TraceLightBounce(ID3D11DeviceContext* native, ID3D11Texture2D* prepared_light, UINT width, UINT height, UINT scale,
                             ID3D11Texture2D* traced, bool traced_kept = false, bool* held = nullptr, const torch_pair::SunDraw& draw = {}) {
  const std::unique_lock lock(runtime.mutex);
  const std::array<UINT, 3> layout = {width, height, scale};
  const bool history_stands = (held != nullptr && *held);
  auto& bridge = dlaa_bridge::bridge;
  // This frame's request asked for the bounce at every render pixel: objects.resolved_bounce takes it whole, and holds the
  // frame before when this one is held. A request the helper could not answer so left its texels there: the apply tells by
  // the picture itself (light_bounce_apply.hlsli).
  const bool resolved = runtime.bounce_sh_asked;
  // Behind the screen-space trace that stood in for missed rays it still is the bounce from before the misses: the frame before is in the
  // caller's history then, which holds the stand-in's light alone (emptied as it took over: light_bounce.hpp).
  const bool from_history = resolved && !traced_kept;
  // A last bounce with the torches' matte light in it is shown only where no other of it is in the picture: not where the game lights
  // them, nor after a torch draw's own request. Nor any last bounce across a camera cut: it is the old view's [NV: DLSS Programming
  // Guide 310.9.16 3.13: every history ends there].
  const bool torches_once = (!runtime.bounce_summed || (runtime.di_frame == runtime.frame && runtime.di_requested_frame != runtime.frame))
                            && !camera_cut::frame_cut.load(std::memory_order_relaxed);
  const bool can_hold = history_stands && runtime.bounce_call_frame + 1 == runtime.frame
                        && runtime.bounce_call_layout == layout && runtime.bounce_resolved == resolved && torches_once;
  if (held != nullptr) {
    *held = false;
    // Its history made again: no paths' sky in it.
    if (!history_stands) {
      runtime.plain_resolves = UINT64_MAX;
    }
  }
  // The caller's resolves since its last sky before this call's; this call's counted (its sky sets 0 below).
  const uint64_t resolves_since_sky = runtime.plain_resolves;
  if (runtime.plain_resolves != UINT64_MAX) {
    ++runtime.plain_resolves;
  }
  runtime.bounce_call_frame = runtime.frame;
  runtime.bounce_call_layout = layout;
  // This frame's readers before the bounce took the game's ambient out (the first sun draws, the AO chain, Ryse's
  // lighting): a miss keeps the rays' last bounce for them when laid out as this one would be (its texels and scale:
  // the DLSS render scale moves them without a new target). Taken before path_ambient_on's recompute below (the
  // warm-up's last frame: its readers kept the game's ambient).
  const bool replacing = PathsReplaceAmbientNow();
  const auto keep_last = [&] {
    if (!torches_once && replacing) {
      KeepGameAmbient();
    }
    if (!torches_once) {
      // The caller's stand-in takes nothing of that bounce, so its history holds no sky: the next frame, whose first sun draws have the game's
      // ambient light in again (RaysBounceLately), shows it once more and the paths' sky comes a present later (`hold`).
      runtime.plain_resolves = UINT64_MAX;
    }
    // A bounce without the paths' sky stands for a miss as long as one with it: the game draws that itself. Not where
    // this frame's request was to bring the sky (path_ambient_on; a caller starts its average anew there), nor with the row off. [OURS OP-212, as
    // the kept bounce itself: NVIDIA's samples trace in every frame they draw.]
    const bool plain = runtime.settings.light_bounce && runtime.bounced_plain && !runtime.path_ambient_on && RaysBounceLately();
    if (!traced_kept || (!replacing && !plain) || !torches_once || runtime.bounce_size != std::array{width, height}
        || runtime.bounce_scale != scale) {
      return false;
    }
    if (runtime.frame - runtime.bounced_frame <= PATHS_KEPT_FRAMES) {
      runtime.applied_bounce_frame = runtime.frame;
    }
    if (replacing) {
      runtime.plain_resolves = 0;  // its bounce brought the paths' sky
    }
    return true;
  };
  torch_pair::Bounce torches = {.asked = runtime.di_frame == runtime.frame};
  // `rays`: the frame's bounce is theirs, traced or kept, not the screen-space trace's; `last`: the last frame's is on screen.
  const auto torches_after = [&](bool rays, bool last) {
    torches.shown_summed = rays && (last ? runtime.bounce_summed : torches.sent);
    runtime.bounce_summed = rays && (torches.answered ? torches.sent : runtime.bounce_summed);
    runtime.torch_light = torch_pair::AfterBounce(torches);
    runtime.torch_light_frame = runtime.frame;
    if (runtime.torch_light == torch_pair::TorchLight::GAME) runtime.lights_back_frame = runtime.frame;
  };
  if (!runtime.settings.light_bounce || runtime.traced_frame != runtime.frame || !bridge.ray_tracing || !bridge.rt_light.texture
      || width > bridge.input_width || height > bridge.input_height) {
    const bool kept = keep_last();
    torches_after(kept, true);
    return kept;
  }
  const D3D11_BOX region = {.left = 0, .top = 0, .front = 0, .right = width, .bottom = height, .back = 1};
  native->CopySubresourceRegion(bridge.rt_light.texture.Get(), 0, 0, 0, 0, prepared_light, 0, &region);
  runtime.path_frames = PathFrames(runtime.path_frames, runtime.settings.path_tracing, runtime.bounced_frame, runtime.frame);
  // The unified mode, and in Attila 64 every traced bounce, has no light to learn first: with RT_PATH_KEPT_CUBE its sky is the
  // game's ambient light of this frame's first sun draw (rt_sky.hlsli KeptShade, SkyLight), as NVIDIA's reads its sky map from the
  // first frame on. It starts where the frame before can be shown once more (`hold` below: the draws before this bounce have the
  // game's ambient in).
  const bool forgets_rays = bridge.reconstructing || draw.forgets_rays || from_history;
  const bool shows_last = can_hold && (resolves_since_sky == UINT64_MAX || resolves_since_sky >= (forgets_rays ? 1u : HeldAfterSkyFrames(draw.history_frames)));
#if defined(RENODX_TW_TRACED_GI_FORM)
  const bool sky_given = runtime.settings.path_ambient;
#else
  const bool sky_given = UnifiedAsked();
#endif
  // Under its sky the helper learns the screen's mean base colour alone, no light, so its frames are no part of the paths'
  // PATH_AMBIENT_FRAMES; what they learned before it stands.
  if (sky_given && runtime.path_frames > 1) {
    --runtime.path_frames;
  }
  const bool sky_starts = sky_given
                          && ((runtime.path_ambient_on && runtime.path_frames != 0) || (runtime.sun_frame == runtime.frame && shows_last));
  runtime.path_ambient_on = runtime.settings.path_ambient && (runtime.path_frames >= PATH_AMBIENT_FRAMES || sky_starts);
  // The paths' sky starts while this frame's readers kept the game's ambient (the warm-up's last frame, the row turned
  // on, the paths back after misses): a caller whose history was resolved last frame, laid out as now, shows it again,
  // and the sky goes on screen at the next present with the readers. Not while that history still holds the last sky
  // (`shows_last`): this bounce goes on screen now, as the readers after it.
  const bool hold = shows_last && !replacing && runtime.path_ambient_on;
  // RENODX_TW_RR_REUSE (tests): the samples shared under Ray Reconstruction too.
  static const bool always_shares = GetEnvironmentVariableA("RENODX_TW_RR_REUSE", nullptr, 0) != 0;
  // A set's first frame, before Ray Reconstruction answers, shares none either (nor makes ReSTIR GI's memory for it alone).
  const bool shares = !runtime.settings.path_one_ray
                      && (always_shares || dlaa_bridge::bridge.nrd_ask_bounce
                          || SharesSamples(runtime.settings, ReconstructionExpected(runtime.settings), runtime.unified_ask_frame == runtime.frame));
  // The Light Bounce alone asks ReSTIR PT; refused, its bit goes on beside today's words, so that the helper keeps its answer.
  const bool bounce_pt_ask = runtime.bounce_pt_ask_frame == runtime.frame;
  const bool bounce_pt = bounce_pt_ask && runtime.settings.bounce_pt_full;
  const bool sky_picture = TakeSkyPicture(native, draw.sky);
  sky_picture_missing.store(runtime.settings.sky_picture && runtime.path_ambient_on && !sky_picture, std::memory_order_relaxed);
  // The shine in the paths, only behind a frame whose reflections were whole: its pass then shows this light and the cube is its copy (without
  // NVIDIA's Sky Light above this frame's comes later). Without that pass the shine would be missing from the picture.
  const bool whole_stands = runtime.reflect_whole && runtime.reflected_frame + 1 >= runtime.frame && bridge.specular_f0.texture
                            && host.lobe_roughness_guide && host.guides_written();
  const bool shine = runtime.settings.reflections_unified && runtime.unified_ask_frame == runtime.frame && whole_stands
                     && (bridge.reconstructing || (bridge.nrd_ask_bounce && runtime.settings.reflection_material));
  // The haze on every path (dlaa_helper/rt_path.hlsli FogBetween), whoever denoises it, with the reflections off too: the numbers of the last
  // frame's fog draw, for the game draws its fog after this, and the fog's cube as it was copied last: with NVIDIA's Sky Light just above. Beside
  // the shine or that sky, whose cube comes in the same texture, only at that one's side.
  const bool sky_sent = shine || sky_picture;
  const bool haze = runtime.settings.reflection_fog && runtime.fog_sky_size != 0 && (!sky_sent || runtime.fog_sky_size == runtime.environment_side)
                    && runtime.fog_sky_frame + 1 >= runtime.frame && runtime.fog_sky_drawn_frame + 1 >= runtime.frame;
  const dlaa_bridge::BounceRequest request = {
      .frame = static_cast<uint32_t>(runtime.frame),
      .width = runtime.traced_size[0],
      .height = runtime.traced_size[1],
      .bounce_width = width,
      .bounce_height = height,
      .scale = scale,
      .rays = runtime.settings.light_bounce_rays,
      .range = runtime.settings.light_bounce_range * RangeScale(),
      .view_projection = runtime.traced_view_projection,
      .jitter = runtime.traced_jitter,
      .eye = runtime.eye,
      .drawn_jitter = runtime.drawn_jitter,
      .path_flags = runtime.settings.path_tracing ? (dlaa_bridge::RT_PATH_TRACING | (shares ? dlaa_bridge::RT_PATH_REUSE : 0u)
                                                     | ((dlaa_bridge::bridge.reconstructing && !dlaa_bridge::bridge.nrd_ask_bounce) ? dlaa_bridge::RT_PATH_RECONSTRUCTED : 0u)
                                                     | (runtime.path_ambient_on ? dlaa_bridge::RT_PATH_AMBIENT : 0u)
                                                     // With the mode chosen also in its frames without Ray Reconstruction (new shared textures, an upscale
                                                     // that does not come): the picture does not change over to the learned light for them.
                                                     | ((runtime.path_ambient_on && (runtime.settings.path_kept_cube || runtime.settings.unified)) ? dlaa_bridge::RT_PATH_KEPT_CUBE : 0u)
                                                     | ((runtime.path_ambient_on && (sun_colour != 0 || sun_light_written.load(std::memory_order_relaxed)))
                                                            ? dlaa_bridge::RT_PATH_SUN_LIGHT : 0u)
                                                     | (runtime.settings.path_ser ? dlaa_bridge::RT_PATH_SER : 0u)
                                                     // While ReSTIR PT runs too, whose paths read none of its light: its update's hits keep the base colours of what is
                                                     // off the screen (dlaa_helper/rt_sharc_update.hlsli), which they read until R-2386.
                                                     | (runtime.settings.sharc ? dlaa_bridge::RT_PATH_SHARC : 0u)
                                                     // Helpers of bridge 109 and before ask for these three.
                                                     | dlaa_bridge::RT_PATH_REUSE_LEAN | dlaa_bridge::RT_PATH_REUSE_NEAR | dlaa_bridge::RT_PATH_REUSE_BALANCED
                                                     | ((runtime.settings.reuse_balanced == 2) ? dlaa_bridge::RT_PATH_REUSE_BALANCED_RAYTRACED : 0u)
                                                     | ((runtime.settings.path_torch_light || internal::TorchReal()) ? dlaa_bridge::RT_PATH_TORCH_LIGHT : 0u)
                                                     | (runtime.settings.path_short_range ? dlaa_bridge::RT_PATH_SHORT_RANGE : 0u)
                                                     | (haze ? dlaa_bridge::RT_REFLECTIONS_FOG : 0u)
                                                     | (dlaa_bridge::bridge.nrd_ask_bounce ? dlaa_bridge::RT_PATH_NRD : 0u))
                                                  : ((dlaa_bridge::bridge.nrd_ask_bounce ? dlaa_bridge::RT_PATH_NRD : 0u)
                                                     | (runtime.settings.reflections ? dlaa_bridge::RT_PATH_CACHE_FILL : 0u)),
      .path_bounces = runtime.settings.path_bounces,
      .path_samples = runtime.settings.light_bounce_rays,
      .sharc_scene_scale = runtime.settings.sharc_scene_scale,
      .guides = host.guides_written(),
      .restir_flags = runtime.settings.path_tracing
                          ? (((runtime.settings.sharc && runtime.settings.sharc_depth_3) ? dlaa_bridge::RT_RESTIR_SHARC_DEPTH_3 : 0u)
                             | ((runtime.settings.sharc && runtime.settings.sharc_leaves) ? dlaa_bridge::RT_RESTIR_SHARC_LEAVES_ONE_CELL : 0u)
                             | (runtime.settings.sharc ? (runtime.settings.sharc_form << dlaa_bridge::RT_RESTIR_SHARC_FORM_SHIFT) : 0u)
                             | ((runtime.settings.sharc && runtime.settings.debug_view > DEBUG_VIEW_ALL)
                                    ? ((runtime.settings.debug_view - DEBUG_VIEW_ALL) << dlaa_bridge::RT_RESTIR_SHARC_VIEW_SHIFT)
                                    : 0u)
                             | (runtime.settings.water_bent ? dlaa_bridge::RT_RESTIR_WATER_BENT : 0u)
                             | ((runtime.settings.sharc && runtime.settings.sharc_records == 65536) ? dlaa_bridge::RT_RESTIR_SHARC_RECORDS_65536 : 0u)
                             | ((runtime.settings.sharc && runtime.settings.sharc_records == 32768) ? dlaa_bridge::RT_RESTIR_SHARC_RECORDS_32768 : 0u)
                             | ((runtime.unified_ask_frame == runtime.frame || bounce_pt_ask)
                                    ? ((bounce_pt_ask ? dlaa_bridge::RT_RESTIR_PT_BOUNCE : dlaa_bridge::RT_RESTIR_UNIFIED) | (runtime.settings.unified_quality << dlaa_bridge::RT_RESTIR_UNIFIED_QUALITY_SHIFT)
                                       | (runtime.settings.unified_range << dlaa_bridge::RT_RESTIR_UNIFIED_RANGE_SHIFT)
                                       | (runtime.settings.pt_fallback ? dlaa_bridge::RT_RESTIR_PT_FALLBACK : 0u)
                                       | (runtime.settings.no_caustics ? dlaa_bridge::RT_RESTIR_NO_CAUSTICS : 0u))
                                    : 0u)
#if defined(RENODX_TW_TRACED_GI_FORM)
                             // The sky as NVIDIA's map, the game's look kept (R-2383) or not (`sky_picture`). Not for a game whose six colours follow
                             // the camera (Warhammer III: a bake every frame) or that hands over finished light (R.U.S.E.).
                             | (runtime.path_ambient_on ? ((sky_picture ? 2u : 1u) << dlaa_bridge::RT_RESTIR_SKY_FORM_SHIFT) : 0u)
                             | (runtime.settings.path_one_ray ? dlaa_bridge::RT_RESTIR_ONE_RAY : 0u)
                             | ((runtime.settings.preset_paths && !shares) ? dlaa_bridge::RT_RESTIR_PRESET_PATHS : 0u)
#endif
                                 )
                          : 0u,
      .reflection_flags = (shine ? (dlaa_bridge::RT_SHINE_IN_PATHS | (runtime.settings.reflection_material ? dlaa_bridge::RT_REFLECTION_MATERIAL : 0u)) : 0u)
                          // The reflections that follow leave the rough surfaces to this request's rays, where the helper can.
                          | ((whole_stands && runtime.settings.reflections && runtime.settings.reflection_squared_lobe && runtime.settings.reflection_material)
                                 ? (runtime.settings.reflection_limit << dlaa_bridge::RT_REFLECTION_LIMIT_SHIFT) : 0u),
      .environment_size = sky_sent ? runtime.environment_side : (haze ? runtime.fog_sky_size : 0u),
      .environment_count = (sky_sent || haze) ? runtime.environment_count : 0u,
      .strength = draw.strength,
      .camera_range = runtime.settings.bounce_camera_range * RangeScale(),
  };
  // The torches right before it, at a texel a render pixel: this request then adds the paths' light to theirs and cleans the sum
  // [NV: RTXDI FullSample SceneRenderer.cpp:1131-1135].
  torches.tried = runtime.di_nrd_frame == runtime.frame && runtime.di_requested_frame != runtime.frame && scale == 1
                  && runtime.traced_size == std::array<uint32_t, 2>{width, height} && draw.depth_stencil != nullptr
                  && host.torch_di_before_bounce != nullptr;
  torches.sent = torches.tried && host.torch_di_before_bounce(native, runtime.frame, runtime.trace_depth.Get(), draw);
  const bool bounced = dlaa_bridge::TraceBounce(native, request);
  if (bounced && scale == 1 && (bounce_pt || (runtime.unified_ask_frame == runtime.frame && !dlaa_bridge::bridge.reconstructing))) {
    ++runtime.bounce_pt_full_asks;
  }
  const bool kept = !bounced && keep_last();
  torches.answered = bounced;
  torches_after(bounced || kept, !bounced || hold);
  if (const int state = (bounced ? 2 : (kept ? 1 : 0)); state != runtime.logged_bounce) {
    runtime.logged_bounce = state;
    renodx::utils::log::i("[Total War] Ray-traced Light Bounce: ",
                          (bounced ? ((request.path_flags & dlaa_bridge::RT_PATH_TRACING) != 0 ? "path tracing" : "tracing")
                                   : (kept ? "not traced (the last rays' bounce kept)" : "not traced (the screen-space one)")),
                          " (", width, " x ", height, ", ", request.rays, " rays).");
  }
  if (!bounced) return kept;
  if (!resolved) {
    runtime.objects.resolved_bounce = {};
    native->CopySubresourceRegion(traced, 0, 0, 0, 0, bridge.rt_bounce.texture.Get(), 0, &region);
  } else if (!hold || from_history) {
    frame_history::Target& target = runtime.objects.resolved_bounce;
    D3D11_TEXTURE2D_DESC made = {};
    if (target.texture) target.texture->GetDesc(&made);
    if ((made.Width != bridge.input_width || made.Height != bridge.input_height)
        && !frame_history::MakeTarget(runtime.objects.device.Get(), bridge.input_width, bridge.input_height, DXGI_FORMAT_R16G16B16A16_FLOAT, &target)) {
      target = {};
      return false;
    }
    const D3D11_BOX pixels = {.left = 0, .top = 0, .front = 0, .right = runtime.traced_size[0], .bottom = runtime.traced_size[1], .back = 1};
    native->CopySubresourceRegion(target.texture.Get(), 0, 0, 0, 0, bridge.rt_bounce.texture.Get(), 0, &pixels);
  }
  runtime.bounce_resolved = resolved;
  runtime.bounced_frame = runtime.frame;
  runtime.applied_bounce_frame = runtime.frame;
  runtime.bounced_plain = !runtime.path_ambient_on;
  if (runtime.path_ambient_on) {
    runtime.plain_resolves = 0;
  }
  // The draws after this bounce show it, so they take the game's ambient out with its sky; a held one waits for the
  // next present.
  runtime.paths_replace = runtime.path_ambient_on && !hold;
  PublishAmbientReplaced();
  runtime.bounce_scale = scale;
  runtime.bounce_size = {width, height};
  runtime.bounce_strength = draw.strength;
  if (held != nullptr) {
    *held = hold && (!resolved || from_history);
    if (*held && resolved) {
      runtime.held_history_frame = runtime.frame;
    }
  }
  // Each held frame (rare: the warm-up's end, the row turned on, the paths back), for the picture line's readout
  // (light_bounce RENODX_TW_BOUNCE_STEP): its history's calls since the sky, the dwell its window is judged on.
  if (hold) {
    renodx::utils::log::i("[Total War] Light Bounce: held (the paths' sky from the next present), ",
                          (resolves_since_sky == UINT64_MAX ? std::string("no sky in its history")
                                                            : std::format("{} calls since the sky", resolves_since_sky)),
                          ".");
  }
  return true;
}

// After a TraceLightBounce that returned true: the rays' bounce resolved at every render pixel (NRD's SH mode; rgb, w the
// camera distance), to be drawn one to one in place of the caller's `traced`; null: `traced` holds it, or this frame shows
// the caller's history (`held`).
inline ComPtr<ID3D11ShaderResourceView> ResolvedBounce() {
  const std::unique_lock lock(runtime.mutex);
  return (runtime.bounce_resolved && runtime.held_history_frame != runtime.frame) ? runtime.objects.resolved_bounce.srv : nullptr;
}

// A new pixel shader: which sampler it reads each texture with (MaskAddressModes; its code is kept nowhere). Also of a host whose
// draws are classified (Host::scene_draw): Shogun 2 and Divinity: Original Sin also list shaders with a mask and no mask_sampler.
inline void OnInitPixelShader(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count, const reshade::api::pipeline_subobject* subobjects,
                              reshade::api::pipeline pipeline) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    const auto* desc = static_cast<const reshade::api::shader_desc*>(subobject.data);
    if (subobject.type != reshade::api::pipeline_subobject_type::pixel_shader || desc == nullptr || desc->code == nullptr || desc->code_size == 0) continue;
    auto samplers = SamplersOf({static_cast<const uint8_t*>(desc->code), desc->code_size});
    const std::unique_lock lock(pixel_coverage_mutex);
    pixel_samplers[pipeline.handle] = std::move(samplers);
  }
}

// A pipeline going away: its pixel shader's coverage and samplers with it (its handle may come back).
inline void OnDestroyPipeline(reshade::api::device*, reshade::api::pipeline pipeline) {
  const std::unique_lock lock(pixel_coverage_mutex);
  pixel_coverage.erase(pipeline.handle);
  pixel_samplers.erase(pipeline.handle);
}

// A new pipeline: the code of a scene shader without a capture version kept (its stream output is made from it).
inline void OnInitPipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                           const reshade::api::pipeline_subobject* subobjects, reshade::api::pipeline pipeline) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  for (uint32_t index = 0; index < subobject_count; ++index) {
    const auto* desc = static_cast<const reshade::api::shader_desc*>(subobjects[index].data);
    if (desc == nullptr || desc->code == nullptr || desc->code_size == 0) continue;
    const auto* code = static_cast<const uint8_t*>(desc->code);
    if (subobjects[index].type == reshade::api::pipeline_subobject_type::pixel_shader && host.scene_draw != nullptr) {
      PixelCoverage coverage = ClassifyCoverage({code, desc->code_size});
      const std::unique_lock lock(pixel_coverage_mutex);
      pixel_coverage[pipeline.handle] = std::move(coverage);
      continue;
    }
    if (subobjects[index].type == reshade::api::pipeline_subobject_type::domain_shader && std::ranges::any_of(scene_shaders, &SceneShader::tessellated)) {
      const uint32_t domain_hash = renodx::utils::hash::ComputeCRC32(code, desc->code_size);
      const std::unique_lock lock(runtime.mutex);
      game_code[domain_hash].assign(code, code + desc->code_size);
      continue;
    }
    if (subobjects[index].type != reshade::api::pipeline_subobject_type::vertex_shader) continue;
    const uint32_t hash = renodx::utils::hash::ComputeCRC32(code, desc->code_size);
    if (host.scene_draw == nullptr && std::ranges::find(smoke_vertex_shaders, hash, &SmokeVertexShader::hash) == smoke_vertex_shaders.end()
        && std::ranges::none_of(scene_shaders, [hash](const SceneShader& shader) { return shader.hash == hash && (shader.capture_shader.empty() || world_captures); })) {
      continue;
    }
    // Bone inputs: the host's test, else the input signature's semantic names (plain text in the code).
    constexpr std::string_view BONES = "BLENDINDICES";
    const std::string_view bytes(reinterpret_cast<const char*>(code), desc->code_size);
    const bool skinned = (host.skinned_code != nullptr) ? host.skinned_code({code, desc->code_size}) : bytes.find(BONES) != std::string_view::npos;
    // It reads the whole program: not under the lock every draw takes.
    if (host.unreal != nullptr) {
      unreal_meshes::Note(hash, {code, desc->code_size}, host.unreal->time_row);
    }
    const std::unique_lock lock(runtime.mutex);
    game_code[hash].assign(code, code + desc->code_size);
    vertex_shader_code[pipeline.handle] = hash;
    skinned_code[hash] = skinned;
  }
}

// The game's input layouts whose vertices have what placed grass is read by (GrassLayout), kept by their handle. A layout made at the
// address of one that went replaces it, or takes it out.
inline void OnInitGrassLayout(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                              const reshade::api::pipeline_subobject* subobjects, reshade::api::pipeline pipeline) {
  using reshade::api::format;
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    if (subobject.type != reshade::api::pipeline_subobject_type::input_layout) continue;
    enum Found : uint32_t { PLACE = 1, UV = 2, WEIGHT = 4, ALL = 7 };
    GrassLayout layout;
    uint32_t found = 0;
    UINT next_offset = 0;
    for (const auto& element : std::span(static_cast<const reshade::api::input_element*>(subobject.data), subobject.count)) {
      if (element.buffer_binding != 0) continue;
      const UINT offset = vertex_fetch::ElementOffset(element.offset, reshade::api::format_row_pitch(element.format, 1), &next_offset);
      if (element.semantic == nullptr || element.instance_step_rate != 0) continue;
      const auto is = [&element](const char* semantic) { return _stricmp(element.semantic, semantic) == 0; };
      if (element.semantic_index == 1 && is("NORMAL") && reshade::api::format_row_pitch(element.format, 1) == grass_picture::SECOND_NORMAL_BYTES) {
        layout.second_normal = offset;
      }
      if (element.semantic_index != 0) continue;
      if (is("POSITION") && (element.format == format::r16g16b16a16_float || element.format == format::r32g32b32_float)) {
        layout.place = offset;
        layout.half_place = element.format == format::r16g16b16a16_float;
        found |= PLACE;
      } else if (is("TEXCOORD") && (element.format == format::r16g16_float || element.format == format::r32g32_float)) {
        layout.uv = offset;
        layout.half_uv = element.format == format::r16g16_float;
        found |= UV;
      } else if (is("COLOR") && (element.format == format::b8g8r8a8_unorm || element.format == format::r8g8b8a8_unorm)) {
        layout.weight = offset + 3;  // the alpha's byte in both
        found |= WEIGHT;
      }
    }
    const std::unique_lock lock(grass_layouts.mutex);
    if (found == ALL) {
      grass_layouts.known.insert_or_assign(pipeline.handle, layout);
    } else {
      grass_layouts.known.erase(pipeline.handle);
    }
  }
}

// The sources of the game's index-buffer writes OnIndexWrite sees: ReShade's events, and a host's own upload (R.U.S.E.'s replay).
enum IndexWrite : uint32_t { INDEX_UPDATE, INDEX_UPDATE_COMMAND, INDEX_COPY_REGION, INDEX_COPY, INDEX_MAP, INDEX_HOST_UPLOAD };

// The game wrote bytes `offset` to `offset + size` of `dest` (UpdateSubresource or a copy, on any context). A cluster set is
// keyed by its index buffer and range, which stay when the game writes other indices into them: kept, the set laid the old
// triangles over the new vertices, stretched triangles across the scene (traces of 100 ms and more, as suspect 2's wrong
// vertices; Rome Remastered's battle resets, suspect 3). Each set whose range the write touches is made again
// (PrepareClusterSet), its triangles captured meanwhile; grass's also for a write into its vertices' range, by which its doubled
// triangles were told. Only a D3D11 device's handles are ID3D11Resource pointers.
// While a cluster set is held (else it returns at once, and logs nothing): the first write of each `kind` into any index
// buffer, and the first of each kind that marks a set, get a line (whether and how the game rewrites its index buffers:
// the Rome Remastered trace).
inline void OnIndexWrite(reshade::api::device* device, reshade::api::resource dest, uint64_t offset, uint64_t size, IndexWrite kind) {
  const bool sets_held = index_buffers_held.load(std::memory_order_relaxed);
  if ((!sets_held && host.object_engine == nullptr) || dest.handle == 0) return;
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* resource = reinterpret_cast<ID3D11Resource*>(dest.handle);
  D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
  resource->GetType(&dimension);
  if (dimension != D3D11_RESOURCE_DIMENSION_BUFFER) return;
  D3D11_BUFFER_DESC desc = {};
  static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
  const bool index_buffer = (desc.BindFlags & D3D11_BIND_INDEX_BUFFER) != 0;
  if (!index_buffer && (desc.BindFlags & D3D11_BIND_VERTEX_BUFFER) == 0) return;
  const uint64_t end_byte = (size > UINT64_MAX - offset) ? UINT64_MAX : offset + size;
  uint32_t marked = 0;
  {
    const std::unique_lock lock(runtime.mutex);
    // [OURS OP-340: NVIDIA hashes the vertices at each draw.] A thing's mesh whose bytes these are is captured again at its next draw. A compute
    // shader's writes aren't seen; a mapped buffer's meshes are captured every frame anyway.
    if (host.object_engine != nullptr) {
      if (const auto meshes = runtime.mesh_buffers.find(dest.handle); meshes != runtime.mesh_buffers.end()) {
        for (const uint64_t mesh : meshes->second) {
          const auto ranges = runtime.mesh_ranges.find(mesh);
          const auto touched = [&](const Runtime::BufferRange& range) {
            return range.buffer == dest.handle && range.first_byte < end_byte && offset < range.end_byte;
          };
          if (ranges == runtime.mesh_ranges.end() || std::ranges::none_of(ranges->second, touched)) continue;
          // An indexed mesh's last vertex isn't known: 65,536 from its first on are asked, its neighbours' too.
          const bool vertices_alone = std::ranges::none_of(ranges->second, [&](const Runtime::BufferRange& range) { return range.indices && touched(range); });
          if (const auto known = runtime.known.find(mesh); known != runtime.known.end()) {
            known->second.reshaped = vertices_alone && (!known->second.gone || known->second.reshaped);
            known->second.gone = true;
            known->second.captured_again = false;
          } else if (runtime.captured_keys.contains(mesh)) {
            runtime.known[mesh] = {.frame = runtime.frame, .before = runtime.frame, .gone = true, .reshaped = vertices_alone};
          }
          ++runtime.object_report.written;
        }
      }
      if (!sets_held) return;
    }
    if (const auto keys = runtime.index_buffer_sets.find(dest.handle); keys != runtime.index_buffer_sets.end()) {
      for (const uint64_t set_key : keys->second) {
        if (const auto mesh = runtime.cluster_meshes.find(set_key);
            mesh != runtime.cluster_meshes.end()
            && ((mesh->second.indices.Get() == resource && mesh->second.first_byte < end_byte && offset < mesh->second.end_byte)
                || (mesh->second.vertices_held.Get() == resource && mesh->second.first_vertex_byte < end_byte && offset < mesh->second.end_vertex_byte))) {
          mesh->second.rewritten_frame = std::max<uint64_t>(runtime.frame, 1);
          ++marked;
        }
      }
    }
    if (!index_buffer && marked == 0) return;
    const uint32_t logged_bit = 1u << ((kind * 2) + (marked != 0 ? 1 : 0));
    if ((runtime.index_writes_logged & logged_bit) != 0) return;
    runtime.index_writes_logged |= logged_bit;
  }
  constexpr std::array<std::string_view, 6> KINDS = {"update_buffer_region", "update_buffer_region_command", "copy_buffer_region",
                                                     "copy_resource", "map_buffer_region", "the host's upload"};
  constexpr std::array<std::string_view, 4> USAGES = {"default", "immutable", "dynamic", "staging"};
  const std::string range = (size == UINT64_MAX) ? std::string("all of it") : std::format("bytes {} to {}", offset, end_byte);
  renodx::utils::log::i(std::format("[Total War] Ray tracing: the game wrote {} ({} usage, {} bytes) by {}, {}: {} cluster "
                                    "sets made again (the first such write, said once).",
                                    index_buffer ? "an index buffer" : "grass vertices", USAGES[std::min<size_t>(desc.Usage, USAGES.size() - 1)], desc.ByteWidth, KINDS[kind], range, marked));
}

// The game writes a texture (any thread, after its Map): a batched draw's bones there are another soldier's from now on, its
// corners left out this frame (FlushBatch).
inline void OnBatchTextureWritten(uint64_t resource) {
  if (!batch_pending.load(std::memory_order_relaxed)) return;
  const std::unique_lock lock(runtime.mutex);
  for (auto& draw : runtime.batch_draws) {
    if (reinterpret_cast<uint64_t>(draw.animation_texture) == resource) draw.stale = true;
  }
}

inline void OnBatchMapTexture(reshade::api::device*, reshade::api::resource resource, uint32_t, const reshade::api::subresource_box*,
                              reshade::api::map_access access, reshade::api::subresource_data*) {
  if (access != reshade::api::map_access::read_only) OnBatchTextureWritten(resource.handle);
}

inline bool OnBatchUpdateTexture(reshade::api::device*, const reshade::api::subresource_data&, reshade::api::resource resource, uint32_t,
                                 const reshade::api::subresource_box*) {
  OnBatchTextureWritten(resource.handle);
  return false;
}

inline bool OnUpdateIndices(reshade::api::device* device, const void*, reshade::api::resource dest, uint64_t offset, uint64_t size) {
  OnIndexWrite(device, dest, offset, size, INDEX_UPDATE);
  return false;
}

inline bool OnUpdateIndicesCommand(reshade::api::command_list* cmd_list, const void*, reshade::api::resource dest, uint64_t offset, uint64_t size) {
  OnIndexWrite(cmd_list->get_device(), dest, offset, size, INDEX_UPDATE_COMMAND);
  return false;
}

inline bool OnCopyIndices(reshade::api::command_list* cmd_list, reshade::api::resource, uint64_t, reshade::api::resource dest, uint64_t offset, uint64_t size) {
  reflex::internal::OnFrameCall(cmd_list);
  OnIndexWrite(cmd_list->get_device(), dest, offset, size, INDEX_COPY_REGION);
  return false;
}

inline bool OnCopyIndexBuffer(reshade::api::command_list* cmd_list, reshade::api::resource, reshade::api::resource dest) {
  OnIndexWrite(cmd_list->get_device(), dest, 0, UINT64_MAX, INDEX_COPY);
  return false;
}

// A Map for writing: for the log alone (only dynamic and staging buffers map, and neither holds a cluster set:
// PrepareClusterSet); D3D11's always the whole buffer.
inline void OnMapIndices(reshade::api::device* device, reshade::api::resource resource, uint64_t offset, uint64_t size,
                         reshade::api::map_access access, void**) {
  if (!index_maps_logging.load(std::memory_order_relaxed) || access == reshade::api::map_access::read_only) return;
  OnIndexWrite(device, resource, offset, size, INDEX_MAP);
}

// The rays' pictures wait for the meshes' cluster sets again (Trace). runtime.mutex held.
inline void WaitForSets() {
  runtime.sets_wait = true;
  runtime.sets_wait_frames = 0;
  runtime.set_main_worst = 0;
}

// The scene forgotten (a loading screen, the game's device gone): every mesh captured again, its cluster set made again
// (the game's index buffers let go now; this frame's sets and compact draws with them: Trace looks their sets up) and its
// cut-out textures noted again. runtime.mutex held.
inline void ForgetScene() {
#ifdef TWATTILA_HIT_MATERIALS
  rt_material::surfaces.ForgetScene();
#endif
  hit_textures::pages.ReleaseAll();
  runtime.trees.Forget();
  runtime.known.clear();
  ForgetWaiting();
  runtime.mesh_buffers.clear();
  runtime.short_keys.clear();
  runtime.things.Clear();
  runtime.mesh_ranges.clear();
  runtime.new_sets.clear();
  runtime.new_set_bytes = 0;
  runtime.compact.clear();
  runtime.compact_cutoffs.clear();
  runtime.compact_bodies.clear();
  runtime.compact_rows.clear();
  runtime.blended_scene = false;
  runtime.cluster_meshes.clear();
  runtime.picture_sets.clear();
  runtime.plants.clear();
  runtime.index_buffer_sets.clear();
  index_buffers_held.store(false, std::memory_order_relaxed);
  ++runtime.cut_out_scene;
  runtime.cut_out_textures = 0;
  runtime.objects.indirect_probe_source.Reset();
  runtime.kept = {};
  runtime.mask_writes.clear();
  runtime.rewritten_masks = 0;
  runtime.limit_reads.clear();
  runtime.first_set_frame = 0;
  runtime.all_small_frame = 0;
  WaitForSets();
}

// The game's process's video memory as Windows counts it, and the add-on's own part of it by its descriptions (the captured
// vertices, the textures shared with the helper). Whether Windows counts a shared texture in both processes is not known, so both
// numbers stand by themselves. A call into Windows: a report's or a profile's start only.
inline std::string GameMemory() {
  const ComPtr<IDXGIAdapter3> adapter3 = dlaa_bridge::MemoryAdapter(runtime.objects.device.Get());
  if (!adapter3) return "not known (no IDXGIAdapter3)";
  DXGI_QUERY_VIDEO_MEMORY_INFO local = {};
  DXGI_QUERY_VIDEO_MEMORY_INFO non_local = {};
  adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local);
  adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &non_local);
  uint64_t captured_bytes = 0;
  for (const auto& buffer : {runtime.objects.captured, runtime.objects.captured_uv}) {
    if (!buffer) continue;
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    captured_bytes += desc.ByteWidth;
  }
  captured_bytes += dlaa_bridge::bridge.pieces.Bytes();
  uint64_t shared_bytes = 0;
  for (const auto* shared : dlaa_bridge::SetTextures()) shared_bytes += dlaa_bridge::TextureBytes(*shared);
  return std::format("{} MB in video memory of a budget of {} MB, {} MB in shared system memory of {} MB; the add-on's own by their sizes: {} MB "
                     "captured vertices, {} MB of textures shared with the helper",
                     local.CurrentUsage >> 20, local.Budget >> 20, non_local.CurrentUsage >> 20, non_local.Budget >> 20, captured_bytes >> 20,
                     shared_bytes >> 20);
}

}  // namespace internal

// A particle draw (Smoke Shadows): its lit particles streamed out for the next trace or smoke_map.hpp.
constexpr auto OnParticleDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (internal::active.load(std::memory_order_relaxed) || internal::runtime.settings.stream_particles) internal::CaptureParticles(command);
  return {};
};

// The reflections and specular occlusion (the reflection texture: reflected light, the share of samples that met a
// surface; the occlusion: 1 open), traced once a frame at the game's reflection pass (after this frame's trace: its
// G-buffer guides and positions); both null when off or not traced this frame (the pass keeps the game's then).
// `surface_depth` (with the water's reflections on): the pass's depth, the water's in it: the positions and the guides
// again first (the water drawn since: its rays left from the riverbed with its normal, ATN's debug28). `light_buffer`:
// the pass's, for the rays' hits to read this frame's light as the game's own march does, in every Light Bounce mode.
// `environment`: the pass's sky cube, for the whole reflections of a host that has them (Host::environment_copy).
inline std::array<ID3D11ShaderResourceView*, 2> Reflections(ID3D11DeviceContext* native, ID3D11ShaderResourceView* surface_depth = nullptr,
                                                            ID3D11ShaderResourceView* light_buffer = nullptr,
                                                            ID3D11ShaderResourceView* environment = nullptr) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& bridge = dlaa_bridge::bridge;
  if (!(runtime.settings.reflections || runtime.settings.specular_occlusion) || runtime.traced_frame != runtime.frame
      || !bridge.rt_reflection.texture) {
    return {};
  }
  if (runtime.reflected_frame != runtime.frame) {
    runtime.reflected_frame = runtime.frame;
    runtime.water_traced = false;
    if (runtime.settings.reflections && runtime.settings.water_reflections && surface_depth != nullptr
        && internal::host.rewrite_guides != nullptr) {
      auto& objects = runtime.objects;
      ComPtr<ID3D11Resource> resource;
      surface_depth->GetResource(resource.GetAddressOf());
      if (objects.surface_depth_resource != resource.Get()) {
        objects.surface_depth.Reset();
        ComPtr<ID3D11Texture2D> texture;
        D3D11_TEXTURE2D_DESC desc = {};
        if (SUCCEEDED(resource.As(&texture))) texture->GetDesc(&desc);
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        switch (desc.Format) {
          case DXGI_FORMAT_R24G8_TYPELESS:    format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS; break;
          case DXGI_FORMAT_R32G8X24_TYPELESS: format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; break;
          case DXGI_FORMAT_R32_TYPELESS:      format = DXGI_FORMAT_R32_FLOAT; break;
          case DXGI_FORMAT_R16_TYPELESS:      format = DXGI_FORMAT_R16_UNORM; break;
          default:                            break;
        }
        ComPtr<ID3D11Device> device;
        native->GetDevice(device.GetAddressOf());
        D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
        view.Texture2D.MipLevels = 1;
        if (format != DXGI_FORMAT_UNKNOWN && desc.SampleDesc.Count == 1) {
          device->CreateShaderResourceView(resource.Get(), &view, objects.surface_depth.GetAddressOf());
        }
        // Kept only with its view, which holds it: else a later texture at its address would pass for it.
        objects.surface_depth_resource = (objects.surface_depth ? resource.Get() : nullptr);
      }
      if (objects.surface_depth) {
        {
          // The game's bindings back before the guides read the positions and before the helper's signal (TraceReflections).
          // Left bound as UAVs, the runtime unbinds the game's view of a resource bound again for input (D3D11.3 spec 5.3.9.4).
          const auto drawn = (internal::host.drawn_surface != nullptr && runtime.eye[3] != 0.f ? internal::host.drawn_surface(native)
                                                                                               : std::array<ComPtr<ID3D11ShaderResourceView>, 2>{});
          const internal::ComputeState kept(native);
          dlaa_bridge::TakePlaces(static_cast<uint32_t>(runtime.frame), true, runtime.settings.water_soft || runtime.settings.far_water);
          internal::Dispatch(native, (runtime.eye[3] != 0.f ? objects.positions_eye_shader : objects.positions_shader).Get(),
                             {objects.surface_depth.Get(), drawn[0].Get(), drawn[1].Get()},
                             {bridge.rt_positions.uav.Get(), bridge.rt_sun.uav.Get(), bridge.rt_geo_normal.uav.Get()}, &runtime.positions, sizeof(runtime.positions),
                             (runtime.positions.size[0] + 7) / 8, (runtime.positions.size[1] + 7) / 8);
        }
        internal::host.rewrite_guides(native);
        runtime.water_traced = true;
      }
    }
    bool light_copied = false;
    if (runtime.settings.reflections && light_buffer != nullptr && bridge.rt_light.texture) {
      ComPtr<ID3D11Resource> light_resource;
      light_buffer->GetResource(light_resource.GetAddressOf());
      ComPtr<ID3D11Texture2D> light_texture;
      D3D11_TEXTURE2D_DESC light_desc = {};
      if (SUCCEEDED(light_resource.As(&light_texture))) light_texture->GetDesc(&light_desc);
      const bool readable = light_desc.SampleDesc.Count == 1 && light_desc.Width >= runtime.traced_size[0] && light_desc.Height >= runtime.traced_size[1];
      if (readable && light_desc.Format == DXGI_FORMAT_R11G11B10_FLOAT) {
        const D3D11_BOX region = {.left = 0, .top = 0, .front = 0, .right = runtime.traced_size[0], .bottom = runtime.traced_size[1], .back = 1};
        native->CopySubresourceRegion(bridge.rt_light.texture.Get(), 0, 0, 0, 0, light_texture.Get(), 0, &region);
        light_copied = true;
      } else if (readable && light_desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT && !internal::host.light_copy.empty()) {
        auto& shader = runtime.objects.light_copy_shader;
        if (!shader) {
          ComPtr<ID3D11Device> device;
          native->GetDevice(device.GetAddressOf());
          device->CreateComputeShader(internal::host.light_copy.data(), internal::host.light_copy.size(), nullptr, shader.GetAddressOf());
        }
        if (shader) {
          const internal::ComputeState kept(native);
          const std::array<uint32_t, 4> traced_size = {runtime.traced_size[0], runtime.traced_size[1], 0, 0};
          internal::Dispatch(native, shader.Get(), {light_buffer, nullptr}, {bridge.rt_light.uav.Get(), nullptr}, traced_size.data(),
                             sizeof(traced_size), (traced_size[0] + 7) / 8, (traced_size[1] + 7) / 8);
          light_copied = true;
          if (!std::exchange(runtime.light_copy_logged, true)) {
            renodx::utils::log::i(std::format("[Total War] Ray-traced reflections: the hits read the pass's light (R16G16B16A16F, copied), {} x {}.",
                                              traced_size[0], traced_size[1]));
          }
        }
      }
    }
    const bool light_missing = runtime.settings.reflections && light_buffer != nullptr && !light_copied;
    if (light_missing && !std::exchange(runtime.light_missing_logged, true)) {
      renodx::utils::log::w("[Total War] Ray-traced reflections: the pass's light could not be copied; the hits read the radiance cache, without path tracing last frame's picture.");
    }
    // The whole reflections: the cube this very draw would read.
    uint32_t environment_side = 0;
    if (runtime.settings.reflections && !internal::host.environment_copy.empty()) {
      std::string_view missing;
      if ((bridge.shared->rt_nrd_off & dlaa_bridge::RT_NRD_OFF_REFLECT_WHOLE) != 0) {
        missing = "the helper could not take the sky's picture or the surfaces' colours";
      } else if (!internal::host.whole_blurs(native)) {
        missing = "the game's reflection blurs could not be replaced";
      } else {
        environment_side = internal::CopySkyCube(native, environment);
        if (environment_side != 0) {
          runtime.objects.environment = environment;
        } else {
          missing = "the sky's picture could not be copied";
        }
      }
      if (missing != std::exchange(runtime.whole_missing, missing) && !missing.empty()) {
        renodx::utils::log::w(std::format("[Total War] Ray-traced reflections: on smooth surfaces alone: {}.", missing));
      }
      internal::whole_ready.store(environment_side != 0, std::memory_order_relaxed);
    }
    // Only behind guides with their lobe and marks: the frame after the first cube on.
    const bool whole = environment_side != 0 && runtime.settings.reflection_squared_lobe && internal::host.guides_written();
    const bool shares_cache = runtime.settings.reflections && runtime.settings.sharc && runtime.settings.path_tracing;
    const dlaa_bridge::ReflectRequest request = {
        .frame = static_cast<uint32_t>(runtime.frame),
        .width = runtime.traced_size[0],
        .height = runtime.traced_size[1],
        .flags = (runtime.settings.reflections ? dlaa_bridge::RT_REFLECTIONS : 0u)
                 | ((runtime.settings.specular_occlusion && !whole) ? dlaa_bridge::RT_SPECULAR_OCCLUSION : 0u)
                 | (dlaa_bridge::bridge.reconstructing ? dlaa_bridge::RT_REFLECTIONS_RAW : 0u)
                 | (dlaa_bridge::bridge.nrd_ask_reflections ? dlaa_bridge::RT_PATH_NRD : 0u)
                 // Whole: one fresh ray at a pixel, no reuse [NV: RTXPT IntroSample/RTReflections.hlsl:10-16].
                 | ((runtime.settings.reflection_reuse && !whole) ? dlaa_bridge::RT_REFLECTIONS_REUSE : 0u)
                 | (runtime.settings.water_steady ? dlaa_bridge::RT_REFLECTIONS_STEADY : 0u)
                 | (((runtime.settings.water_soft || runtime.settings.far_water) && runtime.water_traced) ? dlaa_bridge::RT_REFLECTIONS_WATER_POSITIONS : 0u)
                 | (runtime.settings.reflection_squared_lobe ? dlaa_bridge::RT_REFLECTIONS_SQUARED_LOBE : 0u)
                 | (light_copied ? dlaa_bridge::RT_REFLECTIONS_LIGHT : 0u)
                 // SHaRC's cache, which this frame's paths filled, and the torches they filled it with. Real torches have no end, so
                 // without the cache too a hit picks from all of them (rt_path.hlsli TORCH_LIGHT_IN_PATHS), else from the 32 nearest.
                 | (shares_cache ? dlaa_bridge::RT_PATH_SHARC : 0u)
                 | (((runtime.settings.reflections && internal::TorchReal()) || (shares_cache && runtime.settings.path_torch_light)) ? dlaa_bridge::RT_PATH_TORCH_LIGHT : 0u)
                 // Only over the scene's light before its fog (this pass's buffer, or the Light Bounce's prepared light): last
                 // frame's picture has its fog in it.
                 | ((runtime.settings.reflection_fog && (light_copied || runtime.bounced_frame == runtime.frame)
                     // Attila's numbers are the last frame's fog draw's, its cube came with the sky's. Without that draw, or at another side: none.
                     && (internal::host.fog_numbers.empty()
                         || (whole && runtime.fog_sky_drawn_frame + 1 >= runtime.frame && runtime.fog_sky_frame + 1 >= runtime.frame
                             && runtime.fog_sky_size == environment_side)))
                        ? dlaa_bridge::RT_REFLECTIONS_FOG
                        : 0u),
        .reflection_flags = (runtime.settings.reflection_graze ? dlaa_bridge::RT_REFLECTION_GRAZE : 0u)
                            | (runtime.settings.water_bent ? dlaa_bridge::RT_REFLECTION_WATER_BENT : 0u)
                            | (internal::host.lobe_roughness_guide ? dlaa_bridge::RT_REFLECTION_LOBE_GUIDE : 0u)
                            | (internal::host.occlusion_round_normal ? dlaa_bridge::RT_REFLECTION_OCCLUSION_NORMAL : 0u)
                            | (light_missing ? dlaa_bridge::RT_REFLECTION_LIGHT_MISSING : 0u)
                            | (whole ? (dlaa_bridge::RT_REFLECTION_WHOLE | (runtime.settings.reflection_limit << dlaa_bridge::RT_REFLECTION_LIMIT_SHIFT)) : 0u)
                            | ((whole && runtime.settings.reflection_material && bridge.specular_f0.texture) ? dlaa_bridge::RT_REFLECTION_MATERIAL : 0u)
                            | ((runtime.settings.far_water && runtime.water_traced && internal::water_lobe_written != nullptr && internal::water_lobe_written(runtime.frame))
                                   ? dlaa_bridge::RT_REFLECTION_WATER_LOBE
                                   : 0u),
        .samples = runtime.settings.reflection_samples,
        // ReSTIR PT's 3 is its own paths' alone (rt_scene.hpp SettingsOf).
        .bounces = runtime.settings.path_tracing ? std::min(runtime.settings.path_bounces, (runtime.settings.unified || runtime.settings.bounce_pt_full) ? 2u : 4u) : 0u,
        .range = runtime.settings.light_bounce_range * internal::RangeScale(),
        // NVIDIA's reach with NVIDIA's ray [NV: RTXPT v1.9.0 SampleUI.h:365].
        .reflection_range = (internal::host.occlusion_round_normal ? 50.f : 10.f) * internal::RangeScale(),
        .view_projection = runtime.traced_view_projection,
        .jitter = runtime.traced_jitter,
        .eye = runtime.eye,
        .drawn_jitter = runtime.drawn_jitter,
        .guides = internal::host.guides_written(),
        .environment_size = (whole ? environment_side : 0u),
        .environment_count = (whole ? runtime.environment_count : 0u),
    };
    const bool reflected = dlaa_bridge::TraceReflections(native, request);
    // Refused: this answer is the split's, and no frame asks again while the helper says so (`missing`).
    const bool refused = whole && bridge.shared != nullptr && (dlaa_bridge::RT_NRD_OFF_REFLECT_WHOLE & bridge.shared->rt_nrd_off) != 0;
    // Water that was not traced has the ground's normal in the guides: the late pass writes its own over it (LATE_BENT).
    bridge.normals_bent = bridge.normals_bent && runtime.water_traced;
    runtime.reflect_whole = reflected && whole && !refused;
    if (reflected != runtime.reflected
        || (reflected && (runtime.water_traced != runtime.water_traced_logged || runtime.reflect_whole != runtime.reflect_whole_logged))) {
      renodx::utils::log::i("[Total War] Ray-traced reflections: ", (reflected ? "tracing" : "not traced (the game's)"),
                            (runtime.reflect_whole ? " at every roughness" : ""),
                            ((reflected && runtime.water_traced) ? ", the water from its own surface" : ""), ".");
      runtime.reflect_whole_logged = runtime.reflect_whole;
      runtime.water_traced_logged = reflected && runtime.water_traced;
    }
    runtime.reflected = reflected;
  }
  if (!runtime.reflected) return {};
  return {bridge.rt_reflection.srv.Get(), bridge.rt_specular.srv.Get()};
}

// rt_reflection.hlsli's rt_reflection_flags.y for this frame's reflections.
inline uint32_t ReflectionForm() {
  const std::shared_lock lock(internal::runtime.mutex);
  const auto& runtime = internal::runtime;
  if (internal::host.environment_copy.empty() || !runtime.reflected || runtime.reflected_frame != runtime.frame) return 0u;
  return (runtime.reflect_whole ? 1u : 0u) | (runtime.settings.reflection_squared_lobe ? 2u : 0u);
}

// Binds the ray-traced reflections (t47, with the reflections on) and the specular occlusion (t46, with it on) for the game's
// reflection pass's draw or dispatch (`compute`), or unbinds them (`bind` false); a draw's b10 says whether the water
// was traced from its own surfaces (`surface_depth`, `environment`: Reflections) and the reflections' form (ReflectionForm). True: the
// reflections are bound (the pass leaves out its screen-space march; rt_reflection.hlsli).
inline bool BindReflections(reshade::api::command_list* cmd_list, bool compute, bool bind, ID3D11ShaderResourceView* surface_depth = nullptr,
                            ID3D11ShaderResourceView* light_buffer = nullptr, ID3D11ShaderResourceView* environment = nullptr) {
  ID3D11DeviceContext* native = internal::NativeContext(cmd_list);
  if (native == nullptr) return false;
  const auto views = (bind && internal::active.load(std::memory_order_relaxed)) ? Reflections(native, surface_depth, light_buffer, environment)
                                                                                 : std::array<ID3D11ShaderResourceView*, 2>{};
  bool reflected = false;
  bool occluded = false;
  ID3D11Buffer* flags = nullptr;
  const uint32_t form = (views[0] != nullptr ? ReflectionForm() : 0u);
  {
    const std::shared_lock lock(internal::runtime.mutex);
    reflected = views[0] != nullptr && internal::runtime.settings.reflections;
    occluded = views[1] != nullptr && internal::runtime.settings.specular_occlusion && (form & 1u) == 0u;
    if (const std::array<uint32_t, 4> values = {internal::runtime.water_traced ? 1u : 0u, form, 0u, 0u}; reflected && !compute && (values[0] | values[1]) != 0u) {
      flags = internal::runtime.objects.reflection_flags.Get();
      native->UpdateSubresource(flags, 0, nullptr, values.data(), 0, 0);
    }
  }
  const std::array<ID3D11ShaderResourceView*, 2> bound = {occluded ? views[1] : nullptr, reflected ? views[0] : nullptr};
  if (compute) {
    native->CSSetShaderResources(46, static_cast<UINT>(bound.size()), bound.data());
  } else {
    native->PSSetShaderResources(46, static_cast<UINT>(bound.size()), bound.data());
    native->PSSetConstantBuffers(10, 1, &flags);
  }
  return reflected;
}

// The game's screen-space reflection march and its blurs (Warhammer, Warhammer II: environment_specular_light raycast,
// filter_blur): left out while the ray-traced reflections replace it in the resolve. True: dispatch.
inline bool OnReflectionMarch(reshade::api::command_list* cmd_list) {
  ID3D11DeviceContext* native = internal::NativeContext(cmd_list);
  if (native == nullptr || !internal::active.load(std::memory_order_relaxed)) return true;
  const auto views = Reflections(native);
  const std::shared_lock lock(internal::runtime.mutex);
  return views[0] == nullptr || !internal::runtime.settings.reflections;
}

constexpr auto OnSceneDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::IndirectArguments>) {
    if (!internal::active.load(std::memory_order_relaxed) || !dlaa_bridge::bridge.ray_tracing) return {};
    // Before the draw while Ray-Traced Shadows Only skips it, as below.
    if (internal::skipping_casters.load(std::memory_order_relaxed)) {
      internal::CaptureIndirect<Context>(command, nullptr);
      return {};
    }
    return {.post_callback = internal::CaptureIndirect<Context>};
  } else if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                       && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    // Nothing without the bridge's ray tracing textures (menus: the helper not started; ATN's debug28 menu at 140 fps).
    if (!internal::active.load(std::memory_order_relaxed) || !dlaa_bridge::bridge.ray_tracing) return {};
    // Before the draw too while Ray-Traced Shadows Only skips it (rt_scene OnCasterDraw, a raw draw event): a post callback
    // has command_action draw it itself, into the skipped sun map (Thrones' terrain BFD9331A / 0BF40414: 678 draws a frame).
    if (!command.template GetCallbackData<SceneShader>().cascade_keep.empty()
        || internal::skipping_casters.load(std::memory_order_relaxed)) {
      internal::CaptureDraw<Context>(command, nullptr);
      return {};
    }
    return {.post_callback = internal::CaptureDraw<Context>};
  }
};

// The Light Bounce's trace (path traced when on) for a host's own bounce passes: see internal::TraceLightBounce.
using internal::ResolvedBounce;
using internal::TraceLightBounce;

// The game's units in a metre: Host::campaign_metre on the campaign map, else 1.
using internal::RangeScale;

// Path-Traced Ambient takes the game's ambient out this frame (internal::PathsReplaceAmbientNow).
inline bool PathsReplaceAmbient() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::PathsReplaceAmbientNow();
}

// Rays cast the sun's shadow and did last frame: a pass before this frame's trace may count on them (a frame with no trace: at most one).
inline bool SunShadowsTraced() {
  auto& runtime = internal::runtime;
  const std::shared_lock lock(runtime.mutex);
  return runtime.settings.sun_shadows && internal::TracedLately();
}

// Whether the rays hold what a campaign map's baked far shadow map holds (sun_replace_maps.hpp baked_held): the far trees' cards, and the
// casters and the ground out of the view from all four squares of this frame's sun map. Its width tells the in-game Shadows setting, so how
// far the last square reaches: `smallest_map` to `largest_map` are the widths of the settings where that is far enough (each game's
// AttachAddon says how far that is). [OURS OP-354: NVIDIA's own renderers never keep a game's shadow map beside the rays, so they have no
// rule for when to drop one.]
inline bool CampaignFarShadowsHeld(UINT smallest_map, UINT largest_map) {
  auto& runtime = internal::runtime;
  const std::shared_lock lock(runtime.mutex);
  return frame_history::campaign_frames.load(std::memory_order_relaxed) != 0 && runtime.settings.far_tree_shadows
         && runtime.settings.casters_out_of_view && runtime.ground_square == 4 && runtime.ground_map_width >= smallest_map
         && runtime.ground_map_width <= largest_map;
}

// The shared set goes before the next frame draws (anti_aliasing SetWillChange): no trace stands any more, so that frame is drawn as a
// battle's first one, with the game's AO and shadow casters, which its own trace then replaces. On the game's thread, at present.
// `paths_replace` stays: Path-Traced Ambient takes the game's ambient and AO out before that trace, both would light the frame twice
// (its first trace failed: one frame without either, as after every new set).
inline void DropTrace() {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& objects = runtime.objects;
  // A wait for the cut-outs' masks that ended before the last trace stays ended (Trace asks which came later; never is 0 there): else
  // the first trace after each exchange starts the upscaler's history again.
  if (runtime.uncounted_frame + 1 < runtime.traced_frame + 1) {
    runtime.uncounted_frame = UINT64_MAX;
  }
  runtime.traced_frame = UINT64_MAX;
  runtime.occlusion_frame = UINT64_MAX;
  objects.traced_ambient.Reset();
  runtime.sun_ask_frame = UINT64_MAX;
  runtime.sun_share_frame = UINT64_MAX;
  // The game's AO keeps its own blurs in that frame.
  dlaa_bridge::bridge.nrd_ambient = false;
#if defined(RENODX_TW_TRACED_GI_FORM)
  dlaa_bridge::bridge.ambient_half = false;
#endif
  if (objects.occlusion || objects.sun_occlusion) {
    ComPtr<ID3D11DeviceContext> native;
    objects.device->GetImmediateContext(native.GetAddressOf());
    constexpr std::array<ID3D11ShaderResourceView*, 2> NONE = {};
    native->PSSetShaderResources(49, static_cast<UINT>(NONE.size()), NONE.data());
  }
  objects.sun_occlusion.Reset();
  objects.sun_occlusion_srv.Reset();
  objects.sun_occlusion_uav.Reset();
  objects.occlusion.Reset();
  objects.occlusion_srv.Reset();
  objects.occlusion_uav.Reset();
  internal::PublishAmbientReplaced();
}

// The sun light's occlusion for the patched sun shaders this frame (the screen-space shadows' `screen_space` mask, or
// null without it, and the traced sun's, the darker); null: no traced sun this frame (the screen-space mask alone).
// `high_definition`: a main-view deferred sun draw whose light has no limit at 1: where the sun was in the torches' memory this frame
// it takes its share out of that (1 - K, K above 1 where the pixel's one pick was the sun), with the share's own colour. Every other
// reader (water, particles, forward passes: SunOcclusion) keeps the exact ray's. No share beside a screen-space mask.
inline ID3D11ShaderResourceView* Occlusion(ID3D11DeviceContext* native, ID3D11ShaderResourceView* screen_space, bool high_definition = false) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& objects = runtime.objects;
  const auto& bridge = dlaa_bridge::bridge;
  const bool share = high_definition && screen_space == nullptr && runtime.sun_share_frame == runtime.frame;
  // Coloured Shadows' filter at t50 (screen_space_shadows' TINT_SLOT), and in its alpha the share cloth lets through (RT_SCENE_SUN_SHEETS), with
  // this frame's trace, else none.
  ID3D11ShaderResourceView* tint = nullptr;
  if ((runtime.settings.coloured_shadows || runtime.settings.sun_through_sheets) && runtime.traced_frame == runtime.frame) {
    // The share's own colour once the helper says that it writes the share; until then, and where it refuses the sun, the exact ray's.
    tint = ((share && runtime.sun_ok) ? bridge.rt_sun_share_tint.srv.Get() : bridge.rt_tint.srv.Get());
  }
  native->PSSetShaderResources(50, 1, &tint);
  if (!runtime.settings.sun_shadows || runtime.traced_frame != runtime.frame) return nullptr;
  // Beside a share too: water, particles and the forward passes read it, and `occlusion_frame` keeps the shadow map's casters skipped
  // (rt_scene.hpp SunOcclusion, CastersSkipped).
  if (runtime.occlusion_frame != runtime.frame) {
    if (!internal::MakeOcclusion(DXGI_FORMAT_R8_UNORM, std::addressof(objects.occlusion), std::addressof(objects.occlusion_srv), std::addressof(objects.occlusion_uav))) return nullptr;
    // Not bound for the pixel shaders while written.
    ID3D11ShaderResourceView* none = nullptr;
    native->PSSetShaderResources(49, 1, &none);
    const internal::ComputeState kept(native);
    const std::array<uint32_t, 4> size = {runtime.traced_size[0], runtime.traced_size[1], 0, 0};
    internal::Dispatch(native, objects.occlusion_shader.Get(), {bridge.rt_visibility.srv.Get(), screen_space},
                       {objects.occlusion_uav.Get(), nullptr}, size.data(), sizeof(size), (bridge.input_width + 7) / 8, (bridge.input_height + 7) / 8);
    runtime.occlusion_frame = runtime.frame;
  }
  return share ? objects.sun_occlusion_srv.Get() : objects.occlusion_srv.Get();
}

// The Debug View (Settings.debug_view; DEBUG_VIEW_ALL: the first eight tiled, over it the light cache's pictures) over `target`, the tone mapper's output (the bridge
// textures' size, or the traced one with Host::depth_at_render_size; RGBA16F): that effect's result this frame as the
// picture (rt_debug; magenta where it made none).
inline void DrawDebugView(ID3D11DeviceContext* native, ID3D11Texture2D* target) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& objects = runtime.objects;
  const auto& bridge = dlaa_bridge::bridge;
  const uint32_t view = runtime.settings.debug_view;
  if (view == 0 || !objects.debug_shader || !bridge.ray_tracing) return;
  D3D11_TEXTURE2D_DESC desc = {};
  target->GetDesc(&desc);
  const bool render_sized = internal::host.depth_at_render_size && desc.Width == runtime.traced_size[0] && desc.Height == runtime.traced_size[1];
  if (((desc.Width != bridge.width || desc.Height != bridge.height) && !render_sized) || desc.SampleDesc.Count != 1 || desc.ArraySize != 1
      || desc.MipLevels != 1 || (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && desc.Format != DXGI_FORMAT_R16G16B16A16_TYPELESS)) {
    return;
  }
  D3D11_TEXTURE2D_DESC current = {};
  if (objects.debug_texture) objects.debug_texture->GetDesc(&current);
  if (current.Width != desc.Width || current.Height != desc.Height) {
    objects.debug_uav.Reset();
    objects.debug_texture.Reset();
    D3D11_TEXTURE2D_DESC debug_desc = desc;
    debug_desc.Usage = D3D11_USAGE_DEFAULT;
    debug_desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    debug_desc.CPUAccessFlags = 0;
    debug_desc.MiscFlags = 0;
    const D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
    if (FAILED(objects.device->CreateTexture2D(&debug_desc, nullptr, objects.debug_texture.GetAddressOf()))
        || FAILED(objects.device->CreateUnorderedAccessView(objects.debug_texture.Get(), &uav_desc, objects.debug_uav.GetAddressOf()))) {
      objects.debug_uav.Reset();
      objects.debug_texture.Reset();
      return;
    }
  }
  // The views' results (rt_debug's t0-t6) and which this frame made.
  const bool traced = runtime.traced_frame == runtime.frame;
  const bool reflected = runtime.reflected && runtime.reflected_frame == runtime.frame;
  const std::array<bool, 8> made = {traced && runtime.settings.sun_shadows,
                                    traced && runtime.settings.ambient_occlusion,
                                    runtime.bounced_frame == runtime.frame,
                                    reflected && runtime.settings.reflections,
                                    reflected && runtime.settings.specular_occlusion,
                                    traced && runtime.lights_traced,
                                    traced && runtime.settings.fog_shadows,
                                    runtime.debug_ambient_frame == runtime.frame && objects.debug_ambient};
  uint32_t made_bits = 0;
  for (size_t index = 0; index < made.size(); ++index) made_bits |= made[index] ? (1u << index) : 0u;
  // The pictures of the light cache, in the Light Bounce's place (alpha 0; a helper that makes none leaves its light there).
  if (made[2] && view > DEBUG_VIEW_ALL && runtime.settings.sharc && runtime.settings.path_tracing) made_bits |= 1u << (view - 1);
  struct DebugConstants {
    std::array<uint32_t, 4> view;
    std::array<float, 4> size;
    std::array<float, 4> ao_mapping;
  };
  const DebugConstants constants = {
      .view = {view, made_bits, static_cast<uint32_t>(runtime.lights.size()), runtime.bounce_scale},
      .size = {static_cast<float>(runtime.traced_size[0]), static_cast<float>(runtime.traced_size[1]), static_cast<float>(desc.Width),
               static_cast<float>(desc.Height)},
      .ao_mapping = {runtime.debug_ambient_mapping, 0.f, 0.f, 0.f},
  };
  {
    const internal::ComputeState kept(native);
    // t2-t7 here (put back after), t0-t1 by Dispatch.
    BoundSlots<ID3D11ShaderResourceView, 6> game_views;
    native->CSGetShaderResources(2, static_cast<UINT>(game_views.size()), game_views.data());
    const std::array<ID3D11ShaderResourceView*, 6> results = {bridge.rt_bounce.srv.Get(),     bridge.rt_reflection.srv.Get(),
                                                              bridge.rt_specular.srv.Get(),   bridge.rt_light_mask.srv.Get(),
                                                              bridge.rt_fog.srv.Get(),        objects.debug_ambient.Get()};
    native->CSSetShaderResources(2, static_cast<UINT>(results.size()), results.data());
    internal::Dispatch(native, objects.debug_shader.Get(), {bridge.rt_visibility.srv.Get(), bridge.rt_ambient.srv.Get()},
                       {objects.debug_uav.Get(), nullptr}, &constants, sizeof(constants), (desc.Width + 7) / 8, (desc.Height + 7) / 8);
    native->CSSetShaderResources(2, static_cast<UINT>(game_views.size()), game_views.data());
  }
  native->CopyResource(target, objects.debug_texture.Get());
}

// What Path-Traced (ReSTIR PT) does now, for its line on the page: not asked in the last frame (a menu, no Ray
// Reconstruction), its pipelines on their way, running, off after a GPU reset, too little free video memory for it, or path
// tracing without it.
enum class UnifiedState : uint8_t { NOT_ASKED, GETTING_READY, RUNS, PAUSED, NO_ROOM, FALLS_BACK };
inline UnifiedState UnifiedStateNow() {
  const auto& runtime = internal::runtime;
  const std::shared_lock lock(internal::runtime.mutex);
  // Its denoiser could not be made: not asked any more (UnifiedAsked), and the page says so.
  if (runtime.settings.unified && runtime.settings.path_tracing && dlaa_bridge::bridge.nrd_ask_bounce && internal::PairRefused()) {
    return UnifiedState::FALLS_BACK;
  }
  // The mode, or the Light Bounce alone.
  const auto asked = [&runtime](uint64_t frame) { return frame != UINT64_MAX && frame + 1 >= runtime.frame; };
  if (!asked(runtime.unified_ask_frame) && !asked(runtime.bounce_pt_ask_frame)) return UnifiedState::NOT_ASKED;
  if (runtime.unified_runs) return UnifiedState::RUNS;
  if (runtime.unified_paused) return UnifiedState::PAUSED;
  if (runtime.unified_no_room) return UnifiedState::NO_ROOM;
  return (!runtime.unified_never && GetTickCount64() < runtime.unified_ready_tick) ? UnifiedState::GETTING_READY : UnifiedState::FALLS_BACK;
}

// Whether the mod's older torch shadows stand in for Path-Traced Torch Light, for its line on the page: the helper could not make its denoiser.
inline bool TorchesStandIn() {
  const auto& runtime = internal::runtime;
  const std::shared_lock lock(internal::runtime.mutex);
  return runtime.settings.torch_di && runtime.settings.local_lights && !internal::ReconstructionExpected(runtime.settings) && internal::PairRefused();
}

// Every present: the settings and a new frame; scene keys unseen for RELEASE_FRAMES forgotten (the helper released them).
inline void Update(const Settings& settings) {
  ray_regeneration::Update();
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  internal::ForgetGoneBuffers();  // without the rays too: the list ends with its frame
  constexpr uint64_t STATUS_LINE_DELAY_MS = 3000;
  if (!(runtime.settings == settings)) runtime.status_log_time = GetTickCount64() + STATUS_LINE_DELAY_MS;
  if (runtime.settings.torch_real != settings.torch_real) {
    // The other form's light would fade out of the light cache over its whole history.
    camera_cut::untold_cut.store(true, std::memory_order_relaxed);
  }
  if (runtime.settings.reflections_unified != settings.reflections_unified) {
    // Ray Reconstruction starts again on the other rays' noise [NV: RTXDI FullSample SceneRenderer.cpp:1657].
    dlaa_bridge::bridge.reset_next[dlaa_bridge::EVALUATE] = true;
  }
  runtime.settings = settings;
  internal::whole_ready.store(false, std::memory_order_relaxed);
  internal::torch_real_wanted.store(settings.torch_real && settings.local_lights, std::memory_order_relaxed);
  const bool nrd = internal::NrdAsked(settings);
  dlaa_bridge::bridge.nrd_ask_bounce = nrd && settings.light_bounce;
  dlaa_bridge::bridge.nrd_ask_reflections = nrd && settings.reflections;
#if defined(RENODX_TW_TRACED_GI_FORM)
  // The sun's denoiser asks no material. The paths ask for the cloth that light goes through, whatever cleans them (dlaa_helper rt_path.hlsli
  // SeenSheet), ReSTIR PT's shine for the plants too (rt_rtxdi_pt_bridge.hlsli PtStrand). So does the torches' memory, with or without paths
  // (rt_light_surface.cs_5_0.hlsl), and the sun's light through it.
  material_id::SetMarks(material_id::MARKS_RAYS, (nrd && (settings.ambient_occlusion || settings.light_bounce || settings.reflections || settings.specular_occlusion))
                                                     || (settings.path_tracing && settings.light_bounce) || (settings.torch_di && settings.local_lights)
                                                     || settings.sun_through_sheets);
#endif
  const uint32_t nrd_off = (dlaa_bridge::bridge.shared != nullptr) ? dlaa_bridge::bridge.shared->rt_nrd_off : 0u;
  dlaa_bridge::bridge.nrd_bounce = dlaa_bridge::bridge.nrd_ask_bounce && (nrd_off & dlaa_bridge::RT_NRD_OFF_BOUNCE) == 0;
  // NVIDIA's NRD takes the torches wherever Ray Reconstruction does not, whatever the Denoiser row says [NV: RTXDI FullSample fdbd9b3
  // SceneRenderer.cpp:890-898]: AMD's Ray Regeneration takes no light of theirs, and Built-in has nothing for a few rays' noise, as for
  // the sun's soft shadows there (BuiltInSoftSun).
  internal::torch_pair_wanted.store(settings.torch_di && settings.local_lights && !internal::ReconstructionExpected(settings) && !internal::PairRefused(),
                                    std::memory_order_relaxed);
  dlaa_bridge::bridge.nrd_reflections = dlaa_bridge::bridge.nrd_ask_reflections && (nrd_off & dlaa_bridge::RT_NRD_OFF_REFLECTIONS) == 0;
  if (!dlaa_bridge::bridge.rt_sun_share.texture) {
    runtime.objects.sun_occlusion.Reset();
    runtime.objects.sun_occlusion_srv.Reset();
    runtime.objects.sun_occlusion_uav.Reset();
  }
  if (!dlaa_bridge::bridge.nrd_ask_bounce) {
    runtime.objects.resolved_bounce = {};  // its memory with the bounce or the denoiser off, or Ray Reconstruction on
    if (runtime.bounce_resolved) {
      // The caller's `traced` holds an older bounce than the one that just went: no miss keeps it (TraceLightBounce).
      runtime.bounce_size = {};
      runtime.bounce_resolved = false;
    }
  }
  if (!settings.smoke_shadows && !settings.stream_particles) {
    runtime.particle_stream = {};
    runtime.particles = 0;
  } else if (runtime.particles_frame + 1 < runtime.frame) {
    // No smoke since the frame before last: the game's pictures don't live on through its next map.
    runtime.particle_stream.cards.ready = false;
    runtime.particle_stream.cards.pictures.Reset();
  }
  dlaa_bridge::bridge.details = settings.debug_log;
  internal::index_maps_logging.store(settings.debug_log && (runtime.index_writes_logged & (1u << (2 * internal::INDEX_MAP))) == 0,
                                     std::memory_order_relaxed);
  internal::active.store(internal::Enabled(), std::memory_order_relaxed);
  // Only while the host says what moves: else a ship or siege tower that left the view would stay where it left it.
  const bool keep_seen = settings.keep_seen_casters && (internal::host.moving_known == nullptr || internal::host.moving_known());
  const bool keep_placed = internal::host.keep_placed && (settings.casters_out_of_view || keep_seen)
                           && (internal::host.placed_row == nullptr || *internal::host.placed_row != 0.f);
  runtime.keep_seen = keep_placed && keep_seen;
  if (!runtime.keep_seen && !runtime.ground.places.empty()) {
    runtime.ground = {};
  }
  // The whole list with the rays tracing the torches, or for the paths alone [NV: RTXDI FullSample
  // SceneRenderer.cpp:1472-1480 PrepareLights: every light, every frame], Smoke Light or the fog march; else the list is forgotten here, not at a
  // light draw.
  const bool all_lights = internal::ListedWhole(settings) || internal::AirKeepsTorches(settings);
  internal::all_lights_wanted.store(all_lights, std::memory_order_relaxed);
  if (!all_lights) {
    runtime.light_history.Clear();
  }
  const uint64_t tick = GetTickCount64();
  if (runtime.traced_frame == runtime.frame || runtime.uncounted_frame == runtime.frame) runtime.traced_tick = tick;
  // The traced frame's census (this present comes before the frame trace's, which saves it), then cleared.
  if (frame_trace::Tracing()) {
    using namespace internal;
    std::array<uint32_t, CENSUS_COUNT> counts = {};
    for (size_t field = 0; field < counts.size(); ++field) {
      counts[field] = census[field].exchange(0, std::memory_order_relaxed);
    }
    census_sun_map.store(false, std::memory_order_relaxed);
    const std::string push_split =
        (census_listening ? std::format("sampler {}, views {}, other {}", counts[CENSUS_PUSH_SAMPLERS], counts[CENSUS_PUSH_VIEWS],
                                        counts[CENSUS_PUSH_OTHER])
                          : std::string("not counted: an on-demand trace"));
    frame_trace::Mark(std::format(
        "RT capture census: captures {}; short-path hits {}; short key ambiguous {}; known by full key {}; new {} (first {}, again {}); "
        "placed {} (in turn {}, rested {}); dynamic {} (redrawn {}); cascade-only {}; left out {}; buffers described {}; "
        "push_descriptors by type ({})",
        counts[CENSUS_CAPTURES], counts[CENSUS_SHORT_HITS], counts[CENSUS_SHORT_AMBIGUOUS], counts[CENSUS_KNOWN],
        counts[CENSUS_NEW_FIRST] + counts[CENSUS_NEW_AGAIN], counts[CENSUS_NEW_FIRST], counts[CENSUS_NEW_AGAIN], counts[CENSUS_PLACED],
        counts[CENSUS_PLACED_IN_TURN], counts[CENSUS_PLACED_RESTED], counts[CENSUS_DYNAMIC], counts[CENSUS_DYNAMIC_REDRAWN],
        counts[CENSUS_CASCADE], counts[CENSUS_LEFT_OUT], counts[CENSUS_DESCRIBED], push_split));
    frame_trace::Mark(std::format(
        "sun map census: draws {} (quadrants {} {} {} {}); skipped at the draw {}; kept for the out-of-view capture {}; seen by the "
        "cut-out census {}",
        counts[CENSUS_SUN_DRAWS], counts[CENSUS_SUN_QUADRANT_0], counts[CENSUS_SUN_QUADRANT_1], counts[CENSUS_SUN_QUADRANT_2],
        counts[CENSUS_SUN_QUADRANT_3], counts[CENSUS_SUN_SKIPPED], counts[CENSUS_SUN_KEPT], counts[CENSUS_SUN_CUT_OUT]));
  }
  // The push_descriptors census listens from the present before a traced frame (FrameTrace) to that frame's end.
  if (const bool listen = frame_trace::Wanted(); listen != internal::census_listening) {
    internal::census_listening = listen;
    if (listen) {
      reshade::register_event<reshade::addon_event::push_descriptors>(internal::OnCensusPushDescriptors);
    } else {
      reshade::unregister_event<reshade::addon_event::push_descriptors>(internal::OnCensusPushDescriptors);
    }
  }
  ++runtime.frame;
  runtime.last_ground_square = std::exchange(runtime.ground_square, 0u);
  runtime.ground_map_width = 0;
  hit_textures::pages.Present();
  runtime.trace_depth.Reset();
  if (runtime.address_space_present == runtime.frame + 1) {
    internal::address_space_after_present.store(true, std::memory_order_relaxed);
  } else if (runtime.address_space_present == runtime.frame) {
    runtime.address_space_present = 0;
    renodx::utils::log::i("[Total War] Ray tracing: the next present: ", device_end::FreeAddressSpace(), ".");
  }
  // A release's later line (a walk) SCENE_GONE_FRAMES presents on, or one present later when the chain's L3 walks in this
  // one (its flag above): one walk a present.
  if (runtime.address_space_release != 0 && runtime.frame >= runtime.address_space_release + internal::SCENE_GONE_FRAMES
      && runtime.address_space_present != runtime.frame + 1) {
    renodx::utils::log::i(std::format("[Total War] Ray tracing: {} presents after the loading screen's release: {}.",
                                      runtime.frame - runtime.address_space_release, device_end::AddressSpace()));
    runtime.address_space_release = 0;
  }
  // Capture's depth-stencil view read again next frame: none of the game's held past its frame (a resize's old depth goes).
  runtime.depth_seen = {};
  runtime.game_ao.Reset();
  runtime.objects.no_ambient_cube.source.Reset();
  runtime.objects.no_environment.source.Reset();
  runtime.indirect_arguments_buffer.Reset();
  internal::light_frame.store((runtime.frame << 2) | (uint64_t{settings.local_lights} << 1) | uint64_t{settings.local_lights || settings.lights_collected}, std::memory_order_relaxed);
  // The helper started its ray tracing again (a GPU fault or hang removed its device, or a request failed), released its
  // scene after 10 s without a trace (the rays off, a menu) or resumed it after a stall (dlaa_helper main.cpp: the stalled
  // resume's ++rt_device): every mesh captured again. Only the first is a warning.
  if (const uint32_t device = dlaa_bridge::RayTracingDevice(); device != runtime.helper_device) {
    runtime.helper_device = device;
    // The new scene's learned light (shade, sky scale, base colour) starts empty (dlaa_helper rt_d3d12.hpp EnsureCache:
    // new buffers, zeroed) and nothing is learned while RT_PATH_AMBIENT came within 2 frames (PATH_KEEP_LIGHT_FRAMES):
    // Path-Traced Ambient's warm-up again, else its far bounce stays grey and its sky dark. The game's AO with it
    // (AmbientReplacedNow).
    runtime.path_frames = 0;
    runtime.path_ambient_on = false;
    runtime.known.clear();
    internal::ForgetWaiting();
    runtime.things.Clear();
    runtime.short_keys.clear();
    // What came after the last trace was placed in the scene that is gone.
    runtime.late_frame = UINT64_MAX;
    runtime.late_counts = {};
    hit_textures::pages.NewScene();
    // Its sets go again, more than one request takes, and a battle loaded behind another window (no ForgetScene) has all new ones.
    internal::WaitForSets();
    for (auto& [set_key, mesh] : runtime.cluster_meshes) mesh.sent = false;
    if (internal::Enabled() || dlaa_bridge::bridge.ray_tracing) {
#if defined(_WIN64)
      const std::string address_space;
#else
      const std::string address_space = "; " + device_end::FreeAddressSpace();
      // The chain where its last lines come (OnPresentAddressSpace registered), and not again while it runs.
      if (internal::address_space_callback.load(std::memory_order_relaxed) && !runtime.address_space_trace && runtime.address_space_present == 0) {
        runtime.address_space_capture = true;
      }
#endif
      if (tick >= runtime.traced_tick + internal::HELPER_IDLE_RELEASE_MS) {
        renodx::utils::log::i("[Total War] Ray tracing: the helper let its scene go after 10 s without rays, the scene is captured again",
                              address_space, ".");
      } else {
        renodx::utils::log::w("[Total War] Ray tracing: the helper started again (why: renodx-tw-dlaa64.log), the scene is captured again",
                              address_space, ".");
        // The status line again for the new device: the last one named the old device's (R.U.S.E.'s plan, R-330).
        runtime.status_log_time = tick + STATUS_LINE_DELAY_MS;
      }
    }
  }
  // What the helper had no room for waits and is captured again as soon as there is, the longest waiting first; nothing waits for an answer
  // [NV: RTXMG streaming.cpp:20-37]. Until then a rewritten mesh stands in its old shape, every other one is missing.
  const auto placed_meshes = [&] {
    std::vector<kept_casters::Mesh> meshes;
    for (const auto& [key, seen] : runtime.known) {
      if (!seen.placed_mesh) continue;
      meshes.push_back({.frame = seen.frame, .triangles = seen.triangles, .corners = seen.corners,
                        .grass = runtime.keep_seen && seen.grass});
    }
    return meshes;
  };
  if (dlaa_bridge::RoomAnswer room; dlaa_bridge::ReadRoom(&room)) {
    size_t refused = 0;
    for (const dlaa_bridge::RtRefused& entry : room.refused) {
      const auto known = runtime.known.find(entry.key);
      // Another scene's, or captured again since: that capture's answer counts [NV: vk_lod_clusters scene_streaming.cpp:540-547].
      if (known == runtime.known.end() || known->second.captured_frame != entry.frame) continue;
      ++refused;
      runtime.room_refused_frame = entry.frame;
      internal::Runtime::Known& seen = known->second;
      // Its buffers went since: another mesh comes under this key.
      if (!seen.gone || seen.reshaped) {
        auto& waiting = runtime.waiting.try_emplace(entry.key, internal::Runtime::Waiting{.first_frame = entry.frame}).first->second;
        waiting.last_frame = seen.frame;
        waiting.triangles = seen.triangles;
        waiting.corners = seen.corners;
        waiting.asked_frame = 0;
      }
      if (entry.stands == 0) {
        runtime.known.erase(known);
      } else if (!seen.gone && seen.over_old) {
        seen.gone = true;
        seen.reshaped = true;
        seen.captured_again = false;
      } else if (!seen.gone) {
        // Captured once more: the helper has it as it was.
        seen.triangles = seen.triangles_before;
        seen.corners = (seen.corners != 0 ? seen.triangles_before * 3 : 0u);
#ifdef TWATTILA_HIT_MATERIALS
        seen.held.corners = seen.corners_before;
#endif
      }
    }
    if (refused != 0 && !std::exchange(runtime.waiting_logged, true)) {
      renodx::utils::log::i(std::format("[Total War] Ray tracing: the helper has no room for {} meshes: they wait for it (said once).", refused));
    }
    const auto answered = [&](uint32_t frame) { return static_cast<int32_t>(room.frame - frame) >= 0; };
    std::erase_if(runtime.sent_stills, [&](const auto& sent) { return answered(sent.frame); });
    // Asked, answered, and no entry came: it is there. One not asked and not drawn any more goes, too [NV: rtx_blas_build_budget.cpp:117-126;
    // hers is one frame, our placed meshes are looked at every PLACE_TURNS].
    erase_if(runtime.waiting, [&](const auto& entry) {
      const auto& mesh = entry.second;
      return (mesh.asked_frame != 0) ? answered(static_cast<uint32_t>(mesh.asked_frame)) : mesh.last_frame + kept_casters::UNSEEN_FRAMES < runtime.frame;
    });
    if (runtime.waiting.empty()) {
      runtime.granted.clear();
    } else if (runtime.traced_frame + 1 == runtime.frame || runtime.uncounted_frame + 1 == runtime.frame) {
      // The plan, behind a traced frame alone: drawn in the last frame first, then the oldest, then the smallest; a grant nobody used lapses,
      // the place stays [NV: rtx_scene_manager.cpp:802-806, rtx_blas_build_budget_planner.h:82-119].
      runtime.granted.clear();
      std::vector<std::pair<uint64_t, internal::Runtime::Waiting>> places;
      for (const auto& [key, mesh] : runtime.waiting) {
        if (mesh.asked_frame == 0) places.emplace_back(key, mesh);
      }
      std::ranges::sort(places, {}, [&](const auto& place) {
        const auto& [key, mesh] = place;
        return std::tuple{mesh.last_frame + 1 < runtime.frame, mesh.first_frame, mesh.triangles, key};
      });
      // What goes for them: what is missing is added up, what is on its way back taken off, the least recently drawn go until it is covered
      // [NV: rtx_opacity_micromap_manager.cpp:2054, :2571-2610]. Not before the last cut is in the numbers [NV: vk_lod_clusters
      // scene_streaming.cpp:535-550], and only where the host keeps what is out of view.
      const bool may_cut = keep_placed && runtime.room_drawn_before == 0 && answered(runtime.room_cut_frame);
      kept_casters::Missing missing = {.meshes = places.size()};
      for (const auto& mesh : std::views::values(places)) {
        missing.triangles += mesh.triangles;
        missing.corners += mesh.corners;
      }
      const auto less = [&](const std::array<uint64_t, 3>& there) {
        missing.meshes -= std::min(missing.meshes, there[0]);
        missing.triangles -= std::min(missing.triangles, there[1]);
        missing.corners -= std::min(missing.corners, there[2]);
      };
      const std::array<uint64_t, 3> coming = {room.coming[0], room.coming[1], room.coming[2]};
      const auto cut = [&] {
        auto meshes = placed_meshes();
        runtime.room_drawn_before = kept_casters::DrawnBeforeForRoom(&meshes, missing, runtime.frame);
      };
      if (room.no_structures) {
        // No number tells this room: one try at a time, the next behind its answer [REF: RFC 9293 3.8.6.1, probing a window of zero], and a
        // cut behind each refused try. What the last cut let go comes back later than its places (rt_room_back).
        const bool cut_back = static_cast<int32_t>(room.back - runtime.room_cut_frame) >= 0;
        if (may_cut && cut_back && static_cast<int32_t>(runtime.room_refused_frame - runtime.room_cut_frame) > 0) {
          less(coming);
          cut();
        }
        if (cut_back && runtime.room_drawn_before == 0 && places.size() == runtime.waiting.size()) {
          runtime.granted.insert(places.front().first);
        }
      } else {
        // The told room is some traces old: less what was sent since [NV: RTXMG streaming.cpp:1206-1210].
        std::array<uint64_t, 3> left = {room.left[0], room.left[1], room.left[2]};
        const auto take = [&](const std::array<uint64_t, 3>& taken) {
          for (size_t kind = 0; kind < left.size(); ++kind) left[kind] -= std::min(left[kind], taken[kind]);
        };
        for (const auto& sent : runtime.sent_stills) take({sent.meshes, sent.triangles, sent.corners});
        const std::array<uint64_t, 3> free = left;
        const internal::Runtime::Waiting* passed_over = nullptr;  // the first
        for (const auto& [key, mesh] : places) {
          // What does not fit is passed over, the next one is tried [NV: RTXMG streaming.cpp:1305-1323; vk_lod_clusters
          // scene_streaming.cpp:1013-1040; dxvk-remix rtx_opacity_micromap_manager.cpp:2357-2360].
          if (mesh.triangles > room.run[0] || mesh.corners > room.run[1] || left[0] == 0 || mesh.triangles > left[1] || mesh.corners > left[2]) {
            passed_over = (passed_over != nullptr ? passed_over : &mesh);
            continue;
          }
          runtime.granted.insert(key);
          take({1, mesh.triangles, mesh.corners});
        }
        if (may_cut && passed_over != nullptr) {
          less(free);
          less(coming);
          // All of it is free, but in pieces [REF: memcached items.c do_item_alloc_pull: the oldest goes, then the allocation is tried again;
          // with nothing left to evict, or after ten tries, it gives up].
          if (missing.meshes == 0 && missing.triangles == 0 && missing.corners == 0 && coming == std::array<uint64_t, 3>{}) {
            missing = {.meshes = 1, .triangles = passed_over->triangles, .corners = passed_over->corners};
          }
          cut();
        }
      }
    }
  }
  runtime.masks_wait = hit_textures::pages.MasksOnTheirWay() || runtime.sets_wait;
  // Path-Traced Ambient's answer for this frame (PathsReplaceAmbientNow), after a new helper scene's reset; then the
  // published one.
  runtime.paths_replace = runtime.settings.path_ambient && runtime.path_ambient_on && internal::RaysBounceLately();
  internal::PublishAmbientReplaced();
  // The AO's blurs are left out only where the frame that begins has the rays' AO (TracedAmbient: this frame's or the last's):
  // without it the game's own is in the target, and its blurs are its own.
  const bool ambient_cleaned = settings.ambient_occlusion && (nrd_off & dlaa_bridge::RT_NRD_OFF_AMBIENT) == 0 && internal::TracedLately();
  dlaa_bridge::bridge.nrd_ambient = nrd && ambient_cleaned;
#if defined(RENODX_TW_TRACED_GI_FORM)
  dlaa_bridge::bridge.ambient_half = settings.ambient_half && ambient_cleaned;
#endif
  // Off for longer than the helper's IDLE_RELEASE: its scene is gone and nothing points at these, the addon's memory back.
  if (internal::Enabled() || dlaa_bridge::bridge.ray_tracing) {
    runtime.wanted_tick = tick;
  } else if (runtime.objects.device && tick > runtime.wanted_tick + 15000) {
    // The cut-outs' shared pages too (24 MB and more), with every mesh that names one of their textures.
    internal::ForgetScene();
    hit_textures::pages.Reset();
    runtime.objects = {};
    if (internal::host.corner_pieces) dlaa_bridge::bridge.pieces.LetGoAll();
    runtime.limit_reads.clear();
    runtime.trees.Forget();  // the far cards' buffers are held (some 27 MB of the game's), and with the rays off no loading screen lets them go
  }
  // Its full set pool dropped sets (v16): each sent again as it is drawn.
  if (const uint32_t state = dlaa_bridge::CompactState(); state != runtime.compact_state) {
    runtime.compact_state = state;
    for (auto& [set_key, mesh] : runtime.cluster_meshes) mesh.sent = false;
  }
  if (const auto [left_out, key] = dlaa_bridge::RayTracingLeftOut(); left_out != runtime.helper_left_out) {
    const auto shader = runtime.key_shaders.find(key);
    runtime.left_out_shaders[(shader != runtime.key_shaders.end()) ? shader->second : 0u] +=
        (left_out > runtime.helper_left_out ? left_out - runtime.helper_left_out : left_out);
    runtime.helper_left_out = left_out;
  }
  auto& costs = runtime.costs;
  if (internal::Enabled()) {
    ++costs.frames;
    costs.dynamic_vertices += runtime.dynamic_vertices;
  }
  if (runtime.timed) {
    const auto& scene = runtime.scene;
    costs.scene.Add(scene);
    if (internal::Enabled()) {
      ++costs.scene_frames;
    }
    uint64_t asked_triangles = 0;
    for (const auto& asked : scene.asked) asked_triangles += asked.triangles;
    if (asked_triangles > costs.fullest_triangles) {
      costs.fullest = scene;
      costs.fullest_triangles = asked_triangles;
    }
    const uint64_t small_draws = scene.set_draws[internal::SET_MADE];
    const uint64_t large_draws = scene.set_draws[internal::SET_NOT_YET];
    if (runtime.first_set_frame == 0 && small_draws + large_draws != 0) {
      runtime.first_set_frame = runtime.frame;
    }
    if (runtime.all_small_frame == 0 && small_draws != 0 && large_draws == 0) {
      runtime.all_small_frame = runtime.frame;
    }
  }
  const bool timed = runtime.timed;
  runtime.timed = settings.debug_log || runtime.profile.file.is_open();
  if (auto& objects = runtime.objects; timed && objects.device) {
    ComPtr<ID3D11DeviceContext> context;
    objects.device->GetImmediateContext(context.GetAddressOf());
    for (auto& timing : objects.timings) {
      D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
      std::array<UINT64, std::tuple_size_v<decltype(timing.stamps)>> stamps = {};
      if (!timing.pending || context->GetData(timing.disjoint.Get(), &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
        continue;
      }
      bool ready = true;
      for (size_t index = 0; index < stamps.size(); ++index) {
        ready = ready && context->GetData(timing.stamps[index].Get(), &stamps[index], sizeof(UINT64), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
      }
      if (!ready) continue;
      timing.pending = false;
      if (disjoint.Disjoint || disjoint.Frequency == 0 || !std::ranges::is_sorted(stamps)) continue;
      const auto ms_between = [&](size_t first) {
        return static_cast<double>(stamps[first + 1] - stamps[first]) * 1000.0 / static_cast<double>(disjoint.Frequency);
      };
      const size_t request = internal::TRACE_PARTS.size();
      const double passes_ms = static_cast<double>(stamps[request] - stamps[0]) * 1000.0 / static_cast<double>(disjoint.Frequency);
      const double waiting_ms = ms_between(request);
      costs.passes_ms += passes_ms;
      costs.waiting_ms += waiting_ms;
      for (size_t part = 0; part < internal::TRACE_PARTS.size(); ++part) {
        runtime.profile.part_ms[part] = ms_between(part);
        costs.part_ms[part] += runtime.profile.part_ms[part];
      }
      ++costs.timed;
      runtime.profile.gpu_frame = timing.frame;
      runtime.profile.passes_ms = passes_ms;
      runtime.profile.waiting_ms = waiting_ms;
    }
  }
  // The profile's line for the frame that ended (runtime.frame - 1).
  if (auto& profile = runtime.profile; profile.file.is_open()) {
    LARGE_INTEGER now;
    LARGE_INTEGER frequency;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    const auto ms = [&](int64_t ticks) { return static_cast<double>(ticks) * 1000.0 / static_cast<double>(frequency.QuadPart); };
    const int64_t set_ticks = runtime.set_ticks.load();
    const auto& scene = runtime.scene;
    internal::SceneSum asked;
    internal::SceneSum in;
    internal::SceneSum missing_lists;
    for (size_t kind = 0; kind < internal::SCENE_KINDS; ++kind) {
      asked.Add(scene.asked[kind]);
      in.Add(scene.in[kind]);
      for (size_t reason = internal::MISSING_CAPTURE_LIST; reason <= internal::MISSING_CORNER_ROOM; ++reason) missing_lists.Add(scene.missing[reason][kind]);
    }
    profile.file << std::format("{},{:.2f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{},{},{},{},{},{:.3f},{:.3f},{:.3f},{:.3f},{},{},{},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{}"
                                ",{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{}\n",
                                runtime.frame - 1, ms(now.QuadPart - profile.started.QuadPart), ms(now.QuadPart - profile.presented.QuadPart),
                                ms(costs.capture_ticks - profile.capture_ticks), ms(costs.trace_ticks - profile.trace_ticks),
                                ms(dlaa_bridge::bridge.answer_ticks - profile.answer_ticks), ms(set_ticks - profile.set_ticks), runtime.set_builds,
                                profile.counts[0], profile.counts[1], profile.counts[2], profile.counts[3], static_cast<double>(profile.counts[4]) / 1.0e6,
                                runtime.dynamic_vertices / 1.0e6, static_cast<double>(costs.left_out - profile.left_out) / 1.0e6,
                                static_cast<double>(costs.no_room - profile.no_room) / 1.0e6, profile.counts[5],
                                (runtime.traced_frame + 1 == runtime.frame) ? 1 : 0, profile.gpu_frame, profile.passes_ms, profile.waiting_ms,
                                ms(dlaa_bridge::bridge.present_answer_ticks - profile.present_answer_ticks), profile.part_ms[0],
                                profile.part_ms[1], profile.part_ms[2], profile.part_ms[3], profile.light_order,
                                ms(costs.torch_di_part_ticks - profile.torch_di_part_ticks),
                                ms(costs.di_request_ticks - profile.di_request_ticks), ms(runtime.set_main_ticks),
                                static_cast<double>(asked.triangles) / 1.0e6, static_cast<double>(in.triangles) / 1.0e6,
                                static_cast<double>(asked.small_corners) / 1.0e6,
                                static_cast<double>(scene.missing_by_set[internal::SET_NOT_YET].triangles) / 1.0e6,
                                static_cast<double>(scene.missing_by_set[internal::SET_MADE].triangles) / 1.0e6,
                                static_cast<double>(scene.missing_by_set[internal::SET_NEVER].triangles) / 1.0e6,
                                static_cast<double>(missing_lists.triangles) / 1.0e6, scene.set_draws[internal::SET_NOT_YET]);
    profile.counts = {};
    profile.light_order = 0;
    profile.presented = now;
    profile.capture_ticks = costs.capture_ticks;
    profile.trace_ticks = costs.trace_ticks;
    profile.torch_di_part_ticks = costs.torch_di_part_ticks;
    profile.di_request_ticks = costs.di_request_ticks;
    profile.answer_ticks = dlaa_bridge::bridge.answer_ticks;
    profile.present_answer_ticks = dlaa_bridge::bridge.present_answer_ticks;
    profile.set_ticks = set_ticks;
    profile.left_out = costs.left_out;
    profile.no_room = costs.no_room;
    ++profile.frames;
    if (GetTickCount64() >= profile.end_time) {
      profile.file.close();
      renodx::utils::log::i(std::format("[Total War] Ray tracing profile: {} frames saved to {} (the helper's requests: tw_rt_profile_helper.csv).",
                                        profile.frames, renodx::utils::path::ToUtf8(profile.path)));
    }
  }
  if (runtime.status_line_without_helper && runtime.status_log_time == 0 && !dlaa_bridge::TraceStatus().empty()
      && !dlaa_bridge::TraceStarting()) {
    runtime.status_line_without_helper = false;
    runtime.status_log_time = GetTickCount64() + STATUS_LINE_DELAY_MS;
  }
  if (runtime.status_log_time != 0 && GetTickCount64() >= runtime.status_log_time) {
    runtime.status_log_time = 0;
    std::string effects;
    for (const auto& [on, name] : {std::pair{settings.sun_shadows, "sun shadows"}, std::pair{settings.ambient_occlusion, "AO"},
                                   std::pair{settings.light_bounce, "Light Bounce"}, std::pair{settings.path_tracing, "path tracing"},
                                   std::pair{settings.reflections, "reflections"}, std::pair{settings.specular_occlusion, "specular occlusion"},
                                   std::pair{settings.local_lights, "point lights"}, std::pair{settings.fog_shadows, "fog shadows"},
                                   std::pair{settings.micromaps, "leaf micromaps"}, std::pair{settings.smoke_shadows, "smoke shadows"}}) {
      if (on) effects += (effects.empty() ? "" : ", ") + std::string(name);
    }
    constexpr std::array<const char*, 5> TESTS = {"", " (scene test: the terrain alone)", " (scene test: objects and trees alone)",
                                                  " (scene test: no leaves)", " (scene test: none kept off-screen)"};
    // Before the helper's first status, why there is none (a missing status line is a finding: no trace point, or every
    // request refused).
    std::string status = dlaa_bridge::TraceStatus();
    runtime.status_line_without_helper = status.empty() || dlaa_bridge::TraceStarting();
    if (status.empty()) {
      status = (runtime.trace_asked ? "no status from the helper yet (see the \"no trace this frame\" lines)"
                                    : "no trace asked yet (the pass that asks for it has not run)");
    }
    // The Light Bounce's rays and bounces too: its GPU time follows them (ATN's 2026-11-13 log: 19-40 ms for a minute
    // between two settings changes, 5-7 ms around them, the rays not in the log).
    renodx::utils::log::i("[Total War] Ray tracing with ", (effects.empty() ? std::string("nothing") : effects),
                          TESTS[std::min<size_t>(settings.scene_test, TESTS.size() - 1)],
                          settings.light_bounce ? std::format(" (Light Bounce {} rays, {} bounces)", settings.light_bounce_rays,
                                                              settings.path_tracing ? settings.path_bounces : 0u)
                                                : std::string(),
                          ": ", status);
  }
  if (const uint64_t now = GetTickCount64(); now >= runtime.new_static_time + 10000) {
    if (!settings.debug_log) {
      if (runtime.left_out_said) runtime.left_out_shaders.clear();
      runtime.shadow_readers.clear();
    }
    if (const auto report = std::exchange(runtime.object_report, {}); settings.debug_log && internal::host.object_engine != nullptr) {
      size_t meshes = 0;
      size_t most = 0;
      size_t of_one = 0;
      uint64_t mesh = 0;
      runtime.things.ForEach([&](const object_places::Instance& thing) {
        if (of_one == 0 || thing.mesh != mesh) {
          mesh = thing.mesh;
          of_one = 0;
          ++meshes;
        }
        most = std::max(most, ++of_one);
      });
      const auto by_shader = [](const std::unordered_map<uint32_t, uint32_t>& counts) {
        std::vector<std::pair<uint32_t, uint32_t>> sorted(counts.begin(), counts.end());
        std::ranges::sort(sorted, std::ranges::greater{}, &std::pair<uint32_t, uint32_t>::second);
        std::string line;
        for (const auto& [hash, draws] : sorted | std::views::take(6)) line += std::format("{}{:08X} x{}", (line.empty() ? "" : ", "), hash, draws);
        return (line.empty() ? std::string("none") : line);
      };
      renodx::utils::log::i(std::format("[Total War] Ray tracing: things by their matrix in 10 s: {} draws read; {} things of {} meshes, at most {} of one; {} moved, {} in another shape "
                                        "({} new shapes where several stand), {} drawn alone, {} waited for the frame's room, {} meshes written again, {} without a corner, {} emptied as skies; {} shadows of "
                                        "another mesh at a thing in view.",
                                        report.read, runtime.things.Count(), meshes, most, report.moved, report.changed, report.shape_beside, report.alone, report.waited, report.written,
                                        report.empty, report.emptied, report.other_mesh));
      renodx::utils::log::i(std::format("[Total War] Ray tracing: things gone in 10 s: {} in view, {} seen once, {} moving, {} without a mesh, {} at a cut, {} at {}; {} wait for their box; {} "
                                        "bytes of constants kept, {} reads back; matrix not read: {}; drawn after the trace: {}.",
                                        report.gone.in_view, report.gone.once, report.gone.moving, report.gone.mesh, report.gone.cut, report.gone.most, object_places::OBJECTS_TO_KEEP,
                                        report.gone.no_box, object_places::internal::copied_bytes.exchange(0, std::memory_order_relaxed),
                                        object_places::internal::read_back.exchange(0, std::memory_order_relaxed), by_shader(report.not_read), by_shader(report.after_trace)));
    }
    if (!runtime.new_static.empty()) {
      std::vector<std::pair<uint32_t, uint32_t>> counts(runtime.new_static.begin(), runtime.new_static.end());
      std::ranges::sort(counts, std::ranges::greater{}, &std::pair<uint32_t, uint32_t>::second);
      std::string line;
      for (size_t index = 0; index < std::min<size_t>(counts.size(), 6); ++index) {
        line += std::format("{}{:08X} x{}", (index == 0 ? "" : ", "), counts[index].first, counts[index].second);
      }
      renodx::utils::log::i("[Total War] Ray tracing: new static meshes in 10 s by vertex shader: ", line, " (", runtime.known.size(), " known).");
      for (const auto& example : runtime.new_static_examples[counts.front().first]) {
        renodx::utils::log::i(std::format("[Total War] Ray tracing: new {:08X}: {}.", counts.front().first, example));
      }
      runtime.new_static.clear();
      runtime.new_static_examples.clear();
    }
    if (!runtime.left_out_shaders.empty()) {
      uint32_t total = 0;
      std::string shaders;
      for (const auto& [hash, triangles] : runtime.left_out_shaders) {
        total += triangles;
        shaders += std::format("{}{:08X} ({})", (shaders.empty() ? "" : ", "), hash, triangles);
      }
      // The limits: dlaa_helper/rt_scene_data.hlsli MAX_COORDINATE, MAX_PART, MAX_EDGE.
      renodx::utils::log::w(std::format("[Total War] Ray tracing: {} garbage triangles left out in 10 s (a coordinate past 200,000 m, a part's "
                                        "edge past 200 m, another's past 5,000 m: a scene in other units?), by the vertex shader of each "
                                        "trace's last: {}{}",
                                        total, shaders,
                                        settings.debug_log ? "." : "; said once without Debug Log, an example in renodx-tw-dlaa64.log."));
      runtime.left_out_said = true;
    }
    runtime.left_out_shaders.clear();
    runtime.key_shaders.clear();
    if (!runtime.shadow_readers.empty()) {
      std::string readers;
      for (const uint64_t pair : runtime.shadow_readers) {
        readers += std::format("{}{:08X} (vs {:08X})", (readers.empty() ? "" : ", "), pair >> 32, pair & 0xFFFFFFFFu);
      }
      renodx::utils::log::i("[Total War] Ray tracing: pixel shaders reading the game's sun shadow map without the rays' shadows "
                            "(lit everywhere under Ray-Traced Shadows Only): ", readers, ".");
      runtime.shadow_readers.clear();
    }
    if (runtime.settings.shadows_only && settings.debug_log) runtime.readers_frame = runtime.frame + 1;
    for (const auto& [hash, draws] : runtime.dynamic_buffers) {
      renodx::utils::log::i(std::format("[Total War] Ray tracing: {:08X} in dynamic vertex buffers, captured every frame: {} draws in 10 s.",
                                        hash, draws));
    }
    runtime.dynamic_buffers.clear();
    if (costs.frames != 0 && settings.debug_log) {
      LARGE_INTEGER frequency;
      QueryPerformanceFrequency(&frequency);
      const double frame_ms = 1000.0 / static_cast<double>(frequency.QuadPart) / costs.frames;
      std::string parts;
      for (size_t part = 0; part < internal::TRACE_PARTS.size(); ++part) {
        parts += std::format("{}{} {:.2f}", (part == 0 ? "" : ", "), internal::TRACE_PARTS[part], (costs.timed != 0 ? costs.part_ms[part] / costs.timed : 0.0));
      }
      renodx::utils::log::i(std::format("[Total War] Ray tracing's own cost a frame: CPU {:.2f} ms capturing, {:.2f} ms tracing ({:.2f} of it the terrain's count); GPU "
                                        "{:.2f} ms its passes ({}), {:.2f} ms waiting for the helper; every frame {:.2f} M vertices captured "
                                        "({:.0f} compact draws; {} cluster sets, {} unsorted), {:.2f} M left out (their share full), {:.2f} M "
                                        "without room (captures or vertex texture full).",
                                        costs.capture_ticks * frame_ms, costs.trace_ticks * frame_ms, costs.terrain_wait_ticks * frame_ms,
                                        (costs.timed != 0 ? costs.passes_ms / costs.timed : 0.0), parts,
                                        (costs.timed != 0 ? costs.waiting_ms / costs.timed : 0.0),
                                        static_cast<double>(costs.dynamic_vertices) / 1.0e6 / costs.frames,
                                        static_cast<double>(costs.compact_draws) / costs.frames,
                                        std::ranges::count_if(runtime.cluster_meshes, [](const auto& entry) { return static_cast<bool>(entry.second.remap); }),
                                        std::ranges::count_if(runtime.cluster_meshes, [](const auto& entry) { return entry.second.remap && entry.second.unsorted; }),
                                        static_cast<double>(costs.left_out) / 1.0e6 / costs.frames,
                                        static_cast<double>(costs.no_room) / 1.0e6 / costs.frames));
      if (costs.mixed_draws != 0) {
        renodx::utils::log::i(std::format("[Total War] Ray tracing: {:.1f} draws a frame past {} captures or the room for sizes: clusters round things of several sizes.",
                                          static_cast<double>(costs.mixed_draws) / costs.frames, internal::THING_CAPTURES));
      }
      // What was left out, and which share was full (the largest first).
      std::vector<std::tuple<uint64_t, uint32_t, size_t>> left_out;
      for (const auto& [hash, shares] : costs.left_out_shaders) {
        for (size_t share = 0; share < shares.size(); ++share) {
          if (shares[share] != 0) left_out.emplace_back(shares[share], hash, share);
        }
      }
      std::ranges::sort(left_out, std::greater<>());
      std::string shaders;
      for (const auto& [texels, hash, share] : std::span(left_out).first(std::min<size_t>(left_out.size(), 8))) {
        shaders += std::format("{}{:08X} {:.2f} M ({} full)", shaders.empty() ? "" : ", ", hash,
                               static_cast<double>(texels) / 1.0e6 / costs.frames, internal::SHARE_NAMES[share]);
      }
      if (!shaders.empty()) renodx::utils::log::i("[Total War] Ray tracing: left out a frame by vertex shader: ", shaders, ".");
      // What the draws asked of the rays: the report's mean, then its fullest frame (`frames`: how many the counts hold).
      const auto log_scene = [](const char* which, const internal::SceneCounts& scene, double frames) {
        const auto millions = [frames](uint64_t count) { return static_cast<double>(count) / 1.0e6 / frames; };
        std::string kinds;
        std::string missing;
        for (size_t kind = 0; kind < internal::SCENE_KINDS; ++kind) {
          const auto& asked = scene.asked[kind];
          if (asked.draws == 0) continue;
          const auto& in = scene.in[kind];
          kinds += std::format("{}{} {:.3f} M triangles asked, {:.3f} M in ({:.0f} draws, {:.0f} in; {:.2f} M corners as drawn, {:.2f} M in the small form, "
                               "{:.2f} M of them estimated; {:.0f} clusters, {:.0f} in)",
                               kinds.empty() ? "" : "; ", internal::SCENE_KIND_NAMES[kind], millions(asked.triangles), millions(in.triangles),
                               static_cast<double>(asked.draws) / frames, static_cast<double>(in.draws) / frames, millions(asked.corners),
                               millions(asked.small_corners), millions(asked.guessed_corners), static_cast<double>(asked.clusters) / frames,
                               static_cast<double>(in.clusters) / frames);
          for (size_t reason = 0; reason < scene.missing.size(); ++reason) {
            const auto& sum = scene.missing[reason][kind];
            if (sum.draws == 0) continue;
            missing += std::format("{}{} {:.3f} M triangles in {:.1f} draws ({})", missing.empty() ? "" : "; ", internal::SCENE_KIND_NAMES[kind],
                                   millions(sum.triangles), static_cast<double>(sum.draws) / frames, internal::MISSING_NAMES[reason]);
          }
        }
        for (size_t reason = 0; reason < scene.still_missing.size(); ++reason) {
          const auto& sum = scene.still_missing[reason];
          if (sum.draws == 0) continue;
          missing += std::format("{}still meshes {:.3f} M triangles in {:.1f} draws ({})", missing.empty() ? "" : "; ", millions(sum.triangles),
                                 static_cast<double>(sum.draws) / frames, internal::MISSING_NAMES[reason]);
        }
        if (kinds.empty()) return;
        std::string states;
        for (size_t state = 0; state < internal::SET_STATES; ++state) {
          const auto& sum = scene.missing_by_set[state];
          states += std::format("{}{} {:.3f} M triangles, {:.3f} M texels, {:.1f} draws", states.empty() ? "" : "; ", internal::SET_STATE_NAMES[state],
                                millions(sum.triangles), millions(state == internal::SET_MADE ? sum.small_corners : sum.corners),
                                static_cast<double>(sum.draws) / frames);
        }
        renodx::utils::log::i("[Total War] Ray tracing: the scene ", which, ": ", kinds, ". Missing: ", missing.empty() ? std::string("nothing") : missing,
                              ". The missing by their mesh: ", states, ".");
      };
      if (costs.scene_frames != 0) {
        log_scene("a frame", costs.scene, costs.scene_frames);
        log_scene("in the fullest frame", costs.fullest, 1.0);
      }
      std::vector<uint64_t> waits;
      for (const auto& [set_key, mesh] : runtime.cluster_meshes) {
        if (mesh.small_after) waits.push_back(*mesh.small_after);
      }
      if (!waits.empty()) {
        std::ranges::sort(waits);
        renodx::utils::log::i(std::format("[Total War] Ray tracing: small forms: {} meshes, {} frames from a mesh's first draw to its first small one in the "
                                          "middle, {} at most; {}.",
                                          waits.size(), waits[waits.size() / 2], waits.back(),
                                          runtime.all_small_frame != 0 ? std::format("every draw small {} frames after the first", runtime.all_small_frame - runtime.first_set_frame)
                                                                       : std::string("no frame yet with every draw small")));
      }
      std::array<size_t, internal::ONCE_STATES> grass_states = {};
      uint64_t same_winding = 0;
      uint64_t gone = 0;
      for (const auto& [set_key, mesh] : runtime.cluster_meshes) {
        if (!mesh.grass || !mesh.remap) continue;
        ++grass_states[mesh.once];
        same_winding += mesh.same_winding;
        gone += mesh.gone;
      }
      if (const size_t refused = grass_states[internal::ONCE_NO_LAYOUT] + grass_states[internal::ONCE_BUFFER_REFUSED] + grass_states[internal::ONCE_OTHER_BYTES];
          refused + grass_states[internal::ONCE_DONE] != 0) {
        std::array<size_t, 2> still_copies = {};  // with each triangle once, all whose mesh is known so
        for (const auto& [key, seen] : runtime.known) {
          const auto set = (seen.grass ? runtime.cluster_meshes.find(seen.set_key) : runtime.cluster_meshes.end());
          if (set == runtime.cluster_meshes.end() || !set->second.kept) continue;
          ++still_copies[1];
          still_copies[0] += (seen.triangles * 3 == set->second.kept_count ? 1u : 0u);
        }
        std::string line = std::format("[Total War] Ray tracing: grass meshes: {} with each triangle once ({} triangles went, {} same-winding doubles kept), {} as the game has them "
                                       "(no layout {}, a buffer the card writes {}, bytes not the drawn ones {}); still copies once: {} of {}.",
                                       grass_states[internal::ONCE_DONE], gone, same_winding, refused, grass_states[internal::ONCE_NO_LAYOUT],
                                       grass_states[internal::ONCE_BUFFER_REFUSED], grass_states[internal::ONCE_OTHER_BYTES], still_copies[0], still_copies[1]);
        if (line != runtime.grass_line) {
          renodx::utils::log::i(line);
          runtime.grass_line = std::move(line);
        }
      }
      renodx::utils::log::i("[Total War] Ray tracing: the game's memory: ", internal::GameMemory(), ".");
      if (runtime.keep_seen) {
        const kept_casters::Kept& kept = runtime.kept;
        renodx::utils::log::i(std::format("[Total War] Ray tracing: kept out of view: {} meshes remembered (what is in the rays: \"placed instances with those kept\" on "
                                          "the helper's line), {:.2f} M triangles, {:.2f} M leaf corners; meshes cut by a limit: {}{}.",
                                          kept.unseen, static_cast<double>(kept.unseen_triangles) / 1.0e6, static_cast<double>(kept.unseen_corners) / 1.0e6,
                                          runtime.kept_cut_most,
                                          kept.limit != kept_casters::LIMIT_COUNT ? std::format(" (now: {})", kept_casters::LIMIT_NAMES[kept.limit]) : std::string()));
        if (!runtime.ground.places.empty()) {
          size_t pieces = 0;
          uint64_t triangles = 0;
          for (const auto& place : std::views::values(runtime.ground.places)) {
            pieces += place.pieces.size();
            for (const auto& piece : place.pieces) triangles += piece.triangles;
          }
          renodx::utils::log::i(std::format("[Total War] Ray tracing: kept ground: {} pieces ({:.2f} M triangles), {} of them out of view in the last request.", pieces,
                                            static_cast<double>(triangles) / 1.0e6, runtime.ground.named));
        }
      }
      if (costs.particles != 0) {
        renodx::utils::log::i(std::format("[Total War] Ray tracing: Smoke Shadows, {:.0f} particles a frame, most quads {}, least {:.2f}.",
                                          static_cast<double>(costs.particles) / costs.frames, costs.most_smoke_quads, runtime.objects.smoke_least));
      }
    }
    costs = {};
    runtime.profile.capture_ticks = 0;
    runtime.profile.trace_ticks = 0;
    runtime.profile.torch_di_part_ticks = 0;
    runtime.profile.di_request_ticks = 0;
    runtime.profile.left_out = 0;
    runtime.profile.no_room = 0;
    runtime.new_static_time = now;
    runtime.kept_cut_most = 0;
    // Meshes not drawn for RELEASE_FRAMES give their sets (and the game's index buffers) back.
    std::erase_if(runtime.cluster_meshes, [&](const auto& entry) { return entry.second.used_frame + internal::RELEASE_FRAMES < runtime.frame; });
    // As long as a kept mesh may be (kept_frames; 0: none is kept): a kept tree seen again under the facts' defaults would be another
    // mesh, in the rays twice.
    std::erase_if(runtime.plants, [&](const auto& entry) {
      const auto& [key, plant] = entry;
      return plant.used_frame + std::max<uint64_t>(runtime.kept_frames, internal::RELEASE_FRAMES) < runtime.frame;
    });
    runtime.index_buffer_sets.clear();
    runtime.picture_sets.clear();
    for (const auto& [set_key, mesh] : runtime.cluster_meshes) {
      if (mesh.picture) runtime.picture_sets.insert_or_assign(mesh.mesh_key, set_key);
      if (mesh.indices) runtime.index_buffer_sets[reinterpret_cast<uint64_t>(mesh.indices.Get())].push_back(set_key);
      if (mesh.vertices_held) runtime.index_buffer_sets[reinterpret_cast<uint64_t>(mesh.vertices_held.Get())].push_back(set_key);
    }
    internal::index_buffers_held.store(!runtime.index_buffer_sets.empty(), std::memory_order_relaxed);
    std::erase_if(runtime.limit_reads, [&](const auto& entry) { return entry.second.used_frame + internal::RELEASE_FRAMES < runtime.frame; });
  }
  // The draws after its trace are the next frame's (SceneShader::blended_pixel_shaders): what they brought stays.
  if (runtime.late_frame + 1 != runtime.frame) {
    internal::ForgetLostCaptures();
    internal::ClearCaptures();
  }
  if (internal::host.corner_pieces) {
    auto& pieces = dlaa_bridge::bridge.pieces;
    pieces.Sweep(dlaa_bridge::Opening(), dlaa_bridge::bridge.watchdog.freed.load());
    if (internal::Enabled() && runtime.objects.device && dlaa_bridge::bridge.ray_tracing) {
      pieces.Begin(runtime.objects.device.Get(),
                   dlaa_bridge::bridge.shared != nullptr
                       && (std::atomic_ref(dlaa_bridge::bridge.shared->rt_di_ok).load(std::memory_order_acquire) & dlaa_bridge::RT_DI_OK_LAST_CORNERS) != 0);
    }
    if (const std::string said = pieces.TakeSaid(); !said.empty()) renodx::utils::log::i("[Total War] Ray tracing: ", said);
  }
#ifdef TWATTILA_HIT_MATERIALS
  rt_material::surfaces.NewFrameValues();
#endif
  runtime.unit_room.reset();
  // A picture that waits for its scene (uncounted_frame) tells it too: the soldiers out of view come while the game's light still hides
  // their loose triangles, not with the first pictures of the rays. Never is UINT64_MAX: 0 here.
  const uint64_t last_traced = std::max(runtime.traced_frame + 1, runtime.uncounted_frame + 1);
  if (internal::Enabled() && last_traced != 0 && last_traced + internal::SCENE_GONE_FRAMES > runtime.frame) {
    runtime.unit_room = {
        // Past the alpha-tested corners' share a soldier in the picture turns solid (Capture): a limit of the units' like the
        // others. The share of the frame that ended: before the next one's below.
        .share = std::max(soldier_reach::FullestShare({.vertices = runtime.unit_vertices,
                                                       .triangles = runtime.unit_triangles,
                                                       .clusters = runtime.unit_clusters},
                                                      {.vertices = internal::MaxUnitVertices(),
                                                       .triangles = internal::MAX_UNIT_TRIANGLES,
                                                       .clusters = internal::MAX_UNIT_CLUSTERS}),
                          static_cast<float>(runtime.unit_corners) / static_cast<float>(runtime.tree_share)),
        .total = soldier_reach::FullestShare({.vertices = runtime.dynamic_vertices,
                                              .triangles = runtime.dynamic_triangles,
                                              .clusters = runtime.dynamic_clusters},
                                             {.vertices = internal::MAX_DYNAMIC_VERTICES,
                                              .triangles = dlaa_bridge::RT_DYNAMIC_TRIANGLES,
                                              .clusters = dlaa_bridge::RT_DYNAMIC_CLUSTERS}),
        .left_out = runtime.dynamic_left_out,
    };
  }
  // Until a new scene's meshes are small (Trace's wait) its loose triangles fill the room, about four times the texels of their small forms:
  // that says nothing of the pictures the rays are shown in, and soldier_reach::Next would hold the reach at none for 60 more of them.
  // All of the reach comes meanwhile [NV: RTXPT Sample.cpp:1543-1570, every mesh of the scene before the first picture, in view or not].
  if (runtime.unit_room && runtime.sets_wait && (runtime.sets_wait_frames < 3 || runtime.sets_on_way != 0)) {
    runtime.unit_room = soldier_reach::Room{};
  }
  // The last frame's cards, sprite soldiers and smoke keep their room: the helper serves the compact draws (grass, leaves) first, and
  // past the room a card is a solid board and the smoke is left out, while grass and leaves stand still there. Of what they leave, each
  // share is half, or all that the other did not ask for, at most half the helper's room: nothing is taken off while all of it fits.
  const uint32_t alpha_corners = dlaa_bridge::DynamicUvs();
  const uint32_t shared_corners = alpha_corners - std::min(runtime.capture_corners, alpha_corners / 2);
  const auto share = [&](uint32_t other_asked) {
    return std::min(alpha_corners / 2, std::max(shared_corners / 2, shared_corners - std::min(other_asked, shared_corners)));
  };
  runtime.grass_share = share(runtime.tree_asked);
  runtime.tree_share = share(runtime.grass_asked);
  static_cast<internal::FrameCounts&>(runtime) = std::exchange(runtime.late_counts, {});
  runtime.set_builds = 0;
  if (runtime.sets_wait) {
    runtime.set_main_worst = std::max(runtime.set_main_worst, runtime.set_main_ticks);
  }
  runtime.set_main_ticks = 0;
  runtime.scene = {};
  runtime.plant_reads = 0;
  // Batched unit draws of a frame without a trace: nothing reads their corners.
  internal::ClearBatch();
  std::swap(runtime.lights_last, runtime.lights_drawn);
  runtime.lights_drawn.clear();
  // The list's most things (Tracker::Keep, once a trace) in a frame that came to none too: a moving thing is a new one each frame while no
  // box comes back [NV: dxvk-remix rtx_options.h:668].
  if (internal::host.object_engine != nullptr && runtime.traced_frame + 1 != runtime.frame && runtime.uncounted_frame + 1 != runtime.frame
      && runtime.things.Count() >= object_places::OBJECTS_TO_KEEP) {
    runtime.things.ForgetUndrawn(runtime.frame - 1);
  }
  // A frame that drew the scene and was not traced (a resize, no camera, a refused request) told the helper nothing: its meshes keep the
  // frame they were last drawn in before it (not the last traced one: one that came into view only now was unseen for longer), or a
  // cut by age between the two would leave one known here that the helper let go. With the row off too: it may be switched on later
  // (scene_release: Attila's; Warhammer III's meshes age as before).
  if (internal::host.scene_release && runtime.scene_frame + 1 == runtime.frame && runtime.traced_frame + 1 != runtime.frame
      && runtime.uncounted_frame + 1 != runtime.frame) {
    for (auto& seen : std::views::values(runtime.known)) {
      if (seen.frame == runtime.scene_frame) {
        seen.frame = seen.before;
      }
    }
  }
  // Presents since the last that drew the scene (0: this one did). Only those in front count towards a loading screen (out of
  // front the game draws no scene either, and after a short alt-tab the helper still has the scene), up to SCENE_GONE_FRAMES:
  // no foreground asked after.
  const uint64_t sceneless = runtime.frame - runtime.scene_frame - 1;
  runtime.scene_return.Present(sceneless == 0, runtime.frame - 1, tick - runtime.scene_tick, internal::SCENE_GONE_MS,
                               runtime.sceneless_presents > internal::SCENE_GONE_FRAMES);
  if (sceneless == 0) {
    runtime.sceneless_presents = 0;
    runtime.scene_tick = tick;
  } else if (internal::host.scene_release && runtime.sceneless_presents < internal::SCENE_GONE_FRAMES && internal::Enabled()
             && internal::game_in_front()) {
    ++runtime.sceneless_presents;
  }
  const bool loading_screen = runtime.sceneless_presents == internal::SCENE_GONE_FRAMES && tick >= runtime.scene_tick + internal::SCENE_GONE_MS;
  // WH3's (Host::keep_placed, no scene_release) kept meshes forgotten when the scene is gone, in front or not. With scene_release
  // the rule above does it: 30 presents are 0.1 s at 300 fps, or an alt-tab.
  const bool kept_forgotten = keep_placed && !internal::host.scene_release && internal::Enabled() && sceneless == internal::SCENE_GONE_FRAMES;
  // A loading screen: the scene it left is forgotten (its buffers' addresses come back as other meshes) and what it holds
  // let go now, not RELEASE_FRAMES later inside the next battle's load (the 32-bit games' address space then): its cluster
  // sets with the game's index buffers, its masks with the game's textures, the cut-out textures.
  if (loading_screen) {
    runtime.sceneless_presents = internal::SCENE_GONE_FRAMES + 1;  // once: counted again after a scene draw
    const size_t known_meshes = runtime.known.size();
    const size_t cluster_sets = runtime.cluster_meshes.size();
    const size_t masks = runtime.mask_writes.size();
    const size_t rewritten_masks = runtime.rewritten_masks;
    const size_t cut_out_textures = runtime.cut_out_textures;
    // No line with nothing to let go (the front end before the helper's first trace) and not more often than RELEASE_LINE_MS.
    const bool line = known_meshes + cluster_sets + masks + cut_out_textures != 0 && tick >= runtime.release_line_tick + internal::RELEASE_LINE_MS;
#if !defined(_WIN64)
    const std::string address_space = device_end::FreeAddressSpace();
#endif
    internal::ForgetScene();
    runtime.light_history.Forget();
    runtime.scene_gone = true;
    if (line) {
      runtime.release_line_tick = tick;
      std::string text = std::format("[Total War] Ray tracing: {} presents in front without the scene (a loading screen): let go {} known meshes, "
                                     "{} cluster sets, {} masks ({} the game wrote after their first capture), {} cut-out textures",
                                     internal::SCENE_GONE_FRAMES, known_meshes, cluster_sets, masks, rewritten_masks, cut_out_textures);
#if !defined(_WIN64)
      // What is let go is destroyed later (D3D11 at a flush, the heap keeps its segments): its address space again later,
      // with the largest free block (the release's one walk, SCENE_GONE_FRAMES presents on: in the loading screen unless it
      // ends sooner).
      text += "; before it: " + address_space;
      runtime.address_space_release = runtime.frame;
#endif
      renodx::utils::log::i(text, ".");
    }
  } else if (kept_forgotten) {
    runtime.known.clear();
    internal::ForgetWaiting();
    runtime.short_keys.clear();
    runtime.scene_gone = true;
    runtime.things.Clear();
    runtime.mesh_ranges.clear();
  }
#ifdef TWATTILA_HIT_MATERIALS
  // From the first frame that carries materials on (the end of the helper's wait) what the scene holds gets them as it is drawn. It goes, as at a new
  // battle's start, with a new helper, after the player's own pause and at his first asking in its middle (Surfaces::Begin).
  const bool carried = rt_material::surfaces.On();
  const bool textures = carried && !rt_material::surfaces.CornersAlone();
  if (bool fresh = false; runtime.objects.device
                          && rt_material::surfaces.Begin(runtime.objects.device.Get(),
                                                         (runtime.settings.path_tracing || runtime.settings.reflections),
                                                         runtime.settings.smooth_edges != 0 && (runtime.settings.sun_shadows || runtime.settings.local_lights),
                                                         dlaa_bridge::RefusesHitMaterials(), &fresh)) {
    if (fresh) {
      internal::ClearCaptures();
      runtime.known.clear();
      internal::ForgetWaiting();
      runtime.short_keys.clear();
      runtime.scene_gone = true;
      runtime.things.Clear();
      runtime.mesh_ranges.clear();
    } else if (textures && rt_material::surfaces.CornersAlone()) {
      // The corners stay for Smooth Shadow Edges; no hit reads the textures any more. What was drawn behind the last trace (late_frame)
      // names their materials: it goes as if no trace had come.
      internal::ForgetLostCaptures();
      internal::ClearCaptures();
      for (auto& known : std::views::values(runtime.known)) known.held.materials.clear();
    }
  } else if (carried) {
    // No hit reads them any more: their textures are let go (rt_material_table.hpp KeepAll). What was drawn behind the last trace names
    // corners in the buffers that go: it goes, too.
    internal::ForgetLostCaptures();
    internal::ClearCaptures();
    for (auto& known : std::views::values(runtime.known)) {
      known.held = {};
      known.corners_before = false;
    }
  }
  // Their values within RTX Remix's budget [NV: dxvk-remix rtx_blas_build_budget.h:55, 30 million triangles a second].
  const auto values_now = std::chrono::steady_clock::now();
  runtime.values_budget.Begin(runtime.frame, std::chrono::duration<double>(values_now - std::exchange(runtime.values_budget_time, values_now)).count(), false);
  if (internal::host.use_ground != nullptr) {
    internal::host.use_ground(rt_material::surfaces.GroundSize());
  }
#endif
  // Host::keep_placed: as long as there's room. Then the oldest meshes go, here and in the helper by the one number it's sent.
  if (keep_placed) {
    if (!loading_screen && !kept_forgotten && (runtime.kept_frames == 0 || (runtime.frame % 64) == 0)) {
      std::vector<kept_casters::Mesh> meshes = placed_meshes();
      for (const auto& seen : std::views::values(runtime.known)) {
        // Its cluster set stays with it: made anew, the set's order asks for the mesh's corners once more, and the capture gives
        // the mesh another place in the helper, away from its unseen instances.
        if (!seen.placed_mesh || !runtime.keep_seen || seen.set_key == 0) continue;
        if (const auto set = runtime.cluster_meshes.find(seen.set_key); set != runtime.cluster_meshes.end()) {
          set->second.used_frame = runtime.frame;
        }
      }
      runtime.kept = kept_casters::Fit(&meshes, runtime.frame, runtime.keep_seen ? kept_casters::SEEN_LIMITS : kept_casters::OLD_LIMITS);
      runtime.kept_cut_most = std::max(runtime.kept_cut_most, runtime.kept.cut);
      // A room is full of what the list holds alone: all of it that is unseen goes, as at 10,000 [NV: rtx_options.h:667-668: her number
      // stands for a limit of memory] [OURS OP-342: the helper's rooms are that limit].
      if (runtime.kept.limit != kept_casters::LIMIT_COUNT && runtime.kept.frames <= kept_casters::UNSEEN_FRAMES) {
        runtime.things.ForgetUndrawn(runtime.frame - 1);  // the frame just drawn: Update has counted on
      }
    }
    runtime.kept_frames = (runtime.keep_seen ? runtime.scene_return.Frames(runtime.kept.frames, runtime.frame) : runtime.kept.frames);
    // What goes for the meshes that wait for room: for one trace, no limit stays lower.
    runtime.room_cut = 0;
    if (runtime.room_drawn_before != 0) {
      runtime.room_cut_frame = static_cast<uint32_t>(runtime.frame);
      runtime.room_cut = static_cast<uint32_t>(runtime.frame - runtime.room_drawn_before);
      // As behind Fit (OP-342): each thing of the list counts as drawn, else nothing of theirs could go.
      if (runtime.room_cut <= kept_casters::UNSEEN_FRAMES) {
        runtime.things.ForgetUndrawn(runtime.frame - 1);
      }
    }
  } else {
    runtime.kept_frames = 0;
    runtime.room_cut = 0;
    runtime.kept = {};
  }
  const uint64_t kept_release = std::min<uint64_t>(runtime.kept_frames != 0 ? runtime.kept_frames : internal::RELEASE_FRAMES,
                                                   runtime.room_cut != 0 ? runtime.room_cut : UINT64_MAX);
  // Nothing ages out while the oldest of the last walk are within their time (a mesh's frame only grows, a new one's is later): no
  // walk over every known mesh in between. Their frames, not the frame they go in: kept_release grows by one a frame after an alt-tab.
  if (runtime.oldest_placed + kept_release < runtime.frame || runtime.oldest_other + internal::RELEASE_FRAMES < runtime.frame) {
    runtime.oldest_placed = runtime.frame;
    runtime.oldest_other = runtime.frame;
    if (std::erase_if(runtime.known, [&](const auto& entry) {
          const auto& [key, seen] = entry;
          if (seen.frame + (seen.placed_mesh ? kept_release : internal::RELEASE_FRAMES) < runtime.frame) return true;
          uint64_t* const oldest = (seen.placed_mesh ? &runtime.oldest_placed : &runtime.oldest_other);
          *oldest = std::min(*oldest, seen.frame);
          return false;
        }) != 0) {
      std::erase_if(runtime.short_keys, [&](const auto& entry) { return !runtime.known.contains(entry.second.key); });
    }
  }
  if (internal::host.object_engine != nullptr) {
    const auto now = std::chrono::steady_clock::now();
    runtime.mesh_budget.Begin(runtime.frame, std::chrono::duration<double>(now - std::exchange(runtime.mesh_budget_time, now)).count(),
                              runtime.known.empty() || camera_cut::frame_cut.load(std::memory_order_relaxed));
    object_places::SetWanted(internal::Enabled());
    if (!internal::Enabled()) {
      runtime.things.Clear();
    } else if ((runtime.frame % 64) == 0) {
      const auto known = [&](uint64_t mesh) { return runtime.known.contains(mesh); };
      runtime.things.ForgetBoxes(known);
      erase_if(runtime.mesh_ranges, [&](const auto& ranges) { return !known(ranges.first); });
      // A game that keeps its meshes in a few large buffers writes them often: only those that are there are asked (OnIndexWrite).
      for (auto& meshes : std::views::values(runtime.mesh_buffers)) {
        erase_if(meshes, [&](uint64_t mesh) { return !known(mesh) && !runtime.plants.contains(mesh); });
      }
    }
  }
  // Not in the frame that walks the known meshes above.
  if ((runtime.frame % 64) == 32) {
    internal::KeepMasks();
  }
}

// 32-bit, a present callback registered after swapchain::Use's (ReShade calls them in their order: its fake fullscreen's
// "applied_fake_fullscreen" line comes before this one when it applied in this present): the address space's chain after
// that callback, in the present of the frame whose trace it logged. With the largest free block: the chain's one walk
// (its other lines the free total alone), at the end of the frame the scene came back in.
inline void OnPresentAddressSpace(reshade::api::command_queue*, reshade::api::swapchain*, const reshade::api::rect*, const reshade::api::rect*,
                                  uint32_t, const reshade::api::rect*) {
  internal::address_space_callback.store(true, std::memory_order_relaxed);
  if (!internal::address_space_after_present.exchange(false, std::memory_order_relaxed)) return;
  renodx::utils::log::i("[Total War] Ray tracing: that frame's present callbacks done: ", device_end::AddressSpace(), ".");
}

// Record Ray Tracing Profile: PROFILE_MS of frames from the next present (Profile).
inline void StartProfile() {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& profile = runtime.profile;
  if (profile.file.is_open()) return;
  profile = {};
  profile.path = renodx::utils::path::GetExecutableBasePath() / "tw_rt_profile.csv";
  profile.file.open(profile.path, std::ios::trunc);
  if (!profile.file) {
    renodx::utils::log::w("[Total War] Ray tracing profile: ", renodx::utils::path::ToUtf8(profile.path), " could not be written.");
    return;
  }
  // left_out_mtexels are texels as they would have been captured, three a triangle for a mesh without its set: not to be compared
  // with asked_small_mcorners. The missing_ columns are millions of triangles, missing_lists those of any of the three states
  // without room in a list or the vertex texture.
  profile.file << "frame,time_ms,frame_ms,capture_ms,trace_ms,answer_wait_ms,set_worker_ms,sets_started,captures,compact_draws,placements,"
                  "new_sets,captured_mtexels,dynamic_mtexels,left_out_mtexels,no_room_mtexels,lights,traced,gpu_frame,gpu_passes_ms,"
                  "gpu_helper_wait_ms,present_pacing_ms,gpu_vertices_ms,gpu_smoke_ms,gpu_positions_ms,gpu_lights_ms,light_order,"
                  "torch_di_light_draws_ms,torch_di_request_ms,set_main_ms,"
                  "asked_mtriangles,in_mtriangles,asked_small_mcorners,missing_no_set,missing_has_set,missing_never,missing_lists,draws_no_set\n";
  profile.end_time = GetTickCount64() + internal::PROFILE_MS;
  QueryPerformanceCounter(&profile.started);
  profile.presented = profile.started;
  profile.capture_ticks = runtime.costs.capture_ticks;
  profile.trace_ticks = runtime.costs.trace_ticks;
  profile.torch_di_part_ticks = runtime.costs.torch_di_part_ticks;
  profile.di_request_ticks = runtime.costs.di_request_ticks;
  profile.answer_ticks = dlaa_bridge::bridge.answer_ticks;
  profile.present_answer_ticks = dlaa_bridge::bridge.present_answer_ticks;
  profile.set_ticks = runtime.set_ticks.load();
  profile.left_out = runtime.costs.left_out;
  profile.no_room = runtime.costs.no_room;
  renodx::utils::log::i("[Total War] Ray tracing profile: recording 30 s into ", renodx::utils::path::ToUtf8(profile.path), "; the game's memory: ", internal::GameMemory(), ".");
}

// After a present's Update: how full the soldiers' room in the ray scene was in the frame that ended; none while the rays do
// not run.
inline std::optional<soldier_reach::Room> UnitRoom() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.unit_room;
}

// Whether the ground out of view is kept for the rays: its tiles are asked of the game's engine (ground_pieces.hpp).
inline bool KeepsGround() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::Enabled() && internal::runtime.keep_seen;
}

// Whether ray tracing wants the bridge's textures (the anti-aliasing's DLAA makes them).
inline bool Wanted() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::Enabled();
}

// The helper's ray tracing status (one line).
inline std::string Status() {
  return dlaa_bridge::TraceStatus();
}

// This frame's trace from the main view's `depth` (null: the addon wrote the bridge's positions) and `camera` at a pass
// of the game's (the addons' own hooks); false: not traced (off, already traced this frame), or its picture waits (MasksOnTheirWay).
inline bool Trace(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth, const Camera& camera) {
  const std::unique_lock lock(internal::runtime.mutex);
  if (!internal::active.load(std::memory_order_relaxed)) return false;
  internal::Trace(native, depth, camera);
  const bool traced = internal::runtime.traced_frame == internal::runtime.frame;
  // The last bounce is not shown across a camera cut (TraceLightBounce): said here, before the game's sky passes ask.
  if (!traced && camera_cut::frame_cut.load(std::memory_order_relaxed)) internal::KeepGameAmbient();
  return traced;
}

// This frame's trace went out and its picture is not used yet: the next frame's is to go out too (a host that asks less often after a miss).
inline bool MasksOnTheirWay() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.uncounted_frame == internal::runtime.frame;
}

// Who makes the fog's smoke maps from now on (null: nobody, no smoke in the fog).
inline void SetFogSmoke(internal::FogSmoke function) {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::fog_smoke = function;
}

// Batched Unit Capture: before the game writes the bones its unit draws read again (Host::flushes_unit_captures: Attila's
// PackAnimations hook), the batched draws so far get their corners while their bones are still there. Only on the thread of
// those draws (the immediate context's).
inline void FlushUnitCaptures() {
  if (!internal::batch_pending.load(std::memory_order_relaxed)) return;
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (!runtime.objects.device || runtime.batch_thread != std::this_thread::get_id()) return;
  ComPtr<ID3D11DeviceContext> native;
  runtime.objects.device->GetImmediateContext(native.GetAddressOf());
  internal::FlushBatch(native.Get());
}

// The sun's direction for the next trace (toward the sun, world space, unit length), where the game's lighting buffers
// do not hold it in the TW games' layout (rt_sun), and its light (`light`, w 1; w 0: not given): texel 2, as rt_sun.cs
// writes it, the light on a diffuse surface (the guides' albedo x light x N.L x the shadow is the game's lit). Given, the
// paths take it as the sun's light under Path-Traced Ambient (RT_PATH_SUN_LIGHT).
inline void WriteSun(ID3D11DeviceContext* native, const std::array<float, 3>& toward_sun, const std::array<float, 4>& light = {}) {
  auto& bridge = dlaa_bridge::bridge;
  if (!bridge.rt_sun.texture) return;
  const std::array<float, 4> sun = {toward_sun[0], toward_sun[1], toward_sun[2], 1.f};
  const D3D11_BOX texel = {.left = 0, .top = 0, .front = 0, .right = 1, .bottom = 1, .back = 1};
  native->UpdateSubresource(bridge.rt_sun.texture.Get(), 0, &texel, sun.data(), 16, 0);
  if (light[3] == 0.f) return;
  const D3D11_BOX light_texel = {.left = 2, .top = 0, .front = 0, .right = 3, .bottom = 1, .back = 1};
  native->UpdateSubresource(bridge.rt_sun.texture.Get(), 0, &light_texel, light.data(), 16, 0);
  internal::sun_light_written.store(true, std::memory_order_relaxed);
}

// This frame's traced sun and ambient visibility (R8 at the render size, the bridge's textures' top-left; 1 open); null
// when not traced this frame.
inline std::array<ID3D11ShaderResourceView*, 2> Visibilities() {
  const std::shared_lock lock(internal::runtime.mutex);
  if (internal::runtime.traced_frame != internal::runtime.frame) return {};
  return {dlaa_bridge::bridge.rt_visibility.srv.Get(), dlaa_bridge::bridge.rt_ambient.srv.Get()};
}

namespace internal {
// One light drawn by shaders of both falloffs (the copy kept decides): said once.
inline void LightFalloffsDisagree() {
  static std::atomic_bool said = false;
  if (!said.exchange(true, std::memory_order_relaxed)) {
    renodx::utils::log::w("[Total War] Local lights: a light drawn with both a linear-falloff and a smooth-falloff shader (one falloff kept).");
  }
}
}  // namespace internal

// A local light a light draw had (one drawn twice counts once): the next frame's trace picks the nearest and brightest of
// this frame's.
inline void AddLocalLight(const LocalLight& light) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (!runtime.settings.local_lights || !(light.light[3] > 0.f) || runtime.lights_drawn.size() >= internal::MAX_LOCAL_LIGHTS) return;
  if (const auto drawn = std::ranges::find(runtime.lights_drawn, light.light, &LocalLight::light); drawn != runtime.lights_drawn.end()) {
    if (drawn->falloff != light.falloff) {
      internal::LightFalloffsDisagree();
    }
    return;
  }
  runtime.lights_drawn.push_back(light);
}

// Many at once (an instanced light draw's: each once); light_order: the profile's (1 the last sorted frame's order taken,
// 2 sorted again).
inline void AddLocalLights(std::span<const LocalLight> lights, uint32_t light_order) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  runtime.profile.light_order = light_order;
  if (!runtime.settings.local_lights) return;
  for (const LocalLight& light : lights) {
    if (runtime.lights_drawn.size() >= internal::MAX_LOCAL_LIGHTS) break;
    if (light.light[3] > 0.f) runtime.lights_drawn.push_back(light);
  }
}

// For a light draw (its pixel shader with rt_local_lights.hlsli): this frame's lit bits at t42, the whole list's place table at
// t60 and the traced lights' positions at b9; false: none traced this frame, or its DI light did not come (nothing bound).
// Real torches: a draw without any of these still gets b9 with the real form's mark (nothing at t42: the game's own shadow), so no
// torch of the frame has the other form.
inline bool BindLocalLights(ID3D11DeviceContext* native) {
  ID3D11ShaderResourceView* mask = nullptr;
  ID3D11ShaderResourceView* table = nullptr;
  ID3D11Buffer* constants = nullptr;
  {
    auto& runtime = internal::runtime;
    auto& objects = runtime.objects;
    const std::unique_lock lock(runtime.mutex);
    const bool given_back = runtime.lights_back_frame == runtime.frame;
    if (!given_back && runtime.traced_frame == runtime.frame && runtime.lights_traced) {
      mask = dlaa_bridge::bridge.rt_light_mask.srv.Get();
      table = objects.light_table.table_view.Get();
      constants = objects.light_constants.Get();
    } else if (internal::TorchReal() && objects.real_light_constants) {
      constants = internal::RealLightConstants(native);
    } else {
      return false;
    }
  }
  native->PSSetShaderResources(42, 1, &mask);
  if (table != nullptr) {
    native->PSSetShaderResources(60, 1, &table);
  }
  native->PSSetConstantBuffers(9, 1, &constants);
  return true;
}

// For a fog draw (its pixel shader with rt_fog.hlsli): this frame's fog shadows at t43, the positions they were traced
// from at t45 (its upsample keeps to the pixel's kind of surface), or the fog march alone at t44 with its sizes at b10; false: not
// traced this frame (nothing bound). b10 is touched only where the game's shader reads the march there (Host::fog_march): other games
// keep constants of their own at it.
inline bool BindFogShadows(ID3D11DeviceContext* native) {
  std::array<ID3D11ShaderResourceView*, 3> fog = {};
  ID3D11Buffer* lights = nullptr;
  ID3D11Buffer* view = nullptr;
  bool traced = false;
  {
    const std::shared_lock lock(internal::runtime.mutex);
    const auto& runtime = internal::runtime;
    const auto& bridge = dlaa_bridge::bridge;
    if (runtime.traced_frame == runtime.frame && runtime.settings.fog_shadows) {
      const bool lit = runtime.air_lights && runtime.settings.light_glow > 0.f;
      if (internal::host.fog_march && runtime.fog_march_frame == runtime.frame && bridge.shared != nullptr
          && (std::atomic_ref(bridge.shared->rt_di_ok).load(std::memory_order_acquire) & dlaa_bridge::RT_DI_OK_VOLUME) != 0) {
        fog[1] = bridge.rt_fog_march.srv.Get();
        view = runtime.objects.smoke_light_constants.Get();
        lights = (lit ? runtime.objects.light_constants.Get() : nullptr);
        traced = true;
      } else {
        fog[0] = bridge.rt_fog.srv.Get();
        fog[2] = bridge.rt_positions.srv.Get();
        // The local lights' light in the fog (t44) and its strength (b9's y) where they were traced with it.
        if (lit && (!runtime.lights.empty() || runtime.air_apart)) {
          fog[1] = bridge.rt_fog_lights.srv.Get();
          lights = runtime.objects.light_constants.Get();
        }
        traced = fog[0] != nullptr;
      }
    }
  }
  if (internal::host.fog_march) {
    native->PSSetConstantBuffers(10, 1, &view);
  }
  if (!traced) return false;
  native->PSSetShaderResources(43, 3, fog.data());
  native->PSSetConstantBuffers(9, 1, &lights);
  return true;
}

inline void UnbindFogShadows(ID3D11DeviceContext* native) {
  constexpr std::array<ID3D11ShaderResourceView*, 3> NO_FOG = {};
  ID3D11Buffer* no_lights = nullptr;
  native->PSSetShaderResources(43, 3, NO_FOG.data());
  native->PSSetConstantBuffers(9, 1, &no_lights);
  if (internal::host.fog_march) {
    native->PSSetConstantBuffers(10, 1, &no_lights);
  }
}

inline void UnbindLocalLights(ID3D11DeviceContext* native) {
  ID3D11ShaderResourceView* no_mask = nullptr;
  ID3D11Buffer* no_constants = nullptr;
  native->PSSetShaderResources(42, 1, &no_mask);
#if defined(RT_LIGHT_LIST)
  native->PSSetShaderResources(60, 1, &no_mask);
#endif
  native->PSSetConstantBuffers(9, 1, &no_constants);
}

// The sun in the torches' memory this frame, for TorchDiLightDraw's host.
struct SunShare {
  bool asked = false;   // this frame's trace request carried RT_DI_SUN
  bool checks = false;  // the trace went out with the unified mode: the sun draws' checks count for the next frame's ask
};

// Path-Traced Torch Light at one of the host's point-light draws (torch_di.hpp OnLightDraw), after that draw's
// BindLocalLights: under the runtime's lock, so its DI request never interleaves with the other bridge requests, while the
// row is on with a denoiser for it and the set holds its textures (false: not; no COM call then, but in a frame that
// asked before that ended).
// `light_draw(native, frame, asked, sun, light, trace_depth, trace_di, time_part)`: `asked` when this frame's trace request carried
// RT_DI_LIGHTS for its torches and this draw sends the DI request, `sun` the same of the sun, `light` what the draw does with the torches' light, `trace_depth` the resource this frame's trace read its depth from
// (null: none), `trace_di(request)` its DI request (RequestDi), `time_part(part)` a scope object adding its CPU time to the
// profile's part timer when `part` (design d_s8_1205.md 5.8: the host's own copy, clears and pack). It returns whether the
// frame's DI light does not come after its ask: the mask, dark where DI was to light, goes from this draw and the frame's
// later ones; the lights in fog and smoke read the list alone and stay. `at_light_draw` false: before the main view's sun draws or
// at their end (torch_di_host.hpp OnFirstSunDraw, OnSunEnd), where nothing of a light draw's is bound. A DI request with the sun is
// followed by the pass that makes objects.sun_occlusion of its share.
template <typename LightDraw>
bool TorchDiLightDraw(reshade::api::command_list* cmd_list, bool at_light_draw, const LightDraw& light_draw) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  const bool on = internal::active.load(std::memory_order_relaxed) && runtime.settings.torch_di && internal::TorchesDenoised()
                  && dlaa_bridge::bridge.options.torch_di;
  const torch_pair::TorchLight light = ((runtime.torch_light_frame == runtime.frame) ? runtime.torch_light : torch_pair::TorchLight::OWN);
  const bool asked = runtime.di_frame == runtime.frame && light == torch_pair::TorchLight::OWN;
  if (!on && !asked) return false;
  auto* native = internal::NativeContext(cmd_list);
  if (native == nullptr) return on;
  bool lights_back = asked;
  if (on) {
    lights_back = light_draw(
        native, runtime.frame, asked,
        SunShare{.asked = runtime.sun_ask_frame == runtime.frame, .checks = runtime.unified_ask_frame == runtime.frame},
        light, runtime.trace_depth.Get(),
        [&](const dlaa_bridge::DiRequest& request) {
          if (!internal::RequestDi(native, request, false)) return false;
          auto& objects = runtime.objects;
          if ((request.di_flags & dlaa_bridge::RT_DI_SUN) != 0u && objects.sun_share_shader != nullptr
              && internal::MakeOcclusion(DXGI_FORMAT_R16_FLOAT, std::addressof(objects.sun_occlusion), std::addressof(objects.sun_occlusion_srv), std::addressof(objects.sun_occlusion_uav))) {
            const auto& bridge = dlaa_bridge::bridge;
            // Not bound for the pixel shaders while written.
            constexpr std::array<ID3D11ShaderResourceView*, 2> NONE = {};
            native->PSSetShaderResources(49, static_cast<UINT>(NONE.size()), NONE.data());
            const internal::ComputeState kept(native);
            const std::array<uint32_t, 4> size = {runtime.traced_size[0], runtime.traced_size[1], 0, 0};
            internal::Dispatch(native, objects.sun_share_shader.Get(), {bridge.rt_visibility.srv.Get(), bridge.rt_sun_share.srv.Get()},
                               {objects.sun_occlusion_uav.Get(), nullptr}, size.data(), sizeof(size), (bridge.input_width + 7) / 8, (bridge.input_height + 7) / 8);
            runtime.sun_share_frame = runtime.frame;
          }
          return true;
        },
        [&](bool part) {
          return internal::CpuTime((runtime.timed && part) ? &runtime.costs.torch_di_part_ticks : nullptr);
        });
  }
  if (lights_back) {
    runtime.lights_back_frame = runtime.frame;
    if (at_light_draw) {
      UnbindLocalLights(native);
      if (internal::TorchReal()) {
        ID3D11Buffer* constants = internal::RealLightConstants(native);
        native->PSSetConstantBuffers(9, 1, &constants);
      }
    }
  }
  return on;
}

// A scene draw's pixel shader (the one bound; host.scene_draw's): its alpha test into `shader` (foliage: the UV's
// input, its own cut-off or Host::leaf_cutoff's); false: left out of the scene (a mask read some other way).
inline bool SceneCoverage(ID3D11DeviceContext* native, SceneShader* shader) {
  ComPtr<ID3D11PixelShader> pixel_shader;
  native->PSGetShader(pixel_shader.GetAddressOf(), nullptr, nullptr);
  if (!pixel_shader) return true;
  const std::shared_lock lock(internal::pixel_coverage_mutex);
  const auto found = internal::pixel_coverage.find(reinterpret_cast<uint64_t>(pixel_shader.Get()));
  if (found == internal::pixel_coverage.end() || found->second.coverage == internal::Coverage::LEFT_OUT) return false;
  // A mask at a moved UV: in the scene only where the host's rt_vertices makes it.
  if (!found->second.transform.steps.empty() && !internal::host.mask_uv_scales) return false;
  if (found->second.coverage == internal::Coverage::MASKED) {
    shader->foliage = true;
    shader->uv_semantic = found->second.uv_semantic.c_str();
    shader->uv_semantic_index = found->second.uv_index;
    shader->uv_component = found->second.uv_component;
    shader->mask_slot = found->second.mask_slot;
    shader->mask_sampler = found->second.mask_sampler;
    shader->mask_channel = found->second.mask_channel;
    shader->mask_transform = found->second.transform.steps.empty() ? nullptr : &found->second.transform;
    if (!found->second.limit.steps.empty()) {
      shader->mask_limit = &found->second.limit;
      shader->alpha_cutoff = 0.f;
    } else if (internal::host.leaf_cutoff != 0.f) {
      shader->alpha_cutoff = internal::host.leaf_cutoff;
    }
  }
  return true;
}

// Whether a game vertex shader (its hash) has bone inputs (host.scene_draw's skinned draws); false: unknown.
inline bool SkinnedVertexShader(uint32_t hash) {
  const std::shared_lock lock(internal::runtime.mutex);
  const auto found = internal::skinned_code.find(hash);
  return found != internal::skinned_code.end() && found->second;
}

// Any draw (host.scene_draw tells the scene's apart), captured before it as a cascade's draw is (OnSceneDraw): a post
// callback has command_action draw it again itself, every draw of a traced frame, and such a draw reaches the GPU before
// the draw events after command_action's run (a host's skip of it, a fix of its targets: Ryse's back_buffer_fix) and
// whatever they return.
constexpr auto OnAnyDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                || std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    if (internal::active.load(std::memory_order_relaxed)) {
      internal::CaptureAnyDraw<Context>(command, nullptr);
    }
  }
  return {};
};

#ifdef TWATTILA_HIT_MATERIALS
// On rt_material::ROCK_MATERIALS, as the add-on registers it.
constexpr auto OnRockDraw = []<typename Context>(Context&) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!internal::active.load(std::memory_order_relaxed) || !dlaa_bridge::bridge.ray_tracing) return {};
  return {.post_callback = &internal::FillRock<Context>};
};
#endif

// Host::object_engine: the engine's write of changed objects into their buffer.
constexpr auto OnObjectScatter = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if constexpr (std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::DispatchArguments>) {
    if (auto* native = internal::NativeContext(command.cmd_list); native != nullptr) {
      object_places::Scattered(native, command.arguments.group_count_x, internal::active.load(std::memory_order_relaxed));
    }
  }
  return {};
};

// A host replaying another API's draws on its own D3D11 device (R.U.S.E.'s D3D9 scene): no ReShade draw events, so no
// InstallScene; `host` (its scene_draw only marks the capture versions as the host's own) and a clip-space scene whose
// draws come through CaptureReplayed.
inline void InstallReplayedScene(const Host& host) {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::scene_shaders = {};
  internal::host = host;
  object_places::SetEngine(host.object_engine);
  frame_history::campaign_metre.store(host.campaign_metre, std::memory_order_relaxed);
  frame_history::campaign_figure_metre.store(host.campaign_figure_metre, std::memory_order_relaxed);
  internal::clip_captures = true;
  internal::world_captures = false;
}

// InstallReplayedScene's draws: the indexed draw the host bound on `cmd_list`'s immediate context, captured as
// Host::scene_draw's are (`shader` as scene_draw fills it, its capture_shader the replayed vertex shader); its scene key
// for MarkDrawn (known once a trace took it; 0: off).
inline uint64_t CaptureReplayed(reshade::api::command_list* cmd_list, const SceneShader& shader,
                                const renodx::utils::command_action::DrawIndexedArguments& arguments) {
  if (!internal::active.load(std::memory_order_relaxed)) return 0u;
  renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawIndexedArguments> command = {
      .cmd_list = cmd_list,
      .arguments = arguments,
  };
  {
    const std::unique_lock lock(internal::runtime.mutex);
    internal::runtime.last_key = 0u;
  }
  internal::Capture(command, shader);
  const std::unique_lock lock(internal::runtime.mutex);
  return internal::runtime.last_key;
}

// A static mesh CaptureReplayed gave `key` for, unchanged since in the host's view: drawn this frame without its draw;
// false: not in the scene any more (the host captures it again).
inline bool MarkDrawn(uint64_t key) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  const auto known = runtime.known.find(key);
  if (known == runtime.known.end() || known->second.gone) return false;
  // The scene drawn (Update's loading-screen test): a replayed frame may mark every mesh without a capture.
  runtime.scene_frame = runtime.frame;
  if (known->second.Drawn(runtime.frame)) {
    internal::AddDrawn(key);
  }
  return true;
}

// The scene's shaders (`shaders`, the addon's, kept while installed; or every draw host.scene_draw accepts) and the
// game's view (`host`).
inline void InstallScene(std::span<const SceneShader> shaders, const Host& host) {
  internal::scene_shaders = shaders;
  internal::host = host;
  if (host.object_engine != nullptr) {
    object_places::SetEngine(host.object_engine);
    object_places::Install();
    if (host.object_engine->scatter_shader != 0) {
      renodx::utils::command_action::Register(
          OnObjectScatter, {.shader_hash = host.object_engine->scatter_shader, .command_types = renodx::utils::command_action::COMMAND_TYPE_DISPATCH});
    }
  }
  frame_history::campaign_metre.store(host.campaign_metre, std::memory_order_relaxed);
  frame_history::campaign_figure_metre.store(host.campaign_figure_metre, std::memory_order_relaxed);
  // A bench's A/B arm (read once here).
  if (std::array<char, 2> value = {}; host.scene_release
      && GetEnvironmentVariableA("RENODX_TW_SCENE_RELEASE", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == '0') {
    internal::host.scene_release = false;
    renodx::utils::log::i("[Total War] Ray tracing: the loading screen's release off (RENODX_TW_SCENE_RELEASE=0).");
  }
  // A cascade draw streaming out world positions (Host::cascade_world, SceneShader::cascade_world) is no clip-space capture, nor
  // is a geometry capture (SceneShader::capture_geometry_shader).
  internal::clip_captures = host.scene_draw != nullptr || std::ranges::any_of(shaders, [&host](const SceneShader& shader) {
                              return shader.capture_shader.empty() && shader.capture_geometry_shader.empty()
                                     && !((host.cascade_world || shader.cascade_world) && !shader.cascade_keep.empty());
                            });
  internal::world_captures = internal::clip_captures && (host.unreal != nullptr || std::ranges::any_of(shaders, [](const SceneShader& shader) {
                               return !shader.rows_shader.empty() || shader.cascade_world || (shader.sun_facing && !shader.capture_shader.empty());
                             }));
  internal::cascade_captures =
      host.scene_draw != nullptr || std::ranges::any_of(shaders, [](const SceneShader& shader) { return !shader.cascade_keep.empty(); });
  hit_textures::Install();
  internal::runtime.trees.textures = {
      .find = [](const tree_species::BoundContent& content) {
        return hit_textures::pages.Find({content.hash, static_cast<uint32_t>(content.view_format), content.size, content.mips});
      },
      .use = [](ID3D11ShaderResourceView* view) { return hit_textures::pages.Use(view, hit_textures::DEFINE_KEEP_TOP); },
      .keep = [](uint32_t id, const tree_species::BoundContent& content) {
        // An id comes back for another picture some time after its own went; a picture's hash takes a few frames.
        if (!hit_textures::pages.Keep(id)) return false;
        const auto shown = hit_textures::pages.ContentOf(id);
        return !shown || *shown == hit_textures::PageWriter::Content(content.hash, static_cast<uint32_t>(content.view_format), content.size, content.mips);
      },
  };
  if (internal::clip_captures) reshade::register_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  internal::grass_layouts_registered = std::ranges::any_of(shaders, [](const SceneShader& shader) { return shader.grass && !shader.rows_shader.empty(); });
  if (internal::grass_layouts_registered) {
    reshade::register_event<reshade::addon_event::init_pipeline>(internal::OnInitGrassLayout);
  }
  reshade::register_event<reshade::addon_event::init_pipeline>(internal::OnInitPixelShader);
  reshade::register_event<reshade::addon_event::destroy_pipeline>(internal::OnDestroyPipeline);
  reshade::register_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateIndices);
  reshade::register_event<reshade::addon_event::update_buffer_region_command>(internal::OnUpdateIndicesCommand);
  reshade::register_event<reshade::addon_event::copy_buffer_region>(internal::OnCopyIndices);
  reshade::register_event<reshade::addon_event::copy_resource>(internal::OnCopyIndexBuffer);
  reshade::register_event<reshade::addon_event::destroy_resource>(internal::OnDestroyMeshBuffer);
  float log_details_saved = 0.f;
  reshade::get_config_value(nullptr, (renodx::utils::settings::global_name + "-preset1").c_str(), internal::LOG_DETAILS_KEY, log_details_saved);
  internal::index_maps_registered = log_details_saved != 0.f;
  if (internal::index_maps_registered) {
    reshade::register_event<reshade::addon_event::map_buffer_region>(internal::OnMapIndices);
  }
  if (internal::BatchInScene()) {
    reshade::register_event<reshade::addon_event::map_texture_region>(internal::OnBatchMapTexture);
    reshade::register_event<reshade::addon_event::update_texture_region>(internal::OnBatchUpdateTexture);
  }
  for (const SceneShader& shader : shaders) {
    renodx::utils::command_action::Register(
        OnSceneDraw, {.shader_hash = shader.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW | (shader.indirect ? renodx::utils::command_action::COMMAND_TYPE_INDIRECT : 0u)}, &shader);
  }
  if (host.scene_draw != nullptr) {
    renodx::utils::command_action::Register(OnAnyDraw, {.shader_hash = 0u, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
    // OnAnyDraw acts only while the scene is traced (internal::active, set once a frame).
    renodx::utils::command_action::fast::SetGate(OnAnyDraw, {.active = [](reshade::api::command_list*) {
                                                   return internal::active.load(std::memory_order_relaxed);
                                                 }});
  }
}

// A grass mesh's index list with each blade once (null: none); the buffer is the mesh's, kept by the reference.
struct GrassPicture {
  ComPtr<ID3D11Buffer> indices;
  UINT count = 0;
};

// Makes the lists from here on (Install, before the first draw).
inline void KeepGrassPictures() { internal::grass_pictures = true; }

// The list of the mesh of that key (grass_picture::Mesh::Key), while its indices and vertices are those it was made from.
inline GrassPicture FindGrassPicture(uint64_t key) {
  const std::shared_lock lock(internal::runtime.mutex);
  const auto set = internal::runtime.picture_sets.find(key);
  if (set == internal::runtime.picture_sets.end()) return {};
  const auto mesh = internal::runtime.cluster_meshes.find(set->second);
  if (mesh == internal::runtime.cluster_meshes.end() || mesh->second.mesh_key != key || mesh->second.rewritten_frame != 0) return {};
  return {.indices = mesh->second.picture, .count = mesh->second.picture_count};
}

inline void UninstallScene() {
  hit_textures::Uninstall();
  if (internal::host.object_engine != nullptr) {
    object_places::Uninstall();
    renodx::utils::command_action::Unregister(OnObjectScatter);
  }
  if (internal::clip_captures) reshade::unregister_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  if (std::exchange(internal::grass_layouts_registered, false)) {
    reshade::unregister_event<reshade::addon_event::init_pipeline>(internal::OnInitGrassLayout);
  }
  reshade::unregister_event<reshade::addon_event::init_pipeline>(internal::OnInitPixelShader);
  reshade::unregister_event<reshade::addon_event::destroy_pipeline>(internal::OnDestroyPipeline);
  reshade::unregister_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateIndices);
  reshade::unregister_event<reshade::addon_event::update_buffer_region_command>(internal::OnUpdateIndicesCommand);
  reshade::unregister_event<reshade::addon_event::copy_buffer_region>(internal::OnCopyIndices);
  reshade::unregister_event<reshade::addon_event::copy_resource>(internal::OnCopyIndexBuffer);
  reshade::unregister_event<reshade::addon_event::destroy_resource>(internal::OnDestroyMeshBuffer);
  if (std::exchange(internal::index_maps_registered, false)) {
    reshade::unregister_event<reshade::addon_event::map_buffer_region>(internal::OnMapIndices);
  }
  if (internal::BatchInScene()) {
    reshade::unregister_event<reshade::addon_event::map_texture_region>(internal::OnBatchMapTexture);
    reshade::unregister_event<reshade::addon_event::update_texture_region>(internal::OnBatchUpdateTexture);
  }
  renodx::utils::command_action::Unregister(OnSceneDraw);
  renodx::utils::command_action::fast::ClearGate(OnAnyDraw);
  renodx::utils::command_action::Unregister(OnAnyDraw);
  const std::unique_lock lock(internal::runtime.mutex);
  if (std::exchange(internal::census_listening, false)) {
    reshade::unregister_event<reshade::addon_event::push_descriptors>(internal::OnCensusPushDescriptors);
  }
  internal::scene_shaders = {};
  // 64-bit Attila quits with its device alive (addon.cpp OnExitProcess): what the scene holds goes here, while the workers
  // still run. Left to this module's static destructors, a cluster set whose worker the exit killed would be waited for
  // without an end (~future), and the D3D11 objects released under the loader lock.
  internal::ForgetScene();
  internal::runtime.objects = {};
  internal::runtime.batch_draws.clear();
  internal::runtime.batch_mesh_texels = 0;
  internal::runtime.batch_instances = 0;
  internal::runtime.particle_stream = {};
  internal::runtime.depth_seen = {};
  internal::runtime.game_ao.Reset();
  internal::runtime.ambient_game_lighting.Reset();
  internal::runtime.trace_depth.Reset();
  internal::runtime.sky_cover = {};
#if defined(RENODX_TW_TRACED_GI_FORM)
  internal::runtime.ambient_kept.Reset();
  internal::runtime.ambient_kept_device.Reset();
#endif
  internal::runtime.indirect_arguments_buffer.Reset();
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  internal::destroyed_devices.fetch_add(1, std::memory_order_relaxed);
  const std::unique_lock lock(internal::runtime.mutex);
  if (internal::runtime.particle_stream.device.Get() == native) internal::runtime.particle_stream = {};
  // Whichever device's view it is (Capture tests the depth before it prepares a device).
  internal::runtime.depth_seen = {};
  internal::runtime.game_ao.Reset();
  internal::runtime.objects.no_ambient_cube.source.Reset();
  internal::runtime.objects.no_environment.source.Reset();
  internal::runtime.trace_depth.Reset();
  if (internal::runtime.sky_cover.device.Get() == native) {
    internal::runtime.sky_cover = {};
  }
#if defined(RENODX_TW_TRACED_GI_FORM)
  if (internal::runtime.ambient_kept_device.Get() == native) {
    internal::runtime.ambient_kept.Reset();
    internal::runtime.ambient_kept_device.Reset();
  }
  if (internal::runtime.torch_open_device.Get() == native) {
    internal::runtime.torch_open.Reset();
    internal::runtime.torch_open_sampler.Reset();
    internal::runtime.torch_open_device.Reset();
  }
#endif
  internal::runtime.indirect_arguments_buffer.Reset();
  if (internal::host.object_engine != nullptr) {
    object_places::ReleaseReadbacks();
  }
  if (internal::runtime.objects.device.Get() == native) {
    internal::runtime.objects = {};
    internal::runtime.batch_draws.clear();
    internal::runtime.batch_mesh_texels = 0;
    internal::runtime.batch_instances = 0;
  }
  internal::ForgetScene();
#ifdef TWATTILA_HIT_MATERIALS
  rt_material::surfaces.ForgetDevice();
  see_through_capture::Release();
#endif
  internal::runtime.trees.Reset();
  hit_textures::pages.Reset();
}

}  // namespace twattila::rt_scene
