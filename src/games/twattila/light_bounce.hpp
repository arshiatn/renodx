/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <type_traits>
#if defined(RENODX_TW_TRACED_GI_FORM)
#include <utility>
#include <vector>
#endif

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#if defined(RENODX_TW_TRACED_GI_FORM)
#include "../../utils/command_action_fast.hpp"
#include "../../utils/resource_upgrade.hpp"
#include "../../utils/state.hpp"
#include "./compute_bindings.hpp"
#include "./material_id.hpp"
#include "./output_bindings.hpp"
#endif
#include "./ask_again.hpp"
#if defined(RENODX_TW_SKIN_STENCIL)
#include "./material_id.hpp"
#endif
#include "./bound_slots.hpp"
#include "./camera_cut.hpp"
#include "./device_end.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_history.hpp"
#include "./light_bounce.h"
#include "./pass_timing.hpp"
#include "./view_share.hpp"
#include "./torch_pair.hpp"
#include "./nrd_settings.hpp"
#if defined(RENODX_NRD_D3D11)
#include "./light_bounce_nrd.hpp"
#include "./material_id.hpp"
#include "./object_motion.hpp"
#endif

// Light Bounce (Experimental): screen-space indirect light with the game's deferred sun light draws (each lighting
// model draws its own pixels, by stencil), their camera and G-buffer, bound again at the addon's own slots (t42-t45,
// b11) for its shaders. After the frame's first standard draw (most of the screen lit by then), at full, half, quarter
// or eighth resolution with the addon's full-screen triangle: a copy of the light buffer (t40; with the game's MSAA its
// resolve), the prepare pass
// (light_bounce_prepare: light, position and normal per texel, t46-t47; with Multi-Bounce the last trace's output at
// t41 too) and its levels at 1/2 to 1/32 of that
// (light_bounce_levels: the trace's far samples read them, in the texture cache; in Attila's 64-bit build with Back-Face
// Rejection the planes of its samples first, light_bounce_planes), then the trace (light_bounce_trace)
// into the raw target (light_bounce_trace, the history at t41 for Checkerboard), the resolve (light_bounce_resolve: this
// frame and the last frames' bounce held within the frame's neighbourhood) into one of two history textures, reading
// the other (t41) and the last frame's camera (b10, a copy made after each trace; in Attila's 64-bit build the short history first,
// light_bounce_fast, whose neighbourhood holds the long one: SHORT_HISTORY_BUILT), and with the Denoiser
// (light_bounce_denoise: 16 taps along the surface) into the denoised target the apply then reads.
// After every sun draw: the apply (light_bounce_apply), that draw again (its vertices, depth / stencil: its pixels),
// added to the light buffer; draws before the trace take the last frame's. Everything it binds is put back after.
// Directional Light Bounce (Sliders::directional; its shader code in Attila's *_sh builds of the passes, internal::Passes,
// light_bounce.h): the screen-space trace, the resolve and the denoiser write each texel's (g, w) and zonal amplitude
// beside their bounce (ShTargets), the next pass and the apply read them at t56-t59.
// With the game's MSAA (its *_ms sun light draws: a multisampled light buffer and G-buffer) the prepare and the apply are
// their *_ms builds (light_bounce_gbuffer.hlsli: the prepare reads sample 0, the apply each sample, or with the Fast
// MSAA setting once per pixel at sample 0: its *_ms_pixel build). D3D11, the main
// view (the display's size). Every Total War game with the Light Bounce, each with its own light_bounce_*.hlsl wrappers
// of these shaders (its G-buffer's decode: light_bounce.hlsli).
namespace twattila::light_bounce {

using Microsoft::WRL::ComPtr;

// SunDraw::ambient_final_sites' Warhammer II form (screen_space_shadows::PatchAmbient): one place, after the spherical
// harmonics' if (on lighting_VS_PS c11.y). _Z: Warhammer's, the if on c11.z.
constexpr uint32_t AMBIENT_AFTER_HARMONICS = UINT32_MAX;
constexpr uint32_t AMBIENT_AFTER_HARMONICS_Z = UINT32_MAX - 1;
// Attila's, Rome II's and Thrones' shadowless foliage skins: the cube at the normal is their second c7 / c6 read (their
// first is the sky sheen's, at the reflection).
constexpr uint32_t AMBIENT_SECOND_CUBE = UINT32_MAX - 2;

// One of the game's sun light draws: its pixel shader, whether it is the standard lighting model's (the trace follows
// the frame's first), its G-buffer's first slot (normal, colour, constants, depth: 4), its camera's, its lighting_VS_PS'
// and sun_direction's first float there (the screen-space shadows'), its camera's layout when not Attila's (for the
// screen-space shadows and ao_filter.hpp; the Light Bounce's shaders declare each game's own), and its ambient
// occlusion texture's slot (ao_filter.hpp; none: UINT_MAX).
struct SunDraw {
  uint32_t shader_hash = 0u;
  bool standard = false;
  UINT gbuffer_slot = 0;
  UINT camera_slot = 0;
  UINT lighting_slot = 2;
  UINT sun_direction = 1;  // c0.y
  std::span<const frame_history::CameraRun> camera_layout = {};
  UINT ao_slot = UINT_MAX;
  UINT sky_slot = UINT_MAX;  // the sky's cube (s_environment), for NVIDIA's Sky Light; UINT_MAX: this draw reads none
  // Warhammer III: its cb_ssao, whose two overscans say where the AO texture holds a pixel (UINT_MAX: where it is on screen).
  UINT ssao_constants_slot = UINT_MAX;
  // How many places its final ambient is made in (screen_space_shadows::PatchAmbient; 0: the first cube read, Attila's;
  // AMBIENT_SECOND_CUBE: the second; AMBIENT_AFTER_HARMONICS: Warhammer II's one place; AMBIENT_AFTER_HARMONICS_Z:
  // Warhammer's).
  uint32_t ambient_final_sites = 0;
  // The game's shadows-off build (no shadow term of its own): screen_space_shadows::Patch puts (1 - t49) on its sun colour.
  bool shadowless = false;
  // With `shadowless`: its first sun colour reads that take (1 - t49) twice, the skinlm builds' translucency lobe (2), as
  // their shadowed twins shadow it (screen_space_shadows::Patch's `lobe_reads`). Rome II's and Thrones'.
  uint32_t shadowless_lobe_reads = 0;
  // With `shadowless`: a rule for each read of its sun colour in code order (screen_space_shadows::Patch's `reads`), where a
  // shader reads it for the environment light's share in the shadow too, which keeps the whole sun (Warhammer III). Empty: every
  // read takes (1 - t49).
  std::span<const std::pair<uint8_t, float>> shadowless_reads = {};
  // With `shadowless`: (1 - t49) goes into its clouds' shadow instead of its sun colour, where its shadowed twins put theirs (Warhammer
  // III's 76A707E5; screen_space_shadows::Patch's `on_clouds`).
  bool shadowless_clouds = false;
  // A build with a shadow of its own: (1 - t49) goes once on the whole of the sun's light, as NVIDIA's one visibility does (RTXPT
  // PathTracerNEE.hlsli, Remix integrator_direct.slangh), and its own shadow stays as the game has it (screen_space_shadows::Patch's
  // `end_site` with `shadowless`). Attila's skins, whose own shadow lies on the translucency lobe twice.
  bool whole_light = false;
  // For its light_bounce.hlsli's BounceDiffuseAlbedo, where a game's sun shaders differ (Attila's: 0 standard, 1 skin).
  float diffuse_rule = 0.f;
  // Attila's builds that cut the sum of their light at 1: no share of the sun above 1 goes there (torch_di_host.hpp).
  bool low_definition = false;
  // Attila's water mirror's view: its G-buffer is not the picture's, whatever its size (torch_di_host.hpp InstallFirstSunDraw).
  bool mirror_view = false;
  // Warhammer III: its t_world_spherical_harmonics, for the sky rt_sun builds (UINT_MAX: rt_sun reads no texture).
  UINT sky_harmonics_slot = UINT_MAX;
  // Warhammer III: the slot of its environment_PS constants, its t_specular_array and its sampler (the same in its sun
  // shaders), for the sky rt_sun builds as the game's light probes see it (UINT_MAX: none).
  UINT environment_slot = UINT_MAX;
  // The campaign's painted overlay (rivers, borders), which its last block lays over all of its light (light_bounce_overlay.hlsli): the
  // slots of its s_overlay / t_overlay, that one's sampler and its directional_light_PS (UINT_MAX: it reads none).
  UINT overlay_slot = UINT_MAX;
  UINT overlay_sampler_slot = 0;
  UINT overlay_constants_slot = 0;
  // Warhammer III: which of its last steps the light added after it takes, and at which slots (its light_bounce_last_steps.hlsli; 0: none).
  float last_steps = 0.f;
  UINT sun_map_slot = UINT_MAX;  // the game's sun shadow map (its shadowmap_PS at b1), for water_light.hpp; UINT_MAX: this draw reads none
};

// The Light Bounce sliders, as the addon's settings hold them (strength 0: off).
struct Sliders {
  float strength = 0.f;
  float radius = 3.f;      // metres
  float thickness = 0.15f;  // metres, the ambient occlusion's
  float quality = 0.f;     // 8 x 2^this samples per side of a direction (0-2)
  float directions = 1.f;  // 2^this directions (0-4)
  float resolution = 1.f;  // the trace at 1 / 2^this of the resolution (0-3)
  float temporal = 1.f;    // 1: the last frames' bounce kept (with the noise moving every frame)
  float msaa_pixel = 0.f;  // 1: with the game's MSAA the apply once per pixel (else each sample)
  float multi_bounce = 0.f;  // 0-1: the share of the last frame's bounce that bounces again (0: one bounce)
  float checkerboard = 0.f;  // 1: with temporal, half the texels traced each frame
  float backface = 0.f;        // 1: light from a surface's back side rejected (Attila 64: its direction the depth buffer's)
  float auto_thickness = 0.f;  // 1: each occluder as thick as it is wide
  float denoise = 0.f;         // 1: the resolved bounce smoothed along surfaces before the apply; 2 (NRD_BUILT): NVIDIA's NRD instead
  float directional = 0.f;     // 1: Directional Light Bounce (the screen-space trace's; light_bounce.h)
  float units_per_metre = 1.f;  // the world's units a metre (the campaign map's scale)

  bool operator==(const Sliders&) const = default;
};

// GT-VBAO's rows, as the addon's settings hold them (Share).
struct OcclusionRows {
  float resolution = 0.f;  // Full, 3/4, Half, 1/4
  float strength = 1.f;
  float radius = 12.5f;     // metres
  float thickness = 0.1f;   // metres
  float quality = 2.f;      // 8 x 2^this samples per side of a direction (0-5)
  float directions = 0.f;   // 2^this directions (0-3)
  float auto_thickness = 0.f;
  float temporal = 1.f;
  float denoise = 1.f;

  bool operator==(const OcclusionRows&) const = default;
};

// NVIDIA's NRD as the screen-space trace's denoiser (light_bounce_nrd.hpp), in place of the resolve over frames, Checkerboard and the
// denoiser: Attila's 64-bit release build.
#if defined(RENODX_NRD_D3D11)
constexpr bool NRD_BUILT = true;
#else
constexpr bool NRD_BUILT = false;
#endif

namespace internal {

// The passes Directional Light Bounce changes, as embed/shaders.h holds them: their own builds, and with it on their
// _sh entries' (each defines LIGHT_BOUNCE_DIRECTIONAL first, light_bounce.h). Attila's alone: every other add-on's passes
// stay without its code, and it stays off there.
struct Passes {
  std::span<const uint8_t> prepare;
  std::span<const uint8_t> prepare_msaa;
  std::span<const uint8_t> trace;
  std::span<const uint8_t> fast;  // SHORT_HISTORY_BUILT's, before the resolve
  std::span<const uint8_t> resolve;
  std::span<const uint8_t> denoise;
  std::span<const uint8_t> apply;
  std::span<const uint8_t> apply_msaa;
  std::span<const uint8_t> apply_msaa_pixel;
#if defined(RENODX_TW_TRACED_GI_FORM)
  std::span<const uint8_t> apply_direct;
  std::span<const uint8_t> composite;
  std::span<const uint8_t> composite_direct;
  // SharesMask's (none where the add-on does not hold them).
  std::span<const uint8_t> prepare_moved;
  std::span<const uint8_t> trace_open;
  std::span<const uint8_t> resolve_open;
  std::span<const uint8_t> denoise_open;
#endif
};
// The trace and its levels: where the add-on holds them, Attila's 64-bit build, the published reach with more steps where it is
// wider on screen (Therrien, Levesque and Gilet 2023, light_bounce_trace.hlsli LIGHT_BOUNCE_SCREEN_REACH), each level's texel with
// its own light (light_bounce_levels_texel), and the pass of the planes its samples' patches lie on and its Back-Face Rejection goes
// by (SAMPLE_PLANES, light_bounce_planes). Its 32-bit build and every other add-on keep the capped reach and the G-buffer's normals.
#if defined(_WIN64) && __has_include(<embed/light_bounce_trace_screen_reach.h>)
constexpr bool PLANES_BUILT = true;
constexpr std::span<const uint8_t> SAMPLE_PLANES = __light_bounce_planes;
constexpr std::span<const uint8_t> SAMPLE_PLANES_MSAA = __light_bounce_planes_ms;
constexpr std::span<const uint8_t> LEVELS = __light_bounce_levels_texel;
constexpr std::span<const uint8_t> TRACE = __light_bounce_trace_screen_reach;
constexpr std::span<const uint8_t> TRACE_DIRECTIONAL = __light_bounce_trace_screen_reach_sh;
#else
constexpr bool PLANES_BUILT = false;
constexpr std::span<const uint8_t> SAMPLE_PLANES = {};
constexpr std::span<const uint8_t> SAMPLE_PLANES_MSAA = {};
constexpr std::span<const uint8_t> LEVELS = __light_bounce_levels;
constexpr std::span<const uint8_t> TRACE = __light_bounce_trace;
#if __has_include(<embed/light_bounce_apply_sh.h>)
constexpr std::span<const uint8_t> TRACE_DIRECTIONAL = __light_bounce_trace_sh;
#endif
#endif
// The prepare and the resolve: where the add-on holds them, Attila's 64-bit build, those whose history follows what moves on its own
// (light_bounce_history.hlsli BOUNCE_OWN_MOTION; its trace above does too). SHORT_HISTORY_BUILT, there alone too: that history is the
// temporal part of NVIDIA's RELAX (light_bounce_short_history.hlsli), over a time and not a number of frames (Runtime::history_share).
#if defined(_WIN64) && __has_include(<embed/light_bounce_resolve_motion.h>)
constexpr bool OWN_MOTION_BUILT = true;
constexpr bool SHORT_HISTORY_BUILT = true;
constexpr std::span<const uint8_t> FAST = __light_bounce_fast_motion;
constexpr std::span<const uint8_t> FAST_DIRECTIONAL = __light_bounce_fast_motion_sh;
constexpr std::span<const uint8_t> PREPARE = __light_bounce_prepare_motion;
constexpr std::span<const uint8_t> PREPARE_DIRECTIONAL = __light_bounce_prepare_motion_sh;
constexpr std::span<const uint8_t> RESOLVE = __light_bounce_resolve_motion;
constexpr std::span<const uint8_t> RESOLVE_DIRECTIONAL = __light_bounce_resolve_motion_sh;
#else
constexpr bool OWN_MOTION_BUILT = false;
constexpr bool SHORT_HISTORY_BUILT = false;
constexpr std::span<const uint8_t> FAST = {};
constexpr std::span<const uint8_t> FAST_DIRECTIONAL = {};
constexpr std::span<const uint8_t> PREPARE = __light_bounce_prepare;
constexpr std::span<const uint8_t> RESOLVE = __light_bounce_resolve;
#if __has_include(<embed/light_bounce_apply_sh.h>)
constexpr std::span<const uint8_t> PREPARE_DIRECTIONAL = __light_bounce_prepare_sh;
constexpr std::span<const uint8_t> RESOLVE_DIRECTIONAL = __light_bounce_resolve_sh;
#endif
#endif
#if defined(RENODX_TW_TRACED_GI_FORM)
// GT-VBAO and this bounce from one visibility mask (SharesMask).
#if defined(_WIN64) && __has_include(<embed/light_bounce_trace_open.h>)
constexpr bool OPEN_BUILT = PLANES_BUILT && OWN_MOTION_BUILT;
constexpr std::span<const uint8_t> KEEP = __light_bounce_keep;
constexpr std::span<const uint8_t> OPEN = __light_bounce_open;
constexpr std::span<const uint8_t> OPEN_DIRECT = __light_bounce_open_direct;
constexpr std::array<std::span<const uint8_t>, 4> OPEN_PASSES = {__light_bounce_prepare_moved, __light_bounce_trace_open, __light_bounce_resolve_open,
                                                                 __light_bounce_denoise_open};
constexpr std::array<std::span<const uint8_t>, 4> OPEN_PASSES_DIRECTIONAL = {__light_bounce_prepare_moved_sh, __light_bounce_trace_open_sh,
                                                                             __light_bounce_resolve_open_sh, __light_bounce_denoise_open_sh};
#else
constexpr bool OPEN_BUILT = false;
constexpr std::span<const uint8_t> KEEP = {};
constexpr std::span<const uint8_t> OPEN = {};
constexpr std::span<const uint8_t> OPEN_DIRECT = {};
constexpr std::array<std::span<const uint8_t>, 4> OPEN_PASSES = {};
constexpr std::array<std::span<const uint8_t>, 4> OPEN_PASSES_DIRECTIONAL = {};
#endif
// The same march for GT-VBAO alone (Form::MASK): its prepare, its levels and its trace take no light.
#if defined(_WIN64) && __has_include(<embed/light_bounce_trace_mask.h>)
constexpr bool MASK_BUILT = OPEN_BUILT;
constexpr std::span<const uint8_t> MASK_PREPARE = __light_bounce_prepare_mask;
constexpr std::span<const uint8_t> MASK_LEVELS = __light_bounce_levels_mask;
constexpr std::span<const uint8_t> MASK_TRACE = __light_bounce_trace_mask;
#else
constexpr bool MASK_BUILT = false;
constexpr std::span<const uint8_t> MASK_PREPARE = {};
constexpr std::span<const uint8_t> MASK_LEVELS = {};
constexpr std::span<const uint8_t> MASK_TRACE = {};
#endif
#endif
constexpr Passes PASSES = {
    .prepare = PREPARE,
#if defined(RENODX_TW_TRACED_GI_FORM)
    .prepare_msaa = __light_bounce_prepare_ms_sky,
#else
    .prepare_msaa = __light_bounce_prepare_ms,
#endif
    .trace = TRACE,
    .fast = FAST,
    .resolve = RESOLVE,
    .denoise = __light_bounce_denoise,
#if defined(RENODX_TW_TRACED_GI_FORM)
    .apply = __light_bounce_apply_models,
    .apply_msaa = __light_bounce_apply_ms_models,
    .apply_msaa_pixel = __light_bounce_apply_ms_pixel_models,
    .apply_direct = __light_bounce_apply_direct,
    .composite = __light_bounce_composite,
    .composite_direct = __light_bounce_composite_direct,
    .prepare_moved = OPEN_PASSES[0],
    .trace_open = OPEN_PASSES[1],
    .resolve_open = OPEN_PASSES[2],
    .denoise_open = OPEN_PASSES[3],
#else
    .apply = __light_bounce_apply,
    .apply_msaa = __light_bounce_apply_ms,
    .apply_msaa_pixel = __light_bounce_apply_ms_pixel,
#endif
};
#if __has_include(<embed/light_bounce_apply_sh.h>)
constexpr bool DIRECTIONAL_BUILT = true;
constexpr Passes DIRECTIONAL_PASSES = {
    .prepare = PREPARE_DIRECTIONAL,
    .prepare_msaa = __light_bounce_prepare_ms_sh,
    .trace = TRACE_DIRECTIONAL,
    .fast = FAST_DIRECTIONAL,
    .resolve = RESOLVE_DIRECTIONAL,
    .denoise = __light_bounce_denoise_sh,
    .apply = __light_bounce_apply_sh,
    .apply_msaa = __light_bounce_apply_ms_sh,
    .apply_msaa_pixel = __light_bounce_apply_ms_pixel_sh,
#if defined(RENODX_TW_TRACED_GI_FORM)
    .apply_direct = __light_bounce_apply_sh_direct,
    .composite = __light_bounce_composite_sh,
    .composite_direct = __light_bounce_composite_sh_direct,
    .prepare_moved = OPEN_PASSES_DIRECTIONAL[0],
    .trace_open = OPEN_PASSES_DIRECTIONAL[1],
    .resolve_open = OPEN_PASSES_DIRECTIONAL[2],
    .denoise_open = OPEN_PASSES_DIRECTIONAL[3],
#endif
};
#else
constexpr bool DIRECTIONAL_BUILT = false;
constexpr Passes DIRECTIONAL_PASSES = PASSES;
#endif

// The addon's views at t40-t48.
constexpr UINT VIEWS_SLOT = 40;
constexpr size_t LIGHT_VIEW = 0;     // the light copy
constexpr size_t HISTORY_VIEW = 1;   // the trace's last output, then the apply's bounce
constexpr size_t GBUFFER_VIEW = 2;   // the sun draw's 4 G-buffer channels
constexpr size_t PREPARED_VIEW = 6;  // the prepared light and geometry
// The resolve's last frame counts (SHORT_HISTORY_BUILT: the short history, theirs in its alpha); Attila's prepare and planes, Rome II's and
// Thrones' prepare: material_id::Stencil.
constexpr size_t FRAMES_VIEW = 8;
constexpr size_t RECEIVER_VIEW = 8;  // PLANES_BUILT's trace: the prepared geometry, its samples' at PREPARED_VIEW + 1
constexpr UINT VIEW_COUNT = 9;
// Its constant buffers at b9-b12: the sun draw's lighting constants (the prepare's diffuse bound), the last frame's
// camera, the sun draw's camera, the Light Bounce constants.
constexpr UINT CONSTANTS_SLOT = 9;
constexpr UINT CONSTANTS_COUNT = 4;
constexpr size_t LIGHTING_CONSTANTS = 0;
constexpr size_t CAMERA_CONSTANTS = 2;
constexpr float HISTORY_SHARE = 0.95f;  // at most (about the last 20 frames; fewer where newly seen; none under RR: Update)
// SHORT_HISTORY_BUILT's in its place: RTXPT's 25 frames [NV: NrdConfig.cpp:35] as the time they take at 60 a second, turned into frames by
// NRD's own rule [NV: NRDSettings.h:377 "always accumulate in seconds", GetMaxAccumulatedFrameNum]. [OURS OP-533: RTXPT tells no time.]
constexpr float HISTORY_SECONDS = 25.f / 60.f;
constexpr UINT PREPARED_LEVELS = 6;     // the prepared textures' own size and 1/2 to 1/32 of it (1/64 too: Prepare)
// Directional Light Bounce's views at t56-t59: a bounce target's (g, w) and zonal amplitude (t56-t57: the trace's for the
// resolve, the resolve's for the denoiser, the apply's), the last history's (t58-t59: the trace's Checkerboard, the
// resolve).
constexpr UINT SH_VIEWS_SLOT = 56;
constexpr UINT SH_VIEW_COUNT = 4;
// And this frame's short history of the two, for the resolve (SHORT_HISTORY_BUILT; t58-t59 are the last one's in light_bounce_fast).
constexpr UINT FAST_SH_VIEWS_SLOT = 67;
constexpr UINT FAST_SH_VIEW_COUNT = 2;
// The apply's (light_bounce_overlay.hlsli): SunDraw::overlay_slot's texture, its sampler, its constants.
constexpr UINT OVERLAY_VIEW_SLOT = 53;
constexpr UINT OVERLAY_SAMPLER_SLOT = 15;
constexpr UINT OVERLAY_CONSTANTS_SLOT = 8;
// OWN_MOTION_BUILT's views at t60-t64, for the prepare, the trace and the resolve (light_bounce_history.hlsli): the last history's
// normals and materials, OwnMotion's three, the game's stencil.
constexpr UINT OWN_MOTION_SLOT = 60;
constexpr UINT OWN_MOTION_VIEW_COUNT = 5;
#if defined(RENODX_TW_TRACED_GI_FORM)
// SharesMask's views beside them: the last history's open share and this frame's.
constexpr UINT OPEN_HISTORY_SLOT = 65;
constexpr UINT OPEN_SLOT = 66;
// RENODX_TW_ONE_MASK, read once: 0 (unset) GT-VBAO and the Light Bounce each with a march of its own; 1 the same rules with two marches (a
// test arm: the open share before the sun draws, the bounce by a second march behind the first standard one); 2 one march for both; 3 also
// GT-VBAO alone by that march, where no Light Bounce shares it.
static int one_mask = [] {
  std::array<char, 2> value = {};
  const bool told = GetEnvironmentVariableA("RENODX_TW_ONE_MASK", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] >= '0' && value[0] <= '3';
  return told ? value[0] - '0' : 0;
}();
#if defined(RENODX_TW_TEST_ONE_MARCH)
// A test build of the add-on only (CL=/DRENODX_TW_TEST_ONE_MARCH, never shipped): the row One March (Test), which sets one_mask to 0 or 3 at every
// present, whatever the variable says.
static float one_march_row = 0.f;
#endif
#endif
// The denoiser's and the apply's half transport (light_bounce_denoise.hlsli, light_bounce_apply.hlsli): 0, as no value
// kept the quarter trace's mean light within 1% of the full trace's in test/tw_bounce_sh's item 4 (0 the closest).
constexpr float DIRECTIONAL_TRANSPORT = 0.f;
#if defined(RENODX_TW_TRACED_GI_FORM)
constexpr UINT SHARE_SLOT = 52;  // the game's share of a draw's bounce (light_bounce_apply.hlsli t_bounce_share): a test alone
#endif

// A sun draw's painted overlay (SunDraw::overlay_slot).
struct PaintedOverlay {
  ComPtr<ID3D11ShaderResourceView> view;  // null: none
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11Buffer> constants;
  float read = 0.f;  // LightBounceConstants::last_steps
};

// Directional Light Bounce's beside a bounce target (made with it on): (g, w) RGBA16F, the zonal amplitude R16F.
struct ShTargets {
  frame_history::Target direction;
  frame_history::Target zonal;
};

// A prepared texture: the prepare draws its first level, light_bounce_levels each next one from the one above; the trace
// reads every level.
struct PreparedTarget {
  ComPtr<ID3D11Texture2D> texture;
  std::array<ComPtr<ID3D11RenderTargetView>, PREPARED_LEVELS + 1> level_rtvs;
  std::array<ComPtr<ID3D11ShaderResourceView>, PREPARED_LEVELS + 1> level_srvs;
  ComPtr<ID3D11ShaderResourceView> srv;  // every level
};

// The picture line's readout (test only: RENODX_TW_BOUNCE_STEP=1, read once; d_r907_1209 10.6 / 10.13; Attila's alone:
// light_bounce_step): the light after each apply summed on the GPU over STEP_TILE x STEP_TILE tiles in 32-bit float into
// a staging copy a frame, read a frame later (Update: no stall) and added in double (the exact mean: its step no longer
// the light format's) into a ring with the frame's held bit (rt_core TraceLightBounce `held`), then a window of lines
// around each held frame (rt_core logs each hold with its calls since the sky: the dwell), at most STEP_WINDOWS.
static const bool step_readout = [] {
  std::array<char, 2> value = {};
  return GetEnvironmentVariableA("RENODX_TW_BOUNCE_STEP", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == '1';
}();
constexpr uint64_t STEP_BEFORE = 120;
constexpr uint64_t STEP_AFTER = 60;
constexpr size_t STEP_RING = 192;
constexpr uint32_t STEP_WINDOWS = 4;
constexpr UINT STEP_TILE = 64;  // light_bounce_step's STEP_THREADS x STEP_TEXELS (run.ps1's R-907 bar holds them equal)
// The mean's step, relative to it: a tile's sum rounds 24 times at 2^-24 (16 adds in a thread, 8 tree levels; the
// double sum after adds no more), far above one texel's own quantum over the texel count (ours, from the shader).
constexpr double STEP_RELATIVE = 24.0 / 16777216.0;
struct StepMean {
  uint64_t frame = UINT64_MAX;
  std::array<double, 3> mean = {};
  bool held = false;
};

#if defined(RENODX_TW_TRACED_GI_FORM)
// How the bounce enters the light buffer (`composite_form`): the game's draw again after each sun draw; the same into the
// light buffer's RGBA16F twin; or one compute composite after each run of the main view's sun draws, into the twin [NV:
// RTXPT IntroSample.cpp:204-270, one combine after the lighting and the trace; RenderTargets.cpp:163-174, into
// R16G16B16A16_FLOAT]. [OURS: a run ends at the first command that is not such a draw: D3D11 has no mark for the end of
// the lighting.]
constexpr int FORM_PER_DRAW = 0;
constexpr int FORM_TWIN = 1;
constexpr int FORM_COMPOSITE = 2;

// light_bounce_composite's constants: a run's sun draws, each by its stencil test.
constexpr size_t RUN_ENTRIES = 8;
struct RunEntry {
  uint32_t read_mask = 0;
  uint32_t function = D3D11_COMPARISON_ALWAYS;
  uint32_t reference = 0;
  float diffuse_rule = 0.f;
};
struct RunConstants {
  std::array<RunEntry, RUN_ENTRIES> entries = {};
  uint32_t entry_count = 0;
  std::array<uint32_t, 2> view_size = {};
  uint32_t overlay_entries = 0;  // a bit an entry: its draw has Run::overlay
};
static_assert(sizeof(RunConstants) == 144);

// A run of the main view's sun draws whose bounce is still to come, as its first draw had them: what the composite reads
// is the run's, not the ending command's (its camera's contents: DeviceObjects::run_camera, a copy).
struct Run {
  ComPtr<ID3D11DeviceContext> context;  // null: none
  ComPtr<ID3D11Texture2D> light;
  ComPtr<ID3D11UnorderedAccessView> light_write;
  std::array<ComPtr<ID3D11ShaderResourceView>, PREPARED_VIEW - GBUFFER_VIEW> gbuffer;
  ComPtr<ID3D11Buffer> camera;
  PaintedOverlay overlay;  // of its one draw that has one; its constants' contents: DeviceObjects::run_overlay, a copy
  RunConstants constants = {};
};

// A texture of the game's and its RGBA16F clone, once that is on.
struct TwinPicture {
  const ID3D11Texture2D* original = nullptr;  // the game's own, compared alone
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> read;
};

// The light buffer's RGBA16F clone, once it is on (SwitchTwin). With the game's MSAA it has the light's samples, `write` and `read` are null
// (D3D11 has no unordered access to samples: every bounce is drawn) and `resolved` holds the one-sample pictures the game resolves it into, as
// NVIDIA has both [NV: KickstartRT_demo KickstartRT_Sample_Main.cpp:135-163, HdrColor with samples and ResolvedColor, RGBA16_FLOAT].
struct LightTwin {
  // The native one: a texture's own GetDevice gives ReShade's proxy, whose context raises our commands' events again and whose
  // last release ends the device a second time.
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11UnorderedAccessView> write;
  ComPtr<ID3D11ShaderResourceView> read;
  const ID3D11Texture2D* original = nullptr;  // the game's own, compared alone
  bool refused = false;  // logged; `original`'s light stays per draw in it (a new light buffer is asked anew)
  std::vector<TwinPicture> resolved;  // OnResolveLight
  bool resolve_refused = false;       // logged: one stays R11G11B10
};
#endif

// What Prepare makes: the Light Bounce's passes and textures; those and SharesMask's beside them; GT-VBAO's march alone (no light).
enum class Form : uint8_t {
  BOUNCE,
  SHARED,
  MASK,
};

// Made on the game's device, again when it changes.
struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  bool failed = false;
  std::array<bool, 2> passes_failed = {};  // their builds (Passes) without and with Directional Light Bounce
  AskAgain again;           // the textures
  bool made = false;                       // the textures, for the light buffer, scale and forms noted below
  ComPtr<ID3D11VertexShader> full_screen;
  ComPtr<ID3D11PixelShader> prepare;
  ComPtr<ID3D11PixelShader> prepare_msaa;
  ComPtr<ID3D11PixelShader> planes;  // PLANES_BUILT's, as planes_msaa and prepared_planes
  ComPtr<ID3D11PixelShader> planes_msaa;
  ComPtr<ID3D11PixelShader> levels;
  ComPtr<ID3D11PixelShader> trace;
  ComPtr<ID3D11PixelShader> fast;
  ComPtr<ID3D11PixelShader> resolve;
  ComPtr<ID3D11PixelShader> denoise;
  ComPtr<ID3D11PixelShader> apply;
  ComPtr<ID3D11PixelShader> apply_msaa;
  ComPtr<ID3D11PixelShader> apply_msaa_pixel;
#if defined(RENODX_TW_TRACED_GI_FORM)
  ComPtr<ID3D11PixelShader> apply_direct;
  // The composite's (a null shader: refused by the device, per draw).
  ComPtr<ID3D11ComputeShader> composite;
  ComPtr<ID3D11ComputeShader> composite_direct;
  ComPtr<ID3D11Buffer> run_constants;
  ComPtr<ID3D11Buffer> run_camera;
  ComPtr<ID3D11Buffer> run_overlay;
  // SharesMask's (`form`: the passes and textures below are made but for BOUNCE): the march before the sun draws by the last frame's light,
  // moved (`kept_light`, written behind the first standard one in `kept_frame`), and the open share beside every bounce target.
  Form form = Form::BOUNCE;
  ComPtr<ID3D11PixelShader> prepare_moved;
  ComPtr<ID3D11PixelShader> trace_open;
  ComPtr<ID3D11PixelShader> resolve_open;
  ComPtr<ID3D11PixelShader> denoise_open;
  ComPtr<ID3D11PixelShader> keep;
  ComPtr<ID3D11PixelShader> open_share;
  ComPtr<ID3D11PixelShader> open_share_direct;
  frame_history::Target kept_light;  // R16G16B16A16_FLOAT: kept and moved in R11G11B10_FLOAT the light is cut twice, 2 % of its blue
  // A share of 0 to 1 kept over frames is a UNORM, as NVIDIA's ambient occlusion history (RTXPT 1.9.0 AORenderer.cpp:198, 8 bits at .9 kept):
  // it rounds to nearest, a half is cut, and the average sinks. 16 bits (NRD 4.18.0 Reblur.cpp:36), as .95 is kept here. NRD 4.18.1, the one
  // built in, has a half there because its hit distances go to 2 (UPDATE.md:361-362); this share never goes to NRD.
  frame_history::Target traced_open;
  std::array<frame_history::Target, 2> history_open;
  frame_history::Target denoised_open;
  uint64_t kept_frame = UINT64_MAX;
  uint64_t before_frame = UINT64_MAX;        // the last march before a sun draw
  bool march_again = false;                  // that frame's bounce comes by a second one
  frame_history::OwnMotion before_motion;    // for it
#endif
  ComPtr<ID3D11BlendState> replace_blend;
  ComPtr<ID3D11BlendState> add_blend;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11DepthStencilState> no_depth;
  ComPtr<ID3D11Buffer> constants;
  LightBounceConstants uploaded = {};
  ComPtr<ID3D11Buffer> previous_camera;
  // The light buffer's copy (its size); the prepared light and geometry and the two histories (1 / scale of `covered`).
  D3D11_TEXTURE2D_DESC light_desc = {};
  std::array<UINT, 2> covered = {};
  DXGI_FORMAT light_view_format = DXGI_FORMAT_UNKNOWN;
  UINT bounce_scale = 0;
  ComPtr<ID3D11Texture2D> light_copy;
  ComPtr<ID3D11ShaderResourceView> light_copy_srv;
  PreparedTarget prepared_light;
  PreparedTarget prepared_geometry;
  PreparedTarget prepared_planes;  // none until a frame draws them (OnSunDraw), as `denoised`; SharesMask's forms have both at once (Prepare)
  AskAgain planes_again;
  UINT prepared_levels = 0;
  frame_history::Target traced;  // this frame's trace
  std::array<frame_history::Target, 2> history;
  std::array<frame_history::Target, 2> history_frames;  // each history's frame count per texel (SHORT_HISTORY_BUILT: none)
  // SHORT_HISTORY_BUILT's: the short history as light_bounce_fast made it and as the resolve left it for the next frame, alpha the frames both
  // histories hold; none until a frame keeps a history (HasShortHistory), and given back when none has for SHORT_HISTORY_FRAMES.
  frame_history::Target fast_now;
  frame_history::Target fast_kept;
  uint64_t fast_frame = 0;  // the last frame that kept one
  AskAgain fast_again;
  std::array<frame_history::Target, 2> history_surfaces;  // OWN_MOTION_BUILT's: each history's normals and materials (nothing where its alpha is 0)
  size_t history_index = 0;  // the one the last resolve wrote
  frame_history::Target denoised;
  AskAgain denoised_again;
  // Directional Light Bounce's (none while it is off).
  bool directional = false;
  ShTargets traced_sh;
  std::array<ShTargets, 2> history_sh;
  ShTargets fast_now_sh;
  ShTargets fast_kept_sh;
  ShTargets denoised_sh;
  // NRD's (none while it does not denoise the trace: then without the histories, `traced` and `denoised` above): the view's render pixels
  // it was made for (0: none), and those this device refused it for.
#if defined(RENODX_NRD_D3D11)
  std::unique_ptr<BounceNrd> nrd;
#endif
  std::array<uint32_t, 2> nrd_view = {};
  std::array<uint32_t, 2> nrd_refused = {};
  bool nrd_failed = false;  // it broke off: refused from the next frame on (Update), what it left is this frame's
  bool sh_traced = false;  // the last trace was the screen-space one with it on (the rays' have none)
  bool traced_rays = false;  // `traced` holds the rays' bounce (the screen-space trace writes over it)
  bool held_rays = false;    // the bounce a held frame shows was the rays'
  ComPtr<ID3D11ShaderResourceView> resolved_bounce;  // the last trace's, resolved at the render pixels (none: the passes')
  uint64_t traced_frame = UINT64_MAX;
  float texel_centre = 0.f;  // the last trace's LightBounceConstants::texel_centre (its history's)
  // A frame that shows the last frame's bounce (rt_core TraceLightBounce's `held`), and that bounce's texel_centre and
  // sh_traced (this frame's trace sets the two above for its own history).
  uint64_t held_frame = UINT64_MAX;
  float held_texel_centre = 0.f;
  bool held_sh = false;
  // The readout's (step_readout): the light's tile sums, their shader, their staging copies (even and odd frames) and the
  // frame each holds.
  ComPtr<ID3D11Texture2D> step_sums;
  ComPtr<ID3D11ComputeShader> step_reduce;
  std::array<ComPtr<ID3D11Texture2D>, 2> step_copies;
  std::array<uint64_t, 2> step_copied = {UINT64_MAX, UINT64_MAX};
};

#if defined(RENODX_TW_TRACED_GI_FORM)
// What a refusal of a march before the sun draws hangs on (Share).
struct ShareKey {
  const ID3D11Device* device = nullptr;
  std::array<UINT, 4> light = {};  // width, height, format, samples
  std::array<UINT, 2> view = {};
  OcclusionRows ao;
  Sliders sliders;

  bool operator==(const ShareKey&) const = default;
};

// Why a march before the sun draws stays off: `refused` until `refused_for` changes.
struct Refusal {
  bool refused = false;
  uint32_t missed = 0;  // frames in a row whose standard sun draw came without the march before
  std::optional<ShareKey> refused_for;
};

// Whose march gives this frame's open share (SharesMask): none (GT-VBAO's own passes), the Light Bounce's, one for it alone, or that one
// beside a march of the Light Bounce's own (NVIDIA's NRD denoises it, or the shared one is refused), by the same reach and Auto Thickness.
enum class MaskOf : uint8_t {
  NONE,
  BOUNCE,
  ALONE,
  ALONE_BESIDE_BOUNCE,
};
#endif

struct Runtime {
  std::shared_mutex mutex;
  // Set by the addon every present.
  LightBounceConstants settings = {};
  uint64_t frame = 0;
  UINT display_width = 0;
  UINT display_height = 0;
  bool apply_per_pixel = false;  // with the game's MSAA
  bool denoise = false;
  bool directional = false;
  float history_share = HISTORY_SHARE;  // LightBounceConstants::history where one is kept
  NrdFrameClock history_clock;          // SHORT_HISTORY_BUILT's
  bool nrd = false;   // its setting, without Ray Reconstruction (one denoiser a signal)
  bool rays = false;  // ray tracing traces the bounce (SetRayTraced): its own denoiser
  DeviceObjects objects;
  // The readout's (step_readout): the light's means, the held frame whose window is due, the windows logged, and
  // whether it stopped (STEP_WINDOWS logged, or the light or its objects refused).
  std::array<StepMean, STEP_RING> step_means = {};
  uint64_t step_held = UINT64_MAX;
  uint64_t step_logged_held = UINT64_MAX;
  uint32_t step_windows = 0;
  bool step_done = false;
#if defined(RENODX_TW_TRACED_GI_FORM)
  std::span<const SunDraw> draws;  // Install's
  Run run;
  LightTwin twin;
  // SharesMask's this frame (Share).
  bool shares = false;
  bool open_denoise = false;  // the Denoiser row over the open share, also under Ray Reconstruction below Full
  Refusal share_refusal;
  Sliders sliders;
  // GT-VBAO alone by that march (Share), with objects and settings of its own: the Light Bounce's are gone while that is off, and in one
  // frame its rays or NRD's march run at another size.
  bool mask_alone = false;
  bool mask_denoise = false;
  DeviceObjects mask;
  LightBounceConstants mask_settings = {};
  Refusal mask_refusal;
  uint64_t mask_seen_frame = UINT64_MAX;       // the last frame whose first standard sun draw was asked for its march,
  const ID3D11Device* mask_device = nullptr;   // on this device (compared alone),
  std::array<UINT, 4> mask_light = {};         // into this light buffer (ShareKey::light)
  bool fallback_logged = false;
#endif
};

// 2^`exponent` (0 to `most`).
inline float PowerOfTwo(float exponent, float most) {
  return static_cast<float>(1u << static_cast<uint32_t>(std::clamp(exponent, 0.f, most)));
}

static Runtime runtime;
#if defined(RENODX_TW_TRACED_GI_FORM)
static std::atomic<MaskOf> mask_of = MaskOf::NONE;  // Runtime::shares and mask_alone, for the hooks that hold locks of their own
#endif

#if defined(RENODX_TW_TRACED_GI_FORM)
// The game's own light buffer behind a main view's sun draw or torch light since the last present, for its twin (Update). A lock of its own,
// the last one taken: the torches tell it under the rays' lock (rt_core.hpp TorchDiLightDraw), which OnSunDraw takes with Runtime's held.
struct SeenLight {
  std::shared_mutex mutex;
  ID3D11Texture2D* light = nullptr;  // the game's, not held
  ComPtr<ID3D11Device> device;       // its device
};
static SeenLight seen_light;
// Of the game's own, compared alone, null again once the game lets them go (OnDestroyLight, which may come with any lock held and so takes
// none): the last light buffer with samples (SeeLight); LightTwin's, where that is refused: no twin comes for it.
static std::atomic<const ID3D11Texture2D*> light_with_samples = nullptr;
static std::atomic<const ID3D11Texture2D*> refused_light = nullptr;
// The game copied `light_with_samples` since the last present (OnCopyLight): the copy of a clone with samples is not made.
static std::atomic_bool light_copied = false;
#endif

// Our Denoiser smooths the bounce the frame shows: not one NRD cleaned (the rays'; below Full its resolve over frames stays, NRD's
// texels are coarser). The screen-space trace that stands in for rays that gave none is no signal of NRD's.
inline bool DenoiserSmooths() {
  const auto& objects = runtime.objects;
  const bool rays = (objects.held_frame == runtime.frame ? objects.held_rays : objects.traced_rays);
  return runtime.denoise && objects.nrd_view[0] == 0 && !(rays && dlaa_bridge::bridge.nrd_bounce);
}
// The trace through rays (rt_scene.hpp: the prepared light's first level, its texels' size and scale, the raw target;
// `traced_kept`: `traced` holds the rays' last bounce; false: the screen-space trace; `held`: in, the history holds this
// caller's traces since its targets were made; out, this frame shows its last frame's bounce); null: off.
using RayTracedTrace = bool (*)(ID3D11DeviceContext* context, ID3D11Texture2D* prepared_light, UINT width, UINT height, UINT scale,
                                ID3D11Texture2D* traced, bool traced_kept, bool* held, const torch_pair::SunDraw& draw);
static std::atomic<RayTracedTrace> ray_traced_trace = nullptr;
// After it: its bounce resolved at every render pixel (rt_core.hpp ResolvedBounce), drawn without the resolve and the
// denoiser; null: its `traced`.
using ResolvedBounce = ComPtr<ID3D11ShaderResourceView> (*)();
static std::atomic<ResolvedBounce> resolved_bounce = nullptr;
// The light the frame's last sun draw (or torch light) went into is R11G11B10F and gets its RGBA16F twin at the next present
// (SwitchTwin): what goes by the scene's format waits for it (anti_aliasing.hpp PrepareBridge). Read without the lock.
static std::atomic_bool twin_coming = false;
#if defined(RENODX_NRD_D3D11)
// The main view's cameras for a history (anti_aliasing.hpp HistoryCamerasNow, set by its Install: that file includes this one); null: none.
using HistoryCamerasOf = frame_history::HistoryNow (*)(ID3D11Buffer* bound);
static std::atomic<HistoryCamerasOf> history_cameras = nullptr;
#endif
// What moves on its own this frame (anti_aliasing.hpp OwnMotionNow; `camera`: the sun draw's camera constants); null: nothing.
using OwnMotionNow = frame_history::OwnMotion (*)(ID3D11DeviceContext* context, ID3D11Buffer* camera);
static std::atomic<OwnMotionNow> own_motion_now = nullptr;
#if defined(RENODX_TW_TRACED_GI_FORM)
// FORM_*: InstallRunEnds makes it the composite, or what RENODX_TW_COMPOSITE says (test only).
static std::atomic<int> composite_form = FORM_PER_DRAW;
// The unordered access view of `light` where it is the light buffer's RGBA16F twin, else null (TwinOf; null: per draw).
using TwinWrite = ID3D11UnorderedAccessView* (*)(ID3D11Texture2D* light);
static std::atomic<TwinWrite> twin_of = nullptr;
// This frame's stencil byte of each pixel (material_id.hpp View), null where none was written.
using MaterialView = ID3D11ShaderResourceView* (*)();
static std::atomic<MaterialView> material_id_of = nullptr;
// Whether runtime.run waits for its composite, its camera's buffer, and whether the game wrote that one since the run's
// first draw (CameraUploaded): read without the lock.
static std::atomic_bool run_pending = false;
static std::atomic<const ID3D11Buffer*> run_camera = nullptr;
static std::atomic_bool run_camera_changed = false;
// The path-traced torches' own pass at the end of the main view's sun draws (torch_di_host.hpp OnSunEnd; null: none), after the
// pending run's composite and before the next command, while it is due. `pixel_shader`: that command's, 0 where it is no draw.
using SunEnd = void (*)(reshade::api::command_list* cmd_list, uint32_t pixel_shader);
static std::atomic<SunEnd> sun_end = nullptr;
static std::atomic_bool sun_end_due = false;
// Whether this frame's sun draws can join a run (Update: the composite, the Light Bounce on, the light buffer in its twin): no
// other frame needs material_id.hpp's plane.
static std::atomic_bool takes_runs = false;
// The device the game made a blend state on that reads the target's alpha (OnInitPipeline); null: none.
static std::atomic<const reshade::api::device*> alpha_reader = nullptr;
#endif

// A prepared texture (PreparedTarget) of `levels` levels; false: none, nothing kept.
inline bool MakePrepared(ID3D11Device* device, UINT width, UINT height, UINT levels, DXGI_FORMAT format, PreparedTarget* prepared) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = levels,
      .ArraySize = 1,
      .Format = format,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
  };
  bool made = SUCCEEDED(device->CreateTexture2D(&desc, nullptr, prepared->texture.ReleaseAndGetAddressOf()))
              && SUCCEEDED(device->CreateShaderResourceView(prepared->texture.Get(), nullptr, prepared->srv.ReleaseAndGetAddressOf()));
  for (UINT level = 0; made && level < levels; ++level) {
    const D3D11_RENDER_TARGET_VIEW_DESC target_view = {
        .Format = format,
        .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
        .Texture2D = {.MipSlice = level},
    };
    const D3D11_SHADER_RESOURCE_VIEW_DESC level_view = {
        .Format = format,
        .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
        .Texture2D = {.MostDetailedMip = level, .MipLevels = 1},
    };
    made = SUCCEEDED(device->CreateRenderTargetView(prepared->texture.Get(), &target_view, prepared->level_rtvs[level].ReleaseAndGetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(prepared->texture.Get(), &level_view, prepared->level_srvs[level].ReleaseAndGetAddressOf()));
  }
  if (!made) {
    *prepared = {};
  }
  return made;
}

// The frames without a history after which the short one's memory goes back, as the helper's denoisers' does: Ray Reconstruction starts some
// frames after the Light Bounce, which keeps a history until then.
constexpr uint64_t SHORT_HISTORY_FRAMES = 120;
inline void DropShortHistory(DeviceObjects* objects) {
  objects->fast_now = {};
  objects->fast_kept = {};
  objects->fast_now_sh = {};
  objects->fast_kept_sh = {};
}

// The shaders and states on `device`, then the textures for this light buffer and scale (with `directional`
// Directional Light Bounce's too; `nrd_view` above 0: NRD's for a view of so many render pixels in place of its and of the
// histories, or, refused, those; `form` other than BOUNCE: SharesMask's too, or its march's alone). Under the lock.
inline bool Prepare(ID3D11DeviceContext* context, ID3D11Device* device, const D3D11_TEXTURE2D_DESC& light_desc,
                    DXGI_FORMAT light_view_format, UINT scale, bool directional, const std::array<uint32_t, 2>& nrd_view,
                    [[maybe_unused]] Form form = Form::BOUNCE, DeviceObjects* prepared_objects = &runtime.objects) {
  auto& objects = *prepared_objects;
#if defined(RENODX_TW_TRACED_GI_FORM)
  const bool mask = (form == Form::MASK);
  const std::span<const uint8_t> levels = (mask ? MASK_LEVELS : LEVELS);
#else
  constexpr bool mask = false;
  constexpr std::span<const uint8_t> levels = LEVELS;
#endif
  if (objects.device.Get() != device) {
    objects = {};
    objects.device = device;
    D3D11_BLEND_DESC replace = {};
    replace.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_BLEND_DESC add = {};
    add.RenderTarget[0] = {
        .BlendEnable = TRUE,
        .SrcBlend = D3D11_BLEND_ONE,
        .DestBlend = D3D11_BLEND_ONE,
        .BlendOp = D3D11_BLEND_OP_ADD,
        .SrcBlendAlpha = D3D11_BLEND_ZERO,
        .DestBlendAlpha = D3D11_BLEND_ONE,
        .BlendOpAlpha = D3D11_BLEND_OP_ADD,
        .RenderTargetWriteMask = static_cast<UINT8>(D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN
                                                    | D3D11_COLOR_WRITE_ENABLE_BLUE),
    };
    const D3D11_RASTERIZER_DESC rasterizer = {
        .FillMode = D3D11_FILL_SOLID,
        .CullMode = D3D11_CULL_NONE,
        .DepthClipEnable = TRUE,
    };
    const D3D11_DEPTH_STENCIL_DESC no_depth = {};
    const D3D11_BUFFER_DESC constants = {
        .ByteWidth = sizeof(LightBounceConstants),
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    objects.failed =
        FAILED(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr, objects.full_screen.GetAddressOf()))
        || FAILED(device->CreatePixelShader(levels.data(), levels.size(), nullptr, objects.levels.GetAddressOf()))
        || (PLANES_BUILT
            && (FAILED(device->CreatePixelShader(SAMPLE_PLANES.data(), SAMPLE_PLANES.size(), nullptr, objects.planes.GetAddressOf()))
                || FAILED(device->CreatePixelShader(SAMPLE_PLANES_MSAA.data(), SAMPLE_PLANES_MSAA.size(), nullptr, objects.planes_msaa.GetAddressOf()))))
        || FAILED(device->CreateBlendState(&replace, objects.replace_blend.GetAddressOf()))
        || FAILED(device->CreateBlendState(&add, objects.add_blend.GetAddressOf()))
        || FAILED(device->CreateRasterizerState(&rasterizer, objects.rasterizer.GetAddressOf()))
        || FAILED(device->CreateDepthStencilState(&no_depth, objects.no_depth.GetAddressOf()))
        || FAILED(device->CreateBuffer(&constants, nullptr, objects.constants.GetAddressOf()));
    if (objects.failed) renodx::utils::log::w("[Total War] Light Bounce: could not create its shaders: off.");
  }
  if (objects.failed || objects.passes_failed[directional ? 1 : 0]) return false;
  // What the passes fill. SharesMask's forms: the 3D image alone, as NVIDIA makes its ambient occlusion's textures by the render size [NV: RTXPT
  // 1.9.0 AORenderer.cpp:186-209]: at 4K and 50 % the light buffer's size takes 719 MB for 180. Another render size is a first frame, as
  // there. The Light Bounce's own keeps the light buffer's: the rays' last bounce in it outlives such a change (rt_core.hpp TraceLightBounce).
  const std::array<UINT, 2> covered = (form == Form::BOUNCE ? std::array<UINT, 2>{light_desc.Width, light_desc.Height}
                                                            : frame_history::RenderSize(light_desc.Width, light_desc.Height));
  // Ones that could not be made: at once for another light buffer, render size, scale, denoiser or form or on another device, else after a wait.
  if (objects.covered == covered && objects.light_desc.Width == light_desc.Width && objects.light_desc.Height == light_desc.Height
      && objects.light_desc.Format == light_desc.Format
      && objects.light_desc.SampleDesc.Count == light_desc.SampleDesc.Count
      && objects.light_view_format == light_view_format && objects.bounce_scale == scale
      && objects.directional == directional && objects.nrd_view == nrd_view
#if defined(RENODX_TW_TRACED_GI_FORM)
      && objects.form == form
#endif
  ) {
    if (objects.made) return true;
    if (objects.again.Waits(runtime.frame)) return false;
  } else {
    objects.again = {};
  }
  objects.made = false;
  if (objects.nrd_view[0] != 0) {
    // Its light with it: the draws before the next trace have none.
    objects.resolved_bounce.Reset();
    objects.texel_centre = 0.f;
  }
  objects.nrd_view = {};
  objects.nrd_failed = false;
  const auto release = [&objects] {
#if defined(RENODX_NRD_D3D11)
    objects.nrd.reset();
#endif
    objects.light_copy.Reset();
    objects.light_copy_srv.Reset();
    objects.prepared_light = {};
    objects.prepared_geometry = {};
    objects.prepared_planes = {};
    objects.planes_again = {};
    objects.traced = {};
    objects.history = {};
    objects.history_frames = {};
    DropShortHistory(&objects);
    objects.fast_again = {};
    objects.history_surfaces = {};
    objects.denoised = {};
    objects.denoised_again = {};
    objects.traced_sh = {};
    objects.history_sh = {};
    objects.denoised_sh = {};
#if defined(RENODX_TW_TRACED_GI_FORM)
    objects.kept_light = {};
    objects.traced_open = {};
    objects.history_open = {};
    objects.denoised_open = {};
#endif
  };
  release();
  objects.sh_traced = false;
#if defined(RENODX_TW_TRACED_GI_FORM)
  objects.form = form;
  objects.kept_frame = UINT64_MAX;
  objects.before_frame = UINT64_MAX;
  objects.march_again = false;
  objects.before_motion = {};
#endif
  objects.step_sums.Reset();
  objects.step_reduce.Reset();
  objects.step_copies = {};
  objects.step_copied = {UINT64_MAX, UINT64_MAX};
  objects.traced_rays = false;
  objects.light_desc = light_desc;
  objects.covered = covered;
  objects.light_view_format = light_view_format;
  objects.bounce_scale = scale;
  const Passes& passes = (directional ? DIRECTIONAL_PASSES : PASSES);
  const auto make_pass = [&](std::span<const uint8_t> code, ComPtr<ID3D11PixelShader>* shader) {
    return SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader->ReleaseAndGetAddressOf()));
  };
#if defined(RENODX_TW_TRACED_GI_FORM)
  if (objects.directional != directional) {
    objects.trace_open.Reset();
  }
  if (form != Form::BOUNCE && !objects.trace_open
      && !(make_pass(mask ? MASK_PREPARE : passes.prepare_moved, &objects.prepare_moved) && make_pass(passes.resolve_open, &objects.resolve_open)
           && (!mask || !SHORT_HISTORY_BUILT || make_pass(passes.fast, &objects.fast)) && make_pass(passes.denoise_open, &objects.denoise_open)
           && (mask || make_pass(KEEP, &objects.keep)) && make_pass(OPEN, &objects.open_share)
           && make_pass(OPEN_DIRECT, &objects.open_share_direct) && make_pass(mask ? MASK_TRACE : passes.trace_open, &objects.trace_open))) {
    objects.trace_open.Reset();
    return false;
  }
#endif
  // Its passes' builds for it (Passes), made again only when it changes. Should they fail, Light Bounce stays off while
  // it stays so (the other's made again when it changes back).
  if (!mask && (!objects.prepare || objects.directional != directional)) {
    objects.directional = directional;
    if (!(make_pass(passes.prepare, &objects.prepare) && make_pass(passes.prepare_msaa, &objects.prepare_msaa)
          && make_pass(passes.trace, &objects.trace) && (!SHORT_HISTORY_BUILT || make_pass(passes.fast, &objects.fast))
          && make_pass(passes.resolve, &objects.resolve)
          && make_pass(passes.denoise, &objects.denoise) && make_pass(passes.apply, &objects.apply)
          && make_pass(passes.apply_msaa, &objects.apply_msaa) && make_pass(passes.apply_msaa_pixel, &objects.apply_msaa_pixel))) {
      objects.passes_failed[directional ? 1 : 0] = true;
      objects.prepare.Reset();
      renodx::utils::log::w("[Total War] Light Bounce: could not create its passes (Directional Light Bounce ",
                            (directional ? "on" : "off"), "): off with it.");
      return false;
    }
#if defined(RENODX_TW_TRACED_GI_FORM)
    if (!make_pass(passes.apply_direct, &objects.apply_direct)) {
      objects.apply_direct = objects.apply;
    }
    // Refused without typed unordered access loads (JoinRun): each shader null then.
    device->CreateComputeShader(passes.composite.data(), passes.composite.size(), nullptr, objects.composite.ReleaseAndGetAddressOf());
    device->CreateComputeShader(passes.composite_direct.data(), passes.composite_direct.size(), nullptr,
                                objects.composite_direct.ReleaseAndGetAddressOf());
#endif
  }
  // Single-sampled (with the game's MSAA its resolve).
  D3D11_TEXTURE2D_DESC copy = light_desc;
  copy.SampleDesc = {.Count = 1};
  copy.Usage = D3D11_USAGE_DEFAULT;
  copy.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  copy.CPUAccessFlags = 0;
  copy.MiscFlags = 0;
  const D3D11_SHADER_RESOURCE_VIEW_DESC copy_view = {
      .Format = light_view_format,
      .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
      .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1},
  };
  const UINT width = (covered[0] + scale - 1) / scale;
  const UINT height = (covered[1] + scale - 1) / scale;
  // The published reach's samples cover their level's texel (light_bounce_trace.hlsli), which grows with the distance to the last level:
  // NVIDIA's own ends at 32 pixels at 1920 x 1080 (Mara, McGuire, Nowrouzezahrai and Luebke 2016, section 3.4, its MAX_MIP_LEVEL 5), so 64
  // at 3840 x 2160. Six levels have that at Half and more at Quarter; at Full they end at 32, and the far samples left gaps between them (a
  // plain room got 0.94 of its light, at Quarter 0.98): one level more there, at every render size (measured at 4K alone; at 1920 x 1080 it is
  // one past NVIDIA's end, for samples 512 pixels away and more).
  objects.prepared_levels = std::min<UINT>(PREPARED_LEVELS + ((PLANES_BUILT && scale == 1u) ? 1u : 0u), std::bit_width(std::max(width, height)));
#if defined(RENODX_NRD_D3D11)
  if (nrd_view[0] != 0) {
    std::string error;
    objects.nrd = std::make_unique<BounceNrd>();
    if (objects.nrd->Create(device, nrd_view, scale, &error)) {
      objects.nrd_view = nrd_view;
    } else {
      objects.nrd.reset();
      objects.nrd_refused = nrd_view;
      renodx::utils::log::w("[Total War] Light Bounce: no NRD at ", nrd_view[0], " x ", nrd_view[1], " (", error, "): the built-in denoiser.");
    }
  }
#endif
  const bool nrd = objects.nrd_view[0] != 0;
  const auto make_sh = [&](ShTargets* sh) {
    return frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, &sh->direction)
           && frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16_FLOAT, &sh->zonal);
  };
  if ((!mask
       && (FAILED(device->CreateTexture2D(&copy, nullptr, objects.light_copy.GetAddressOf()))
           || FAILED(device->CreateShaderResourceView(objects.light_copy.Get(), &copy_view, objects.light_copy_srv.GetAddressOf()))
           || !MakePrepared(device, width, height, objects.prepared_levels, DXGI_FORMAT_R11G11B10_FLOAT, &objects.prepared_light)))
      || !MakePrepared(device, width, height, objects.prepared_levels, DXGI_FORMAT_R32G32_UINT, &objects.prepared_geometry)
      || (PLANES_BUILT && form != Form::BOUNCE
          && !MakePrepared(device, width, height, objects.prepared_levels, DXGI_FORMAT_R32G32_UINT, &objects.prepared_planes))
      || (!nrd
          && !(frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.traced)
               && frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.history[0])
               && frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.history[1])
               && (SHORT_HISTORY_BUILT
                   || (frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16_FLOAT, &objects.history_frames[0])
                       && frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16_FLOAT, &objects.history_frames[1])))
               && (!OWN_MOTION_BUILT
                   || (frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R10G10B10A2_UNORM, &objects.history_surfaces[0])
                       && frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R10G10B10A2_UNORM, &objects.history_surfaces[1])))
               && (form == Form::BOUNCE || frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.denoised))))
      || (directional
          && !(make_sh(&objects.traced_sh) && make_sh(&objects.history_sh[0]) && make_sh(&objects.history_sh[1])
               && make_sh(&objects.denoised_sh)))
#if defined(RENODX_TW_TRACED_GI_FORM)
      || (form != Form::BOUNCE
          && !((mask || frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.kept_light))
               && frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16_UNORM, &objects.traced_open)
               && frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16_UNORM, &objects.history_open[0])
               && frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16_UNORM, &objects.history_open[1])
               && frame_history::MakeTarget(device, width, height, DXGI_FORMAT_R16_FLOAT, &objects.denoised_open)))
#endif
  ) {
    if (objects.again.Failed(runtime.frame)) {
      renodx::utils::log::w("[Total War] Light Bounce: could not create its textures (", light_desc.Width, " x ",
                            light_desc.Height, "): off until it can.");
    }
    release();
    return false;
  }
  objects.again = {};
  // No bounce and no history until the first trace (alpha 0: nothing there; Directional Light Bounce's: only with it).
  constexpr float NOTHING[4] = {0.f, 0.f, 0.f, 0.f};
  for (const frame_history::Target* target :
       {&objects.history[0], &objects.history[1], &objects.history_frames[0], &objects.history_frames[1],
        &objects.history_sh[0].direction, &objects.history_sh[0].zonal, &objects.history_sh[1].direction,
        &objects.history_sh[1].zonal, &objects.denoised_sh.direction, &objects.denoised_sh.zonal}) {
    if (target->rtv) {
      context->ClearRenderTargetView(target->rtv.Get(), NOTHING);
    }
  }
#if defined(RENODX_TW_TRACED_GI_FORM)
  if (form != Form::BOUNCE) {
    constexpr float OPEN_SKY[4] = {1.f, 1.f, 1.f, 1.f};
    if (!mask) {
      context->ClearRenderTargetView(objects.kept_light.rtv.Get(), NOTHING);
    }
    context->ClearRenderTargetView(objects.history_open[0].rtv.Get(), OPEN_SKY);
    context->ClearRenderTargetView(objects.history_open[1].rtv.Get(), OPEN_SKY);
  }
#endif
  objects.traced_frame = UINT64_MAX;
  objects.made = true;
  return true;
}

// Whether `objects` have SHORT_HISTORY_BUILT's textures, made with nothing in them for the first frame that keeps a history (33 MB at Half at
// 3840 x 2160, 41 more with Directional Light Bounce): Ray Reconstruction at Full and NRD keep none (Update gives them back). Without them
// the frame keeps none. Under the lock.
inline bool HasShortHistory(ID3D11DeviceContext* context, DeviceObjects* objects) {
  objects->fast_frame = runtime.frame;
  if (objects->fast_kept.srv) return true;
  if (objects->fast_again.Waits(runtime.frame)) return false;
  D3D11_TEXTURE2D_DESC desc = {};
  objects->history[0].texture->GetDesc(&desc);
  const auto make = [&](DXGI_FORMAT format, frame_history::Target* target) {
    return frame_history::MakeTarget(objects->device.Get(), desc.Width, desc.Height, format, target);
  };
  const auto make_sh = [&](ShTargets* sh) { return make(DXGI_FORMAT_R16G16B16A16_FLOAT, &sh->direction) && make(DXGI_FORMAT_R16_FLOAT, &sh->zonal); };
  if (make(DXGI_FORMAT_R16G16B16A16_FLOAT, &objects->fast_now)
      && (!objects->directional || (make_sh(&objects->fast_now_sh) && make_sh(&objects->fast_kept_sh)))
      && make(DXGI_FORMAT_R16G16B16A16_FLOAT, &objects->fast_kept)) {
    constexpr float NOTHING[4] = {0.f, 0.f, 0.f, 0.f};
    for (const frame_history::Target* target : {&objects->fast_kept, &objects->fast_kept_sh.direction, &objects->fast_kept_sh.zonal}) {
      if (target->rtv) {
        context->ClearRenderTargetView(target->rtv.Get(), NOTHING);
      }
    }
    objects->fast_again = {};
    return true;
  }
  DropShortHistory(objects);
  if (objects->fast_again.Failed(runtime.frame)) {
    renodx::utils::log::w("[Total War] Light Bounce: could not create its short history: no Temporal Smoothing until it can.");
  }
  return false;
}

// The trace's viewport for the game's.
inline D3D11_VIEWPORT TraceViewport(const D3D11_VIEWPORT& view, UINT scale) {
  return {
      .TopLeftX = std::floor(view.TopLeftX / scale),
      .TopLeftY = std::floor(view.TopLeftY / scale),
      .Width = std::ceil(view.Width / scale),
      .Height = std::ceil(view.Height / scale),
      .MaxDepth = 1.f,
  };
}

// The viewport of a level of the samples' planes: the view's part alone, what the trace reads of the level (light_bounce.h BounceRegionLast):
// all of it at 100%.
inline D3D11_VIEWPORT LevelViewport(const D3D11_VIEWPORT& trace_viewport, const D3D11_TEXTURE2D_DESC& prepared_desc, UINT level) {
  const auto part = [level](FLOAT view, UINT size) {
    return static_cast<FLOAT>(std::min(std::max(1u, size >> level), (static_cast<UINT>(view) + (1u << level) - 1u) >> level));
  };
  return {
      .Width = part(trace_viewport.Width, prepared_desc.Width),
      .Height = part(trace_viewport.Height, prepared_desc.Height),
      .MaxDepth = 1.f,
  };
}

#if defined(RENODX_TW_TRACED_GI_FORM)
// What an apply takes of the last trace (OnSunDraw's rules without this form, below): the bounce, Directional Light
// Bounce's trace normals and views, and `direct`: its texel alone (light_bounce_apply_direct), where it is a render pixel and
// a denoiser works on this bounce [NV: RTXPT DeferredLightingCombine.hlsl:50 reads one texel, RTGIRenderer.h:23-24 leaves
// the denoising to DLSS-RR; DLSS-RR Integration Guide 3.5]: Ray Reconstruction after the apply, NRD (the rays' bounce alone)
// or our Denoiser before it. Without one the window is the bounce's only filter over pixels, so it stays [OURS: both SDKs'
// reads stand behind a denoiser]. That texel is this frame's there; a held or an earlier frame's bounce lay on what the camera
// showed then, so it keeps the window, which leaves the texels of another surface out by their depth and plane.
struct ShownBounce {
  ID3D11ShaderResourceView* bounce = nullptr;
  ID3D11ShaderResourceView* geometry = nullptr;
  std::array<ID3D11ShaderResourceView*, 2> sh = {};
  bool direct = false;
};

inline ShownBounce Shown() {
  const auto& objects = runtime.objects;
  const bool held = (objects.held_frame == runtime.frame);
  const bool smoothed = DenoiserSmooths() && objects.denoised.srv && !(objects.traced_frame == objects.held_frame && objects.traced_frame != runtime.frame);
  const size_t index = (held ? (objects.history_index ^ 1) : objects.history_index);
  const auto& bridge = dlaa_bridge::bridge;
  // SharesMask under Ray Reconstruction: a history below Full is the open share's alone, the bounce goes to it as traced (Update).
  const bool raw = objects.form == Form::SHARED && bridge.reconstructing;
  const ShTargets& sh = (raw ? objects.traced_sh : (smoothed ? objects.denoised_sh : objects.history_sh[index]));
  return {
      .bounce = objects.resolved_bounce ? objects.resolved_bounce.Get()
                                        : (raw ? objects.traced : (smoothed ? objects.denoised : objects.history[index])).srv.Get(),
      .geometry = ((held ? objects.held_sh : objects.sh_traced) ? objects.prepared_geometry.srv.Get() : nullptr),
      .sh = {sh.direction.srv.Get(), sh.zonal.srv.Get()},
      .direct = objects.bounce_scale == 1 && objects.light_desc.SampleDesc.Count == 1 && objects.traced_frame == runtime.frame && !held
                && (bridge.reconstructing || smoothed || (bridge.nrd_bounce && objects.traced_rays)),
  };
}

// The addon's full-screen draws at a sun draw (`sun_draw`'s G-buffer, camera and lighting constants at the addon's slots, no depth-stencil
// target), and everything of the game's back at the end.
struct SunDrawPasses {
  static constexpr UINT FIRST_VIEW = VIEWS_SLOT;
  static constexpr UINT VIEW_SLOTS = FAST_SH_VIEWS_SLOT + FAST_SH_VIEW_COUNT - FIRST_VIEW;

  ID3D11DeviceContext* native;
  std::array<ID3D11ShaderResourceView*, VIEW_SLOTS> inputs = {};  // bound by Draw
  BoundSlots<ID3D11ShaderResourceView, PREPARED_VIEW - GBUFFER_VIEW> gbuffer;
  ComPtr<ID3D11Buffer> camera;
  std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> viewports = {};

  SunDrawPasses(ID3D11DeviceContext* native, const SunDraw& sun_draw, const DeviceObjects& objects) : native(native) {
    native->OMGetRenderTargets(static_cast<UINT>(targets_.size()), targets_.data(), depth_.GetAddressOf());
    native->OMGetBlendState(blend_.GetAddressOf(), blend_factor_.data(), &sample_mask_);
    native->OMGetDepthStencilState(depth_state_.GetAddressOf(), &stencil_reference_);
    native->RSGetState(rasterizer_.GetAddressOf());
    native->RSGetViewports(&viewport_count_, viewports.data());
    native->VSGetShader(vertex_shader_.GetAddressOf(), nullptr, nullptr);
    native->IAGetInputLayout(layout_.GetAddressOf());
    native->IAGetPrimitiveTopology(&topology_);
    native->PSGetShader(shader_.GetAddressOf(), nullptr, nullptr);
    native->PSGetShaderResources(FIRST_VIEW, VIEW_SLOTS, views_.data());
    native->PSGetConstantBuffers(CONSTANTS_SLOT, CONSTANTS_COUNT, constants_.data());

    native->PSGetShaderResources(sun_draw.gbuffer_slot, static_cast<UINT>(gbuffer.size()), gbuffer.data());
    std::ranges::copy(gbuffer, inputs.begin() + GBUFFER_VIEW);
    ComPtr<ID3D11Buffer> lighting;
    native->PSGetConstantBuffers(sun_draw.lighting_slot, 1, lighting.GetAddressOf());
    native->PSGetConstantBuffers(sun_draw.camera_slot, 1, camera.GetAddressOf());
    const std::array<ID3D11Buffer*, CONSTANTS_COUNT> constants = {lighting.Get(), objects.previous_camera.Get(), camera.Get(), objects.constants.Get()};
    native->PSSetConstantBuffers(CONSTANTS_SLOT, CONSTANTS_COUNT, constants.data());
    native->OMSetRenderTargets(0, nullptr, nullptr);  // so that its depth-stencil texture can be read below
    native->OMSetBlendState(objects.replace_blend.Get(), nullptr, 0xFFFFFFFF);
    native->OMSetDepthStencilState(objects.no_depth.Get(), 0);
    native->RSSetState(objects.rasterizer.Get());
    native->VSSetShader(objects.full_screen.Get(), nullptr, 0);
    native->IASetInputLayout(nullptr);
    native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  }
  SunDrawPasses(const SunDrawPasses&) = delete;
  SunDrawPasses& operator=(const SunDrawPasses&) = delete;

  ~SunDrawPasses() {
    // The views before the targets: the stencil among them.
    native->PSSetShaderResources(FIRST_VIEW, VIEW_SLOTS, views_.data());
    native->PSSetConstantBuffers(CONSTANTS_SLOT, CONSTANTS_COUNT, constants_.data());
    native->PSSetShader(shader_.Get(), nullptr, 0);
    native->VSSetShader(vertex_shader_.Get(), nullptr, 0);
    native->IASetInputLayout(layout_.Get());
    native->IASetPrimitiveTopology(topology_);
    native->RSSetViewports(viewport_count_, viewports.data());
    native->RSSetState(rasterizer_.Get());
    native->OMSetDepthStencilState(depth_state_.Get(), stencil_reference_);
    native->OMSetBlendState(blend_.Get(), blend_factor_.data(), sample_mask_);
    native->OMSetRenderTargets(static_cast<UINT>(targets_.size()), targets_.data(), depth_.Get());
  }

  // `name`: its Time Each Pass line. The last pass' targets off first and this one's on last, so that no texture is bound as both.
  void Draw(const char* name, std::span<ID3D11RenderTargetView* const> targets, ID3D11PixelShader* shader) {
    const pass_timing::OwnPass mark(native, name, pass_timing::Stage::PIXEL);
    native->OMSetRenderTargets(0, nullptr, nullptr);
    native->PSSetShaderResources(FIRST_VIEW, VIEW_SLOTS, inputs.data());
    native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
    native->PSSetShader(shader, nullptr, 0);
    native->Draw(3, 0);
  }

 private:
  BoundSlots<ID3D11RenderTargetView, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets_;
  ComPtr<ID3D11DepthStencilView> depth_;
  ComPtr<ID3D11BlendState> blend_;
  std::array<FLOAT, 4> blend_factor_ = {};
  UINT sample_mask_ = 0;
  ComPtr<ID3D11DepthStencilState> depth_state_;
  UINT stencil_reference_ = 0;
  ComPtr<ID3D11RasterizerState> rasterizer_;
  UINT viewport_count_ = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
  ComPtr<ID3D11VertexShader> vertex_shader_;
  ComPtr<ID3D11InputLayout> layout_;
  D3D11_PRIMITIVE_TOPOLOGY topology_ = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  ComPtr<ID3D11PixelShader> shader_;
  BoundSlots<ID3D11ShaderResourceView, VIEW_SLOTS> views_;
  BoundSlots<ID3D11Buffer, CONSTANTS_COUNT> constants_;
};

// `settings` into `objects`' constant buffer where they changed.
inline void UploadSettings(ID3D11DeviceContext* native, const LightBounceConstants& settings, DeviceObjects* objects) {
  if (std::memcmp(&objects->uploaded, &settings, sizeof(LightBounceConstants)) == 0) return;
  native->UpdateSubresource(objects->constants.Get(), 0, nullptr, &settings, 0, 0);
  objects->uploaded = settings;
}

// A march for GT-VBAO and the Light Bounce together: one loop, one visibility mask, the bounce from the sectors a sample is the first to cover
// and the open share from those left at the end (Therrien, Levesque and Gilet 2023, Algorithm 1 and 3.2; SSRT3, MIT, SSRTCS.compute:365, :417,
// its one filter for all four channels SSRT_HDRP.cs:218-255). `before`: ahead of the frame's sun draws, by the last frame's light at the
// place each texel had then (three.js r188, MIT); else by this frame's own copy, behind the first standard one: a frame without that light, or
// the test arm of two marches. `again`: this frame's second one, over the same last history. `last`: the frame's last one, whose camera the
// next frame's history asks. `denoise`: the Denoiser over it. `open`: the sun draws' ambient occlusion, at every pixel of the view (null: not
// asked). Objects of Form::MASK: `before` alone, no light in or out, the sectors and their share the very same. Under the lock.
struct MarchOptions {
  bool before = false;
  bool again = false;
  bool last = false;
  bool denoise = false;
  ID3D11RenderTargetView* open = nullptr;
};
inline void March(ID3D11DeviceContext* native, const SunDraw& sun_draw, const frame_history::OwnMotion& own_motion, const MarchOptions& options,
                  LightBounceConstants* settings, DeviceObjects* objects) {
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  SunDrawPasses passes(native, sun_draw, *objects);
  auto& inputs = passes.inputs;
  const D3D11_VIEWPORT& view = passes.viewports[0];
  const D3D11_VIEWPORT trace_viewport = TraceViewport(view, objects->bounce_scale);
  const bool mask = (objects->form == Form::MASK);
  D3D11_TEXTURE2D_DESC prepared_desc = {};
  objects->prepared_planes.texture->GetDesc(&prepared_desc);
  settings->region_width = trace_viewport.Width;
  settings->region_height = trace_viewport.Height;
  settings->level0_width = static_cast<float>(prepared_desc.Width);
  settings->jitter_change_x = own_motion.jitter_change[0] * 0.5f * view.Width;
  settings->jitter_change_y = own_motion.jitter_change[1] * -0.5f * view.Height;
  settings->jitter_delta =
      std::max(std::abs(settings->jitter_change_x), std::abs(settings->jitter_change_y)) / static_cast<float>(objects->bounce_scale);
  settings->texel_centre = 0.f;
  settings->directional = (objects->directional ? 1.f : 0.f);
  if (SHORT_HISTORY_BUILT && settings->history > 0.f && !HasShortHistory(native, objects)) {
    settings->history = 0.f;
    settings->checkerboard = 0.f;
  }
  UploadSettings(native, *settings, objects);
  native->RSSetViewports(1, &trace_viewport);

  if (options.again) {
    objects->history_index ^= 1;
  }
  const size_t last_index = objects->history_index;
  const size_t index = last_index ^ 1;
  const auto set_sh = [&](UINT first, const ShTargets& sh) {
    inputs[SH_VIEWS_SLOT - VIEWS_SLOT + first] = sh.direction.srv.Get();
    inputs[SH_VIEWS_SLOT - VIEWS_SLOT + first + 1] = sh.zonal.srv.Get();
  };
  ID3D11ShaderResourceView* const stencil = material_id::Stencil(device.Get(), passes.gbuffer.back());

  inputs[LIGHT_VIEW] = (options.before ? objects->kept_light.srv : objects->light_copy_srv).Get();
  inputs[HISTORY_VIEW] = objects->history[last_index].srv.Get();
  inputs[FRAMES_VIEW] = stencil;
  inputs[OWN_MOTION_SLOT - VIEWS_SLOT] = objects->history_surfaces[last_index].srv.Get();
  std::ranges::transform(own_motion.views, inputs.begin() + (OWN_MOTION_SLOT + 1 - VIEWS_SLOT), &ComPtr<ID3D11ShaderResourceView>::Get);
  inputs[OWN_MOTION_SLOT + 4 - VIEWS_SLOT] = stencil;
  passes.Draw((mask ? "light_bounce_prepare_mask" : (options.before ? "light_bounce_prepare_moved" : "light_bounce_prepare")),
              std::array{objects->prepared_light.level_rtvs[0].Get(), objects->prepared_geometry.level_rtvs[0].Get()},
              (options.before ? objects->prepare_moved : objects->prepare).Get());
  passes.Draw("light_bounce_planes", std::array{objects->prepared_planes.level_rtvs[0].Get()}, objects->planes.Get());

  inputs[LIGHT_VIEW] = nullptr;
  for (UINT level = 1; level < objects->prepared_levels; ++level) {
    inputs[PREPARED_VIEW] = objects->prepared_light.level_srvs[level - 1].Get();
    inputs[PREPARED_VIEW + 1] = objects->prepared_planes.level_srvs[level - 1].Get();
    const D3D11_VIEWPORT level_viewport = LevelViewport(trace_viewport, prepared_desc, level);
    native->RSSetViewports(1, &level_viewport);
    passes.Draw((mask ? "light_bounce_levels_mask" : "light_bounce_levels"),
                std::array{objects->prepared_light.level_rtvs[level].Get(), objects->prepared_planes.level_rtvs[level].Get()}, objects->levels.Get());
  }
  native->RSSetViewports(1, &trace_viewport);

  inputs[PREPARED_VIEW] = objects->prepared_light.srv.Get();
  inputs[PREPARED_VIEW + 1] = objects->prepared_planes.srv.Get();
  inputs[RECEIVER_VIEW] = objects->prepared_geometry.srv.Get();
  inputs[OPEN_HISTORY_SLOT - VIEWS_SLOT] = objects->history_open[last_index].srv.Get();
  set_sh(2, objects->history_sh[last_index]);
  passes.Draw((mask ? "light_bounce_trace_mask" : "light_bounce_trace_open"),
              std::array{objects->traced.rtv.Get(), objects->traced_sh.direction.rtv.Get(), objects->traced_sh.zonal.rtv.Get(), objects->traced_open.rtv.Get()},
              objects->trace_open.Get());

  inputs[LIGHT_VIEW] = objects->traced.srv.Get();
  inputs[PREPARED_VIEW + 1] = objects->prepared_geometry.srv.Get();
  inputs[OPEN_SLOT - VIEWS_SLOT] = nullptr;
  set_sh(0, objects->traced_sh);
  const auto set_fast_sh = [&](const ShTargets& sh) {
    inputs[FAST_SH_VIEWS_SLOT - VIEWS_SLOT] = sh.direction.srv.Get();
    inputs[FAST_SH_VIEWS_SLOT - VIEWS_SLOT + 1] = sh.zonal.srv.Get();
  };
  if (settings->history > 0.f) {
    inputs[FRAMES_VIEW] = objects->fast_kept.srv.Get();
    set_sh(2, objects->fast_kept_sh);
    passes.Draw("light_bounce_fast",
                std::array{objects->fast_now.rtv.Get(), objects->fast_now_sh.direction.rtv.Get(), objects->fast_now_sh.zonal.rtv.Get()},
                objects->fast.Get());
    set_sh(2, objects->history_sh[last_index]);
    set_fast_sh(objects->fast_now_sh);
  }
  // Also with no history to add (Ray Reconstruction at Full, a cut): it writes the distance, the normal and the material the next frame finds
  // its light by. The short history stays the last frame's before a second march, which starts from it as this one did.
  const bool leaves_fast = options.last || !(settings->history > 0.f);
  const auto fast_target = [&](const frame_history::Target& target) { return leaves_fast ? target.rtv.Get() : nullptr; };
  inputs[FRAMES_VIEW] = objects->fast_now.srv.Get();
  inputs[OPEN_SLOT - VIEWS_SLOT] = objects->traced_open.srv.Get();
  passes.Draw("light_bounce_resolve_open",
              std::array{objects->history[index].rtv.Get(), fast_target(objects->fast_kept), objects->history_sh[index].direction.rtv.Get(),
                         objects->history_sh[index].zonal.rtv.Get(), objects->history_surfaces[index].rtv.Get(), objects->history_open[index].rtv.Get(),
                         fast_target(objects->fast_kept_sh.direction), fast_target(objects->fast_kept_sh.zonal)},
              objects->resolve_open.Get());
  set_fast_sh({});
  inputs[FRAMES_VIEW] = nullptr;
  objects->history_index = index;

  if (options.denoise) {
    inputs[LIGHT_VIEW] = objects->history[index].srv.Get();
    inputs[HISTORY_VIEW] = nullptr;
    inputs[OPEN_SLOT - VIEWS_SLOT] = objects->history_open[index].srv.Get();
    set_sh(0, objects->history_sh[index]);
    set_sh(2, {});
    passes.Draw("light_bounce_denoise_open",
                std::array{objects->denoised.rtv.Get(), objects->denoised_sh.direction.rtv.Get(), objects->denoised_sh.zonal.rtv.Get(), objects->denoised_open.rtv.Get()},
                objects->denoise_open.Get());
  }
  if (options.last && passes.camera) {
    frame_history::KeepCamera(device.Get(), native, passes.camera.Get(), std::addressof(objects->previous_camera));
  }

  if (options.open != nullptr) {
    // Beside each open share the bounce target of the same pass: its texels' distances. The very texel where the bounce is read so (Shown).
    const bool raw = (objects->bounce_scale == 1u && dlaa_bridge::bridge.reconstructing);
    const frame_history::Target& beside = (raw ? objects->traced : (options.denoise ? objects->denoised : objects->history[index]));
    const frame_history::Target& share = (raw ? objects->traced_open : (options.denoise ? objects->denoised_open : objects->history_open[index]));
    inputs[LIGHT_VIEW] = nullptr;
    inputs[HISTORY_VIEW] = beside.srv.Get();
    inputs[OPEN_SLOT - VIEWS_SLOT] = share.srv.Get();
    native->RSSetViewports(1, &view);
    passes.Draw("light_bounce_open", std::array{options.open},
                ((objects->bounce_scale == 1u && (raw || options.denoise)) ? objects->open_share_direct : objects->open_share).Get());
  }
  // As today's trace leaves them (OnSunDraw).
  objects->resolved_bounce.Reset();
  objects->traced_rays = false;
  objects->sh_traced = objects->directional;
  objects->texel_centre = 0.f;
  objects->traced_frame = runtime.frame;
}

// The texture `target` is a view of; all 0 without one.
inline D3D11_TEXTURE2D_DESC TargetDesc(ID3D11RenderTargetView* target) {
  D3D11_TEXTURE2D_DESC desc = {};
  if (target == nullptr) return desc;
  ComPtr<ID3D11Resource> resource;
  target->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  if (SUCCEEDED(resource.As(&texture))) {
    texture->GetDesc(&desc);
  }
  return desc;
}

// The main view's first standard sun draw of the frame, also with the Light Bounce off: whether GT-VBAO's own march came before it, and what
// a refusal of that hangs on (Share). With the game's MSAA at once: nothing is drawn before those (ao_at_sun.hpp). Under the lock.
inline void SeeMask(ID3D11DeviceContext* native, const SunDraw& sun_draw) {
  auto& refusal = runtime.mask_refusal;
  if (!sun_draw.standard || runtime.mask_seen_frame == runtime.frame
      || (!runtime.mask_alone && !refusal.refused && runtime.mask_light[3] <= 1u)) {
    return;
  }
  ComPtr<ID3D11RenderTargetView> light;
  native->OMGetRenderTargets(1, light.GetAddressOf(), nullptr);
  const D3D11_TEXTURE2D_DESC desc = TargetDesc(light.Get());
  if (desc.Width != runtime.display_width || desc.Height != runtime.display_height) return;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  runtime.mask_seen_frame = runtime.frame;
  runtime.mask_device = device.Get();
  runtime.mask_light = {desc.Width, desc.Height, static_cast<UINT>(desc.Format), desc.SampleDesc.Count};
  if (!runtime.mask_alone) return;
  refusal.missed = (runtime.mask.before_frame == runtime.frame) ? 0u : (refusal.missed + 1u);
  refusal.refused = refusal.refused || desc.SampleDesc.Count > 1u;
}

// The six stages' shader resource slots.
struct StageViews {
  decltype(&ID3D11DeviceContext::PSGetShaderResources) get;
  decltype(&ID3D11DeviceContext::PSSetShaderResources) set;
};
constexpr std::array STAGE_VIEWS = {
    StageViews{&ID3D11DeviceContext::VSGetShaderResources, &ID3D11DeviceContext::VSSetShaderResources},
    StageViews{&ID3D11DeviceContext::HSGetShaderResources, &ID3D11DeviceContext::HSSetShaderResources},
    StageViews{&ID3D11DeviceContext::DSGetShaderResources, &ID3D11DeviceContext::DSSetShaderResources},
    StageViews{&ID3D11DeviceContext::GSGetShaderResources, &ID3D11DeviceContext::GSSetShaderResources},
    StageViews{&ID3D11DeviceContext::PSGetShaderResources, &ID3D11DeviceContext::PSSetShaderResources},
    StageViews{&ID3D11DeviceContext::CSGetShaderResources, &ID3D11DeviceContext::CSSetShaderResources},
};

// A slot that holds a view of a texture (ViewsOf).
struct BoundView {
  decltype(StageViews::set) set;
  UINT slot;
  ComPtr<ID3D11ShaderResourceView> view;
};

inline std::vector<BoundView> ViewsOf(ID3D11DeviceContext* native, const ID3D11Resource* texture) {
  std::vector<BoundView> found;
  for (const StageViews& stage : STAGE_VIEWS) {
    BoundSlots<ID3D11ShaderResourceView, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> views;
    (native->*stage.get)(0, static_cast<UINT>(views.size()), views.data());
    for (UINT slot = 0; slot < views.size(); ++slot) {
      if (views[slot] == nullptr) continue;
      ComPtr<ID3D11Resource> resource;
      views[slot]->GetResource(resource.GetAddressOf());
      if (resource.Get() == texture) {
        found.push_back({.set = stage.set, .slot = slot, .view = views[slot]});
      }
    }
  }
  return found;
}

// Whether a pixel whose stencil byte is `stencil` passes `entry` (light_bounce_composite's RunEntryPasses).
constexpr bool StencilPasses(const RunEntry& entry, uint32_t stencil) {
  const uint32_t reference = entry.reference & entry.read_mask;
  stencil &= entry.read_mask;
  switch (entry.function) {
    case D3D11_COMPARISON_LESS:          return reference < stencil;
    case D3D11_COMPARISON_EQUAL:         return reference == stencil;
    case D3D11_COMPARISON_LESS_EQUAL:    return reference <= stencil;
    case D3D11_COMPARISON_GREATER:       return reference > stencil;
    case D3D11_COMPARISON_NOT_EQUAL:     return reference != stencil;
    case D3D11_COMPARISON_GREATER_EQUAL: return reference >= stencil;
    case D3D11_COMPARISON_ALWAYS:        return true;
    default:                             return false;
  }
}

// The pending run's bounce into the light buffer, before `native`'s next command: once for the run (true). Everything it
// takes from the game's state goes back as the native views it was; D3D11 drops every view of a texture bound for writing,
// so the slots that hold the light are kept too (Attila's next command reads it). Under the lock.
inline bool EndRun(ID3D11DeviceContext* native) {
  if (native == nullptr || runtime.run.context.Get() != native) return false;
  const Run run = std::exchange(runtime.run, {});
  run_pending.store(false, std::memory_order_relaxed);
  run_camera.store(nullptr, std::memory_order_relaxed);
  auto& objects = runtime.objects;
  const MaterialView material_of = material_id_of.load(std::memory_order_relaxed);
  const ShownBounce shown = Shown();
  // t40-t57, the share (t52) left empty: the whole irradiance on every lighting model [NV: RTXPT DeferredLightingCombine.hlsl:68].
  constexpr UINT VIEW_SLOTS = SH_VIEWS_SLOT + 2 - VIEWS_SLOT;
  constexpr UINT FIRST_CONSTANTS = CONSTANTS_SLOT + CAMERA_CONSTANTS;
  std::array<ID3D11ShaderResourceView*, VIEW_SLOTS> inputs = {};
  inputs[LIGHT_VIEW] = (material_of != nullptr) ? material_of() : nullptr;
  inputs[HISTORY_VIEW] = shown.bounce;
  std::ranges::transform(run.gbuffer, inputs.begin() + GBUFFER_VIEW, &ComPtr<ID3D11ShaderResourceView>::Get);
  inputs[PREPARED_VIEW + 1] = shown.geometry;
  std::ranges::copy(shown.sh, inputs.begin() + (SH_VIEWS_SLOT - VIEWS_SLOT));
  inputs[OVERLAY_VIEW_SLOT - VIEWS_SLOT] = run.overlay.view.Get();
  // The composite's own: a sun draw that ends this run is applied after it, by runtime.settings, which hold that draw's already.
  LightBounceConstants settings = runtime.settings;
  settings.last_steps = run.overlay.read;
  const std::array<ID3D11Buffer*, 3> constants = {objects.run_camera.Get(), objects.constants.Get(), objects.run_constants.Get()};

  const PredicateOff predicate_off(native);
  const std::vector<BoundView> light_views = ViewsOf(native, run.light.Get());
  {
    const OutputsOff outputs_off(native);
    ComPtr<ID3D11ComputeShader> game_shader;
    native->CSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
    BoundSlots<ID3D11ShaderResourceView, VIEW_SLOTS> game_views;
    native->CSGetShaderResources(VIEWS_SLOT, VIEW_SLOTS, game_views.data());
    BoundSlots<ID3D11Buffer, std::tuple_size_v<decltype(constants)>> game_constants;
    native->CSGetConstantBuffers(FIRST_CONSTANTS, static_cast<UINT>(game_constants.size()), game_constants.data());
    ComPtr<ID3D11SamplerState> game_sampler;
    ComPtr<ID3D11Buffer> game_overlay_constants;
    if (run.overlay.view) {
      native->CSGetSamplers(OVERLAY_SAMPLER_SLOT, 1, game_sampler.GetAddressOf());
      native->CSGetConstantBuffers(OVERLAY_CONSTANTS_SLOT, 1, game_overlay_constants.GetAddressOf());
      native->CSSetSamplers(OVERLAY_SAMPLER_SLOT, 1, run.overlay.sampler.GetAddressOf());
      native->CSSetConstantBuffers(OVERLAY_CONSTANTS_SLOT, 1, objects.run_overlay.GetAddressOf());
    }
    // Every slot: D3D11 also drops a view of the light from another slot than ours.
    BoundSlots<ID3D11UnorderedAccessView, D3D11_1_UAV_SLOT_COUNT> game_writes;
    const UINT write_slots = UavSlots(native);
    native->CSGetUnorderedAccessViews(0, write_slots, game_writes.data());
    constexpr std::array<ID3D11UnorderedAccessView*, D3D11_1_UAV_SLOT_COUNT> NO_WRITES = {};
    native->CSSetUnorderedAccessViews(0, write_slots, NO_WRITES.data(), nullptr);

    if (std::memcmp(&objects.uploaded, &settings, sizeof(LightBounceConstants)) != 0) {
      native->UpdateSubresource(objects.constants.Get(), 0, nullptr, &settings, 0, 0);
      objects.uploaded = settings;
    }
    native->UpdateSubresource(objects.run_constants.Get(), 0, nullptr, &run.constants, 0, 0);
    native->CSSetShaderResources(VIEWS_SLOT, VIEW_SLOTS, inputs.data());
    native->CSSetConstantBuffers(FIRST_CONSTANTS, static_cast<UINT>(constants.size()), constants.data());
    native->CSSetUnorderedAccessViews(0, 1, run.light_write.GetAddressOf(), nullptr);
    native->CSSetShader((shown.direct ? objects.composite_direct : objects.composite).Get(), nullptr, 0);
    {
      const pass_dump::Pass dump(native, "bounce.composite");
      if (pass_dump::Recording()) {
        pass_dump::Value("bounce.direct", shown.direct);
        pass_dump::Value("bounce.entries", run.constants.entry_count);
        pass_dump::Resource(native, "bounce.light", run.light.Get());
        pass_dump::Resource(native, "bounce.material", inputs[LIGHT_VIEW]);
      }
      const pass_timing::OwnPass mark(native, "light_bounce_composite", pass_timing::Stage::COMPUTE);
      native->Dispatch((run.constants.view_size[0] + 7) / 8, (run.constants.view_size[1] + 7) / 8, 1);
    }
    native->CSSetUnorderedAccessViews(0, 1, NO_WRITES.data(), nullptr);

    native->CSSetShader(game_shader.Get(), nullptr, 0);
    native->CSSetShaderResources(VIEWS_SLOT, VIEW_SLOTS, game_views.data());
    native->CSSetConstantBuffers(FIRST_CONSTANTS, static_cast<UINT>(game_constants.size()), game_constants.data());
    if (run.overlay.view) {
      native->CSSetSamplers(OVERLAY_SAMPLER_SLOT, 1, game_sampler.GetAddressOf());
      native->CSSetConstantBuffers(OVERLAY_CONSTANTS_SLOT, 1, game_overlay_constants.GetAddressOf());
    }
    if (std::ranges::any_of(game_writes, [](const auto* view) { return view != nullptr; })) {
      native->CSSetUnorderedAccessViews(0, write_slots, game_writes.data(), KEEP_COUNTS.data());
    }
  }
  for (const BoundView& bound : light_views) {
    (native->*bound.set)(bound.slot, 1, bound.view.GetAddressOf());
  }
  return true;
}

// The run and the light's twin let go: no composite any more. Under the lock.
inline void DropRun() {
  runtime.run = {};
  runtime.twin = {};
  std::unique_lock seen_lock(seen_light.mutex);
  seen_light.light = nullptr;
  const ComPtr<ID3D11Device> gone = std::exchange(seen_light.device, nullptr);  // let go without that lock
  seen_lock.unlock();
  light_with_samples.store(nullptr);
  refused_light.store(nullptr);
  light_copied.store(false, std::memory_order_relaxed);
  run_pending.store(false, std::memory_order_relaxed);
  run_camera.store(nullptr, std::memory_order_relaxed);
}

// A main view's `light` drawn into: the next present's SwitchTwin takes it where it is the game's R11G11B10_FLOAT. Takes
// SeenLight's lock alone: the torches call it under the rays'.
inline void SeeLight(ID3D11Device* device, ID3D11Texture2D* light, const D3D11_TEXTURE2D_DESC& desc) {
  if (composite_form.load(std::memory_order_relaxed) != FORM_PER_DRAW && desc.Format == DXGI_FORMAT_R11G11B10_FLOAT) {
    if (desc.SampleDesc.Count > 1 && light_with_samples.exchange(light) != light) {
      light_copied.store(false, std::memory_order_relaxed);  // the last one's
    }
    ComPtr<ID3D11Device> seen = device;  // the last one goes without the lock
    const std::unique_lock lock(seen_light.mutex);
    seen_light.light = light;
    seen_light.device.Swap(seen);
    twin_coming.store(light != refused_light.load(std::memory_order_relaxed), std::memory_order_relaxed);
  }
}

// `twin_of` in the add-on. Under the lock (OnSunDraw).
inline ID3D11UnorderedAccessView* TwinOf(ID3D11Texture2D* light) {
  return (light == runtime.twin.texture.Get()) ? runtime.twin.write.Get() : nullptr;
}

// `content`, the light buffer (`desc`) or its twin, into `write`, a texture of the other's format: a copy command does not cross
// the two. Under the lock.
inline bool ConvertLight(ID3D11DeviceContext* native, ID3D11Device* device, const D3D11_TEXTURE2D_DESC& desc,
                         ID3D11ShaderResourceView* content, ID3D11UnorderedAccessView* write) {
  ComPtr<ID3D11ComputeShader> copy;
  if (FAILED(device->CreateComputeShader(__light_twin_copy.data(), __light_twin_copy.size(), nullptr, copy.GetAddressOf()))) return false;
  const PredicateOff predicate_off(native);
  const OutputsOff outputs_off(native);
  const ComputeBindings<1, 0> game(native);
  native->CSSetShaderResources(0, 1, &content);
  native->CSSetUnorderedAccessViews(0, 1, &write, nullptr);
  native->CSSetShader(copy.Get(), nullptr, 0);
  native->Dispatch((desc.Width + 7) / 8, (desc.Height + 7) / 8, 1);
  return true;
}

// Every slot and target that holds a view of `texture` takes `counterpart`'s for it (both by ReShade's handle; 0: none, it stays).
template <typename Counterpart>
inline void MoveBound(ID3D11DeviceContext* native, const ID3D11Resource* texture, const Counterpart& counterpart) {
  for (const BoundView& bound : ViewsOf(native, texture)) {
    if (auto* view = reinterpret_cast<ID3D11ShaderResourceView*>(counterpart(reinterpret_cast<uint64_t>(bound.view.Get()))); view != nullptr) {
      (native->*bound.set)(bound.slot, 1, &view);
    }
  }
  BoundSlots<ID3D11RenderTargetView, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
  ComPtr<ID3D11DepthStencilView> depth;
  native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth.GetAddressOf());
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> moved = targets;
  for (ID3D11RenderTargetView*& target : moved) {
    if (target == nullptr) continue;
    ComPtr<ID3D11Resource> bound;
    target->GetResource(bound.GetAddressOf());
    if (bound.Get() != texture) continue;
    if (auto* view = reinterpret_cast<ID3D11RenderTargetView*>(counterpart(reinterpret_cast<uint64_t>(target))); view != nullptr) {
      target = view;
    }
  }
  if (!std::ranges::equal(moved, targets)) {
    native->OMSetRenderTargets(static_cast<UINT>(moved.size()), moved.data(), depth.Get());
  }
}

// Whether `clone` is on for the game's `original`: false where the game let that go, or has another texture at its address.
inline bool CloneIsOn(const ID3D11Texture2D* original, const ID3D11Texture2D* clone) {
  bool on = false;
  renodx::utils::resource::GetResourceInfo({reinterpret_cast<uint64_t>(original)}, [&](const renodx::utils::resource::ResourceInfo& info) {
    on = !info.destroyed && info.clone_enabled && info.clone.handle == reinterpret_cast<uint64_t>(clone);
  });
  return on;
}

// The twin given up and refused for its light buffer: its clone off again, so the game's binds go to the game's own buffer from
// here on, every slot that holds a view of the twin holding the game's, with the twin's light in it (`keeps_light`; not where the
// game's own has the newer one, nor a light with samples, which the game writes before it reads it). The same for its resolved pictures.
// Nothing to put back where the game let its buffer go. Under the lock.
inline void TakeTwinBack(bool keeps_light) {
  namespace resource = renodx::utils::resource;
  const LightTwin twin = std::exchange(runtime.twin, {.original = runtime.twin.original, .refused = true});
  refused_light.store(twin.original);
  if (!twin.texture) return;
  ID3D11Device* const device = twin.device.Get();
  ComPtr<ID3D11DeviceContext> native;
  device->GetImmediateContext(native.GetAddressOf());
  std::vector<TwinPicture> pictures = twin.resolved;
  pictures.push_back({.original = twin.original, .texture = twin.texture, .read = twin.read});
  for (const TwinPicture& picture : pictures) {
    ComPtr<ID3D11Texture2D> light;
    reshade::api::device* owner = nullptr;
    std::vector<uint64_t> game_views;
    resource::GetResourceInfo({reinterpret_cast<uint64_t>(picture.original)}, [&](const resource::ResourceInfo& info) {
      // CloneIsOn's question, in the same look: another thread may let it go between two.
      if (info.destroyed || !info.clone_enabled || info.clone.handle != reinterpret_cast<uint64_t>(picture.texture.Get())) return;
      light = reinterpret_cast<ID3D11Texture2D*>(info.resource.handle);
      owner = info.device;
      game_views.assign(info.resource_view_handles.begin(), info.resource_view_handles.end());
    });
    if (!light) continue;
    if (keeps_light && picture.read) {
      // The game's own has no unordered access: through a texture of its format that has.
      D3D11_TEXTURE2D_DESC desc = {};
      light->GetDesc(&desc);
      desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
      desc.MiscFlags = 0;
      ComPtr<ID3D11Texture2D> through;
      ComPtr<ID3D11UnorderedAccessView> write;
      if (SUCCEEDED(device->CreateTexture2D(&desc, nullptr, through.GetAddressOf()))
          && SUCCEEDED(device->CreateUnorderedAccessView(through.Get(), nullptr, write.GetAddressOf()))
          && ConvertLight(native.Get(), device, desc, picture.read.Get(), write.Get())) {
        const PredicateOff predicate_off(native.Get());
        native->CopyResource(light.Get(), through.Get());
      }
    }
    if (ComPtr<ID3D11ShaderResourceView> own; SUCCEEDED(device->CreateShaderResourceView(light.Get(), nullptr, own.GetAddressOf()))) {
      resource::upgrade::DeactivateCloneHotSwap(owner, {reinterpret_cast<uint64_t>(own.Get())});
    }
    MoveBound(native.Get(), picture.texture.Get(), [&game_views](uint64_t clone) {
      const auto found = std::ranges::find_if(game_views, [clone](uint64_t view) {
        uint64_t view_clone = 0;
        resource::GetResourceViewInfo({view}, [&view_clone](const resource::ResourceViewInfo& info) { view_clone = info.clone.handle; });
        return view_clone == clone;
      });
      return (found != game_views.end()) ? *found : 0;
    });
  }
}

// Whether the add-on's resource upgrade rule for the light (RGBA16F by hot swap, with unordered access) takes this texture.
inline bool UpgradesLight(const renodx::utils::resource::ResourceInfo& info) {
  return info.clone_target != nullptr && info.clone_target->new_format == reshade::api::format::r16g16b16a16_float
         && info.clone_target->use_resource_view_hot_swap
         && (info.clone_target->usage_set & static_cast<uint32_t>(reshade::api::resource_usage::unordered_access)) != 0u;
}

// The clone of the game's `original` on, `own` a view of that: the game's binds go to it from here on, and every slot and target that holds a
// view of the game's own takes the clone's. The form of a clone that can go off again (TakeTwinBack).
inline void TurnCloneOn(ID3D11DeviceContext* native, reshade::api::device* owner, const ID3D11Texture2D* original, ID3D11ShaderResourceView* own) {
  namespace upgrade = renodx::utils::resource::upgrade;
  upgrade::ActivateCloneHotSwap(owner, {reinterpret_cast<uint64_t>(own)});
  MoveBound(native, original, [](uint64_t view) {
    return upgrade::GetResourceViewClone({view}, {.require_enabled = false, .allow_create = true}).handle;
  });
}

// At a present: the light buffer the last frame's sun draws went to (`light`, the game's R11G11B10_FLOAT) continued in its
// RGBA16F clone (the add-on's resource upgrade rule for it, with unordered access): the light's last content in it, alpha 1,
// and every slot that still holds a view of the game's own one holding the clone's. Refused once for this buffer, logged: the
// light stays per draw in the game's. A buffer the game let go by now: nothing, the next one's sun draws ask again. An earlier
// light buffer the game keeps beside this one stays in its clone, per draw. One with samples begins at 0, alpha 1: the game clears it or draws
// the whole screen into it before it reads it. Under the lock.
inline void SwitchTwin(ID3D11DeviceContext* native, ID3D11Device* device, ID3D11Texture2D* light) {
  namespace resource = renodx::utils::resource;
  const reshade::api::resource original = {reinterpret_cast<uint64_t>(light)};
  reshade::api::device* owner = nullptr;
  bool gone = true;  // also without an entry: it leaves the map at the end of its destroy event (utils::resource, R-430 F7)
  bool has_rule = false;
  bool left_behind = false;
  // Before the look whether the game let it go: after that look OnDestroyLight finds it here.
  refused_light.store(light);
  resource::GetResourceInfo(original, [&](const resource::ResourceInfo& info) {
    owner = info.device;
    gone = info.destroyed;
    left_behind = runtime.twin.texture && light == runtime.twin.original
                  && info.clone.handle == reinterpret_cast<uint64_t>(runtime.twin.texture.Get());
    has_rule = UpgradesLight(info);
  });
  if (gone) {
    refused_light.store(nullptr);
    return;
  }
  D3D11_FEATURE_DATA_D3D11_OPTIONS2 options = {};
  const char* reason = nullptr;
  LightTwin made = {.device = device, .original = light};
  ComPtr<ID3D11ShaderResourceView> content;
  D3D11_TEXTURE2D_DESC desc = {};
  light->GetDesc(&desc);
  const bool sampled = desc.SampleDesc.Count > 1;
  UINT quality_levels = 0;
  if (left_behind) {
    reason = "the game's sun draws stayed in it";
    TakeTwinBack(false);
  } else if (alpha_reader.load(std::memory_order_relaxed) != nullptr) {
    reason = "the game has a blend that reads its alpha";
  } else if (!sampled
             && (FAILED(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS2, &options, sizeof(options)))
                 || options.TypedUAVLoadAdditionalFormats == FALSE)) {
    reason = "the GPU has no typed unordered access loads";
  } else if (!has_rule) {
    reason = "no upgrade rule with unordered access takes it";
  } else if (sampled && light_copied.load(std::memory_order_relaxed)) {
    reason = "the game copies it";
  } else if (sampled && desc.SampleDesc.Quality != 0) {
    // The clone's is 0, and the depth and the G-buffer beside it have to have the same.
    reason = "its samples have a quality level";
  } else if (sampled
             && (FAILED(device->CheckMultisampleQualityLevels(DXGI_FORMAT_R16G16B16A16_FLOAT, desc.SampleDesc.Count, &quality_levels))
                 || quality_levels == 0)) {
    reason = "the GPU has no RGBA16F with its samples";
  } else if (sampled) {
    made.texture = reinterpret_cast<ID3D11Texture2D*>(
        resource::upgrade::GetResourceClone(original, {.require_enabled = false, .allow_create = true}).handle);
    ComPtr<ID3D11RenderTargetView> target;
    if (!made.texture || FAILED(device->CreateRenderTargetView(made.texture.Get(), nullptr, target.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(light, nullptr, content.GetAddressOf()))) {
      reason = "the GPU refused its twin";
    } else {
      constexpr std::array<FLOAT, 4> NO_LIGHT = {0.f, 0.f, 0.f, 1.f};
      const PredicateOff predicate_off(native);
      native->ClearRenderTargetView(target.Get(), NO_LIGHT.data());
    }
  } else {
    made.texture = reinterpret_cast<ID3D11Texture2D*>(
        resource::upgrade::GetResourceClone(original, {.require_enabled = false, .allow_create = true}).handle);
    const D3D11_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
    const D3D11_SHADER_RESOURCE_VIEW_DESC read = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                  .Texture2D = {.MipLevels = 1}};
    if (!made.texture || FAILED(device->CreateUnorderedAccessView(made.texture.Get(), &view, made.write.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(made.texture.Get(), &read, made.read.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(light, nullptr, content.GetAddressOf()))
        || !ConvertLight(native, device, desc, content.Get(), made.write.Get())) {
      reason = "the GPU refused its twin";
    }
  }
  if (reason != nullptr) {
    runtime.twin = {.original = light, .refused = true};
    renodx::utils::log::i("[Total War] Light Bounce: the light buffer stays R11G11B10: ", reason, ".");
    return;
  }
  TurnCloneOn(native, owner, light, content.Get());
  runtime.twin = made;
  refused_light.store(nullptr);
  renodx::utils::log::i("[Total War] Light Bounce: the light buffer continues in RGBA16F (", desc.Width, " x ", desc.Height,
                        (sampled ? std::format(", {} samples", desc.SampleDesc.Count) : std::string()), ").");
}
#endif

}  // namespace internal

#if defined(RENODX_TW_TRACED_GI_FORM)
// The pending run's composite, before any command that is not a sun draw of the main view's: what every ending command
// calls (OnRunEnd, the events), the tests and the replay too. True: a composite ran.
inline bool EndRun(ID3D11DeviceContext* native) {
  if (!internal::run_pending.load(std::memory_order_relaxed)) return false;
  const std::unique_lock lock(internal::runtime.mutex);
  return internal::EndRun(native);
}

// The path-traced torches are about to be added to the light buffer in target 0 (torch_di_host.hpp): its RGBA16F twin is asked for
// as a sun draw's is, so that what they add up to is not cut by R11G11B10, also with the Light Bounce off (each of the torches' own
// two textures still is: dlaa_bridge.hpp).
inline void TorchesJoinLight(ID3D11DeviceContext* native) {
  ComPtr<ID3D11RenderTargetView> target;
  native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  if (target == nullptr) return;
  ComPtr<ID3D11Resource> resource;
  target->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> light;
  if (FAILED(resource.As(&light))) return;
  D3D11_TEXTURE2D_DESC desc = {};
  light->GetDesc(&desc);
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  internal::SeeLight(device.Get(), light.Get(), desc);
}

// The game wrote `buffer`'s constants (anti_aliasing.hpp's camera uploads): a run that began with them takes no more
// draws. Takes no lock (the caller holds its own).
inline void CameraUploaded(const ID3D11Buffer* buffer) {
  if (buffer == internal::run_camera.load(std::memory_order_relaxed)) {
    internal::run_camera_changed.store(true, std::memory_order_relaxed);
  }
}

namespace internal {

inline ID3D11DeviceContext* NativeContext(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return nullptr;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  return native;
}

// Every draw, dispatch and indirect command, before the callbacks of its own shader (which may read the light): the
// pending run ends, but at a sun draw of the main view's, which OnSunDraw takes into it or ends it for. Then the torches' pass.
constexpr auto OnRunEnd = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!run_pending.load(std::memory_order_relaxed) && !sun_end_due.load(std::memory_order_relaxed)) return {};
  auto* native = NativeContext(command.cmd_list);
  if (native == nullptr) return {};
  using Arguments = typename Context::ArgumentType;
  uint32_t hash = 0;
  if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                || std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    hash = renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader);
    if (std::ranges::find(runtime.draws, hash, &SunDraw::shader_hash) != runtime.draws.end() && frame_history::MainViewport(native)) return {};
  }
  light_bounce::EndRun(native);
  if (sun_end_due.load(std::memory_order_relaxed)) {
    sun_end.load(std::memory_order_relaxed)(command.cmd_list, hash);
  }
  return {};
};

// The other commands that touch a texture (ReShade's events): the pending run ends before each, the command goes on.
template <typename Handler>
struct RunEndEvent;
template <typename Result, typename... Arguments>
struct RunEndEvent<Result (*)(reshade::api::command_list*, Arguments...)> {
  static Result On(reshade::api::command_list* cmd_list, Arguments... /*arguments*/) {
    if (run_pending.load(std::memory_order_relaxed)) {
      light_bounce::EndRun(NativeContext(cmd_list));
    }
    if (sun_end_due.load(std::memory_order_relaxed)) {
      sun_end.load(std::memory_order_relaxed)(cmd_list, 0u);
    }
    return Result();
  }
};
template <reshade::addon_event... EVENTS>
struct RunEndEvents {
  static void Register() {
    (reshade::register_event<EVENTS>(RunEndEvent<typename reshade::addon_event_traits<EVENTS>::decl>::On), ...);
  }
  static void Unregister() {
    (reshade::unregister_event<EVENTS>(RunEndEvent<typename reshade::addon_event_traits<EVENTS>::decl>::On), ...);
  }
};
using RunEnds = RunEndEvents<reshade::addon_event::copy_resource, reshade::addon_event::copy_buffer_to_texture,
                             reshade::addon_event::copy_texture_region, reshade::addon_event::copy_texture_to_buffer,
                             reshade::addon_event::resolve_texture_region, reshade::addon_event::clear_render_target_view,
                             reshade::addon_event::clear_depth_stencil_view, reshade::addon_event::clear_unordered_access_view_uint,
                             reshade::addon_event::clear_unordered_access_view_float, reshade::addon_event::generate_mipmaps,
                             reshade::addon_event::execute_secondary_command_list>;

// The game resolves its light buffer with samples: the picture it goes into continues in its RGBA16F clone from this resolve on, which the
// resource upgrade, called after this, then makes from clone to clone (as its use_auto_cloning turns a resolve's target on). Until here every
// reader has the game's own, which holds last frame's picture: some read that before the resolve. A picture that cannot (another size, no rule)
// stays the game's: the resource upgrade resolves into it by way of its format.
inline bool OnResolveLight(reshade::api::command_list* cmd_list, reshade::api::resource source, uint32_t source_subresource,
                           const reshade::api::subresource_box* source_box, reshade::api::resource dest, uint32_t dest_subresource,
                           uint32_t dest_x, uint32_t dest_y, uint32_t dest_z, reshade::api::format /*format*/) {
  namespace resource = renodx::utils::resource;
  if (source.handle == 0u || source.handle != reinterpret_cast<uint64_t>(light_with_samples.load(std::memory_order_relaxed))) return false;
  ID3D11DeviceContext* const native = NativeContext(cmd_list);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return false;
  const std::unique_lock lock(runtime.mutex);
  auto& twin = runtime.twin;
  if (!twin.texture || twin.write || source.handle != reinterpret_cast<uint64_t>(twin.original)) return false;
  auto* const picture = reinterpret_cast<ID3D11Texture2D*>(dest.handle);
  if (const auto known = std::ranges::find(twin.resolved, picture, &TwinPicture::original); known != twin.resolved.end()) {
    if (CloneIsOn(picture, known->texture.Get())) return false;
    twin.resolved.erase(known);
  }
  D3D11_TEXTURE2D_DESC light_desc = {};
  twin.texture->GetDesc(&light_desc);
  reshade::api::device* owner = nullptr;
  bool fits = false;
  resource::GetResourceInfo(dest, [&](const resource::ResourceInfo& info) {
    const auto& texture = info.desc.texture;
    owner = info.device;
    fits = !info.destroyed && UpgradesLight(info) && info.desc.type == reshade::api::resource_type::texture_2d
           && texture.format == reshade::api::format::r11g11b10_float && texture.samples == 1 && texture.levels == 1
           && texture.depth_or_layers == 1 && texture.width == light_desc.Width && texture.height == light_desc.Height
           && source_subresource == 0 && source_box == nullptr && dest_subresource == 0 && dest_x == 0 && dest_y == 0 && dest_z == 0;
  });
  TwinPicture made = {.original = picture};
  ComPtr<ID3D11ShaderResourceView> own;
  if (fits) {
    made.texture = reinterpret_cast<ID3D11Texture2D*>(
        resource::upgrade::GetResourceClone(dest, {.require_enabled = false, .allow_create = true}).handle);
  }
  if (!made.texture || FAILED(twin.device->CreateShaderResourceView(made.texture.Get(), nullptr, made.read.GetAddressOf()))
      || FAILED(twin.device->CreateShaderResourceView(picture, nullptr, own.GetAddressOf()))) {
    if (!std::exchange(twin.resolve_refused, true)) {
      renodx::utils::log::i("[Total War] Light Bounce: the picture the game resolves it into stays R11G11B10.");
    }
    return false;
  }
  TurnCloneOn(native, owner, picture, own.Get());
  if (twin.resolved.empty()) {
    renodx::utils::log::i("[Total War] Light Bounce: its resolved picture too.");
  }
  twin.resolved.push_back(std::move(made));
  return false;
}

// The game copies its light buffer with samples, which the resource upgrade can't out of a clone: no twin for it (SwitchTwin, Update).
template <typename... Arguments>
inline bool OnCopyLight(reshade::api::command_list* /*cmd_list*/, reshade::api::resource source, Arguments... /*arguments*/) {
  if (source.handle != 0u && source.handle == reinterpret_cast<uint64_t>(light_with_samples.load(std::memory_order_relaxed))) {
    light_copied.store(true, std::memory_order_relaxed);
  }
  return false;
}

// The game lets a texture go: a new one can get its address. After the resource utility's own handler (SwitchTwin looks at that one's word).
inline void OnDestroyLight(reshade::api::device* /*device*/, reshade::api::resource resource) {
  for (auto* const known : {&light_with_samples, &refused_light}) {
    const auto* texture = reinterpret_cast<const ID3D11Texture2D*>(resource.handle);
    known->compare_exchange_strong(texture, nullptr);
  }
}

// The game's buffer reads alpha 1, the twin what was stored: a blend that reads the target's alpha keeps the twin off, or
// takes it back at the next present (Update)
// [OURS: RTXPT blends nothing into its output; which of the game's blends meet the light is known only as they come].
inline void OnInitPipeline(reshade::api::device* device, reshade::api::pipeline_layout /*layout*/, uint32_t subobject_count,
                           const reshade::api::pipeline_subobject* subobjects, reshade::api::pipeline /*pipeline*/) {
  constexpr auto READS_ALPHA = [](reshade::api::blend_factor factor) {
    return factor == reshade::api::blend_factor::dest_alpha || factor == reshade::api::blend_factor::one_minus_dest_alpha
           || factor == reshade::api::blend_factor::source_alpha_saturate;
  };
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    if (subobject.type != reshade::api::pipeline_subobject_type::blend_state) continue;
    for (const auto& desc : std::span(static_cast<const reshade::api::blend_desc*>(subobject.data), subobject.count)) {
      for (size_t target = 0; target < std::size(desc.blend_enable); ++target) {
        if (desc.blend_enable[target]
            && (READS_ALPHA(desc.source_color_blend_factor[target]) || READS_ALPHA(desc.dest_color_blend_factor[target])
                || READS_ALPHA(desc.source_alpha_blend_factor[target]) || READS_ALPHA(desc.dest_alpha_blend_factor[target]))) {
          alpha_reader.store(device, std::memory_order_relaxed);
        }
      }
    }
  }
}

}  // namespace internal
#endif

#if defined(RENODX_TW_TRACED_GI_FORM)
// Whether GT-VBAO comes from the Light Bounce's march this frame, for both or for itself alone (Share): every direction then counts once, as
// open (the game's ambient light x the open share) or as covered (the bounce). The hooks of the ambient occlusion ask it under locks of their
// own.
inline bool SharesMask() { return internal::mask_of.load(std::memory_order_relaxed) != internal::MaskOf::NONE; }

// For the rows: whether that march is the drawn Light Bounce's too, so that its rows rule it, and whether its reach and its Auto Thickness
// are the Light Bounce's (also beside a march of that one's own: open + covered is 1 only where both reach equally far).
inline bool SharesBounce() { return internal::mask_of.load(std::memory_order_relaxed) == internal::MaskOf::BOUNCE; }
inline bool SharesReach() {
  const internal::MaskOf mask_of = internal::mask_of.load(std::memory_order_relaxed);
  return mask_of == internal::MaskOf::BOUNCE || mask_of == internal::MaskOf::ALONE_BESIDE_BOUNCE;
}

// This frame's bounce as the ground's apply reads it, for a pass that wants it without the ground's colour (borrowed_ground.hpp): its views,
// the traced view's camera and the apply's constants, until the next present. No `constants`: none was traced in this frame.
struct FrameBounce {
  internal::ShownBounce shown;
  ID3D11Buffer* camera = nullptr;
  ID3D11Buffer* constants = nullptr;
};
inline FrameBounce BounceOfFrame() {
  const auto& runtime = internal::runtime;
  const std::unique_lock lock(internal::runtime.mutex);
  if (runtime.objects.traced_frame != runtime.frame) return {};
  return {.shown = internal::Shown(), .camera = runtime.objects.previous_camera.Get(), .constants = runtime.objects.constants.Get()};
}

// The march at the frame's first sun draw of the main view (`sun_draw`, its bindings on `native`; ao_at_sun.hpp), after the
// frame's camera is told (anti_aliasing.hpp NoteMainCamera): the open share into `target`, a texel a render pixel, for this draw and those
// after it. The G-buffer is whole there: 51 of the game's decals are drawn into it after its own ambient occlusion pass. False: not drawn.
// Locks: ao_at_sun's, this one, anti_aliasing's.
inline bool TraceBefore(ID3D11DeviceContext* native, const SunDraw& sun_draw, ID3D11RenderTargetView* target) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (!runtime.shares && !runtime.mask_alone) return false;
  const bool mask = !runtime.shares;
  auto& objects = (mask ? runtime.mask : runtime.objects);
  auto& settings = (mask ? runtime.mask_settings : runtime.settings);
  if (objects.before_frame == runtime.frame) return false;
  // Before the targets are read: it takes its own off them (object_motion::Target).
  frame_history::OwnMotion own_motion;
  if (const internal::OwnMotionNow own_motion_now = internal::own_motion_now.load(std::memory_order_relaxed);
      own_motion_now != nullptr && objects.traced_frame + 1 == runtime.frame) {
    ComPtr<ID3D11Buffer> camera;
    native->PSGetConstantBuffers(sun_draw.camera_slot, 1, camera.GetAddressOf());
    own_motion = own_motion_now(native, camera.Get());
  }
  ComPtr<ID3D11RenderTargetView> light;
  native->OMGetRenderTargets(1, light.GetAddressOf(), nullptr);
  const D3D11_TEXTURE2D_DESC light_desc = internal::TargetDesc(light.Get());
  if (light_desc.MipLevels != 1 || light_desc.ArraySize != 1 || light_desc.SampleDesc.Count != 1 || light_desc.Width != runtime.display_width
      || light_desc.Height != runtime.display_height) {
    return false;
  }
  D3D11_RENDER_TARGET_VIEW_DESC light_view = {};
  light->GetDesc(&light_view);
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (!internal::Prepare(native, device.Get(), light_desc, light_view.Format, static_cast<UINT>(settings.scale), !mask && runtime.directional, {},
                         (mask ? internal::Form::MASK : internal::Form::SHARED), &objects)) {
    (mask ? runtime.mask_refusal : runtime.share_refusal).refused = true;  // from the next frame on today's passes (Share)
    return false;
  }
  settings.diffuse_rule = sun_draw.diffuse_rule;
  settings.sun_direction_first = static_cast<float>(sun_draw.sun_direction);
  // What the last frame left: its light, of the mask alone its history.
  const bool last_known =
      (mask ? objects.traced_frame : objects.kept_frame) + 1 == runtime.frame && !camera_cut::frame_cut.load(std::memory_order_relaxed);
  settings.light_known = ((last_known || mask) ? 1.f : 0.f);
  if (!last_known) {
    // In both of the frame's marches.
    settings.history = 0.f;
    settings.checkerboard = 0.f;
    settings.bounces = 0.f;
  }
  if (objects.resolved_bounce) {
    settings.bounces = 0.f;
  }
  objects.march_again = !mask && (!last_known || internal::one_mask == 1);
  internal::March(native, sun_draw, own_motion,
                  {.before = true, .last = !objects.march_again, .denoise = (mask ? runtime.mask_denoise : runtime.open_denoise), .open = target},
                  &settings, &objects);
  objects.before_frame = runtime.frame;
  if (objects.march_again) {
    objects.before_motion = own_motion;
  }
  return true;
}

// Every present, behind Update and SetRayTraced and before ao_pass::Update: whether the next frame's GT-VBAO (`ao`: chosen, not the rays'
// in its place, without Sky Light Through Openings) and Light Bounce share one march. Two stay with rays, with NVIDIA's NRD as the denoiser,
// with the game's MSAA, and after a refusal until something it hung on changes. Shared, the march's size is the ambient occlusion's
// (its Resolution, 3/4 counts as Half), as is its Strength; the rest is the Light Bounce's rows. Without a bounce to share with, GT-VBAO alone
// takes that march by its own `rows` (one_mask 3).
inline void Share(bool ao, const OcclusionRows& rows) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  const auto& objects = runtime.objects;
  auto& settings = runtime.settings;
  const auto refused = [&](const char* what, const ID3D11Device* device, const std::array<UINT, 4>& light, internal::Refusal* refusal) {
    refusal->refused = refusal->refused || refusal->missed >= 2u;
    if (!refusal->refused) return false;
    const internal::ShareKey key = {
        .device = device,
        .light = light,
        .view = frame_history::RenderSize(runtime.display_width, runtime.display_height),
        .ao = rows,
        .sliders = runtime.sliders,
    };
    if (!refusal->refused_for.has_value()) {
      refusal->refused_for = key;
      renodx::utils::log::w("[Total War] ", what, ": refused (",
                            (refusal->missed >= 2u ? "no march before the sun draws" : "the light buffer, its passes or its textures"), ").");
    } else if (*refusal->refused_for != key) {
      *refusal = {};
    }
    return refusal->refused;
  };
  const bool shared_refused =
      refused("One march for GT-VBAO and the Light Bounce", objects.device.Get(),
              {objects.light_desc.Width, objects.light_desc.Height, static_cast<UINT>(objects.light_desc.Format), objects.light_desc.SampleDesc.Count},
              &runtime.share_refusal);
  // The game's MSAA whatever row changed: a refusal let go for that would leave one frame without any ambient occlusion.
  const bool mask_refused = refused("The Light Bounce's march for GT-VBAO alone", runtime.mask_device, runtime.mask_light, &runtime.mask_refusal)
                            || runtime.mask_light[3] > 1u;
  runtime.shares = internal::OPEN_BUILT && internal::one_mask >= 1 && settings.strength > 0.f && ao && !runtime.rays && !runtime.nrd && !shared_refused
                   && objects.light_desc.SampleDesc.Count <= 1u;
  runtime.mask_alone = internal::MASK_BUILT && internal::one_mask >= 3 && ao && !runtime.shares && !mask_refused;
  const bool beside_bounce = settings.strength > 0.f && !runtime.rays;
  internal::MaskOf mask_of = internal::MaskOf::NONE;
  if (runtime.shares) {
    mask_of = internal::MaskOf::BOUNCE;
  } else if (runtime.mask_alone) {
    mask_of = (beside_bounce ? internal::MaskOf::ALONE_BESIDE_BOUNCE : internal::MaskOf::ALONE);
  }
  internal::mask_of.store(mask_of, std::memory_order_relaxed);
  if (!runtime.mask_alone && runtime.mask.device) {
    runtime.mask = {};
  }
  if (mask_of == internal::MaskOf::NONE) return;
  // The plants' marks rule the open share too, whatever Back-Face Rejection and the history say.
  material_id::SetMarks(material_id::MARKS_HISTORY, true);
  constexpr std::array<float, 4> HALVINGS = {0.f, 1.f, 1.f, 2.f};  // Full, 3/4, Half, 1/4
  const float scale = internal::PowerOfTwo(HALVINGS[std::clamp(static_cast<int>(rows.resolution), 0, 3)] - frame_history::EffectSteps(), 3.f);
  const float white_noise = -static_cast<float>(1u + (runtime.frame % (1u << 20)));
  if (runtime.mask_alone) {
    // Under Ray Reconstruction as today's passes (ao_pass.hpp Update): at Full raw by white noise, below it with their history and denoiser.
    const bool white = dlaa_bridge::bridge.reconstructing && scale == 1.f;
    const bool temporal = rows.temporal != 0.f && !white;
    runtime.mask_denoise = rows.denoise != 0.f && !white;
    runtime.mask_settings = {
        .radius = (beside_bounce ? settings.radius : (rows.radius * runtime.sliders.units_per_metre)),
        .thickness = rows.thickness,
        .steps = 8.f * internal::PowerOfTwo(rows.quality, 5.f),
        .slices = internal::PowerOfTwo(rows.directions, 3.f),
        .scale = scale,
        .history = (temporal ? runtime.history_share : 0.f),
        .frame = (white ? white_noise : (temporal ? static_cast<float>((runtime.frame - 1u) % 64u) : 0.f)),  // Update's, a frame on by now
        .auto_thickness = (beside_bounce ? settings.auto_thickness : ((rows.auto_thickness != 0.f) ? 1.f : 0.f)),
        .units_per_metre = runtime.sliders.units_per_metre,
        .open_strength = rows.strength,
        .light_known = 1.f,
    };
    return;
  }
  settings.scale = scale;
  settings.open_strength = rows.strength;
  runtime.open_denoise = runtime.denoise;
  if (dlaa_bridge::bridge.reconstructing) {
    // The bounce goes to Ray Reconstruction as traced (Shown). The open share too at Full; below it that keeps its history and its
    // denoiser [NV: RTXPT IntroSample.cpp:182-195: GTAO "always runs its internal denoiser" there]. White noise at every size, new in each frame
    // [NV: DLSS-RR Integration Guide 3.5].
    const bool filtered = settings.scale > 1.f;
    settings.history = ((filtered && runtime.sliders.temporal != 0.f) ? runtime.history_share : 0.f);
    runtime.open_denoise = filtered && runtime.sliders.denoise != 0.f;
    settings.frame = white_noise;
  }
}
#else
constexpr bool SharesMask() { return false; }
constexpr bool SharesBounce() { return false; }
constexpr bool SharesReach() { return false; }
#endif

constexpr auto OnSunDraw = []<typename T, typename Context>(
                               Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
    // Other views' sun draws (the battle portrait's 3D) neither trace nor take the main view's bounce.
    if (!frame_history::MainViewport(native)) return {};
    auto& runtime = internal::runtime;
    const std::unique_lock lock(runtime.mutex);
#if defined(RENODX_TW_TRACED_GI_FORM)
    // Every way out before `joined`: this draw then runs without us, the pending run's bounce goes in before it.
    struct EndRunFirst {
      ID3D11DeviceContext* native;
      ~EndRunFirst() { internal::EndRun(native); }
    };
    EndRunFirst left_out = {native};
#endif
    const auto& sun_draw = command.template GetCallbackData<T>();
#if defined(RENODX_TW_TRACED_GI_FORM)
    internal::SeeMask(native, sun_draw);
#endif
    if (!(runtime.settings.strength > 0.f)) return {};
    std::array<uint32_t, 2> nrd_view = {};
#if defined(RENODX_NRD_D3D11)
    // NRD's cameras and the frame's object motion before anything of this draw's is kept: the call for the motion puts the game's own
    // targets and shaders back (object_motion.hpp RestoreBindings). One of the two missing: BounceNrd::Frame.
    frame_history::HistoryNow history = {};
    object_motion::Targets motion = {};
    if (runtime.nrd && !runtime.rays) {
      if (!sun_draw.standard || runtime.objects.traced_frame == runtime.frame) {
        // The draw the trace follows says for which view NRD is. The frame's others keep what is there, whatever they draw into: another
        // size would be another object, its memory and its history anew.
        nrd_view = runtime.objects.nrd_view;
      } else {
        UINT view_count = 1;
        D3D11_VIEWPORT view = {};
        native->RSGetViewports(&view_count, &view);
        nrd_view = {static_cast<uint32_t>(view.Width), static_cast<uint32_t>(view.Height)};
        // The passes' pixels count from the light buffer's corner.
        if (nrd_view == runtime.objects.nrd_refused || view.TopLeftX != 0.f || view.TopLeftY != 0.f) {
          nrd_view = {};
        }
        if (const internal::HistoryCamerasOf cameras_of = internal::history_cameras.load(std::memory_order_relaxed);
            nrd_view[0] != 0 && cameras_of != nullptr) {
          ComPtr<ID3D11Buffer> camera;
          native->PSGetConstantBuffers(sun_draw.camera_slot, 1, camera.GetAddressOf());
          history = cameras_of(camera.Get());
          motion = object_motion::Target(native, history.frame);
        }
      }
    }
#endif
    // What moves on its own, before the game's targets are read: it takes its own off them (object_motion::Target). Only beside a history
    // of the last frame, whose places its motion gives (NRD keeps its own; Multi-Bounce reads the last frame's all the same).
    frame_history::OwnMotion own_motion;
    if (const internal::OwnMotionNow own_motion_now = internal::own_motion_now.load(std::memory_order_relaxed);
        own_motion_now != nullptr && sun_draw.standard && runtime.objects.traced_frame + 1 == runtime.frame
        && ((runtime.settings.history > 0.f && nrd_view[0] == 0) || runtime.settings.bounces > 0.f)) {
      ComPtr<ID3D11Buffer> camera;
      native->PSGetConstantBuffers(sun_draw.camera_slot, 1, camera.GetAddressOf());
      own_motion = own_motion_now(native, camera.Get());
    }

    std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets;
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_target_pointers = {};
    ComPtr<ID3D11DepthStencilView> game_depth;
    native->OMGetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(),
                               game_depth.GetAddressOf());
    for (size_t index = 0; index < game_targets.size(); ++index) game_targets[index].Attach(game_target_pointers[index]);
    if (!game_targets[0]) return {};
    ComPtr<ID3D11Resource> light_resource;
    game_targets[0]->GetResource(light_resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> light_texture;
    if (FAILED(light_resource.As(&light_texture))) return {};
    D3D11_TEXTURE2D_DESC light_desc = {};
    light_texture->GetDesc(&light_desc);
    if (light_desc.MipLevels != 1 || light_desc.ArraySize != 1
        || light_desc.Width != runtime.display_width || light_desc.Height != runtime.display_height) {
      return {};
    }
    D3D11_RENDER_TARGET_VIEW_DESC light_view = {};
    game_targets[0]->GetDesc(&light_view);
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    const auto scale = static_cast<UINT>(runtime.settings.scale);
    const bool msaa = (light_desc.SampleDesc.Count > 1);
#if defined(RENODX_TW_TRACED_GI_FORM)
    const bool shares = runtime.shares && !runtime.share_refusal.refused && !msaa;
#else
    constexpr bool shares = false;
#endif
    if (!internal::Prepare(native, device.Get(), light_desc, light_view.Format, scale, runtime.directional && nrd_view[0] == 0, nrd_view,
                           (shares ? internal::Form::SHARED : internal::Form::BOUNCE))) {
      return {};
    }
    auto& objects = runtime.objects;
    const bool nrd = objects.nrd_view[0] != 0;
    if (nrd) {
      // It keeps the history, over every texel each frame, and takes white noise that never repeats (noise.hlsli WhiteNoise), also
      // with Temporal Smoothing off. Update sets them again at the present.
      runtime.settings.history = 0.f;
      runtime.settings.checkerboard = 0.f;
      runtime.settings.frame = static_cast<float>(runtime.frame & 0xFFFFFFu);
    }
    runtime.settings.diffuse_rule = sun_draw.diffuse_rule;
    runtime.settings.sun_direction_first = static_cast<float>(sun_draw.sun_direction);
    // Its painted overlay. A 1 x 1 texture is the battles' stand-in, nothing painted: none, so nothing changes there; without the texture
    // or its constants none too (an empty slot would read as all covered).
    internal::PaintedOverlay overlay;
    if (sun_draw.overlay_slot != UINT_MAX) {
      native->PSGetShaderResources(sun_draw.overlay_slot, 1, overlay.view.GetAddressOf());
      native->PSGetSamplers(sun_draw.overlay_sampler_slot, 1, overlay.sampler.GetAddressOf());
      native->PSGetConstantBuffers(sun_draw.overlay_constants_slot, 1, overlay.constants.GetAddressOf());
      D3D11_TEXTURE2D_DESC overlay_desc = {.Width = 1, .Height = 1};
      if (overlay.view && overlay.constants) {
        ComPtr<ID3D11Resource> overlay_resource;
        overlay.view->GetResource(overlay_resource.GetAddressOf());
        if (ComPtr<ID3D11Texture2D> overlay_texture; SUCCEEDED(overlay_resource.As(&overlay_texture))) {
          overlay_texture->GetDesc(&overlay_desc);
        }
      }
      if (overlay_desc.Width == 1 && overlay_desc.Height == 1) {
        overlay = {};
      } else {
        const bool scaled = view_share::internal::frame_share_x.load(std::memory_order_relaxed) != 0.f;
        overlay.read = (scaled && view_share::internal::DisplaySized(overlay.view.Get()) ? 2.f : 1.f);
      }
    }
    runtime.settings.last_steps = (sun_draw.overlay_slot != UINT_MAX ? overlay.read : sun_draw.last_steps);
    bool shows_held = (objects.held_frame == runtime.frame);
    runtime.settings.texel_centre = (shows_held ? objects.held_texel_centre : objects.texel_centre);
    runtime.settings.directional = ((shows_held ? objects.held_sh : objects.sh_traced) ? 1.f : 0.f);
    // A camera cut (camera_cut::frame_cut), or frames between that traced nothing (a loading screen, one without the main view): nothing of the
    // last frames' bounce this frame (the resolve's history, the Checkerboard's kept half, Multi-Bounce's light, NRD's too), as at the first
    // trace, and as the ambient occlusion's and the reflections' histories do [NV: NRD 8f54396 NRDSettings.h:187-194, README.md:911: a frame
    // number that goes up by 1 each frame, else RESTART for one frame; the application asks]. Update sets them again at the present.
    const bool gap = objects.traced_frame != UINT64_MAX && objects.traced_frame != runtime.frame && objects.traced_frame + 1 != runtime.frame;
    if (gap || camera_cut::frame_cut.load(std::memory_order_relaxed)) {
      runtime.settings.history = 0.f;
      runtime.settings.checkerboard = 0.f;
      runtime.settings.bounces = 0.f;
    }
    // The ray tracing resolved the last frame's bounce: the history here stood still since, and is cleared only after the prepare has read
    // it for Multi-Bounce (below, `was_resolved`). Not NRD's: it leaves each frame's light and surfaces (BounceNrd::Texels).
    if (objects.resolved_bounce && !nrd) {
      runtime.settings.bounces = 0.f;
    }
    // `name`: the pass dump's. Unlike the compute sites, this pass does not stop on a mismatch: the game's draw ran
    // already and our state is half set, so it runs on to the normal end (restore + bypass).
    const auto upload = [&](const char* name) {
      if (!pass_dump::Bytes(name, &runtime.settings, sizeof(LightBounceConstants))) {
        // No-op: Bytes lists the mismatch for the replay (bounce.sun_draw is not replayed).
      }
      if (std::memcmp(&objects.uploaded, &runtime.settings, sizeof(LightBounceConstants)) != 0) {
        native->UpdateSubresource(objects.constants.Get(), 0, nullptr, &runtime.settings, 0, 0);
        objects.uploaded = runtime.settings;
      }
    };

#if defined(RENODX_TW_TRACED_GI_FORM)
    left_out.native = nullptr;
    internal::SeeLight(device.Get(), light_texture.Get(), light_desc);
    // The draw taken into a run: its bounce then comes with the run's composite. False: per draw, as before. A draw the pending
    // run cannot hold (another view, G-buffer or camera, a second painted overlay, a stencil value an earlier draw of it takes, a
    // ninth) ends that run first: the game's sun draws replace the light under them, so one composite after both would add the
    // earlier draw's bounce to the later one's light.
    const bool joined = [&] {
      auto& run = runtime.run;
      const internal::TwinWrite write_of = internal::twin_of.load(std::memory_order_relaxed);
      ID3D11UnorderedAccessView* light_write =
          (internal::composite_form.load(std::memory_order_relaxed) == internal::FORM_COMPOSITE && write_of != nullptr)
              ? write_of(light_texture.Get())
              : nullptr;
      if (light_write == nullptr) {
        internal::EndRun(native);
        return false;
      }
      UINT viewport_count = 1;
      D3D11_VIEWPORT viewport = {};
      native->RSGetViewports(&viewport_count, &viewport);
      BoundSlots<ID3D11ShaderResourceView, internal::PREPARED_VIEW - internal::GBUFFER_VIEW> gbuffer;
      native->PSGetShaderResources(sun_draw.gbuffer_slot, static_cast<UINT>(gbuffer.size()), gbuffer.data());
      ComPtr<ID3D11Buffer> camera;
      native->PSGetConstantBuffers(sun_draw.camera_slot, 1, camera.GetAddressOf());
      ComPtr<ID3D11ShaderResourceView> share;
      native->PSGetShaderResources(internal::SHARE_SLOT, 1, share.GetAddressOf());
      const std::array<uint32_t, 2> size = {static_cast<uint32_t>(viewport.Width), static_cast<uint32_t>(viewport.Height)};
      // Its states (a null one: D3D11's default).
      ComPtr<ID3D11BlendState> blend;
      std::array<FLOAT, 4> blend_factor = {};
      UINT sample_mask = 0;
      native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &sample_mask);
      D3D11_BLEND_DESC blend_desc = {};
      if (blend) {
        blend->GetDesc(&blend_desc);
      }
      ComPtr<ID3D11RasterizerState> rasterizer;
      native->RSGetState(rasterizer.GetAddressOf());
      D3D11_RASTERIZER_DESC raster_desc = {.CullMode = D3D11_CULL_BACK};
      if (rasterizer) {
        rasterizer->GetDesc(&raster_desc);
      }
      D3D11_DEPTH_STENCIL_DESC depth_desc = {};
      UINT reference = 0;
      if (game_depth) {
        ComPtr<ID3D11DepthStencilState> depth_state;
        native->OMGetDepthStencilState(depth_state.GetAddressOf(), &reference);
        depth_desc.DepthEnable = TRUE;
        if (depth_state) {
          depth_state->GetDesc(&depth_desc);
        }
      }
      internal::RunEntry entry = {.diffuse_rule = sun_draw.diffuse_rule};
      if (depth_desc.StencilEnable != FALSE) {
        const D3D11_DEPTH_STENCILOP_DESC& face = (raster_desc.CullMode == D3D11_CULL_FRONT ? depth_desc.BackFace : depth_desc.FrontFace);
        entry = {.read_mask = depth_desc.StencilReadMask, .function = static_cast<uint32_t>(face.StencilFunc), .reference = reference,
                 .diffuse_rule = sun_draw.diffuse_rule};
      }
      const char* reason = nullptr;  // what the composite does not replay, or lacks
      if (const internal::MaterialView material_of = internal::material_id_of.load(std::memory_order_relaxed);
          material_of == nullptr || material_of() == nullptr) {
        reason = "no stencil read this frame";
      } else if (viewport.TopLeftX != 0.f || viewport.TopLeftY != 0.f) {
        reason = "the view is not at the light buffer's top left";
      } else if (!camera) {
        reason = "a sun draw without a camera";
      } else if (share) {
        reason = "a sun draw takes the game's share of the bounce (a test)";
      } else if (internal::step_readout) {
        reason = "RENODX_TW_BOUNCE_STEP reads the light after each draw's bounce";
      } else if (!objects.composite || !objects.composite_direct) {
        reason = "the GPU refused its shaders";
      } else if (blend_desc.RenderTarget[0].BlendEnable != FALSE) {
        reason = "a sun draw blends";
      } else if (raster_desc.ScissorEnable != FALSE) {
        reason = "a sun draw has a scissor";
      } else if (depth_desc.DepthEnable != FALSE) {
        reason = "a sun draw tests the depth";
      } else if (depth_desc.StencilEnable != FALSE && raster_desc.CullMode == D3D11_CULL_NONE
                 && depth_desc.FrontFace.StencilFunc != depth_desc.BackFace.StencilFunc) {
        reason = "a sun draw has two stencil tests";
      }
      // The run's entry `index` is this draw: its overlay, its constants as they are now (the game may write them before the run ends).
      const auto keep_overlay = [&](uint32_t index) {
        if (!overlay.view) return;
        const PredicateOff predicate_off(native);
        run.overlay = overlay;
        run.constants.overlay_entries = 1u << index;
        frame_history::KeepCamera(device.Get(), native, overlay.constants.Get(), std::addressof(objects.run_overlay));
      };
      if (reason == nullptr && run.context) {
        const auto overlaps = [&entry](const internal::RunEntry& earlier) {
          for (uint32_t stencil = 0; stencil <= UINT8_MAX; ++stencil) {
            if (internal::StencilPasses(earlier, stencil) && internal::StencilPasses(entry, stencil)) return true;
          }
          return false;
        };
        if (run.context.Get() == native && run.light == light_texture && run.constants.entry_count < internal::RUN_ENTRIES
            && run.constants.view_size == size
            && std::ranges::none_of(std::span(run.constants.entries).first(run.constants.entry_count), overlaps) && run.camera == camera
            && !internal::run_camera_changed.load(std::memory_order_relaxed) && !(run.overlay.view && overlay.view)
            && std::ranges::equal(run.gbuffer, gbuffer, {}, &ComPtr<ID3D11ShaderResourceView>::Get)) {
          keep_overlay(run.constants.entry_count);
          run.constants.entries[run.constants.entry_count++] = entry;
          return true;
        }
        internal::EndRun(native);
        return false;
      }
      internal::EndRun(native);
      if (reason == nullptr && !objects.run_constants) {
        const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(internal::RunConstants), .Usage = D3D11_USAGE_DEFAULT,
                                        .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
        if (FAILED(device->CreateBuffer(&desc, nullptr, objects.run_constants.GetAddressOf()))) {
          reason = "the GPU refused its constants";
        }
      }
      if (reason != nullptr) {
        if (!runtime.fallback_logged) {
          renodx::utils::log::i("[Total War] Light Bounce: added per draw, not by one composite: ", reason, ".");
          runtime.fallback_logged = true;
        }
        return false;
      }
      {
        const PredicateOff predicate_off(native);
        frame_history::KeepCamera(device.Get(), native, camera.Get(), std::addressof(objects.run_camera));
      }
      run = {.context = native, .light = light_texture, .light_write = light_write, .camera = camera};
      std::ranges::copy(gbuffer, run.gbuffer.begin());
      run.constants.entries[0] = entry;
      run.constants.entry_count = 1;
      run.constants.view_size = size;
      keep_overlay(0);
      internal::run_camera_changed.store(false, std::memory_order_relaxed);
      internal::run_camera.store(camera.Get(), std::memory_order_relaxed);
      internal::run_pending.store(true, std::memory_order_relaxed);
      return true;
    }();
#endif

    // The game's draw first.
    frame_history::DrawAgain(native, command.arguments);
#if defined(RENODX_TW_TRACED_GI_FORM)
    if (joined && !(sun_draw.standard && (objects.traced_frame != runtime.frame || (shares && objects.kept_frame != runtime.frame)))) return {.bypass = true};
#endif

    // Pass dump (test only): from after the game's draw (the light buffer as it left it) to after the apply: the inputs,
    // the outputs before and after, and the CPU state the replay sets.
    const pass_dump::Pass dump(native, "bounce.sun_draw");
    if (pass_dump::Recording()) {
      pass_dump::Value("bounce.frame", runtime.frame);
      pass_dump::Value("bounce.traced_frame", objects.traced_frame);
      pass_dump::Value("bounce.held_frame", objects.held_frame);
      pass_dump::Value("bounce.history_index", objects.history_index);
      pass_dump::Value("bounce.sh_traced", objects.sh_traced);
      pass_dump::Value("bounce.texel_centre", objects.texel_centre);
      pass_dump::Value("bounce.scale", objects.bounce_scale);
      pass_dump::Value("bounce.standard", sun_draw.standard);
      pass_dump::Value("bounce.gbuffer_slot", sun_draw.gbuffer_slot);
      pass_dump::Value("bounce.camera_slot", sun_draw.camera_slot);
      pass_dump::Value("bounce.denoise", runtime.denoise);
      pass_dump::Value("bounce.directional", runtime.directional);
      pass_dump::Value("bounce.apply_per_pixel", runtime.apply_per_pixel);
      pass_dump::Value("bounce.ray_traced", internal::ray_traced_trace.load() != nullptr);
      pass_dump::Value("bounce.shares_mask", shares);
      pass_dump::Value("bridge.reconstructing", dlaa_bridge::bridge.reconstructing);
      pass_dump::Value("bridge.nrd_bounce", dlaa_bridge::bridge.nrd_bounce);
      pass_dump::Resource(native, "bounce.light", light_texture.Get());
      pass_dump::Resource(native, "bounce.light_copy", objects.light_copy.Get());
      pass_dump::Resource(native, "bounce.prepared_light", objects.prepared_light.texture.Get());
      pass_dump::Resource(native, "bounce.prepared_geometry", objects.prepared_geometry.texture.Get());
      if (objects.prepared_planes.texture) {
        pass_dump::Resource(native, "bounce.prepared_planes", objects.prepared_planes.texture.Get());
      }
      pass_dump::Resource(native, "bounce.traced", objects.traced.texture.Get());
      pass_dump::Resource(native, "bounce.history_0", objects.history[0].texture.Get());
      pass_dump::Resource(native, "bounce.history_1", objects.history[1].texture.Get());
      if (internal::SHORT_HISTORY_BUILT) {
        pass_dump::Resource(native, "bounce.fast_now", objects.fast_now.texture.Get());
        pass_dump::Resource(native, "bounce.fast_kept", objects.fast_kept.texture.Get());
        pass_dump::Resource(native, "bounce.fast_now_sh_direction", objects.fast_now_sh.direction.texture.Get());
        pass_dump::Resource(native, "bounce.fast_now_sh_zonal", objects.fast_now_sh.zonal.texture.Get());
        pass_dump::Resource(native, "bounce.fast_kept_sh_direction", objects.fast_kept_sh.direction.texture.Get());
        pass_dump::Resource(native, "bounce.fast_kept_sh_zonal", objects.fast_kept_sh.zonal.texture.Get());
      } else {
        pass_dump::Resource(native, "bounce.history_frames_0", objects.history_frames[0].texture.Get());
        pass_dump::Resource(native, "bounce.history_frames_1", objects.history_frames[1].texture.Get());
      }
      if (internal::OWN_MOTION_BUILT) {
        pass_dump::Resource(native, "bounce.history_surfaces_0", objects.history_surfaces[0].texture.Get());
        pass_dump::Resource(native, "bounce.history_surfaces_1", objects.history_surfaces[1].texture.Get());
        constexpr std::array<const char*, 3> OWN_MOTION_NAMES = {"bounce.redrawn_motion", "bounce.drawn_motion", "bounce.drawn_motion_depth"};
        for (size_t index = 0; index < own_motion.views.size(); ++index) {
          if (!own_motion.views[index]) continue;
          ComPtr<ID3D11Resource> texture;
          own_motion.views[index]->GetResource(texture.GetAddressOf());
          pass_dump::Resource(native, OWN_MOTION_NAMES[index], texture.Get());
        }
      }
      pass_dump::Resource(native, "bounce.denoised", objects.denoised.texture.Get());
      pass_dump::Resource(native, "bounce.traced_sh_direction", objects.traced_sh.direction.texture.Get());
      pass_dump::Resource(native, "bounce.traced_sh_zonal", objects.traced_sh.zonal.texture.Get());
      pass_dump::Resource(native, "bounce.history_sh_0_direction", objects.history_sh[0].direction.texture.Get());
      pass_dump::Resource(native, "bounce.history_sh_0_zonal", objects.history_sh[0].zonal.texture.Get());
      pass_dump::Resource(native, "bounce.history_sh_1_direction", objects.history_sh[1].direction.texture.Get());
      pass_dump::Resource(native, "bounce.history_sh_1_zonal", objects.history_sh[1].zonal.texture.Get());
      pass_dump::Resource(native, "bounce.denoised_sh_direction", objects.denoised_sh.direction.texture.Get());
      pass_dump::Resource(native, "bounce.denoised_sh_zonal", objects.denoised_sh.zonal.texture.Get());
      pass_dump::Resource(native, "bounce.previous_camera", objects.previous_camera.Get());
    }
    upload("bounce.constants");

    ComPtr<ID3D11PixelShader> game_shader;
    native->PSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
    BoundSlots<ID3D11ShaderResourceView, internal::VIEW_COUNT> game_views;
    native->PSGetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, game_views.data());
    // Directional Light Bounce's slots only with it on.
    BoundSlots<ID3D11ShaderResourceView, internal::SH_VIEW_COUNT> game_sh_views;
    if (objects.directional) {
      native->PSGetShaderResources(internal::SH_VIEWS_SLOT, internal::SH_VIEW_COUNT, game_sh_views.data());
    }
    BoundSlots<ID3D11Buffer, internal::CONSTANTS_COUNT> game_constants;
    native->PSGetConstantBuffers(internal::CONSTANTS_SLOT, internal::CONSTANTS_COUNT, game_constants.data());
    ComPtr<ID3D11BlendState> game_blend;
    std::array<FLOAT, 4> game_blend_factor = {};
    UINT game_sample_mask = 0;
    native->OMGetBlendState(game_blend.GetAddressOf(), game_blend_factor.data(), &game_sample_mask);

    // This draw's G-buffer and camera at the addon's slots, with the last frame's camera and the constants.
    std::array<ID3D11ShaderResourceView*, internal::VIEW_COUNT> inputs = {};
    std::array<ID3D11ShaderResourceView*, internal::SH_VIEW_COUNT> sh_inputs = {};
    BoundSlots<ID3D11ShaderResourceView, internal::PREPARED_VIEW - internal::GBUFFER_VIEW> gbuffer;
    native->PSGetShaderResources(sun_draw.gbuffer_slot, static_cast<UINT>(gbuffer.size()), gbuffer.data());
    std::ranges::copy(gbuffer, inputs.begin() + internal::GBUFFER_VIEW);
    ComPtr<ID3D11Buffer> lighting;
    ComPtr<ID3D11Buffer> camera;
    native->PSGetConstantBuffers(sun_draw.lighting_slot, 1, lighting.GetAddressOf());
    native->PSGetConstantBuffers(sun_draw.camera_slot, 1, camera.GetAddressOf());
    const std::array<ID3D11Buffer*, internal::CONSTANTS_COUNT> constants = {lighting.Get(), objects.previous_camera.Get(), camera.Get(),
                                                                            objects.constants.Get()};
    static_assert(internal::LIGHTING_CONSTANTS == 0 && internal::CAMERA_CONSTANTS == 2);
    native->PSSetConstantBuffers(internal::CONSTANTS_SLOT, internal::CONSTANTS_COUNT, constants.data());
    // The prepare and the trace, once a frame after the first standard draw, with the addon's full-screen triangle over
    // the game's viewport / scale (no depth / stencil: every texel). The game's vertex stage, input, viewports,
    // rasterizer, depth / stencil state and targets are put back after.
    const bool sh = objects.directional;  // the passes' *_sh shaders (Time Each Pass's marks: their embed names)
    // The light as the game's sun draw left it, for the prepare.
    const auto copy_light = [&](const D3D11_VIEWPORT& trace_viewport) {
      if (const pass_timing::OwnPass mark(native, "light_bounce_light_copy", pass_timing::Stage::NONE); msaa) {
        native->ResolveSubresource(objects.light_copy.Get(), 0, light_texture.Get(), 0, light_view.Format);
      } else {
        // Only the texels the prepare reads: `scale` a side for each pixel of the trace's viewport (all of them at 100%; below it
        // the view is the texture's top-left part, and the rest was three quarters of the copy at half the size).
        const D3D11_BOX read = {
            .left = static_cast<UINT>(trace_viewport.TopLeftX) * scale,
            .top = static_cast<UINT>(trace_viewport.TopLeftY) * scale,
            .front = 0,
            .right = std::min(objects.light_desc.Width, static_cast<UINT>(trace_viewport.TopLeftX + trace_viewport.Width) * scale),
            .bottom = std::min(objects.light_desc.Height, static_cast<UINT>(trace_viewport.TopLeftY + trace_viewport.Height) * scale),
            .back = 1,
        };
        native->CopySubresourceRegion(objects.light_copy.Get(), 0, read.left, read.top, 0, light_texture.Get(), 0, &read);
      }
    };
#if defined(RENODX_TW_TRACED_GI_FORM)
    if (shares && sun_draw.standard && objects.kept_frame != runtime.frame) {
      // One mask: this frame's march ran before the sun draws (TraceBefore). Its light is kept for the next one's, before any bounce is added.
      const bool traced = (objects.before_frame == runtime.frame);
      runtime.share_refusal.missed = (traced ? 0u : runtime.share_refusal.missed + 1u);
      {
        internal::SunDrawPasses passes(native, sun_draw, objects);
        const D3D11_VIEWPORT trace_viewport = internal::TraceViewport(passes.viewports[0], scale);
        copy_light(trace_viewport);
        native->RSSetViewports(1, &trace_viewport);
        passes.inputs[internal::LIGHT_VIEW] = objects.light_copy_srv.Get();
        passes.inputs[internal::FRAMES_VIEW] = material_id::Stencil(device.Get(), passes.gbuffer.back());  // the skin (BOUNCE_DIFFUSE_RULE)
        passes.Draw("light_bounce_keep", std::array{objects.kept_light.rtv.Get()}, objects.keep.Get());
      }
      objects.kept_frame = runtime.frame;
      if (!traced || objects.march_again) {
        // The bounce of a frame without the last one's light (the first, a camera cut, a new size), or of the test arm: by this frame's own.
        if (!traced) {
          runtime.settings.history = 0.f;
          runtime.settings.checkerboard = 0.f;
          runtime.settings.bounces = 0.f;
        }
        runtime.settings.light_known = 1.f;
        internal::March(native, sun_draw, (traced ? std::exchange(objects.before_motion, {}) : own_motion),
                        {.again = traced, .last = true, .denoise = runtime.open_denoise}, &runtime.settings, &objects);
        objects.march_again = false;
      }
    }
#endif
    if (sun_draw.standard && objects.traced_frame != runtime.frame) {
      ComPtr<ID3D11VertexShader> game_vertex_shader;
      native->VSGetShader(game_vertex_shader.GetAddressOf(), nullptr, nullptr);
      ComPtr<ID3D11InputLayout> game_layout;
      native->IAGetInputLayout(game_layout.GetAddressOf());
      D3D11_PRIMITIVE_TOPOLOGY game_topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
      native->IAGetPrimitiveTopology(&game_topology);
      std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> game_viewports = {};
      UINT game_viewport_count = static_cast<UINT>(game_viewports.size());
      native->RSGetViewports(&game_viewport_count, game_viewports.data());
      ComPtr<ID3D11RasterizerState> game_rasterizer;
      native->RSGetState(game_rasterizer.GetAddressOf());
      ComPtr<ID3D11DepthStencilState> game_depth_state;
      UINT game_stencil_reference = 0;
      native->OMGetDepthStencilState(game_depth_state.GetAddressOf(), &game_stencil_reference);

      const D3D11_VIEWPORT& game_viewport = game_viewports[0];
      const D3D11_VIEWPORT trace_viewport = internal::TraceViewport(game_viewport, scale);
      copy_light(trace_viewport);
      // The view's part of the prepared textures (all of them at 100%; the top-left with the DLSS render scale).
      D3D11_TEXTURE2D_DESC prepared_desc = {};
      objects.prepared_light.texture->GetDesc(&prepared_desc);
      runtime.settings.region_width = trace_viewport.Width;
      runtime.settings.region_height = trace_viewport.Height;
      runtime.settings.level0_width = static_cast<float>(prepared_desc.Width);
      // From clip space (y up) to render pixels (y down), as the view is drawn.
      runtime.settings.jitter_change_x = own_motion.jitter_change[0] * 0.5f * game_viewport.Width;
      runtime.settings.jitter_change_y = own_motion.jitter_change[1] * -0.5f * game_viewport.Height;
      runtime.settings.jitter_delta =
          std::max(std::abs(runtime.settings.jitter_change_x), std::abs(runtime.settings.jitter_change_y)) / static_cast<float>(scale);
      // Directional Light Bounce's block normal only for the screen-space trace: predicted by the last trace, as this one's
      // is known only after the prepare. Not by the rays' hook: it stays installed with the rays off. The frame of a change
      // has the other normal once.
      const internal::RayTracedTrace ray_traced = internal::ray_traced_trace.load(std::memory_order_relaxed);
      runtime.settings.directional = ((objects.directional && !objects.traced_rays) ? 1.f : 0.f);
      upload("bounce.constants_prepare");
      native->OMSetBlendState(objects.replace_blend.Get(), nullptr, 0xFFFFFFFF);
      native->OMSetDepthStencilState(objects.no_depth.Get(), 0);
      native->RSSetState(objects.rasterizer.Get());
      native->RSSetViewports(1, &trace_viewport);
      native->IASetInputLayout(nullptr);
      native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      native->VSSetShader(objects.full_screen.Get(), nullptr, 0);

      // The prepare: the light copy and the G-buffer (and the last trace's output) into the prepared light and geometry.
      inputs[internal::LIGHT_VIEW] = objects.light_copy_srv.Get();
      inputs[internal::HISTORY_VIEW] = objects.history[objects.history_index].srv.Get();
#if defined(RENODX_NRD_D3D11)
      if (nrd) {
        inputs[internal::HISTORY_VIEW] = objects.nrd->Texels();
      }
#endif
#if defined(RENODX_TW_TRACED_GI_FORM) || defined(RENODX_TW_SKIN_STENCIL)
      native->OMSetRenderTargets(0, nullptr, nullptr);  // the game's depth-stencil texture among them
      inputs[internal::FRAMES_VIEW] = material_id::Stencil(device.Get(), gbuffer.back());
#endif
      native->PSSetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, inputs.data());
      BoundSlots<ID3D11ShaderResourceView, internal::OWN_MOTION_VIEW_COUNT> game_own_motion_views;
      if (internal::OWN_MOTION_BUILT) {
        native->PSGetShaderResources(internal::OWN_MOTION_SLOT, internal::OWN_MOTION_VIEW_COUNT, game_own_motion_views.data());
        ID3D11ShaderResourceView* last_surfaces = objects.history_surfaces[objects.history_index].srv.Get();
#if defined(RENODX_NRD_D3D11)
        if (nrd) {
          last_surfaces = objects.nrd->Surfaces();
        }
#endif
        const std::array<ID3D11ShaderResourceView*, internal::OWN_MOTION_VIEW_COUNT> views = {
            last_surfaces, own_motion.views[0].Get(), own_motion.views[1].Get(), own_motion.views[2].Get(), inputs[internal::FRAMES_VIEW]};
        native->PSSetShaderResources(internal::OWN_MOTION_SLOT, internal::OWN_MOTION_VIEW_COUNT, views.data());
      }
      inputs[internal::FRAMES_VIEW] = nullptr;
      ID3D11RenderTargetView* prepared[] = {objects.prepared_light.level_rtvs[0].Get(),
                                            objects.prepared_geometry.level_rtvs[0].Get()};
      native->OMSetRenderTargets(2, prepared, nullptr);
      const ComPtr<ID3D11PixelShader>& prepare = (msaa ? objects.prepare_msaa : objects.prepare);
      native->PSSetShader(prepare.Get(), nullptr, 0);
      {
        const pass_timing::OwnPass mark(native,
                                        msaa ? (sh ? "light_bounce_prepare_ms_sh" : "light_bounce_prepare_ms")
                                             : (sh ? "light_bounce_prepare_sh" : "light_bounce_prepare"),
                                        pass_timing::Stage::PIXEL);
        native->Draw(3, 0);
      }

      // The trace through rays when ray tracing has it, or their last bounce kept (TraceLightBounce; the prepared
      // textures no longer targets: it reads their first level).
      native->OMSetRenderTargets(0, nullptr, nullptr);
      ComPtr<ID3D11ShaderResourceView> sky;
      if (sun_draw.sky_slot != UINT_MAX) {
        native->PSGetShaderResources(sun_draw.sky_slot, 1, sky.GetAddressOf());
      }
      // In: the history holds this caller's traces since its targets were made, and of this camera (after a cut the last frame's
      // bounce is the old view's); out: this frame shows its last frame's bounce (TraceLightBounce `held`).
      // Under this module's lock (the passes after it use the objects a device's end would clear): rt_core's is taken
      // inside it, never the other way round.
      bool held = (objects.traced_frame != UINT64_MAX && !camera_cut::frame_cut.load(std::memory_order_relaxed));
      const bool last_rays = objects.traced_rays;
      const bool rays = !nrd && ray_traced != nullptr
                        && ray_traced(native, objects.prepared_light.texture.Get(), static_cast<UINT>(trace_viewport.Width),
                                      static_cast<UINT>(trace_viewport.Height), scale, objects.traced.texture.Get(),
                                      objects.traced_rays, &held,
                                      {.depth_stencil = game_depth.Get(), .channels = {gbuffer[0], gbuffer[1], gbuffer[2]},
                                       .sky = sky.Get(), .strength = runtime.settings.strength,
                                       .history_frames = runtime.history_share / (1.f - runtime.history_share),
                                       .forgets_rays = dlaa_bridge::bridge.nrd_bounce});  // its history is 0 at each change below, then
      objects.traced_rays = rays;
      const internal::ResolvedBounce resolved_bounce = internal::resolved_bounce.load(std::memory_order_relaxed);
      const bool was_resolved = objects.resolved_bounce != nullptr;
      objects.resolved_bounce = (rays && resolved_bounce != nullptr) ? resolved_bounce() : nullptr;
      if (was_resolved && !objects.resolved_bounce && !nrd) {
        // The passes below stood still while the ray tracing resolved its bounce: their history is of that time. The short one, the normals and
        // Directional Light Bounce's with it: each is read only where one of these texels holds a distance.
        constexpr float NOTHING[4] = {0.f, 0.f, 0.f, 0.f};
        for (const frame_history::Target* target : {&objects.history[0], &objects.history[1], &objects.history_frames[0], &objects.history_frames[1]}) {
          if (target->rtv) {
            native->ClearRenderTargetView(target->rtv.Get(), NOTHING);
          }
        }
      }
      if (rays && held) {
        objects.held_frame = runtime.frame;
        objects.held_texel_centre = objects.texel_centre;
        objects.held_sh = objects.sh_traced;
        objects.held_rays = last_rays;
        shows_held = true;
      }
      // The apply weighs the texels where this trace took them: the rays' at their block's centre pixel (scale / 2 off the
      // top-left the screen-space trace's sit at: weighed there, their light, torches' too, came out that far toward the
      // top-left; at a crack, light from its lit side onto the dark one).
      objects.texel_centre = rays ? static_cast<float>(scale / 2) : 0.f;
      if (objects.resolved_bounce) {
        objects.texel_centre = -objects.texel_centre;
      }
      if (nrd) {
        // Resolved below, at every render pixel. Not minus its texels' place: that is 0, and -0 is not below 0 (light_bounce_apply.hlsli).
        objects.texel_centre = -1.f;
      }
      runtime.settings.texel_centre = objects.texel_centre;
      // Directional Light Bounce: the screen-space trace's (the rays' have none: the bounce as without it).
      objects.sh_traced = objects.directional && !rays;
      runtime.settings.directional = (objects.sh_traced ? 1.f : 0.f);
      // NRD's bounce at a texel a render pixel is finished: no second average over frames behind it [NV: NRD-Sample
      // Composition.cs.hlsl:74, one load of the denoised light]. Below Full without its SH mode the resolve stays: the texels are
      // coarser than the pixels.
      if (rays && scale == 1 && dlaa_bridge::bridge.nrd_bounce) {
        runtime.settings.history = 0.f;
      }
      // The screen-space trace in place of rays that missed, and the rays back after it, with NRD at any scale: the history is the other's
      // bounce. The rays' has the paths' sky in it (at Full the torches too), which the game lights itself in the stand-in's frame (rt_core
      // TraceLightBounce); the stand-in's has none, and NRD's needs no average behind it. Or the paths' sky begins in this bounce (held: the
      // game's goes out at the next present), and the history has none yet. Nothing of it, as after a camera cut
      // [NV: NRDSettings.h AccumulationMode::RESTART]. Update sets them again at the present.
      if ((last_rays != rays || shows_held) && dlaa_bridge::bridge.nrd_bounce) {
        runtime.settings.history = 0.f;
        runtime.settings.checkerboard = 0.f;
      }
      if (internal::SHORT_HISTORY_BUILT && !objects.resolved_bounce && runtime.settings.history > 0.f && !internal::HasShortHistory(native, &objects)) {
        runtime.settings.checkerboard = 0.f;
        runtime.settings.history = 0.f;
      }
      upload("bounce.constants_trace");
      // Else the prepared light and geometry's levels, each from the one above (that level only, at t46-t47): Attila 64's trace takes
      // the planes' in the geometry's place, drawn first (its samples' patches lie on them, light_bounce_trace.hlsli).
      const bool wants_planes = internal::PLANES_BUILT && !rays;
      // Their texture from the first frame that draws them (84 MB at 3840 x 2160: none while the rays trace the bounce); without memory
      // for it the G-buffer's own geometry.
      if (wants_planes && !objects.prepared_planes.texture && !objects.planes_again.Waits(runtime.frame)
          && !internal::MakePrepared(device.Get(), prepared_desc.Width, prepared_desc.Height, objects.prepared_levels, DXGI_FORMAT_R32G32_UINT,
                                     &objects.prepared_planes)
          && objects.planes_again.Failed(runtime.frame)) {
        renodx::utils::log::w("[Total War] Light Bounce: could not create its samples' planes: the G-buffer's normals until it can.");
      }
      const bool by_planes = wants_planes && objects.prepared_planes.texture;
      const internal::PreparedTarget& sampled_geometry = (by_planes ? objects.prepared_planes : objects.prepared_geometry);
      if (by_planes) {
        const pass_timing::OwnPass mark(native, msaa ? "light_bounce_planes_ms" : "light_bounce_planes", pass_timing::Stage::PIXEL);
        ID3D11RenderTargetView* planes_target = objects.prepared_planes.level_rtvs[0].Get();
        native->OMSetRenderTargets(1, &planes_target, nullptr);
#if defined(RENODX_TW_TRACED_GI_FORM)
        // Which surfaces are lit alike from both sides (marked for this pass: Update).
        ID3D11ShaderResourceView* const stencil = material_id::Stencil(device.Get(), gbuffer.back(), msaa);
        native->PSSetShaderResources(internal::VIEWS_SLOT + internal::FRAMES_VIEW, 1, &stencil);
#endif
        const ComPtr<ID3D11PixelShader>& planes = (msaa ? objects.planes_msaa : objects.planes);
        native->PSSetShader(planes.Get(), nullptr, 0);
        native->Draw(3, 0);
      }
      if (!rays) {
        const pass_timing::OwnPass mark(native, "light_bounce_levels", pass_timing::Stage::PIXEL);
        native->PSSetShader(objects.levels.Get(), nullptr, 0);
        for (UINT level = 1; level < objects.prepared_levels; ++level) {
          ID3D11RenderTargetView* level_targets[] = {objects.prepared_light.level_rtvs[level].Get(),
                                                     sampled_geometry.level_rtvs[level].Get()};
          native->OMSetRenderTargets(2, level_targets, nullptr);
          ID3D11ShaderResourceView* above[] = {objects.prepared_light.level_srvs[level - 1].Get(),
                                               sampled_geometry.level_srvs[level - 1].Get()};
          native->PSSetShaderResources(internal::VIEWS_SLOT + internal::PREPARED_VIEW, 2, above);
          const D3D11_VIEWPORT level_viewport = internal::LevelViewport(trace_viewport, prepared_desc, level);
          native->RSSetViewports(1, &level_viewport);
          native->Draw(3, 0);
        }
        native->RSSetViewports(1, &trace_viewport);
      }

#if defined(RENODX_NRD_D3D11)
      if (nrd) {
        inputs[internal::LIGHT_VIEW] = nullptr;
        inputs[internal::HISTORY_VIEW] = nullptr;
        inputs[internal::PREPARED_VIEW] = objects.prepared_light.srv.Get();
        inputs[internal::PREPARED_VIEW + 1] = sampled_geometry.srv.Get();
        inputs[internal::RECEIVER_VIEW] = objects.prepared_geometry.srv.Get();
        const std::array<ID3D11RenderTargetView*, 2> targets = objects.nrd->Targets();
        {
          const pass_timing::OwnPass mark(native, "light_bounce_nrd_trace", pass_timing::Stage::PIXEL);
          native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
          native->PSSetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, inputs.data());
          native->PSSetShader(objects.nrd->Trace(), nullptr, 0);
          native->Draw(3, 0);
        }
        native->OMSetRenderTargets(0, nullptr, nullptr);
        inputs[internal::RECEIVER_VIEW] = nullptr;
        // Its last pass writes the surfaces the prepare read.
        ID3D11ShaderResourceView* const no_view = nullptr;
        native->PSSetShaderResources(internal::OWN_MOTION_SLOT, 1, &no_view);
        std::string error;
        objects.nrd->Draw(native,
                          {
                              .gbuffer = {gbuffer[0], gbuffer[1], gbuffer[2], gbuffer[3]},
                              .geometry = objects.prepared_geometry.srv.Get(),
                              .stencil = material_id::Stencil(device.Get(), gbuffer.back()),
                              .motion = {motion.redrawn.Get(), motion.drawn_motion.Get(), motion.drawn_depth.Get()},
                              .motion_depth = motion.depth_change,
                              .camera = camera.Get(),
                              .constants = objects.constants.Get(),
                              .cameras = (history.cameras ? &*history.cameras : nullptr),
                              .index = static_cast<uint32_t>(history.frame),
                              .restart = camera_cut::frame_cut.load(std::memory_order_relaxed),
                              .msaa = msaa,
                              // A cut or a gap takes the last frames' light alone away (`bounces` 0 above): its own trace's is for the next frame.
                              .texels = runtime.settings.bounces > 0.f || gap || camera_cut::frame_cut.load(std::memory_order_relaxed),
                              .units_per_metre = runtime.settings.units_per_metre,
                          },
                          &error);
        if (!error.empty()) {
          objects.nrd_failed = true;
          renodx::utils::log::w("[Total War] Light Bounce: ", error, ": the built-in denoiser.");
        }
        objects.resolved_bounce = objects.nrd->Resolved();
      }
#endif

      // The rays' bounce resolved at the render pixels already, or NRD's: none of the passes below, the history as it stood.
      if (!objects.resolved_bounce) {
        // The screen-space trace (the last history at t41 for Checkerboard), the resolve into the other history and its frame counts
        // (this frame's trace at t40, the last history at t41, its counts at t48), with the Denoiser its output smoothed
        // (at t40) into the denoised target. The last pass' targets off first and this one's on last, so no texture is bound as both. Directional
        // Light Bounce's targets beside each (their SV_Target after the pass' own; none while it is off: those slots
        // unbound) and views at t56-t59.
        // Each pass a Time Each Pass line (`name`: its shader's).
        std::array<ID3D11ShaderResourceView*, internal::FAST_SH_VIEW_COUNT> fast_sh_inputs = {};
        BoundSlots<ID3D11ShaderResourceView, internal::FAST_SH_VIEW_COUNT> game_fast_sh_views;
        if (internal::SHORT_HISTORY_BUILT && objects.directional) {
          native->PSGetShaderResources(internal::FAST_SH_VIEWS_SLOT, internal::FAST_SH_VIEW_COUNT, game_fast_sh_views.data());
        }
        const auto pass = [&](const char* name, std::initializer_list<const frame_history::Target*> targets, ID3D11PixelShader* shader) {
          const pass_timing::OwnPass mark(native, name, pass_timing::Stage::PIXEL);
          std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> rtvs = {};
          UINT count = 0;
          for (const frame_history::Target* target : targets) {
            rtvs[count++] = (target != nullptr ? target->rtv.Get() : nullptr);
          }
          native->OMSetRenderTargets(0, nullptr, nullptr);
          native->PSSetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, inputs.data());
          if (objects.directional) {
            native->PSSetShaderResources(internal::SH_VIEWS_SLOT, internal::SH_VIEW_COUNT, sh_inputs.data());
            if (internal::SHORT_HISTORY_BUILT) {
              native->PSSetShaderResources(internal::FAST_SH_VIEWS_SLOT, internal::FAST_SH_VIEW_COUNT, fast_sh_inputs.data());
            }
          }
          native->OMSetRenderTargets(count, rtvs.data(), nullptr);
          native->PSSetShader(shader, nullptr, 0);
          native->Draw(3, 0);
        };
        const size_t previous_index = objects.history_index;
        objects.history_index ^= 1;
        const internal::ShTargets& previous_sh = objects.history_sh[previous_index];
        const internal::ShTargets& resolved_sh = objects.history_sh[objects.history_index];
        inputs[internal::LIGHT_VIEW] = nullptr;
        inputs[internal::HISTORY_VIEW] = objects.history[previous_index].srv.Get();
        inputs[internal::PREPARED_VIEW] = objects.prepared_light.srv.Get();
        inputs[internal::PREPARED_VIEW + 1] = objects.prepared_geometry.srv.Get();
        sh_inputs = {nullptr, nullptr, previous_sh.direction.srv.Get(), previous_sh.zonal.srv.Get()};
        if (!rays) {
          if (internal::PLANES_BUILT) {
            inputs[internal::PREPARED_VIEW + 1] = sampled_geometry.srv.Get();
            inputs[internal::RECEIVER_VIEW] = objects.prepared_geometry.srv.Get();
          }
          pass(sh ? "light_bounce_trace_sh" : "light_bounce_trace", {&objects.traced, &objects.traced_sh.direction, &objects.traced_sh.zonal},
               objects.trace.Get());
          inputs[internal::PREPARED_VIEW + 1] = objects.prepared_geometry.srv.Get();
        }
        // Under Ray Reconstruction the resolve keeps no history (Update) and passes the trace on: it stays, as a held frame
        // shows the history before it, which the rays' next trace into `traced` would write over. The denoiser is off
        // under RR (Update).
        inputs[internal::LIGHT_VIEW] = objects.traced.srv.Get();
        inputs[internal::FRAMES_VIEW] = objects.history_frames[previous_index].srv.Get();
        sh_inputs[0] = objects.traced_sh.direction.srv.Get();
        sh_inputs[1] = objects.traced_sh.zonal.srv.Get();
        if (internal::SHORT_HISTORY_BUILT && runtime.settings.history > 0.f) {
          inputs[internal::FRAMES_VIEW] = objects.fast_kept.srv.Get();
          sh_inputs[2] = objects.fast_kept_sh.direction.srv.Get();
          sh_inputs[3] = objects.fast_kept_sh.zonal.srv.Get();
          pass(sh ? "light_bounce_fast_sh" : "light_bounce_fast", {&objects.fast_now, &objects.fast_now_sh.direction, &objects.fast_now_sh.zonal},
               objects.fast.Get());
          inputs[internal::FRAMES_VIEW] = objects.fast_now.srv.Get();
          sh_inputs[2] = previous_sh.direction.srv.Get();
          sh_inputs[3] = previous_sh.zonal.srv.Get();
          fast_sh_inputs = {objects.fast_now_sh.direction.srv.Get(), objects.fast_now_sh.zonal.srv.Get()};
        }
        pass(sh ? "light_bounce_resolve_sh" : "light_bounce_resolve",
             {&objects.history[objects.history_index], (internal::SHORT_HISTORY_BUILT ? &objects.fast_kept : &objects.history_frames[objects.history_index]),
              &resolved_sh.direction, &resolved_sh.zonal, &objects.history_surfaces[objects.history_index], nullptr, &objects.fast_kept_sh.direction,
              &objects.fast_kept_sh.zonal},
             objects.resolve.Get());
        inputs[internal::FRAMES_VIEW] = nullptr;
        fast_sh_inputs = {};
        // Shown: the history before this resolve, under its constants (the denoiser smooths that one again).
        if (shows_held) {
          runtime.settings.texel_centre = objects.held_texel_centre;
          runtime.settings.directional = (objects.held_sh ? 1.f : 0.f);
          upload("bounce.constants_held");
        }
        // The Denoiser's target from the first frame that draws it (63 MB at 3840 x 2160): Ray Reconstruction and NRD never do.
        if (internal::DenoiserSmooths() && !objects.denoised.srv && !objects.denoised_again.Waits(runtime.frame)) {
          if (frame_history::MakeTarget(device.Get(), prepared_desc.Width, prepared_desc.Height, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.denoised)) {
            constexpr float NOTHING[4] = {0.f, 0.f, 0.f, 0.f};
            native->ClearRenderTargetView(objects.denoised.rtv.Get(), NOTHING);
          } else {
            objects.denoised = {};
            if (objects.denoised_again.Failed(runtime.frame)) {
              renodx::utils::log::w("[Total War] Light Bounce: could not create the Denoiser's target: off until it can.");
            }
          }
        }
        if (internal::DenoiserSmooths() && objects.denoised.srv) {
          inputs[internal::LIGHT_VIEW] = objects.history[shows_held ? previous_index : objects.history_index].srv.Get();
          inputs[internal::HISTORY_VIEW] = nullptr;
          const internal::ShTargets& smoothed_sh = (shows_held ? previous_sh : resolved_sh);
          sh_inputs = {smoothed_sh.direction.srv.Get(), smoothed_sh.zonal.srv.Get(), nullptr, nullptr};
          pass(sh ? "light_bounce_denoise_sh" : "light_bounce_denoise", {&objects.denoised, &objects.denoised_sh.direction, &objects.denoised_sh.zonal},
               objects.denoise.Get());
        }
        if (internal::SHORT_HISTORY_BUILT && objects.directional) {
          native->PSSetShaderResources(internal::FAST_SH_VIEWS_SLOT, internal::FAST_SH_VIEW_COUNT, game_fast_sh_views.data());
        }
      }

      // This frame's camera for the next trace.
      if (constants[internal::CAMERA_CONSTANTS] != nullptr) {
        frame_history::KeepCamera(device.Get(), native, constants[internal::CAMERA_CONSTANTS],
                                  std::addressof(objects.previous_camera));
      }

      // Before the game's depth-stencil buffer is a target again: the stencil among them.
      if (internal::OWN_MOTION_BUILT) {
        native->PSSetShaderResources(internal::OWN_MOTION_SLOT, internal::OWN_MOTION_VIEW_COUNT, game_own_motion_views.data());
      }
      native->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
      native->IASetInputLayout(game_layout.Get());
      native->IASetPrimitiveTopology(game_topology);
      native->RSSetViewports(game_viewport_count, game_viewports.data());
      native->RSSetState(game_rasterizer.Get());
      native->OMSetDepthStencilState(game_depth_state.Get(), game_stencil_reference);
      native->OMSetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(),
                                 game_depth.Get());
      objects.traced_frame = runtime.frame;
    }
    ComPtr<ID3D11ShaderResourceView> game_overlay_view;
    ComPtr<ID3D11SamplerState> game_overlay_sampler;
    ComPtr<ID3D11Buffer> game_overlay_constants;
    if (overlay.view) {
      native->PSGetShaderResources(internal::OVERLAY_VIEW_SLOT, 1, game_overlay_view.GetAddressOf());
      native->PSGetSamplers(internal::OVERLAY_SAMPLER_SLOT, 1, game_overlay_sampler.GetAddressOf());
      native->PSGetConstantBuffers(internal::OVERLAY_CONSTANTS_SLOT, 1, game_overlay_constants.GetAddressOf());
      native->PSSetShaderResources(internal::OVERLAY_VIEW_SLOT, 1, overlay.view.GetAddressOf());
      native->PSSetSamplers(internal::OVERLAY_SAMPLER_SLOT, 1, overlay.sampler.GetAddressOf());
      native->PSSetConstantBuffers(internal::OVERLAY_CONSTANTS_SLOT, 1, overlay.constants.GetAddressOf());
    }
#if defined(RENODX_TW_TRACED_GI_FORM)
    // The apply: the game's draw again (its pixels), added to the light buffer; a run's comes with its composite.
    if (!joined) {
      const internal::ShownBounce shown = internal::Shown();
      inputs[internal::LIGHT_VIEW] = nullptr;
      inputs[internal::HISTORY_VIEW] = shown.bounce;
      inputs[internal::PREPARED_VIEW] = nullptr;
      inputs[internal::PREPARED_VIEW + 1] = shown.geometry;
      native->PSSetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, inputs.data());
      if (objects.directional) {
        sh_inputs = {shown.sh[0], shown.sh[1], nullptr, nullptr};
        native->PSSetShaderResources(internal::SH_VIEWS_SLOT, internal::SH_VIEW_COUNT, sh_inputs.data());
      }
      native->OMSetBlendState(objects.add_blend.Get(), nullptr, 0xFFFFFFFF);
      const char* name = nullptr;
      if (msaa && runtime.apply_per_pixel) {
        name = (sh ? "light_bounce_apply_ms_pixel_sh" : "light_bounce_apply_ms_pixel");
        native->PSSetShader(objects.apply_msaa_pixel.Get(), nullptr, 0);
      } else if (msaa) {
        name = (sh ? "light_bounce_apply_ms_sh" : "light_bounce_apply_ms");
        native->PSSetShader(objects.apply_msaa.Get(), nullptr, 0);
      } else if (shown.direct) {
        name = (sh ? "light_bounce_apply_sh_direct" : "light_bounce_apply_direct");
        native->PSSetShader(objects.apply_direct.Get(), nullptr, 0);
      } else {
        name = (sh ? "light_bounce_apply_sh" : "light_bounce_apply");
        native->PSSetShader(objects.apply.Get(), nullptr, 0);
      }
      const pass_timing::OwnPass mark(native, name, pass_timing::Stage::PIXEL);
      frame_history::DrawAgain(native, command.arguments);
    }
#else
    // The apply: the game's draw again (its pixels), added to the light buffer (the denoised bounce with the Denoiser).
    inputs[internal::LIGHT_VIEW] = nullptr;
    // The denoised bounce, but not while the last trace was a held frame's and not this frame's (the frame after it
    // before its trace, or later ones with no standard draw since): `denoised` holds the held bounce smoothed again,
    // the resolve's output is the last trace's own.
    const bool smoothed = internal::DenoiserSmooths() && objects.denoised.srv
                          && !(objects.traced_frame == objects.held_frame && objects.traced_frame != runtime.frame);
    const size_t shown_index = (shows_held ? (objects.history_index ^ 1) : objects.history_index);
    inputs[internal::HISTORY_VIEW] = objects.resolved_bounce ? objects.resolved_bounce.Get()
                                                             : (smoothed ? objects.denoised.srv.Get() : objects.history[shown_index].srv.Get());
    inputs[internal::PREPARED_VIEW] = nullptr;
    // Directional Light Bounce: the texels' trace normals (light_bounce_apply.hlsli).
    const bool shown_sh = (shows_held ? objects.held_sh : objects.sh_traced);
    inputs[internal::PREPARED_VIEW + 1] = (shown_sh ? objects.prepared_geometry.srv.Get() : nullptr);
    native->PSSetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, inputs.data());
    if (objects.directional) {
      const internal::ShTargets& bounce_sh = (smoothed ? objects.denoised_sh : objects.history_sh[shown_index]);
      sh_inputs = {bounce_sh.direction.srv.Get(), bounce_sh.zonal.srv.Get(), nullptr, nullptr};
      native->PSSetShaderResources(internal::SH_VIEWS_SLOT, internal::SH_VIEW_COUNT, sh_inputs.data());
    }
    native->OMSetBlendState(objects.add_blend.Get(), nullptr, 0xFFFFFFFF);
    const ComPtr<ID3D11PixelShader>& apply =
        (msaa ? (runtime.apply_per_pixel ? objects.apply_msaa_pixel : objects.apply_msaa) : objects.apply);
    native->PSSetShader(apply.Get(), nullptr, 0);
    {
      constexpr std::array<std::array<const char*, 2>, 3> APPLY_NAMES = {{{"light_bounce_apply", "light_bounce_apply_sh"},
                                                                          {"light_bounce_apply_ms", "light_bounce_apply_ms_sh"},
                                                                          {"light_bounce_apply_ms_pixel", "light_bounce_apply_ms_pixel_sh"}}};
      const pass_timing::OwnPass mark(native, APPLY_NAMES[msaa ? (runtime.apply_per_pixel ? 2 : 1) : 0][sh ? 1 : 0], pass_timing::Stage::PIXEL);
      frame_history::DrawAgain(native, command.arguments);
    }
#endif
#if __has_include(<embed/light_bounce_step.h>)
    if (internal::step_readout && !runtime.step_done) {
      ComPtr<ID3D11Texture2D>& step_copy = objects.step_copies[runtime.frame & 1];
      const UINT tiles_wide = (light_desc.Width + internal::STEP_TILE - 1) / internal::STEP_TILE;
      const UINT tiles_high = (light_desc.Height + internal::STEP_TILE - 1) / internal::STEP_TILE;
      if (!objects.step_sums) {
        const D3D11_TEXTURE2D_DESC sums = {.Width = tiles_wide, .Height = tiles_high, .MipLevels = 1, .ArraySize = 1,
                                           .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                           .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
        if (FAILED(device->CreateTexture2D(&sums, nullptr, objects.step_sums.GetAddressOf()))
            || FAILED(device->CreateComputeShader(__light_bounce_step.data(), __light_bounce_step.size(), nullptr,
                                                  objects.step_reduce.GetAddressOf()))) {
          objects.step_sums.Reset();
        }
      }
      if (objects.step_sums && !step_copy) {
        D3D11_TEXTURE2D_DESC staging = {};
        objects.step_sums->GetDesc(&staging);
        staging.Usage = D3D11_USAGE_STAGING;
        staging.BindFlags = 0;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        device->CreateTexture2D(&staging, nullptr, step_copy.GetAddressOf());
      }
      // Each frame's views (test only): the light's, read where the game left it, and the sums'.
      ComPtr<ID3D11ShaderResourceView> light_read;
      ComPtr<ID3D11UnorderedAccessView> sums_write;
      const D3D11_SHADER_RESOURCE_VIEW_DESC light_read_desc = {.Format = light_view.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                               .Texture2D = {.MipLevels = 1}};
      if (msaa || !step_copy
          || FAILED(device->CreateShaderResourceView(light_texture.Get(), &light_read_desc, light_read.GetAddressOf()))
          || FAILED(device->CreateUnorderedAccessView(objects.step_sums.Get(), nullptr, sums_write.GetAddressOf()))) {
        renodx::utils::log::w("[Total War] Light Bounce step: no readout (", light_desc.SampleDesc.Count, " samples, bind flags ",
                              light_desc.BindFlags, ", format ", static_cast<int>(light_view.Format), ", its objects ",
                              (step_copy ? "made" : "not made"), ").");
        runtime.step_done = true;
      } else {
        // The light is the game's target: off the output stage while the compute stage reads it, then back.
        ComPtr<ID3D11ComputeShader> game_compute;
        native->CSGetShader(game_compute.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11ShaderResourceView> game_compute_view;
        native->CSGetShaderResources(0, 1, game_compute_view.GetAddressOf());
        ComPtr<ID3D11UnorderedAccessView> game_compute_write;
        native->CSGetUnorderedAccessViews(0, 1, game_compute_write.GetAddressOf());
        native->OMSetRenderTargets(0, nullptr, nullptr);
        native->CSSetShader(objects.step_reduce.Get(), nullptr, 0);
        native->CSSetShaderResources(0, 1, light_read.GetAddressOf());
        native->CSSetUnorderedAccessViews(0, 1, sums_write.GetAddressOf(), nullptr);
        native->Dispatch(tiles_wide, tiles_high, 1);
        native->CSSetShader(game_compute.Get(), nullptr, 0);
        native->CSSetShaderResources(0, 1, game_compute_view.GetAddressOf());
        native->CSSetUnorderedAccessViews(0, 1, game_compute_write.GetAddressOf(), nullptr);
        native->OMSetRenderTargets(static_cast<UINT>(game_target_pointers.size()), game_target_pointers.data(), game_depth.Get());
        // Its step logged at the first dispatch since the sums were made (a refused readout logs "no readout" alone).
        if (objects.step_copied == std::array{UINT64_MAX, UINT64_MAX}) {
          renodx::utils::log::i(std::format("[Total War] Light Bounce step: the mean of {} x {} texels (format {}) from {} x {}"
                                            " tiles' 32-bit sums added in double: step {:.3g} x the mean.",
                                            light_desc.Width, light_desc.Height, static_cast<int>(light_view.Format),
                                            tiles_wide, tiles_high, internal::STEP_RELATIVE));
        }
        native->CopyResource(step_copy.Get(), objects.step_sums.Get());
        objects.step_copied[runtime.frame & 1] = runtime.frame;
      }
    }
#endif

    native->PSSetShader(game_shader.Get(), nullptr, 0);
    native->PSSetShaderResources(internal::VIEWS_SLOT, internal::VIEW_COUNT, game_views.data());
    if (objects.directional) {
      native->PSSetShaderResources(internal::SH_VIEWS_SLOT, internal::SH_VIEW_COUNT, game_sh_views.data());
    }
    native->PSSetConstantBuffers(internal::CONSTANTS_SLOT, internal::CONSTANTS_COUNT, game_constants.data());
    if (overlay.view) {
      native->PSSetShaderResources(internal::OVERLAY_VIEW_SLOT, 1, game_overlay_view.GetAddressOf());
      native->PSSetSamplers(internal::OVERLAY_SAMPLER_SLOT, 1, game_overlay_sampler.GetAddressOf());
      native->PSSetConstantBuffers(internal::OVERLAY_CONSTANTS_SLOT, 1, game_overlay_constants.GetAddressOf());
    }
    native->OMSetBlendState(game_blend.Get(), game_blend_factor.data(), game_sample_mask);
    return {.bypass = true};
  }
};

// Every present: the sliders and the main view's size (the display's; not looked up while no march asks it).
inline void Update(reshade::api::swapchain* swapchain, const Sliders& sliders) {
  reshade::api::resource_desc display = {};
  bool diffuse_light = false;
  bool main_view_asked = sliders.strength > 0.f;
#if defined(RENODX_TW_TRACED_GI_FORM)
  main_view_asked = main_view_asked || internal::one_mask >= 3;  // GT-VBAO's own march, the Light Bounce off
#endif
  if (main_view_asked) {
    display = swapchain->get_device()->get_resource_desc(swapchain->get_current_back_buffer());
  }
  if (sliders.strength > 0.f) {
    // R-687's diffuse light, for ATN's A/B before any row: RENODX_TW_BOUNCE_DIFFUSE=1, read every present while the
    // Light Bounce is on, so the test hooks' env.RENODX_TW_BOUNCE_DIFFUSE switches it within one run.
    std::array<char, 2> diffuse_switch = {};
    diffuse_light = GetEnvironmentVariableA("RENODX_TW_BOUNCE_DIFFUSE", diffuse_switch.data(),
                                            static_cast<DWORD>(diffuse_switch.size())) == 1
                    && diffuse_switch[0] == '1';
  }
  const bool temporal = (sliders.temporal != 0.f);
  // Under Ray Reconstruction none of our history (and so no Checkerboard, which keeps half the texels from it): RR takes
  // the raw bounce, its noise new each frame, and denoises it in its one pass [NV: DLSS-RR Integration Guide 3.5
  // Sampling and Noise: independent samples, no checkerboard rendering, RR "allows turning off other denoising passes"];
  // R-2015 measured raw against the 0.95 history under RR: raw better on still noise, bias and edges, the same in a pan
  // (ATN 12-18 Q11).
  const bool keeps_history = temporal && !dlaa_bridge::bridge.reconstructing;
  const std::unique_lock lock(internal::runtime.mutex);
#if defined(RENODX_TW_TRACED_GI_FORM)
  // A run the present ends, under the frame's own settings; then the light buffer's twin for the next frame, or back (also
  // with the Light Bounce off: the twin outlives its objects).
  if (const ComPtr<ID3D11DeviceContext> context = internal::runtime.run.context; context) {
    internal::EndRun(context.Get());
  }
  std::unique_lock seen_lock(internal::seen_light.mutex);
  ID3D11Texture2D* const light = std::exchange(internal::seen_light.light, nullptr);
  const ComPtr<ID3D11Device> light_device = std::exchange(internal::seen_light.device, nullptr);
  internal::twin_coming.store(false, std::memory_order_relaxed);
  seen_lock.unlock();
  // The game makes its textures anew for another anti-aliasing setting without a resize: what was asked for the old ones goes here. With
  // samples the twin goes too while the Light Bounce is off: the game's own blends cost less in its own format, and nothing else needs it.
  if (auto& twin = internal::runtime.twin; twin.texture
      && (!internal::CloneIsOn(twin.original, twin.texture.Get()) || (!twin.write && !(sliders.strength > 0.f)))) {
    internal::TakeTwinBack(true);
    twin = {};
    internal::refused_light.store(nullptr);
  } else if (twin.refused && internal::refused_light.load() == nullptr) {
    twin = {};
  } else {
    std::erase_if(twin.resolved, [](const internal::TwinPicture& picture) { return !internal::CloneIsOn(picture.original, picture.texture.Get()); });
  }
  if (internal::runtime.twin.texture && internal::alpha_reader.load(std::memory_order_relaxed) != nullptr) {
    internal::TakeTwinBack(true);
    renodx::utils::log::i("[Total War] Light Bounce: the light buffer is R11G11B10 again: the game made a blend that reads its alpha.");
  } else if (internal::runtime.twin.texture && !internal::runtime.twin.write && internal::light_copied.load(std::memory_order_relaxed)) {
    internal::TakeTwinBack(true);
    renodx::utils::log::i("[Total War] Light Bounce: the light buffer is R11G11B10 again: the game copies it.");
  } else if (light != nullptr && !(internal::runtime.twin.refused && internal::runtime.twin.original == light)
             && light_device && (sliders.strength > 0.f || light != internal::light_with_samples.load(std::memory_order_relaxed))) {
    ComPtr<ID3D11DeviceContext> context;
    light_device->GetImmediateContext(context.GetAddressOf());
    internal::SwitchTwin(context.Get(), light_device.Get(), light);
  }
  internal::light_copied.store(false, std::memory_order_relaxed);
  internal::takes_runs.store(internal::composite_form.load(std::memory_order_relaxed) == internal::FORM_COMPOSITE
                                 && sliders.strength > 0.f && internal::runtime.twin.write,
                             std::memory_order_relaxed);
#endif
  if (internal::SHORT_HISTORY_BUILT) {
    internal::runtime.history_clock.Tick(static_cast<uint32_t>(internal::runtime.frame),
                                         std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count());
    // At least 5 frames, so that the short history's 4 stay the fewer (light_bounce_fast.hlsli) [NV: NRDSettings.h: the fast history is shorter].
    const float frames = std::clamp(std::floor((internal::HISTORY_SECONDS * NrdFps(internal::runtime.history_clock.SmoothedMs())) + 0.5f), 5.f, 60.f);
    internal::runtime.history_share = frames / (frames + 1.f);
  }
  internal::runtime.settings = {
      .strength = sliders.strength,
      .radius = sliders.radius * sliders.units_per_metre,
      .thickness = sliders.thickness,
      .steps = 8.f * internal::PowerOfTwo(sliders.quality, 5.f),
      .slices = internal::PowerOfTwo(sliders.directions, 4.f),
      // Effects at Output Resolution: the render scale's steps of 2 off the divisor (the detail of 100%).
      .scale = internal::PowerOfTwo(sliders.resolution - frame_history::EffectSteps(), 3.f),
      .history = (keeps_history ? internal::runtime.history_share : 0.f),
      // White noise, new in each frame, for Ray Reconstruction, Temporal Smoothing off or not: BitmaskNoise is one pattern every 64 pixels
      // [NV: DLSS-RR Integration Guide 3.5: no sampling pattern shared across the screen].
      .frame = (dlaa_bridge::bridge.reconstructing ? -static_cast<float>(1u + (internal::runtime.frame % (1u << 20)))
                                                   : (temporal ? static_cast<float>(internal::runtime.frame % 64) : 0.f)),
      .bounces = std::clamp(sliders.multi_bounce, 0.f, 1.f),
      .checkerboard = ((keeps_history && sliders.checkerboard != 0.f) ? 1.f : 0.f),
      .backface = ((sliders.backface != 0.f) ? 1.f : 0.f),
      .auto_thickness = ((sliders.auto_thickness != 0.f) ? 1.f : 0.f),
      .transport = internal::DIRECTIONAL_TRANSPORT,
      .diffuse_light = (diffuse_light ? 1.f : 0.f),
      .units_per_metre = sliders.units_per_metre,
  };
  internal::runtime.display_width = display.texture.width;
  internal::runtime.display_height = display.texture.height;
  internal::runtime.apply_per_pixel = (sliders.msaa_pixel != 0.f);
  internal::runtime.directional = internal::DIRECTIONAL_BUILT && (sliders.directional != 0.f);
  // Ray Reconstruction denoises it: one denoiser a signal (src: RRG 3.5, "turn off other denoisers"; NRD the same rule: its own
  // bounces, DenoiserSmooths).
  internal::runtime.denoise = (sliders.denoise != 0.f) && !dlaa_bridge::bridge.reconstructing;
  internal::runtime.nrd = NRD_BUILT && sliders.denoise == 2.f && !dlaa_bridge::bridge.reconstructing;
  internal::runtime.rays = false;  // SetRayTraced
#if defined(RENODX_TW_TRACED_GI_FORM)
  internal::runtime.sliders = sliders;
  internal::runtime.objects.before_motion = {};
#endif
  // A refusal holds for its view's size until the setting changes.
  if (!internal::runtime.nrd) {
    internal::runtime.objects.nrd_refused = {};
  } else if (internal::runtime.objects.nrd_failed) {
    internal::runtime.objects.nrd_refused = internal::runtime.objects.nrd_view;
  }
#if defined(RENODX_TW_TRACED_GI_FORM)
  // The marks its Back-Face Rejection asks, unless rays traced the last bounce (the screen-space trace is not drawn then).
  material_id::SetMarks(material_id::MARKS_BACKFACE,
                        sliders.strength > 0.f && sliders.backface != 0.f && !internal::runtime.objects.traced_rays);
  // And all of them for its history, also behind rays: the resolve and Multi-Bounce read it then too.
  material_id::SetMarks(material_id::MARKS_HISTORY,
                        internal::OWN_MOTION_BUILT && sliders.strength > 0.f && (keeps_history || sliders.multi_bounce > 0.f));
#endif
#if defined(RENODX_NRD_D3D11)
  material_id::SetMarks(material_id::MARKS_LIGHT_BOUNCE, sliders.strength > 0.f && internal::runtime.objects.nrd_view[0] != 0);
  object_motion::SetDepthChange(object_motion::DEPTH_CHANGE_SCREEN_BOUNCE, sliders.strength > 0.f && internal::runtime.objects.nrd_view[0] != 0);
#endif
  if (sliders.strength <= 0.f) {
    internal::runtime.objects.resolved_bounce.Reset();  // no draw lets go of it
  }
  // The readout (step_readout): the frame before's tile sums (done on the GPU by now) added in double over its texels
  // into the ring; STEP_AFTER frames after a held one, its window logged (9 digits: finer than STEP_RELATIVE).
  if (auto& objects = internal::runtime.objects; internal::step_readout && !internal::runtime.step_done && objects.device) {
    auto& runtime = internal::runtime;
    const uint64_t frame = runtime.frame - 1;
    if (runtime.step_held == UINT64_MAX && objects.held_frame != UINT64_MAX && objects.held_frame != runtime.step_logged_held) {
      runtime.step_held = objects.held_frame;
    }
    ID3D11Texture2D* step_copy = objects.step_copies[frame & 1].Get();
    ComPtr<ID3D11DeviceContext> immediate;
    objects.device->GetImmediateContext(immediate.GetAddressOf());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (step_copy != nullptr && objects.step_copied[frame & 1] == frame
        && SUCCEEDED(immediate->Map(step_copy, 0, D3D11_MAP_READ, 0, &mapped))) {
      D3D11_TEXTURE2D_DESC sums = {};
      step_copy->GetDesc(&sums);
      std::array<double, 3> mean = {};
      for (UINT y = 0; y < sums.Height; ++y) {
        const auto* row = static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch);
        for (UINT x = 0; x < sums.Width; ++x) {
          std::array<float, 4> tile = {};
          std::memcpy(tile.data(), row + (static_cast<size_t>(x) * sizeof(tile)), sizeof(tile));
          for (size_t channel = 0; channel < mean.size(); ++channel) {
            mean[channel] += tile[channel];
          }
        }
      }
      immediate->Unmap(step_copy, 0);
      const double texels = static_cast<double>(objects.light_desc.Width) * static_cast<double>(objects.light_desc.Height);
      for (double& channel : mean) {
        channel /= texels;
      }
      runtime.step_means[frame % internal::STEP_RING] = {
          .frame = frame,
          .mean = mean,
          .held = (frame == objects.held_frame || frame == runtime.step_held),
      };
    }
    if (runtime.step_held != UINT64_MAX && frame >= runtime.step_held + internal::STEP_AFTER) {
      renodx::utils::log::i("[Total War] Light Bounce step: window ", runtime.step_windows + 1, ", held frame ", runtime.step_held, ".");
      for (uint64_t at = runtime.step_held - internal::STEP_BEFORE; at <= runtime.step_held + internal::STEP_AFTER; ++at) {
        if (const internal::StepMean& step = runtime.step_means[at % internal::STEP_RING]; step.frame == at) {
          renodx::utils::log::i(std::format("[Total War] Light Bounce step: {} {:.9g} {:.9g} {:.9g} held {}",
                                            static_cast<int64_t>(at - runtime.step_held), step.mean[0], step.mean[1],
                                            step.mean[2], step.held ? 1 : 0));
        }
      }
      runtime.step_logged_held = runtime.step_held;
      runtime.step_held = UINT64_MAX;
      if (++runtime.step_windows == internal::STEP_WINDOWS) {
        runtime.step_done = true;
        objects.step_sums.Reset();
        objects.step_reduce.Reset();
        objects.step_copies = {};
      }
    }
  }
  // Off: its memory back (Prepare makes it again).
  if (!(sliders.strength > 0.f) && internal::runtime.objects.device) {
    internal::runtime.objects = {};
  }
  ++internal::runtime.frame;
  for (auto* objects : {&internal::runtime.objects,
#if defined(RENODX_TW_TRACED_GI_FORM)
                        &internal::runtime.mask,
#endif
       }) {
    if (objects->fast_kept.srv && internal::runtime.frame - objects->fast_frame > internal::SHORT_HISTORY_FRAMES) {
      internal::DropShortHistory(objects);
    }
  }
}

#if defined(RENODX_TW_TRACED_GI_FORM)
// Before renodx::mods::swapchain::Use, whose resource upgrade makes the game's copies and resolves of a clone in its own
// callbacks: ReShade calls an event's callbacks in the order they were registered, so a run that ended after those would leave
// them the light without its bounce. The form (the composite; RENODX_TW_COMPOSITE 0 to 2: that one, test only) is taken here
// alone: not called, or too late, the light stays per draw.
inline void InstallRunEnds() {
  std::array<char, 2> form = {};
  const bool told = GetEnvironmentVariableA("RENODX_TW_COMPOSITE", form.data(), static_cast<DWORD>(form.size())) == 1 && form[0] >= '0' && form[0] <= '2';
  const int wanted = told ? form[0] - '0' : internal::FORM_COMPOSITE;
  if (wanted == internal::FORM_PER_DRAW) return;
  if (renodx::utils::resource::upgrade::shared.data != nullptr) {
    renodx::utils::log::e("[Total War] Light Bounce: its run ends installed after the resource upgrade: added per draw.");
    return;
  }
  internal::composite_form.store(wanted);
  internal::RunEnds::Register();
  reshade::register_event<reshade::addon_event::resolve_texture_region>(internal::OnResolveLight);
  reshade::register_event<reshade::addon_event::copy_resource>(internal::OnCopyLight);
  reshade::register_event<reshade::addon_event::copy_texture_region>(internal::OnCopyLight);
}

// A resize (or the swap chain's end): the game makes its screen's textures anew, so no run, twin, refusal or material plane of
// the old ones stays; a light buffer the game keeps is in its own format again and asked anew.
inline void OnDestroySwapchain(reshade::api::swapchain* swapchain, bool /*resize*/) {
  if (swapchain->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  const std::unique_lock lock(internal::runtime.mutex);
  internal::TakeTwinBack(false);
  internal::DropRun();
  material_id::state = {};
}
#endif

// The game's sun light draws (`draws`: the addon's, kept for as long as it is installed; with MSAA, their *_ms ones too).
// Not the unlit model's (no normals). After renodx::mods::shader::Use: its own callback on replaced sun shaders (their injection) first.
inline void Install(std::span<const SunDraw> draws) {
  for (const SunDraw& draw : draws) {
    renodx::utils::command_action::Register(
        OnSunDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW},
        &draw);
  }
#if defined(RENODX_TW_TRACED_GI_FORM)
  internal::runtime.draws = draws;
  if (internal::composite_form.load() != internal::FORM_PER_DRAW) {
    internal::twin_of.store(internal::TwinOf);
    reshade::register_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
    renodx::utils::command_action::Register(
        internal::OnRunEnd,
        {.shader_hash = 0u, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW
                                             | renodx::utils::command_action::COMMAND_TYPE_DISPATCH
                                             | renodx::utils::command_action::COMMAND_TYPE_INDIRECT});
    renodx::utils::command_action::fast::SetGate(internal::OnRunEnd, {.active = [](reshade::api::command_list*) {
                                                   return internal::run_pending.load(std::memory_order_relaxed)
                                                          || internal::sun_end_due.load(std::memory_order_relaxed);
                                                 }});
    reshade::register_event<reshade::addon_event::destroy_swapchain>(OnDestroySwapchain);
    reshade::register_event<reshade::addon_event::destroy_resource>(internal::OnDestroyLight);
  }
#endif
  // Here because every Total War addon installs this module (and registers its OnDestroyDevice).
  reshade::register_event<reshade::addon_event::destroy_swapchain>(device_end::OnDestroySwapchain);
}

// Ray tracing's trace in place of the screen-space one (rt_scene.hpp; null: none).
inline void SetRayTracedTrace(internal::RayTracedTrace trace, internal::ResolvedBounce resolved = nullptr) {
  internal::resolved_bounce.store(resolved);
  internal::ray_traced_trace.store(trace);
}

// What moves on its own, for its history (OWN_MOTION_BUILT; null: the camera's motion alone).
inline void SetOwnMotion(internal::OwnMotionNow now) { internal::own_motion_now.store(now); }

// Every present after Update, while ray tracing traces the Light Bounce (`on`): the rays at their own resolution (1 /
// 2^`resolution`, not the screen-space search's) and every texel each frame (no Checkerboard; ATN 2026-10-30: the
// screen-space search's resolution and Checkerboard made the rays' light coarse and noisy). Traced by `paths`: no
// Multi-Bounce (its row hidden), the paths' own bounces and SHaRC carry the light further, as RTXPT's path tracer
// (Rtxpt/SampleUI.h:225 BounceCount) with no feedback of last frame's bounce. `per_pixel`: a texel a render pixel
// whatever `resolution` says (rt_core.hpp rt_scene::RayTracedLightBouncePerPixel).
inline void SetRayTraced(bool on, float resolution, bool paths, bool per_pixel) {
  if (!on) return;
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.rays = true;
#if defined(RENODX_TW_TRACED_GI_FORM)
  // Half and Quarter of the size that is rendered [NV: "Beyond the High-End", slides 60, 61], whatever Effects at Output Resolution says.
  internal::runtime.settings.scale = internal::PowerOfTwo((per_pixel ? 0.f : resolution), 3.f);
#else
  internal::runtime.settings.scale =
      internal::PowerOfTwo((per_pixel ? 0.f : (resolution - frame_history::EffectSteps())), 3.f);
#endif
  internal::runtime.settings.checkerboard = 0.f;
  if (paths) {
    internal::runtime.settings.bounces = 0.f;
#if defined(RENODX_TW_TRACED_GI_FORM)
    // Under Ray Reconstruction nothing reads the history then: no draw is marked for it.
    if (!(internal::runtime.settings.history > 0.f)) {
      material_id::SetMarks(material_id::MARKS_HISTORY, false);
    }
#endif
  }
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  device_end::Log(device, "device");
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::runtime.mutex);
#if defined(RENODX_TW_TRACED_GI_FORM)
  // The twin outlives the objects while the Light Bounce is off; a refusal has no texture and asks again on any device.
  if (const ComPtr<ID3D11Device>& twin_device = internal::runtime.twin.device; !twin_device || twin_device.Get() == native) {
    internal::DropRun();
  }
  const reshade::api::device* reader = device;
  internal::alpha_reader.compare_exchange_strong(reader, nullptr);
  if (internal::runtime.mask.device.Get() == native) {
    internal::runtime.mask = {};
  }
#endif
  if (internal::runtime.objects.device.Get() != native) return;
  internal::runtime.objects = {};
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::destroy_swapchain>(device_end::OnDestroySwapchain);
  renodx::utils::command_action::Unregister(OnSunDraw);
#if defined(RENODX_TW_TRACED_GI_FORM)
  if (internal::composite_form.load() != internal::FORM_PER_DRAW) {
    reshade::unregister_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
    renodx::utils::command_action::fast::ClearGate(internal::OnRunEnd);
    renodx::utils::command_action::Unregister(internal::OnRunEnd);
    reshade::unregister_event<reshade::addon_event::destroy_resource>(internal::OnDestroyLight);
    reshade::unregister_event<reshade::addon_event::destroy_swapchain>(OnDestroySwapchain);
    reshade::unregister_event<reshade::addon_event::copy_texture_region>(internal::OnCopyLight);
    reshade::unregister_event<reshade::addon_event::copy_resource>(internal::OnCopyLight);
    reshade::unregister_event<reshade::addon_event::resolve_texture_region>(internal::OnResolveLight);
    internal::RunEnds::Unregister();
  }
#endif
  const std::unique_lock lock(internal::runtime.mutex);
#if defined(RENODX_TW_TRACED_GI_FORM)
  internal::DropRun();
  internal::runtime.mask = {};
#endif
  internal::runtime.objects = {};
}

}  // namespace twattila::light_bounce
