/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Specular Anti-Aliasing (Experimental; specular_aa.hpp): a copy of the G-buffer's specular texture with the gloss (x)
// lowered where the normals change inside a pixel, for the tiled lighting alone.
// src: Tokuyoshi, Kaplanyan 2019, Improved Geometric Specular Antialiasing (I3D), listing 2, after NVIDIA's Kaplanyan, Hill,
// Patney, Lefohn 2016, Filtering Distributions of Normals for Shading Antialiasing (HPG), 4.3: a pixel filter with a standard
// deviation of half a pixel (SCREEN_SPACE_VARIANCE 0.5^2; the authors' JCGT paper of 2021 takes 1 / (2 pi)). For a compute
// pass as NVIDIA's RTX Remix has it (dxvk-remix, MIT, gbuffer_psr_prepare.comp.slang:65-110; there it sorts out see-through
// surfaces for Ray Reconstruction's guides, the lighting keeps its roughness): on each axis the change to the pixel's partner
// in its 2 x 2 block, as fine derivatives take it, left out past the screen and across a step in depth;
// min(2 SCREEN_SPACE_VARIANCE (|dn/du|^2 + |dn/dv|^2), KERNEL_ROUGHNESS_CLAMP) added to alpha^2. Alpha^2 is Ryse's own,
// (1 - 0.7 gloss)^12 (0x52C5E005). Its depth is linear: the depths' ratio is the same in any unit.
Texture2D<float4> normal_texture : register(t0);
Texture2D<float4> specular_texture : register(t1);
Texture2D<float> depth_texture : register(t2);  // linear depth / far
RWTexture2D<unorm float4> filtered : register(u0);

static const float SCREEN_SPACE_VARIANCE = 0.25f;
static const float KERNEL_ROUGHNESS_CLAMP = 0.18f;
static const float DEPTH_STEP = 0.05f;  // of the pixel's own depth

float3 WorldNormal(uint2 pixel) {
  const float3 normal = normal_texture[pixel].xyz * 2.f - 1.f;
  return normal * rsqrt(max(dot(normal, normal), 1e-6f));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint2 size;
  normal_texture.GetDimensions(size.x, size.y);
  const uint2 pixel = id.xy;
  if (any(pixel >= size)) return;
  float4 specular = specular_texture[pixel];
  const float3 normal = WorldNormal(pixel);
  const float depth = depth_texture[pixel];
  float normal_change = 0.f;  // squared, both axes'
  [unroll]
  for (uint axis = 0u; axis < 2u; ++axis) {
    const uint2 partner = pixel ^ uint2(axis == 0u, axis == 1u);
    if (any(partner >= size) || abs(depth_texture[partner] - depth) > DEPTH_STEP * abs(depth)) continue;
    const float3 change = WorldNormal(partner) - normal;
    normal_change += dot(change, change);
  }
  const float kernel = min(2.f * SCREEN_SPACE_VARIANCE * normal_change, KERNEL_ROUGHNESS_CLAMP);
  const float alpha_squared = saturate(pow(1.f - 0.7f * specular.x, 12.f) + kernel);
  // Never glossier than the game's.
  specular.x = min(specular.x, saturate((1.f - pow(alpha_squared, 1.f / 12.f)) / 0.7f));
  filtered[pixel] = specular;
}
