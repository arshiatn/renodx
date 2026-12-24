/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Global Illumination through the rays (ray_tracing.hpp): the resolved bounce added to the scene right after
// ClusteredLightingWithSSAO (additive blend, RGB). Each lit pixel (as DeferredSky lights it: not the far plane, not the
// unlit shading model) takes the bounce, times its diffuse colour as the game's IBL diffuse takes it (base colour x (1 -
// metal mask), PBR.shdh DecodeGBufferData) and the strength. Normals: GBuffer1's stereographic view-space normal turned to
// the world by the view's rotation transposed (DeferredSky's invViewMatrix).
// At a texel a pixel under Ray Reconstruction or NRD (settings.z): the pixel's own texel alone, no filter of ours [NV:
// DLSS-RR Integration Guide 310.9.16 3.5: samples with minimal correlation, one denoiser]. Else the bounce texels around it
// [OURS: an edge-aware upsample of the coarser texels, and the only spatial filter where neither denoiser runs]: 3 x 3, by
// distance, by how near their surface lies to its plane and by their normals.
Texture2D<float4> resolved : register(t0);            // the light arriving per bounce texel (scale x scale render pixels)
Texture2D<float4> resolved_positions : register(t1);  // their surfaces (w: 0 the sky, else the packed normal)
Texture2D<float4> positions : register(t2);           // the render pixels' (the helper's)
Texture2D<float2> gbuffer1 : register(t3);            // the view-space normal, stereographic / 1.7777
Texture2D<float4> gbuffer2 : register(t4);            // base colour, fade
Texture2D<float4> gbuffer3 : register(t5);            // roughness, reflectance, metal mask, shading model << 1 (/ 255)
Texture2D<float> linear_depth : register(t6);         // 1: the far plane

cbuffer apply : register(b0) {
  uint4 sizes;      // xy the bounce texels, zw the render size
  float4 settings;  // x the strength, y the render pixels per bounce texel each way (1, 2 or 4), z 1: a denoiser has it
  float4 view[3];   // the View's rows (its rotation in xyz)
};

float3 WorldNormal(int2 pixel) {
  const float3 encoded = float3(gbuffer1.Load(int3(pixel, 0)) * 3.5554f - 1.7777f, 1.f);
  const float g = 2.f / dot(encoded, encoded);
  const float3 normal = float3(g * encoded.xy, g - 1.f);
  return normalize(normal.x * view[0].xyz + normal.y * view[1].xyz + normal.z * view[2].xyz);
}

float4 main(float4 sv_position : SV_Position) : SV_Target {
  const int2 pixel = int2(sv_position.xy);
  const float4 surface = gbuffer3.Load(int3(pixel, 0));
  const float4 position = positions.Load(int3(pixel, 0));
  const uint shading_model = (uint(round(surface.w * 255.f)) >> 1u) & 3u;
  if (linear_depth.Load(int3(pixel, 0)) == 1.f || shading_model == 1u || position.w <= 0.f) return 0.f;
  const int scale = int(settings.y);
  const float3 received = gbuffer2.Load(int3(pixel, 0)).rgb * (1.f - surface.z) * settings.x;
  [branch]
  if (settings.z != 0.f && scale == 1) return float4(resolved.Load(int3(pixel, 0)).rgb * received, 0.f);
  const float3 normal = WorldNormal(pixel);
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
      const float difference = abs(dot(view[2].xyz, there.xyz - position.xyz));
      if (difference < nearest_difference) {
        nearest = at;
        nearest_difference = difference;
      }
      const float2 offset = float2(at) - centre;
      const float plane = abs(dot(normal, there.xyz - position.xyz)) / max(.01f * position.w, .02f);
      const float3 there_normal = WorldNormal(min(at * scale + (scale >> 1), int2(sizes.zw) - 1));
      const float weight = exp(-dot(offset, offset)) * exp(-plane * plane) * pow(saturate(dot(normal, there_normal)), 8.f);
      light += resolved.Load(int3(at, 0)).rgb * weight;
      weights += weight;
    }
  }
  // None of them on this pixel's surface (thin things, sharp edges): the nearest in depth alone, never nothing [NV: NRD README.md:936
  // (4.18.1), "Nearest Z" upsampling, as twattila/light_bounce_apply.hlsli]. Only the sky around it: none.
  if (weights <= 1.0001435e-4f) {
    return (nearest_difference < 1.e30f) ? float4(resolved.Load(int3(nearest, 0)).rgb * received, 0.f) : 0.f;
  }
  return float4(light / weights * received, 0.f);
}
