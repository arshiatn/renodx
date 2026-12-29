/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's stand-in for the helper's DI passes (W3): every light of the probe at every render pixel of the add-on's
// light surface, as the helper's DI shades a picked light (rt_di_surface.hlsli DiLight: the surface unpacked, the
// light's centre, visibility 1, SSAO 1), summed, stored into the DI texture of the pixel's model with
// rt_di_shade.hlsl DiStore's rounding. The world position rebuilt from the depth plane as the game's point-light
// shaders do (shaders/pointlight00, with view_share's render share). u2: the lights with a non-zero term per pixel.
// `in_parts` (dlaa_bridge.h RT_DI_PARTS): the light in its two parts, both models in each texture, as rt_di_shade.hlsl DiStoreParts.
#define TW_POINT_LIGHT_PARTS
#include "../../src/games/twattila/tw_point_light.hlsli"

cbuffer camera_VS_PS : register(b0) {
  float3 camera_position : packoffset(c0);
  float4x4 inv_view_projection : packoffset(c21);
  float4 g_screen_size : packoffset(c27);
  float g_vpos_texel_offset : packoffset(c28);
}

cbuffer point_light_PS : register(b2) {
  float4 g_viewport_offset_scale : packoffset(c0);
}

cbuffer probe : register(b4) {
  uint2 render_size;
  uint light_count;
  float diffuse_scale;  // the sun texture's texel 2 w
  float2 render_share;  // render_scale.hlsli DrawRenderShare
  float2 padding;
  float4 lights[8];   // xyz the centre, w the reach
  float4 colours[8];  // rgb
}

cbuffer request : register(b5) {
  uint in_parts;
}

Texture2D<uint4> light_surface : register(t0);
Texture2D<float> depth : register(t1);
RWTexture2D<float3> di_light_slm : register(u0);
RWTexture2D<float3> di_light_skin : register(u1);
float3 Stored(float3 light) {
  // rt_di_shade.hlsl DiStore: half the R11G11B10 ULP at the value's binade added first (6 / 6 / 5 mantissa bits).
  const float3 kept = (all(isfinite(light)) ? min(light, 65504.f) : 0.f);
  const float3 binade = exp2(floor(log2(max(kept, exp2(-14.f)))));
  return kept + 0.5f * binade * exp2(-float3(6.f, 6.f, 5.f));
}

// The lights that add a non-zero term at the pixel (W3's per-pixel bar: n + 2 ulp, design 5.3).
RWTexture2D<uint> light_counts : register(u2);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= render_size)) return;
  const uint4 texel = light_surface.Load(int3(id.xy, 0));
  TwPointLightSurface surface;
  surface.channel_1 = float4(texel.x & 0xFFu, (texel.x >> 8u) & 0xFFu, (texel.x >> 16u) & 0xFFu, texel.x >> 24u) / 255.f;
  surface.channel_2 = float4(texel.y & 0xFFu, (texel.y >> 8u) & 0xFFu, (texel.y >> 16u) & 0xFFu, texel.y >> 24u) / 255.f;
  surface.channel_3 = float4(texel.z & 0xFFu, (texel.z >> 8u) & 0xFFu, (texel.z >> 16u) & 0xFFu, texel.z >> 24u) / 255.f;
  surface.model = texel.w & 0xFFu;
  const float2 pixel = g_vpos_texel_offset + (float2(id.xy) + 0.5f);
  const float2 view = mad(pixel, g_screen_size.zw, -g_viewport_offset_scale.xy) / g_viewport_offset_scale.zw;
  const float4 world = mul(float4(mad(view / render_share, float2(2.f, -2.f), float2(-1.f, 1.f)),
                                  depth.Load(int3(id.xy, 0)), 1.f),
                           inv_view_projection);
  surface.position = world.xyz / world.w;
  float3 light = 0.f, matte_light = 0.f, shine_light = 0.f;
  uint count = 0u;
  for (uint index = 0u; index < light_count; ++index) {
    float3 matte, shine;
    const float3 term = TwPointLight(surface, lights[index], colours[index].rgb, false, camera_position, diffuse_scale, 1.f, false, matte, shine);
    light += term;
    matte_light += matte;
    shine_light += shine;
    count += any(term != 0.f) ? 1u : 0u;
  }
  light_counts[id.xy] = count;
  const float3 stored = Stored(light);
  di_light_slm[id.xy] = (in_parts != 0u) ? Stored(matte_light) : ((surface.model == TW_POINT_LIGHT_SLM) ? stored : 0.f);
  di_light_skin[id.xy] = (in_parts != 0u) ? Stored(shine_light) : ((surface.model == TW_POINT_LIGHT_SKIN) ? stored : 0.f);
}
