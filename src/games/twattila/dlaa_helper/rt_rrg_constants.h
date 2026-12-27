/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD FSR Ray Regeneration's three passes of ours (R-2413): one layout for the shaders (rt_rrg_pack.hlsl, rt_rrg_finish.hlsl,
// rt_rrg_check.hlsl) and the host (rrg_d3d12.hpp). A place is one AMD context: TRACE (the sun and the ambient), BOUNCE (the
// Light Bounce), REFLECT (the reflections and the specular occlusion), TORCHES (the unified mode's direct light).
//
// The root signature of all three: b0 rt_scene.hlsli's Settings (the host fills frame, width and height alone), b7
// RrgConstants, one table of t1, t2, t40-t48 and u0-u7 (a register a pass does not name is a null view).
//   t1 positions (world, w the distance from the camera, 0 the sky), t2 sun ([1] the camera), at render pixels, as
//   rt_scene.hlsli declares them.
// Pack (at the place's grid; the guides at render pixels):
//   t40 normals (world, x 0: none), t41 roughness, t42 diffuse albedo, t43 specular albedo, t44 the game's motion (render
//   pixels to where the pixel was last frame, no jitter);
//   t45 / t46: TRACE sun_rays (lit share, blocker's distance) / the ambient; BOUNCE light (rgb) / its hit distance;
//   REFLECT light x the share that met (a: its hit distance, -1 left out) / the specular occlusion; TORCHES diffuse / specular;
//   t48 REFLECT the rivers' waves (../water_lobe.hlsli; null: none);
//   t47: REFLECT with RRG_REFLECT_MATERIAL the G-buffer's F0 (dlaa_bridge.h Shared::specular_f0; its alpha 1: water, no material);
//   u0 depth R32F, u1 motion RGBA16F, u2 normals, u3 specular albedo, u4 diffuse albedo (R10G10B10A2), u5 the first signal, u6
//   the second.
// Finish: t40 / t41 AMD's outputs of the first / second signal, t42 / t43 the same packed inputs, t44 the packed depth, t45 the
//   packed specular albedo, t46 the packed normals (the material type); u0 / u1 what the game reads of the first / second signal.
//   REFLECT's two signals together only with the game's environment in the rays' light: else no pixel is marked -1 and the
//   occlusion would be lost, so the light alone (as rt_d3d12.hpp asks NRD for it).
// Check: finish's t40-t46; u0 the RrgTile buffer (structured).
// The first signal: the sun, a diffuse light or a reflections' light; the second: the ambient, the specular occlusion or the
// torches' specular light. A place without one of them leaves its two registers null and its bit in `signals` clear.
// The host dispatches pack and finish in groups of 8 x 8 pixels over `size`, the check as RRG_TILES_X x RRG_TILES_Y groups, a tile
// each.
// Compiled names: RT_RRG_PACK_<place>, RT_RRG_FINISH_<place>, RT_RRG_CHECK.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RRG_CONSTANTS_H_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RRG_CONSTANTS_H_

#if defined(__cplusplus)
#include <array>
#include <cstdint>

namespace twattila::dlaa_helper {
#define RT_RRG_UINT   inline constexpr uint32_t
#define RT_RRG_FLOAT  inline constexpr float
#define RT_RRG_FLOAT4 std::array<float, 4>
#define RT_RRG_UINT1  uint32_t
#define RT_RRG_UINT2  std::array<uint32_t, 2>
#else
#define RT_RRG_UINT   static const uint
#define RT_RRG_FLOAT  static const float
#define RT_RRG_FLOAT4 float4
#define RT_RRG_UINT1  uint
#define RT_RRG_UINT2  uint2
#endif

// RrgConstants::flags.
RT_RRG_UINT RRG_LAST_CAMERA = 1u;   // previous_view_projection is last frame's (else no motion)
RT_RRG_UINT RRG_GAME_MOTION = 2u;   // t44 holds this frame's motion (else the camera's alone)
RT_RRG_UINT RRG_GUIDES = 4u;        // t40-t43 hold this frame's
RT_RRG_UINT RRG_LOBE_GUIDE = 8u;    // rr_specular.hlsli ReflectRoughnessOf's lobe_guide (rt_camera.hlsli LIGHTS_LOBE_GUIDE)
RT_RRG_UINT RRG_SQUARED_LOBE = 16u;  // rr_specular.hlsli's squared_lobe (rt_camera.hlsli PATH_SQUARED_LOBE)
RT_RRG_UINT RRG_CHECK_FIRST = 32u;  // the check's sums start here (else they go on)
RT_RRG_UINT RRG_VIEW_DOWN_Z = 64u;  // AMD's view looks along -z: the packed depth and its change have the other sign
RT_RRG_UINT RRG_CHECKERBOARD = 128u;  // TRACE: the ambient is AMD's checkerboard, packed into the left half (denoising.md 2.5.1)
RT_RRG_UINT RRG_CHECKERBOARD_ODD = 256u;  // its checkerboardOrigin is 1: the pixels with an odd x ^ y were traced

RT_RRG_UINT RRG_REFLECT_MATERIAL = 512u;  // REFLECT: the light holds its material (rt_camera.hlsli PATH_REFLECT_MATERIAL)
RT_RRG_UINT RRG_GAME_DEPTH = 1024u;  // and t44's z the change of the view depth, world units (dlaa_bridge.h RT_SCENE_MOTION_DEPTH)

// RrgConstants::signals: AMD's own bits (ffx_denoiser.h FfxApiDenoiserSignalFlags; rrg_d3d12.hpp asserts them).
RT_RRG_UINT RRG_SIGNAL_AMBIENT_OCCLUSION = 1u;
RT_RRG_UINT RRG_SIGNAL_DIRECT_DIFFUSE = 2u;
RT_RRG_UINT RRG_SIGNAL_DIRECT_SPECULAR = 4u;
RT_RRG_UINT RRG_SIGNAL_DOMINANT_LIGHT = 8u;
RT_RRG_UINT RRG_SIGNAL_INDIRECT_DIFFUSE = 16u;
RT_RRG_UINT RRG_SIGNAL_INDIRECT_SPECULAR = 32u;
RT_RRG_UINT RRG_SIGNAL_SPECULAR_OCCLUSION = 64u;

// A half float's largest: an open sun ray, a ray that met nothing (AMD's g_fp16_max) and, above the depth bounds, the sky.
RT_RRG_FLOAT RRG_FAR = 65504.f;
RT_RRG_FLOAT RRG_LARGEST_DEPTH = 60000.f;  // linearDepthBounds.max, metres
// REFLECT's material type (0 to 3, the packed normals' alpha x 3) of a surface whose light was left out: AMD mixes no two
// pixels of different types (denoising.md 5.4), so its missing light does not darken the next pixels'. All others 0.
RT_RRG_UINT RRG_MATERIAL_LIGHT_LEFT_OUT = 1u;

// The check's grid, the same at every size: a tile is ceil(size / tiles) pixels.
RT_RRG_UINT RRG_TILES_X = 64u;
RT_RRG_UINT RRG_TILES_Y = 36u;
RT_RRG_UINT RRG_TILES = 2304u;

// The check's buffer: the first signal's RRG_TILES, then the second's; row by row. Only pixels inside the depth bounds that
// carry the signal count.
struct RrgTile {
  float input_sum;   // the sun's open rays, the occlusion, the light's mean of r, g and b
  float output_sum;  // the same of AMD's output, finite pixels alone
  RT_RRG_UINT1 pixels;
  RT_RRG_UINT1 not_finite;  // of the output
};

struct RrgConstants {
  RT_RRG_FLOAT4 view_projection[4];           // clip = dot(position, row), world units, no jitter
  RT_RRG_FLOAT4 previous_view_projection[4];  // last frame's
  RT_RRG_UINT2 size;                          // the place's grid
  RT_RRG_UINT2 render_size;                   // rt_scene.hlsli's width and height
  RT_RRG_UINT1 scale;                         // render pixels a texel of the grid each way
  RT_RRG_UINT1 flags;                         // RRG_*
  float metres_per_unit;                      // world units to metres: everything AMD gets is in metres
  float first_range;                          // BOUNCE: its rays' reach, world units (rt_path.hlsli FirstRange)
  RT_RRG_UINT1 frame;                         // for the leaves' white noise
  RT_RRG_UINT1 signals;                       // RRG_SIGNAL_*
  RT_RRG_UINT2 padding;
};

#if defined(__cplusplus)
static_assert(sizeof(RrgTile) == 16);
static_assert(sizeof(RrgConstants) == 176);
}  // namespace twattila::dlaa_helper
#else
ConstantBuffer<RrgConstants> rrg : register(b7);
#endif

#undef RT_RRG_UINT
#undef RT_RRG_FLOAT
#undef RT_RRG_FLOAT4
#undef RT_RRG_UINT1
#undef RT_RRG_UINT2

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RRG_CONSTANTS_H_
