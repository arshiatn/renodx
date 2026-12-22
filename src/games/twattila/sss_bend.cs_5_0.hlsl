/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Screen-space shadows (screen_space_shadows.hpp): one of the dispatches sss_setup listed (b3: its index), Bend
// Studio's WriteScreenSpaceShadow (Shogun 2's copy, bend_sss_gpu.hlsli: Apache 2.0,
// Copyright 2023 Sony Interactive Entertainment; its sample count at run time) over the depth (t0, standard depth: near
// 0, far 1), written as occlusion (BEND_SSS_OCCLUSION: 1 - the shadow term) into the mask the patched sun shaders read.
// SSS_EXTENDED (sss_bend_extended): with Bend's extended march (BEND_SSS_EXTENDED: Auto Thickness, banners at t2) and what
// it found written too: the penumbra's radius (u1, Softer Away from the Caster), the banners' colour (u2, Coloured
// Shadows, from the G-buffer's colour at t3); or, in light mode (b3's y: torch and fire shadows, screen_space_lights.hpp),
// every listed light's dispatches in one (t4, t5: sss_lights'), each pixel's bit of its light cleared in u3 where it is
// shadowed (rt_local_lights.hlsli's mask).
#include "./sss.hlsli"

// S1 (designs\d3d11_pass_speed.md 7.1): groupshared for SAMPLE_COUNT samples (Bend's READ_COUNT x WAVE_SIZE entries a
// group, its count a compile-time macro as in Bend's own header): 1920 here (16 KB a group), 512 in Attila's
// *_short wrappers (5 KB; screen_space_shadows.hpp's BendShader picks them where they hold the march: Length 60 to 480
// at 100 %, below it only where the steps grid fits).
#ifndef SAMPLE_COUNT
#define SAMPLE_COUNT        1920
#endif
#define HARD_SHADOW_SAMPLES 4
#define FADE_OUT_SAMPLES    8
#define BEND_SSS_OCCLUSION
#define BEND_SSS_LIGHT_CASTERS
#ifdef SSS_EXTENDED
#define BEND_SSS_EXTENDED
#endif
#ifdef SSS_AUTO_THICKNESS
#define BEND_SSS_AUTO_THICKNESS
#endif
#ifdef SSS_FIND
#define BEND_SSS_FIND
#endif
#ifdef SSS_LIGHT_FORM
// R-817 (sss_bend_lights*, Attila's torches' own forms of the extended march): the light mode alone, its cull sphere
// (L1) and its march ending at the light's screen point (L2) in bend_sss_gpu.hlsli.
#define BEND_SSS_LIGHT_FORM
#include "../../shaders/math.hlsl"
#endif
#ifdef BEND_SSS_RACE_MAP
// Test only (test/tw_d3d11_replay's race-map build, never an add-on's): every write's tuple (the occlusion, the penumbra
// and the filter as written, -1 not written; the dispatch, b3's index) in the next of the pixel's BEND_SSS_RACE_SLOTS
// slots (run.ps1 sets it), its writers counted (above the slots: overflow), so the pixels two waves of one dispatch write
// are known. The slots' two halves are two buffers: 16 slots of 24 B at 4K are 3.2 GB, above D3D11's 2 GB a resource.
#ifndef BEND_SSS_RACE_SLOTS
#define BEND_SSS_RACE_SLOTS 16
#endif
#define BEND_SSS_RACE_HALF ((uint)BEND_SSS_RACE_SLOTS / 2u)
struct RaceTuple
{
  float occlusion;
  float penumbra;
  float3 tint;
  uint dispatch;
};
RWStructuredBuffer<uint> t_rw_race_count : register(u4);
RWStructuredBuffer<RaceTuple> t_rw_race_tuples : register(u5);
RWStructuredBuffer<RaceTuple> t_rw_race_tuples_high : register(u6);
// Declared before the include: bend_sss_gpu.hlsli's write calls it, and its body (below) needs that file's types.
void RaceRecord(int2 xy, float occlusion, float penumbra, float3 tint);
#endif
#include "./bend_sss_gpu.hlsli"

cbuffer sss_dispatch : register(b3)
{
  uint g_sss_dispatch;
#ifdef SSS_EXTENDED
  uint g_sss_light_mode;
#endif
}

#ifdef BEND_SSS_RACE_MAP
void RaceRecord(int2 xy, float occlusion, float penumbra, float3 tint)
{
  const uint pixel = (uint)xy.y * (uint)g_sss_size.x + (uint)xy.x;
  uint slot;
  InterlockedAdd(t_rw_race_count[pixel], 1u, slot);
  RaceTuple tuple;
  tuple.occlusion = occlusion;
  tuple.penumbra = penumbra;
  tuple.tint = tint;
  tuple.dispatch = g_sss_dispatch;
  if (slot < BEND_SSS_RACE_HALF)
  {
    t_rw_race_tuples[pixel * BEND_SSS_RACE_HALF + slot] = tuple;
  }
  else if (slot < 2u * BEND_SSS_RACE_HALF)
  {
    t_rw_race_tuples_high[pixel * BEND_SSS_RACE_HALF + slot - BEND_SSS_RACE_HALF] = tuple;
  }
}
#endif

Texture2D<float> t_sss_depth : register(t0);
StructuredBuffer<int4> t_sss_parameters : register(t1);
SamplerState s_sss_depth : register(s0);
RWTexture2D<unorm float> t_rw_occlusion : register(u0);

#ifdef SSS_EXTENDED
cbuffer camera_VS_PS : register(b0)
{
  float4x4 projection : packoffset(c5);
  float4x4 inv_projection : packoffset(c17);
#ifdef SSS_LIGHT_FORM
  float4x4 inv_view_projection : packoffset(c21);
#endif
}

#ifdef SSS_LIGHT_FORM
// The listed lights as rt_local_lights.hlsli's b9 holds them (screen_space_lights.hpp's lights.constants): positions and
// reach, the light forms' cull centres.
cbuffer sss_light_list : register(b1)
{
  float4 g_sss_light_positions[32];
}
#endif

Texture2D<float> t_sss_thin : register(t2);
Texture2D<float4> t_sss_colour : register(t3);
// sss_lights': [0] the dispatches' count and their groups; each dispatch's two entries: its first group, waves y and z, its
// light; its wave offset.
StructuredBuffer<int4> t_sss_light_dispatches : register(t4);
StructuredBuffer<float4> t_sss_light_coordinates : register(t5);
RWTexture2D<float> t_rw_penumbra : register(u1);
RWTexture2D<unorm float4> t_rw_tint : register(u2);
RWTexture2D<uint> t_rw_light_mask : register(u3);

static uint light_index = 0u;

// A render pixel's view position.
float3 ViewPosition(float2 pixel, float depth)
{
  const float2 uv = (floor(pixel) + 0.5f) / g_sss_render_size;
  const float4 view = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f), inv_projection);
  return view.xyz / view.w;
}

void WriteExtended(DispatchParameters dp, int2 xy, float result, ExtendedResult extended)
{
#ifdef BEND_SSS_LIGHT_FORM
  // The light forms: the light's bit alone (the light mode's write below).
  if (result > 0.5f) InterlockedAnd(t_rw_light_mask[xy], ~(1u << light_index));
#else
  if (g_sss_light_mode != 0u)
  {
    if (result > 0.5f) InterlockedAnd(t_rw_light_mask[xy], ~(1u << light_index));
    return;
  }
  // R-620 (as bend_sss_gpu.hlsli's plain write, BEND_SSS_TEST_UNROUNDED too): the nearest code of the R8_UNORM mask,
  // the same on every GPU; the penumbra below still from the term as marched.
#ifdef BEND_SSS_TEST_UNROUNDED
  const float written = result;
#else
  const float written = round(result * 255.f) / 255.f;
#endif
  dp.OutputTexture[xy] = written;
#ifdef BEND_SSS_RACE_MAP
  float race_penumbra = -1.f;
  float3 race_tint = -1.f;
#endif
  [branch] if (g_sss_sun_tangent > 0.f)
  {
    // The sun's disk widens the shadow by its distance from its caster: a radius of that x tan(half the disk), in render
    // pixels at the pixel's distance.
    float radius = 0.f;
    if (extended.hit && result > 0.f)
    {
      const float3 receiver = ViewPosition(float2(xy), extended.depth);
      const float caster_depth = abs(t_sss_depth.Load(int3(clamp(int2(extended.hit_xy), 0, int2(g_sss_render_size) - 1), 0)));
      const float3 caster = ViewPosition(extended.hit_xy, caster_depth);
      radius = distance(receiver, caster) * g_sss_sun_tangent * 0.5f * g_sss_render_size.y * projection._m11 / max(abs(receiver.z), 1e-3f);
    }
    t_rw_penumbra[xy] = min(radius, g_sss_soft_radius);
#ifdef BEND_SSS_RACE_MAP
    race_penumbra = min(radius, g_sss_soft_radius);
#endif
  }
  [branch] if (g_sss_coloured != 0.f)
  {
    // As the rays' ThinColour: the banner's colour over its brightest channel (the light through it keeps its brightness).
    float3 filter = 0.f;
    if (extended.thin)
    {
      const float3 albedo = pow(max(t_sss_colour.Load(int3(clamp(int2(extended.thin_xy), 0, int2(g_sss_render_size) - 1), 0)).rgb, 0.f), g_sss_albedo_power);
      filter = (1.f - albedo / max(max(albedo.r, max(albedo.g, albedo.b)), 1.0004024e-3f)) * extended.thin_weight;
    }
    t_rw_tint[xy] = float4(filter, 0.f);
#ifdef BEND_SSS_RACE_MAP
    race_tint = filter;
#endif
  }
#ifdef BEND_SSS_RACE_MAP
  RaceRecord(xy, written, race_penumbra, race_tint);
#endif
#endif
}
#endif

// No shadow map in this pass (Shogun 2's combines its cascades here).
float ReadShadowMap(float2 pixel_xy)
{
  return 1;
}

[numthreads(WAVE_SIZE, 1, 1)]
void main(int3 group_id : SV_GroupID, int thread_id : SV_GroupThreadID)
{
  DispatchParameters dp;
  dp.SetDefaults();
  dp.SurfaceThickness = g_sss_thickness;
  dp.ShadowContrast = g_sss_contrast;
  dp.BilinearThreshold = g_sss_edge_threshold;
  dp.IgnoreEdgePixels = (g_sss_ignore_edges != 0.f);
  dp.UsePrecisionOffset = (g_sss_precision != 0.f);
  dp.BilinearSamplingOffsetMode = (g_sss_along_ray != 0.f);
  dp.HardShadowSamples = (int)g_sss_hard_samples;
  dp.FadeOutSamples = (int)g_sss_fade_samples;
  dp.MirrorEdges = (g_sss_mirror_edges != 0.f);
  dp.CasterLight = g_sss_foliage_light;
  // None past 60% of the far plane's distance (from 40%): Attila's campaign backdrop sits near 75%; battles' far plane
  // is 13 km away.
  dp.FarFade = float2(0.4f, 0.6f);
  dp.LightCoordinate = asfloat(t_sss_parameters[0]);
  dp.WaveOffset = t_sss_parameters[1 + g_sss_dispatch].xy;
  dp.FarDepthValue = 1.f;
  dp.NearDepthValue = 0.f;
  dp.InvDepthTextureSize = g_sss_inverse_size;
  dp.FullSize = g_sss_size;
  dp.RenderSize = g_sss_render_size;
  // O-SS5 (sss_scale_thickness.md 2.2): below 100% one sample a screen pixel, g_sss_samples the length in screen pixels.
#ifndef BEND_SSS_SCREEN_STEPS
  // 100% (the hosts' plain shaders): Bend's one sample a render pixel (SetDefaults' 1, not read).
#elif BEND_SSS_STEP_CONTROL == 4
  // Test only (tw_screen_space_shadows case 11, W1's CONTROL): half a render pixel a sample at any scale.
  dp.ScreenStep = 0.5f;
#else
  dp.ScreenStep = g_sss_render_size.x / g_sss_size.x;
#endif
  dp.DepthTexture = t_sss_depth;
  dp.OutputTexture = t_rw_occlusion;
  dp.PointBorderSampler = s_sss_depth;
#ifdef SSS_EXTENDED
  // Auto Thickness: a run of w render pixels is w x tan(fov / 2) / render height of its distance wide; Bend's window is
  // SurfaceThickness of it, its shadow two windows deep.
  dp.AutoThicknessScale = (g_sss_auto_thickness != 0.f) ? 1.f / (projection._m11 * g_sss_render_size.y * g_sss_thickness) : 0.f;
  dp.ThinCasters = (g_sss_thin_light > 0.f);
  dp.ThinLight = g_sss_thin_light;
  dp.ThinDepth = t_sss_thin;
  dp.FindHit = (g_sss_sun_tangent > 0.f);
  dp.FindThin = (g_sss_coloured != 0.f);
#ifndef SSS_LIGHT_FORM
  [branch] if (g_sss_light_mode != 0u)
#endif
  {
    // This group's dispatch (the one whose groups hold it) and its place in it.
    const int2 header = t_sss_light_dispatches[0].xy;
    const int group_index = group_id.x + group_id.y * 65535;
    if (group_index >= header.y) return;
    uint low = 0u;
    uint high = (uint)header.x - 1u;
    [loop] while (low < high)
    {
      const uint middle = (low + high + 1u) >> 1;
      if (t_sss_light_dispatches[1u + 2u * middle].x <= group_index) {
        low = middle;
      } else {
        high = middle - 1u;
      }
    }
    const int4 dispatch = t_sss_light_dispatches[1u + 2u * low];
    const uint local = (uint)(group_index - dispatch.x);
    const uint waves_y = (uint)dispatch.y;
    group_id = int3(local % WAVE_SIZE, (local / WAVE_SIZE) % waves_y, local / (WAVE_SIZE * waves_y));
    light_index = (uint)dispatch.w;
#ifdef BEND_SSS_TEST_WRITES
    BendTestPass = 1u;  // test harness only (test/tw_screen_space_shadows case 14)
#endif
    dp.LightCoordinate = t_sss_light_coordinates[dispatch.w];
    dp.WaveOffset = t_sss_light_dispatches[2 + 2 * low].xy;
    dp.FarFade = 0.f;
    // R-621's one writer a pixel off: InterlockedAnd's bits do not depend on the writers' order (the look as before).
    dp.UniqueWrites = false;
    dp.NearLightShare = 0.f;
    dp.FindHit = false;
    dp.FindThin = false;
    // Its block skip from 128 quads (Length 524 at 100%): an RTX 5090 at 4K was slower with it at 117, faster at 276.
    dp.BlockSkipQuads = 128;
#ifdef SSS_LIGHT_FORM
    // R-817 L1's sphere: the light's list position, sss_lights_reach's R_j in its dispatch's second entry (+inf: none).
#if BEND_SSS_LIGHT_MUTANT == 3
    // Test only (M3: must fail): the next light's sphere.
    dp.LightCullCenter = g_sss_light_positions[(light_index + 1u) & 31u].xyz;
#else
    dp.LightCullCenter = g_sss_light_positions[light_index].xyz;
#endif
    dp.LightCullRadius = asfloat(t_sss_light_dispatches[2 + 2 * low].z);
    dp.LightCullInvViewProjection = inv_view_projection;
#endif
  }
#endif
  // Bend's loops take four samples at a time (Hard Shadow Samples are fours, its fade lanes i & 3): the count rounded up
  // to fours (a host that scales them by the render share: 30 at 50%), the fade-out's down (4 at least, within those
  // after the hard ones).
  // ours (X27): both marches; the plain one took the hosts' odd counts as they were (up to 3 fade samples unfaded, the
  // fade lanes permuted). Every host's count is fours at 100%: there nothing changes.
#if SAMPLE_COUNT < 1920
  // ours (S1, the *_short tier only): at most its SAMPLE_COUNT (a count above it wrote past the arrays); inert,
  // BendShader picks this tier only for counts it holds. The 1920 tier keeps its bytes (hosts' counts: 1920 at most).
  const int sample_count = min(((int)g_sss_samples + 3) & ~3, SAMPLE_COUNT);
#else
  const int sample_count = ((int)g_sss_samples + 3) & ~3;
#endif
  dp.FadeOutSamples = max(min(dp.FadeOutSamples, sample_count - dp.HardShadowSamples) & ~3, 4);
#ifdef BEND_SSS_TEST_DISPATCH_WRITES
  BendTestDispatch = g_sss_dispatch;  // test harness only (test/tw_screen_space_shadows case 16)
#endif
  WriteScreenSpaceShadow(dp, group_id, thread_id, sample_count);
}
