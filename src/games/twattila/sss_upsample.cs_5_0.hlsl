/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Screen-space shadows' Resolution below Full (screen_space_shadows.hpp): the march's low occlusion (t1), penumbra (t2:
// Softer Away from the Caster, in low pixels; b4's tangent above 0) and filter (t3: Coloured Shadows) up to the render
// pixels (u0-u2), each from the four low pixels around it by Toru's joint bilateral weights (svgf/joint_bilateral.hlsli):
// their render pixels' (sss_resolution.hlsli) positions and normals against its own, from the depth (t0: sss_depth's)
// and the camera (b0, Attila's layout). The sky stays unshadowed, as Bend leaves it. The penumbra over the taps that
// have one, its radius from low pixels to render pixels.
#include "./sss_resolution.hlsli"
#include "./svgf/joint_bilateral.hlsli"

cbuffer camera_VS_PS : register(b0)
{
  float4x4 inv_projection : packoffset(c17);
}

Texture2D<float> t_sss_depth : register(t0);
Texture2D<unorm float> t_sss_low_occlusion : register(t1);
Texture2D<float> t_sss_low_penumbra : register(t2);
Texture2D<unorm float4> t_sss_low_tint : register(t3);
RWTexture2D<unorm float> t_rw_occlusion : register(u0);
RWTexture2D<float> t_rw_penumbra : register(u1);
RWTexture2D<unorm float4> t_rw_tint : register(u2);

#include "./sss_view.hlsli"

[numthreads(8, 8, 1)]
void main(uint2 id : SV_DispatchThreadID)
{
  const int2 pixel = int2(id);
  if (any(pixel >= int2(g_sss_render_size))) return;
  // The four low pixels around it, and its place between the render pixels they were marched from (sss_resolution.hlsli
  // LowRenderPixel), as Toru counts it [world_svgf_upsample.cs_5_0.hlsl: (px - d / 2) / d]: such a pixel keeps its own value.
  // From the low pixels' centres the shadow lay up to half a render pixel off (at 1/2 and 1/4: left and up).
  const float2 span = g_sss_render_size / g_sss_low_size;
  int2 corner = int2(floor((float2(pixel) + 0.5f) / span - 0.5f));
  corner -= int2(pixel < int2(floor((float2(corner) + 0.5f) * span)));
  corner += int2(pixel >= int2(floor((float2(corner) + 1.5f) * span)));
  const float2 first = floor((float2(corner) + 0.5f) * span);
  const float2 fraction = (float2(pixel) - first) / (floor((float2(corner) + 1.5f) * span) - first);
  int2 taps[4];
  [unroll] for (int corner_tap = 0; corner_tap < 4; ++corner_tap)
  {
    taps[corner_tap] = clamp(corner + int2(corner_tap & 1, corner_tap >> 1), 0, int2(g_sss_low_size) - 1);
  }
  float4 weights = 0.f;
  [branch] if (abs(t_sss_depth[pixel]) < 1.f)
  {
    float3 tap_positions[4];
    float3 tap_normals[4];
    bool4 valid;
    [unroll] for (int surface_tap = 0; surface_tap < 4; ++surface_tap)
    {
      const int2 rendered = LowRenderPixel(taps[surface_tap]);
      valid[surface_tap] = abs(t_sss_depth[rendered]) < 1.f;
      tap_positions[surface_tap] = ViewPosition(rendered);
      tap_normals[surface_tap] = ViewNormal(rendered, tap_positions[surface_tap]);
    }
    const float3 position = ViewPosition(pixel);
    weights = JointBilateralWeights(fraction, position, ViewNormal(pixel, position), tap_positions, tap_normals, valid);
  }
  float occlusion = 0.f;
  // The penumbra over the taps that have one (0: lit, no caster): not thinned by the lit pixels beside a shadow.
  float penumbra = 0.f;
  float penumbra_weight = 0.f;
  float4 tint = 0.f;
  [unroll] for (int tap = 0; tap < 4; ++tap)
  {
    occlusion += weights[tap] * t_sss_low_occlusion[taps[tap]];
    const float radius = t_sss_low_penumbra[taps[tap]];
    if (radius > 0.f)
    {
      penumbra += weights[tap] * radius;
      penumbra_weight += weights[tap];
    }
    tint += weights[tap] * t_sss_low_tint[taps[tap]];
  }
#ifndef BEND_SSS_TEST_UNROUNDED
  // R-620, as Bend's write: the nearest code of the R8_UNORM occlusion (a tie's float-to-unorm conversion may round
  // either way: D3D11 allows 0.6 ULP), the same on every GPU. Test harness only: BEND_SSS_TEST_UNROUNDED leaves it out.
  occlusion = round(occlusion * 255) / 255;
#endif
  t_rw_occlusion[pixel] = occlusion;
  [branch] if (g_sss_sun_tangent > 0.f) t_rw_penumbra[pixel] = (penumbra_weight > 0.f) ? penumbra / penumbra_weight * (g_sss_render_size.y / g_sss_low_size.y) : 0.f;
  [branch] if (g_sss_coloured != 0.f) t_rw_tint[pixel] = tint;
}
