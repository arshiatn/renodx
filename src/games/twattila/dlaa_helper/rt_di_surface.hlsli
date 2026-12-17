/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's passes (PT DI step 4c, the PATH_DI builds: rt_di_initial / rt_di_temporal / rt_di_spatial /
// rt_di_shade): the light surface, the pass constants and the game's light, included after rt_scene.hlsli,
// rt_camera.hlsli and rt_light_tiles.hlsli and before rt_rtxdi_bridge.hlsli (whose PATH_DI bodies call these).
// A DI pixel (rt_lights' LIGHTS_DI build): a surface whose tile lists more than LIGHT_RAYS_ALWAYS lights it reaches;
// its mask word 0 (each listed light dark in the game's shaders), its light history's word DI_PIXEL_WORD. The passes
// light it with RTXDI's pick of its tile's listed lights (the integrand: each listed light's game light times its
// visibility; an unlisted light keeps the game's unshadowed light, so it is no candidate: its target 0).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_SURFACE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_SURFACE_HLSLI_

#include "../tw_point_light.hlsli"

RWTexture2D<uint> light_mask : register(u22);
RWTexture2D<uint> light_history[2] : register(u32);
// The addon's light surface (bridge v32 rt_light_surface, RGBA32_UINT at the render pixels): x, y, z the G-buffer's
// channels 1-3 as RGBA8 (r in the low byte), w's low byte the pixel's light model (stencil & 3: TW_POINT_LIGHT_SLM or
// TW_POINT_LIGHT_SKIN; else no point light lights it). Last trace's: the helper's copy.
RWTexture2D<uint4> light_surface : register(u78);
RWTexture2D<uint4> light_surface_previous : register(u79);

// The DI passes' constants (b2, rt_d3d12.hpp DiConstants).
cbuffer DiPass : register(b2) {
  uint di_block_row_pitch;  // RTXDI_ReservoirBufferParameters (RTXDI's CalculateReservoirBufferParameters)
  uint di_array_pitch;
  uint di_flags;           // DI_*
  uint di_uniform_random;  // the frame's number for the temporal pass's permutation
  uint di_offset_mask;     // the neighbour offsets' count - 1
};
// The last trace's reservoirs (DI_SHADE_ARRAY), light surface and light places are valid.
static const uint DI_HISTORY = 1u;
// Test switches (RENODX_TW_DI_TEST, rt_d3d12.hpp): the bias correction (0 ray traced, 1 basic, 2 pairwise, 3 off) at
// bits 1-2, no temporal pass, no spatial pass.
static const uint DI_BIAS_SHIFT = 1u;
static const uint DI_NO_TEMPORAL = 8u;
static const uint DI_NO_SPATIAL = 16u;
// The DI textures' formats (rt_d3d12.hpp; rt_di_shade.hlsl DiStore): the slm texture R11G11B10_FLOAT, the skinlm one
// at the next bit; each else R16G16B16A16_FLOAT (dlaa_bridge.h's two).
static const uint DI_LIGHT_R11G11B10 = 32u;
// Test switch (RENODX_TW_DI_TEST=128): no boiling filter (rt_di_temporal / rt_di_spatiotemporal; today's reservoirs).
static const uint DI_NO_BOIL = 128u;
// RTXDI's boiling filter strength, its default [NV: RTXDI-Library Source\ReSTIRDI.cpp:67-73, on at 0.2]: a reservoir
// whose weight sum stands above (10 / 0.2 - 9 =) 41 x its 8 x 8 group's mean non-zero one is emptied.
static const float DI_BOIL_STRENGTH = 0.2f;

// The reservoirs' two arrays (rt_d3d12.hpp DI_RESERVOIR_ARRAYS).
// ours: two, not the three of RTXDI's ReSTIR DI context (ReSTIRDI.h c_NumReSTIRDIReservoirBuffers; its ReSTIR GI keeps
// two): a pass that loads a reservoir only at its own pixel stores over it, and no pass reads an array that another of
// its threads writes (review pdi4cr_ S3).
#if defined(DI_FUSED)
// The fused variant (rt_di_spatiotemporal; -D DI_FUSED in every DI pass build of it): it reads the last trace's shading
// reservoirs while it writes this trace's, so the two take arrays 0 and 1 in turns by the light history's parity
// (DiParity flips every trace; the history is read only after a flip: DI_HISTORY needs the trace the frame before); the
// initial reservoir is the shading one's array (the fused pass loads it at its own pixel only and stores over it).
#define DI_SHADE_ARRAY DiParity()
#define DI_HISTORY_ARRAY (1u - DiParity())
#define DI_INITIAL_ARRAY DI_SHADE_ARRAY
#else
// The split passes: the initial pass's array, the temporal pass's too (it loads the initial reservoir at its own pixel
// only and stores over it), and the spatial pass's, the shading's and the last trace's (the temporal reuse's history:
// the temporal pass reads it before the spatial pass writes it).
static const uint DI_INITIAL_ARRAY = 0u;
static const uint DI_TEMPORAL_ARRAY = DI_INITIAL_ARRAY;
static const uint DI_SHADE_ARRAY = 1u;
static const uint DI_HISTORY_ARRAY = DI_SHADE_ARRAY;
#endif

// The light history's set this trace writes (rt_lights' parity_written); the last trace's is the other.
// ours: the light history's two sets alternate each trace, as rt_lights writes them.
uint DiParity() {
  return ((path_flags & PATH_AMBIENT_PARITY) != 0u) ? 0u : 1u;
}

// The game's light of local light `light` at a light surface (its point-light shader with visibility 1, at the light's
// centre; SSAO left out: the addon's composite multiplies it into the slm light, rt_di_shade). The DI passes' one
// evaluation of it: the target (rt_rtxdi_bridge.hlsli) and the shading both call this. Highdef only: the addon leaves
// the lowdef shaders' lights to the game (none drawn in any timing capture), so no lowdef light reaches DI. Deviation
// from the game's shader (it takes the colour as sent, unclamped): the colour at 0 and up, as the paths' LightArriving
// takes it (rt_scene.hlsli), so no light is negative (fa9_ U3: the one source of negative DI light found; B2).
// src: commit:01010d235 TwPointLight, the game's 40 point-light shaders (bit-exact on WARP, test/tw_point_light).
float3 DiLight(uint4 texel, float3 position, uint light) {
  // The game's point-light surface at the pixel from its light surface texel.
  TwPointLightSurface surface;
  surface.channel_1 = float4(texel.x & 0xFFu, (texel.x >> 8u) & 0xFFu, (texel.x >> 16u) & 0xFFu, texel.x >> 24u) / 255.f;
  surface.channel_2 = float4(texel.y & 0xFFu, (texel.y >> 8u) & 0xFFu, (texel.y >> 16u) & 0xFFu, texel.y >> 24u) / 255.f;
  surface.channel_3 = float4(texel.z & 0xFFu, (texel.z >> 8u) & 0xFFu, (texel.z >> 16u) & 0xFFu, texel.z >> 24u) / 255.f;
  surface.position = position;
  surface.model = texel.w & 0xFFu;
  // dev: commit:5c04b1019: the colour at 0 and up, the game's shader takes it unclamped; no DI light is negative (B2).
  return TwPointLight(surface, lights[light], max(light_colours[light].rgb, 0.f), LightLinear(light), sun[uint2(1, 0)].xyz,
                      sun[uint2(SUN_LIGHT_TEXEL, 0)].w, 1.f, false);
}

// Whether a ray from `origin` reaches `light_point`, stopping LIGHT_CLEARANCE short of it (rt_lights' rays); `cone`: the
// pixel's (d_r1930_1216.md 3.1 row 2).
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:166 RAB_GetConservativeVisibility's ray, traced as rt_lights'
// LightRayReaches.
bool DiVisible(float3 origin, float3 light_point CONE_PARAMETER) {
  const float3 to_light = light_point - origin;
  const float light_distance = length(to_light);
  // src: commit:6c81d89c5 rt_lights.cs_6_5.hlsl:85, its reach test: a light point within LIGHT_RAY_FLOOR of the ray
  // origin (or a NaN distance) gets no ray and keeps its bit (the game's unshadowed light), so DiVisible reads it
  // visible (it read shadowed before pdf_1127, darker than the bits; W4 part 8). Exact for the light's centre (without
  // Ray Reconstruction); under it the disk point from DI's half-float origin, at most ~0.7 mm off (4K census: 0 such
  // lights). rt_path.hlsli ReuseTexel (Torch and Fire Light in the Light Bounce) reads such a lamp lit too (LAMP 1 MM
  // RULE; CONTROL_LAMP_FLOOR_UNLIT: unlit, as before).
  if (!(light_distance > LIGHT_RAY_FLOOR)) return true;
#if defined(DI_CONSERVATIVE)
  // Source: RTXDI RtxdiApplicationBridge.md, RAB_GetConservativeVisibility ("conservative visibility can skip
  // alpha-tested or translucent surfaces"; the initial samples' kept or discarded "computed in the same way").
  // Deviation (the NV1 variant, nvs_ nv_speedups.md N1; -D DI_CONSERVATIVE only in its rt_di_initial and reuse builds):
  // the solid surfaces alone (OccludedSolid's first query, without its alpha-tested CUT_OUTS one), so a leaf or cut-out
  // never blocks these rays: visibility only ever over-counted, the mean kept (RTXDI's rule), more noise where leaves
  // shadow torches. rt_di_shade's final ray and T1 stay exact (nvs_ C1): built without it.
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = to_light / light_distance;
  ray.TMin = 0.f;  // ours: the origin is already off the surface (rt_di_initial's stored origin, B1)
  ray.TMax = light_distance - min(LIGHT_CLEARANCE, 0.5f * light_distance);
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE, ray);
  query.Proceed();
  return query.CommittedStatus() != COMMITTED_TRIANGLE_HIT;
#else
  return !OCCLUDED_KIND_A(origin, to_light / light_distance, light_distance - min(LIGHT_CLEARANCE, 0.5f * light_distance),
                          NO_GRASS_SMOKE, cone);
#endif
}

// Light `light`'s place in the last trace's list (NO_LIGHT: new): rt_light_tiles.hlsli LIGHT_PREVIOUS_WORDS / _BYTE.
uint LightInLastList(uint light) {
  LIGHT_PREVIOUS_WORDS(light, words, lane)
  return LIGHT_PREVIOUS_BYTE(light, words, lane);
}

// The last trace's lights' places in this one's list (the temporal pass's group builds it: DiCurrentClear, barrier,
// DiCurrentBuild, barrier); 0xFFFFFFFF: gone. Two lights at one place (equal position and reach) keep the first.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:139 RAB_TranslateLightIndex's previous-to-current map, built by
// each group from light_previous.
groupshared uint di_current_of[128];
void DiCurrentClear(uint index) {
  di_current_of[index] = 0xFFFFFFFFu;
  di_current_of[index + 64u] = 0xFFFFFFFFu;
}
void DiCurrentBuild(uint index) {
  // guard inert: a light_count past b4's 128 lights; proof pdf_1127-S5G (every b4 count is CopyLights'
  // SharedLightCount, at most RT_ALL_LIGHTS = 128, or the upload heap's zeroed start); trace HARNESS_LIGHT_STRESS=125
  // (128 lights).
  const uint count = min(light_count, 128u);
  [unroll]
  for (uint pair = 0u; pair < 2u; ++pair) {
    const uint light = index + (pair * 64u);
    if (light >= count) continue;
    const uint previous = LightInLastList(light);
    if (previous != NO_LIGHT) InterlockedMin(di_current_of[previous], light);
  }
}
// The last trace's light `previous`'s index in this trace's list (0xFFFFFFFF: gone).
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md:139 RAB_TranslateLightIndex, previous to current.
uint DiCurrentLight(uint previous) {
  return (previous < 128u) ? di_current_of[previous] : 0xFFFFFFFFu;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_SURFACE_HLSLI_
