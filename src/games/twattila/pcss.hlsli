/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Percentage-closer soft shadows (R. Fernando, "Percentage-Closer Soft Shadows", NVIDIA, 2005; written from the paper)
// for an orthographic shadow map (a sun cascade): contact-hardening shadows, sharp where the caster touches the
// receiver and softer the farther it is. Three steps: the blockers' average depth around the receiver within the widest
// penumbra (texels the comparison sampler finds in shadow: no assumption about the map's depth direction), the
// penumbra the sun's size makes across the gap between them and the receiver, then a comparison filter that wide.
// Samples on a Vogel disk, turned by `rotation`: PcssRotation, or under Ray Reconstruction PcssReconstructedRotation (no
// caller yet: the ports of the games that use this file).
#ifndef SRC_GAMES_TWATTILA_PCSS_HLSLI_
#define SRC_GAMES_TWATTILA_PCSS_HLSLI_

#include "./noise.hlsli"

static const uint PCSS_BLOCKER_SAMPLES = 16u;
static const uint PCSS_FILTER_SAMPLES = 24u;

// The `index`th of `count` points evenly over the unit disk (golden angle), turned by `rotation`.
float2 PcssVogelDisk(uint index, uint count, float rotation)
{
  const float radius = sqrt((index + 0.5f) / count);
  const float angle = index * 2.39996323f + rotation;
  return radius * float2(cos(angle), sin(angle));
}

// The penumbra's width in texels: the sun's size across the gap between the receiver (`receiver_depth`) and its
// blockers' average depth.
float PcssPenumbraTexels(float receiver_depth, float blocker_depth, float texel_world, float depth_world,
                         float sun_tangent, float max_texels)
{
  const float gap_world = abs(receiver_depth - blocker_depth) * depth_world;
  return clamp(gap_world * sun_tangent / texel_world, 1.f, max_texels);
}

// The lit share at `tc` (map uv, depth) in `slice`: `map_size` texels, `texel_world` / `depth_world` world units per
// texel and per unit of the map's depth, `sun_tangent` the tangent of the sun's angular radius, the penumbra at most
// `max_texels` wide (also the blocker search's reach).
float PcssShadow(Texture2DArray shadow_map, SamplerComparisonState comparison, float3 tc, uint slice, float2 map_size,
                 float texel_world, float depth_world, float sun_tangent, float max_texels, float rotation)
#define PCSS_COMPARE(uv) shadow_map.SampleCmpLevelZero(comparison, float3(uv, slice), tc.z)
#define PCSS_DEPTH(texel) shadow_map.Load(int4(texel, slice, 0)).x
#include "./pcss_shadow.hlsli"
#undef PCSS_COMPARE
#undef PCSS_DEPTH

// The same for a map of its own (Texture2D: Ryse's cascades).
float PcssShadow(Texture2D shadow_map, SamplerComparisonState comparison, float3 tc, float2 map_size,
                 float texel_world, float depth_world, float sun_tangent, float max_texels, float rotation)
#define PCSS_COMPARE(uv) shadow_map.SampleCmpLevelZero(comparison, uv, tc.z)
#define PCSS_DEPTH(texel) shadow_map.Load(int3(texel, 0)).x
#include "./pcss_shadow.hlsli"
#undef PCSS_COMPARE
#undef PCSS_DEPTH

// A per-pixel turn for the disks (interleaved gradient noise, J. Jimenez 2014), moved by `frame`. Without Ray
// Reconstruction frame 0 is right: DLSS and TAA smear a pattern that moves every frame, and the paper's disk stands still
// too. Ryse and Shogun 2 still pass a moving frame: theirs to change with their ports.
float PcssRotation(float2 pixel, float frame)
{
  return 6.2831853f * frac(52.9829189f * frac(dot(pixel + 5.588238f * frame, float2(0.06711056f, 0.00583715f))));
}

// The turn under Ray Reconstruction: white noise, new in every pixel and frame [NV: DLSS-RR Integration Guide 3.5 Sampling
// and Noise].
float PcssReconstructedRotation(uint2 pixel, uint frame)
{
  return 6.2831853f * WhiteNoise(pixel, frame).x;
}

#endif  // SRC_GAMES_TWATTILA_PCSS_HLSLI_
