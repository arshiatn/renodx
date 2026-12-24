/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Private ray tracing shader (ray_tracing.hpp), not a game replacement registration: the ray-traced light bounce added
// to the scene colour right after the sun's deferred light draw (additive blend, RGB). Each lit render pixel gathers
// the resolved bounce texels around it (3 x 3, weighted by distance, by how near their surface lies to its plane and by
// their normals), times its diffuse colour (base colour x (1 - metallic)) and the strength. At full resolution under Ray
// Reconstruction or NRD its own texel alone: no filter of ours beside theirs.
Texture2D<float4> resolved : register(t0);            // the light arriving per bounce texel (scale x scale render pixels)
Texture2D<float4> resolved_positions : register(t1);  // their surfaces (metres; w: 0 the sky, else the packed normal)
Texture2D<float4> positions : register(t2);           // the render pixels' (the helper's)
Texture2D<float4> gbuffer_a : register(t3);           // world normal x 0.5 + 0.5
Texture2D<float4> gbuffer_b : register(t4);           // metallic, specular, roughness, shading model | flags << 4 (/ 255)
Texture2D<float4> gbuffer_c : register(t5);           // base colour (linear)

cbuffer apply : register(b0) {
  uint4 sizes;      // xy the bounce texels, zw the render size
  float4 settings;  // x the strength, y the render pixels per bounce texel each way (1, 2 or 4),
                    // z 1: the pixel's own texel alone
  float4 to_depth;  // xyz: a place's view depth (this frame's view-projection, the row of w)
};

float4 main(float4 sv_position : SV_Position) : SV_Target {
  const int2 pixel = int2(sv_position.xy);
  const float4 surface = gbuffer_b.Load(int3(pixel, 0));
  const float4 position = positions.Load(int3(pixel, 0));
  if ((uint(round(surface.a * 255.f)) & 15u) == 0u || position.w <= 0.f) return 0.f;
  const float3 strength = gbuffer_c.Load(int3(pixel, 0)).rgb * ((1.f - surface.r) * settings.x);
  if (settings.z != 0.f) return float4(resolved.Load(int3(pixel, 0)).rgb * strength, 0.f);
  const float3 normal = normalize(gbuffer_a.Load(int3(pixel, 0)).xyz * 2.f - 1.f);
  const int scale = int(settings.y);
  const float2 centre = (float2(pixel) + .5f) / float(scale) - .5f;
  const int2 base = int2(round(centre));
  float3 light = 0.f;
  float weights = 0.f;
  int2 nearest = 0;
  float nearest_difference = 1.e30f;
  [unroll]
  for (int y = -1; y <= 1; ++y) {
    [unroll]
    for (int x = -1; x <= 1; ++x) {
      const int2 at = base + int2(x, y);
      if (any(at < 0) || any(at >= int2(sizes.xy))) continue;
      const float4 there = resolved_positions.Load(int3(at, 0));
      if (there.w <= 0.f) continue;
      const float difference = abs(dot(to_depth.xyz, there.xyz - position.xyz));
      if (difference < nearest_difference) {
        nearest = at;
        nearest_difference = difference;
      }
      const float2 offset = float2(at) - centre;
      const float plane = abs(dot(normal, there.xyz - position.xyz)) / max(.01f * position.w, .02f);
      const float3 there_normal = gbuffer_a.Load(int3(min(at * scale + (scale >> 1), int2(sizes.zw) - 1), 0)).xyz * 2.f - 1.f;
      const float weight = exp(-dot(offset, offset)) * exp(-plane * plane) * pow(saturate(dot(normal, normalize(there_normal))), 8.f);
      light += resolved.Load(int3(at, 0)).rgb * weight;
      weights += weight;
    }
  }
  // None of them on this pixel's surface (thin things, sharp edges): the nearest in depth alone, never nothing [NV: NRD README.md:936
  // (4.18.1), "Nearest Z" upsampling, as twattila/light_bounce_apply.hlsli]. Only the sky around it: none.
  if (weights <= 1.0001435e-4f) {
    return (nearest_difference < 1.e30f) ? float4(resolved.Load(int3(nearest, 0)).rgb * strength, 0.f) : 0.f;
  }
  return float4(light / weights * strength, 0.f);
}
