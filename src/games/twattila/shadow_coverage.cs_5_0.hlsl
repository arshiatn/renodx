/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Shadow coverage fallback (shadow_coverage.hpp, R-850 O3): on a frame whose sun atlas got no draws (a resting frame), the
// game's sun shaders still pick their cascade by interval with today's view depth, against the boxes the last drawn frame
// fitted; where today's pixel falls outside the box of a level it uses, the game's shader counts that level as lit, a hole.
// Cite and deviate: Microsoft's "Cascaded Shadow Maps" (DxTechArts), map-based cascade selection (the tightest map whose
// rectangle holds the pixel), with the receiver's light-space depth inside the map's [0, 1] as well. Ours applies it only
// to the samples whose level failed the game's own bounds test (xy only: G stays the game's); every other sample keeps the
// game's interval choice, and the game's blend weights are kept ("Blend between Cascades").
// Per pixel: G, the game's shadow after its mov_sat (sun_B6DA03C5 :185-598, redone from its constants: camera_VS_PS,
// shadowmap_PS, the atlas and its comparison sampler, all the game's own); D, the same with each failed level's sample
// taken from the finest level that covers the pixel, by the game's kernel for that level. The patched sun shaders end with
// G x (1 - t49), so t49' = 1 - (1 - t49) x D / G gives D x (1 - t49). Unchanged (t49 as read, bit for bit): nothing
// failed, no level covers, D = G, or G = 0.

// camera_VS_PS (sun_B6DA03C5's cb0, by register): 9-12 view_projection, 21-24 inv_view_projection, 27 g_screen_size,
// 28.x g_vpos_texel_offset, 29 g_viewport_dimensions.
cbuffer camera_VS_PS : register(b0) {
  float4 camera[30];
};
// shadowmap_PS (cb1, by register): 0 g_vHardShadowBufferSize, 2-17 g_amHardSplit[4] (four rows a level), 34 g_fFadeRange.xy,
// g_sample_bias (z), g_iSplitCount (w), 35 g_shadow_light_direction, 36-40 g_split_distances[5] (x), 41-44
// g_split_uv_texture_bounds[4]. Read as the shader does: by register, its blend reading 36 + level and 37 + level.
cbuffer shadowmap_PS : register(b1) {
  float4 shadow[45];
};
cbuffer shadow_coverage_settings : register(b2) {
  uint2 g_render_size;
  uint g_trace;  // 1: count into u1
  uint g_padding;
};

Texture2D<float4> t_depth : register(t0);  // the sun draw's G-buffer depth channel (x)
Texture2D<float> t_mask : register(t1);    // this frame's t49 (Screen-Space Shadows off: unbound, 0)
Texture2D<float> t_atlas : register(t2);   // g_tShadowBuffer_SM50
SamplerComparisonState s_atlas : register(s0);  // sShadowBuffer_SM50
RWTexture2D<unorm float> t_rw_mask : register(u0);
// The one-frame trace: failed samples by level (0-3), pixels with any failure (4) and, of those only (a pixel without a
// failure returns before the counts), changed (5), with no level covering (6), G = 0 (7).
RWByteAddressBuffer t_rw_counters : register(u1);

struct Projection {
  bool covered;
  float3 uvz;
};

// The level's atlas uv and depth for `receiver`, and whether its rectangle holds them (the game's test: outside when below
// the rectangle's min or above its max).
Projection Project(uint level, float3 receiver) {
  const float4 position = float4(receiver, 1.f);
  const uint row = (level * 4u) + 2u;
  const float4 projected = float4(dot(position, shadow[row]), dot(position, shadow[row + 1u]), dot(position, shadow[row + 2u]),
                                  dot(position, shadow[row + 3u]));
  Projection projection;
  projection.uvz = projected.xyz / projected.w;
  const float4 bounds = shadow[41u + level];
  const bool outside = projection.uvz.x < bounds.x || projection.uvz.y < bounds.y || bounds.z < projection.uvz.x
                       || bounds.w < projection.uvz.y;
  projection.covered = !outside;
  return projection;
}

// The game's 4-gather filter (sun_B6DA03C5 :219-263, the same in each level's branch): weights over 15; saturated where
// the game saturates it (level 0, and level 1 of four).
float Filter(uint level, float3 uvz) {
  const float2 size = shadow[0].xy;
  const float2 scaled = (uvz.xy * size) + 0.5f;
  const float2 texel = floor(scaled);
  const float fx = scaled.x - texel.x;
  const float fy = scaled.y - texel.y;
  const float2 base = texel / size;
  const float4 g0 = t_atlas.GatherCmp(s_atlas, base, uvz.z, int2(-1, -1));
  const float4 g1 = t_atlas.GatherCmp(s_atlas, base, uvz.z, int2(1, -1));
  const float4 g2 = t_atlas.GatherCmp(s_atlas, base, uvz.z, int2(-1, 1));
  const float4 g3 = t_atlas.GatherCmp(s_atlas, base, uvz.z, int2(1, 1));
  const float upper = 1.f - fy;
  const float one = 1.f - fx;
  const float two = 2.f - fx;
  const float three = 3.f - fx;
  const float right = fx + 1.f;
  const float far_right = fx + 2.f;
  const float twice = 2.f - (fx * 2.f);
  const float first = (((g0.z * two) + (g0.w * one)) * upper) + (((g0.y * two) + (g0.x * one)) * fy)
                      + (((g1.w * right) + (fx * g1.z)) * upper) + (((g1.x * right) + (fx * g1.y)) * fy);
  const float second = (((g2.z * two) + (g2.w * one)) * upper) + (((g2.y * two) + (g2.x * one)) * fy)
                       + (((g0.x * twice) + (g0.y * three)) * upper) + (((g2.w * twice) + (three * g2.z)) * fy);
  const float third = (((g3.w * right) + (fx * g3.z)) * upper) + (((g3.x * right) + (fx * g3.y)) * fy)
                      + ((((fx * g1.y) * 2.f) + (g1.x * far_right)) * upper) + ((((fx * g3.z) * 2.f) + (far_right * g3.w)) * fy);
  const float value = (third + (first + second)) * (1.f / 15.f);
  return (level == 0u || (level == 1u && shadow[34].w == 4.f)) ? saturate(value) : value;
}

[numthreads(8, 8, 1)]
void main(uint3 coords : SV_DispatchThreadID) {
  if (any(coords.xy >= g_render_size)) return;
  const float mask = t_mask.Load(int3(coords.xy, 0));

  // The pixel's world position and view depth, as the sun shader makes them (:169-194).
  const float2 position = float2(coords.xy) + 0.5f + camera[28].x;
  uint2 depth_size;
  t_depth.GetDimensions(depth_size.x, depth_size.y);
  const uint2 depth_texel = min(uint2(position * camera[27].zw * float2(depth_size)), depth_size - 1u);
  const float2 viewport_uv = position * camera[29].zw;
  const float4 ndc = float4((viewport_uv * float2(2.f, -2.f)) + float2(-1.f, 1.f), t_depth.Load(int3(depth_texel, 0)).x, 1.f);
  const float4 world_h = float4(dot(ndc, camera[21]), dot(ndc, camera[22]), dot(ndc, camera[23]), dot(ndc, camera[24]));
  const float3 world = world_h.xyz / world_h.w;
  const float view_depth = dot(float4(world, 1.f), camera[12]);
  const float3 receiver = world - (shadow[35].xyz * shadow[34].z);

  // The game's choice (:196-202): the interval, its level's sample, the next level's in the blend band; outside a level's
  // rectangle that sample is 1 (lit).
  const float split_count = shadow[34].w;
  const float interval = dot(float4(view_depth >= shadow[37].x, view_depth >= shadow[38].x, view_depth >= shadow[39].x,
                                    view_depth >= shadow[40].x),
                             1.f);
  const uint level = (uint)(int)interval;
  const bool last = interval == split_count - 1.f;
  const bool first_used = interval < split_count;
  const bool second_used = !last && float(level + 1u) < split_count;
  Projection first_projection = (Projection)0;
  Projection second_projection = (Projection)0;
  if (first_used) {
    first_projection = Project(level, receiver);
  }
  if (second_used) {
    second_projection = Project(level + 1u, receiver);
  }
  const bool first_failed = first_used && !first_projection.covered;
  const bool second_failed = second_used && !second_projection.covered;
  // Nothing failed (nearly every pixel): the game's shadow stands, t49 as read, and no filter runs.
  if (!first_failed && !second_failed) {
    t_rw_mask[coords.xy] = mask;
    return;
  }
  float first = 1.f;
  if (first_used && !first_failed) {
    first = Filter(level, first_projection.uvz);
  }
  float second = 1.f;
  if (second_used && !second_failed) {
    second = Filter(level + 1u, second_projection.uvz);
  }
  float band_weight = 0.f;
  float fade_weight = 0.f;
  const float level_length = shadow[level + 37u].x - shadow[level + 36u].x;
  if (!last) {
    const float band = level_length * shadow[34].x;
    band_weight = saturate((view_depth - (shadow[level + 37u].x - (level_length * shadow[34].x))) / band);
  } else {
    const float band = level_length * shadow[34].y;
    fade_weight = saturate((view_depth - (shadow[level + 37u].x - (level_length * shadow[34].y))) / band);
  }
  // :581-598.
  const float game = saturate(last ? ((fade_weight * (1.f - first)) + first) : ((band_weight * (second - first)) + first));

  // The finest level whose map holds the receiver: its rectangle (the game's xy test) and its depth range (MSCSM's
  // map-based selection; the game tests no depth, its level being the pixel's slice).
  uint finest = 4u;
  Projection fallback_projection = (Projection)0;
  for (uint candidate = 0u; candidate < 4u && float(candidate) < split_count; ++candidate) {
    fallback_projection = Project(candidate, receiver);
    if (fallback_projection.covered && fallback_projection.uvz.z >= 0.f && fallback_projection.uvz.z <= 1.f) {
      finest = candidate;
      break;
    }
  }
  const bool covered = finest < 4u;
  float result = mask;
  bool changed = false;
  if (covered && game > 0.f) {
    const float fallback = Filter(finest, fallback_projection.uvz);
    const float wanted_first = first_failed ? fallback : first;
    const float wanted_second = second_failed ? fallback : second;
    const float wanted = saturate(last ? ((fade_weight * (1.f - wanted_first)) + wanted_first)
                                       : ((band_weight * (wanted_second - wanted_first)) + wanted_first));
    if (wanted != game) {
      result = saturate(1.f - ((1.f - mask) * (wanted / game)));
      changed = true;
    }
  }
  if (g_trace != 0u) {
    if (first_failed) t_rw_counters.InterlockedAdd(level * 4u, 1u);
    if (second_failed) t_rw_counters.InterlockedAdd((level + 1u) * 4u, 1u);
    t_rw_counters.InterlockedAdd(16u, 1u);
    if (changed) t_rw_counters.InterlockedAdd(20u, 1u);
    if (!covered) t_rw_counters.InterlockedAdd(24u, 1u);
    if (game <= 0.f) t_rw_counters.InterlockedAdd(28u, 1u);
  }
  t_rw_mask[coords.xy] = result;
}
