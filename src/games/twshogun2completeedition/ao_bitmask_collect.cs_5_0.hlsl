/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ambient Occlusion: Visibility Bitmask in place of Shogun 2's AO collect (twwarhammer2/line_sweep_ao.hpp dispatches it,
// 8 x 8 groups, with the collect's depth at t0 and output at u0, the sweep's camera at b0 and the addon's settings at
// b13; the sweep is skipped): Warhammer II's bitmask_ao.hlsli over the viewport (the render scale draws the
// 3D image into the top-left part of the full-size depth), with GTAO's noise tile (AO_TILE_NOISE). The result as it is into
// the game's output and, with its distance, into the addon's target (t_rw_ssao_half, while one is bound), which the filter and
// the history read (twattila/ao_filter.hpp, AO_FILTER_TILE). Half resolution (SI.ssao_resolution): over half the viewport, each
// texel at the pixel it stands for [NV: RTXPT IntroSampleCommon.hlsli:124-134, ao_denoise.hlsli AoPixelOf], into that target
// alone, then the AO_UPSAMPLE build (ao_upsample.cs_5_0.hlsl) over the output [NV: RTXPT AOTemporalUpscale.hlsl:51-94].
#include "./shared.h"

Texture2D<float> gbuffer_depth_texture : register(t0);
RWTexture2D<unorm float> t_rw_ssao : register(u0);

cbuffer camera_VS_PS : register(b0) {
  float4x4 inv_projection : packoffset(c26);
  float4 g_viewport_dimensions : packoffset(c38);
}

static const uint GROUP_SIZE = 8;
static float2 ao_view_size;

float AoDepth(float2 uv) {
  return gbuffer_depth_texture.Load(int3(min(uint2(saturate(uv) * ao_view_size), uint2(ao_view_size) - 1u), 0));
}

float3 AoViewPosition(float2 uv, float depth) {
  const float4 view = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f), inv_projection);
  return view.xyz / view.w;
}

#define AO_TILE_NOISE
#include "../twwarhammer2/bitmask_ao.hlsli"

// The upsample's input; it has no history (the sun draws' AO gets it: ao_filter.hpp).
#define AO_LOAD(texel) t_ao_half.Load(int3(texel, 0))
#define AO_HISTORY_LOAD(texel) float2(0.f, 0.f)
#include "../twattila/ao_denoise.hlsli"

[numthreads(GROUP_SIZE, GROUP_SIZE, 1)]
void main(uint3 coords : SV_DispatchThreadID) {
  uint2 size;
  t_rw_ssao.GetDimensions(size.x, size.y);
  if (any(coords.xy >= size)) return;
  ao_view_size = max(g_viewport_dimensions.xy, 1.f);
  const float scale = (SI.ssao_resolution != 0.f) ? 2.f : 1.f;
  const int2 view_texels = int2(ceil(ao_view_size / scale));
#ifdef AO_UPSAMPLE
  float value = 1.f;
  if (all(float2(coords.xy) < ao_view_size)) {
    const float distance = AoDistance((coords.xy + 0.5f) / ao_view_size, gbuffer_depth_texture.Load(int3(coords.xy, 0)));
    const AoHistoryPoint no_history = {false, float2(0.f, 0.f), 0.f, false};
    if (distance > 0.f) value = AoAccumulate(coords.xy + 0.5f, distance, scale, int2(ao_view_size), view_texels, no_history);
  }
  t_rw_ssao[coords.xy] = value;
#else
  if (any(int2(coords.xy) >= view_texels)) {
    if (scale == 1.f) t_rw_ssao[coords.xy] = 1.f;
    return;
  }
  const float2 texel = 1.f / ao_view_size;
  const int2 pixel = AoPixelOf(int2(coords.xy), scale, int2(ao_view_size));
  const float2 uv = (pixel + 0.5f) * texel;
  const float visibility = BitmaskVisibility(uv, coords.xy, texel, texel, SI.ssao_radius * SI.units_per_metre);
  const float value = exp2(log2(max(visibility, 1e-4f)) * SI.ssao_strength);
  t_rw_ssao_half[coords.xy] = float2(value, AoDistance(uv, gbuffer_depth_texture.Load(int3(pixel, 0))));
  if (scale == 1.f) t_rw_ssao[coords.xy] = value;
#endif
}
