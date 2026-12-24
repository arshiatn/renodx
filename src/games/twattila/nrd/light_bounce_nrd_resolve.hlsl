/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): NRD's REBLUR_DIFFUSE_SH outputs (light_bounce_nrd_trace, nrd_d3d11.hpp) as light at every render
// pixel, for the apply (light_bounce_apply.hlsli LIGHT_BOUNCE_RESOLVED): NVIDIA's resolve at the pixel's own normal and her
// re-jittering, the denoised texels under the pixel by her nearest-depth upsampling: dlaa_helper/rt_nrd_finish_sh.hlsl's text and
// sources. A texel's surface is its block's top-left pixel (light_bounce_geometry.hlsli), the rays' its middle: so `at` here is
// pixel / scale. w: minus the pixel's distance, the sky's a small one: below 0 at every pixel (the apply asks pixel 0, 0).
#pragma warning(disable : 3557)  // light_bounce_geometry.hlsli LoadGeometry at level 0: its loop runs 0 times (/WX here)
#include "../light_bounce.hlsli"
#include "./light_bounce_nrd.hlsli"
#include "NRD.hlsli"

Texture2D<float4> t_sh0 : register(t0);     // OUT_DIFF_SH0 (no Run this frame: IN_DIFF_SH0)
Texture2D<float4> t_sh1 : register(t1);     // OUT_DIFF_SH1 (IN_DIFF_SH1)
Texture2D<float> t_view_z : register(t2);   // IN_VIEWZ, the texels'
RWTexture2D<float4> written : register(u0);  // R16G16B16A16_FLOAT, the view's render pixels

struct TexelSum {
  float4 sh0;
  float3 sh1;
  float weight;
};

TexelSum Upsample(uint2 pixel, float depth) {
  const int2 grid = int2(BounceRegionLast(0u, 16384u)) + 1;
  const float2 at = float2(pixel) / LB.scale;
  const float2 part = frac(at);
  const int2 corner = int2(at);
  const float4 shares = float4((1.f - part.x) * (1.f - part.y), part.x * (1.f - part.y), (1.f - part.x) * part.y, part.x * part.y);
  TexelSum linear_sum = (TexelSum)0;
  TexelSum nearest = (TexelSum)0;
  float nearest_delta = 1.e30f;
  bool apart = false;
  [unroll]
  for (int index = 0; index < 4; ++index) {
    const int3 texel = int3(min(corner + int2(index & 1, index >> 1), grid - 1), 0);
    const float texel_depth = t_view_z.Load(texel);
    const float delta = abs(depth - texel_depth) / depth;
    const float4 texel_sh0 = t_sh0.Load(texel);
    const float3 texel_sh1 = t_sh1.Load(texel).xyz;
    apart = apart || delta >= 0.01f;
    linear_sum.sh0 += texel_sh0 * shares[index];
    linear_sum.sh1 += texel_sh1 * shares[index];
    if (delta < nearest_delta) {
      nearest_delta = delta;
      nearest.sh0 = texel_sh0;
      nearest.sh1 = texel_sh1;
      nearest.weight = (texel_depth < SKY_VIEW_Z) ? 1.f : 0.f;
    }
  }
  linear_sum.weight = 1.f;
  if (apart) return nearest;
  return linear_sum;
}

// A pixel's world normal and view depth; 0: the sky or past the view, where NVIDIA's re-jittering leaves its neighbour as it is.
float4 NormalAndViewZ(int2 pixel) {
  if (any(pixel < 0) || any(pixel >= int2(BounceViewportSize())) || BounceDepth(pixel) == 1.f) return 0.f;
  return float4(BounceWorldNormal(pixel), abs(BounceViewPosition(pixel).z));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const int2 pixel = int2(id.xy);
  if (any(pixel >= int2(BounceViewportSize()))) return;
  const float4 here = NormalAndViewZ(pixel);
  if (here.w <= 0.f) {
    written[id.xy] = float4(0.f, 0.f, 0.f, -exp2(-10.f));
    return;
  }
  const float3 position = BounceViewPosition(pixel);
  const float distance = length(position);
  // World space, as the normals and the light's direction (light_bounce_trace.hlsli LIGHT_BOUNCE_NRD).
  const float3 view_direction = mul(-position / distance, (float3x3)inv_view);
  const TexelSum sum = Upsample(id.xy, here.w);
  float3 light = 0.f;
  if (sum.weight > 0.f) {
    const NRD_SG sg = REBLUR_BackEnd_UnpackSh(sum.sh0, sum.sh1);
    light = NRD_SG_ResolveDiffuse(sg, here.xyz, view_direction, 1.f);
    const float4 e = NormalAndViewZ(pixel + int2(1, 0));
    const float4 w = NormalAndViewZ(pixel + int2(-1, 0));
    const float4 n = NormalAndViewZ(pixel + int2(0, 1));
    const float4 s = NormalAndViewZ(pixel + int2(0, -1));
    light *= NRD_SG_ReJitter(sg, sg, view_direction, 1.f, here.w, e.w, w.w, n.w, s.w, here.xyz, e.xyz, w.xyz, n.xyz, s.xyz).x;
  }
  written[id.xy] = float4(light, -distance);
}
