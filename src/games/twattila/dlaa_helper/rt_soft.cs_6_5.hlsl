/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray-traced soft shadows, after the trace (rt_trace.cs_6_5.hlsl writes each pixel's rays toward the
// sun's centre: the light that came through, and the blockers' mean distance), as percentage-closer soft shadows on the rays (Fernando
// 2005's idea, own code; as Tales of Arise's 0x7A1E0D1F): the mean blocker distance within 8 pixels times the tangent
// of the sun's angular radius gives the penumbra's width there (in pixels from the surface's own pixel size); the rays
// within it are averaged (tent, on this pixel's plane). No noise and no history: moving shadows (units) stay with
// their casters, and shadows harden where they touch them. World units: metres.
// [OURS: the Ray Tracing Denoiser row's Built-in step, a lower step the player can choose (every setting keeps working);
// the row's default is NRD, whose shadow denoiser is SIGMA (NV: NRD README.md:16), and Ray Reconstruction gets one raw ray.]
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_soft.h -Vn RT_SOFT.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"

#if defined(LATE_SURFACE)  // the late surfaces' (rt_late_sun.hlsl); a neighbour without one is left out, as the sky is
#include "./rt_late_surface.hlsli"
RWTexture2D<unorm float> visibility : register(u133);
RWTexture2D<float2> sun_rays : register(u135);
#define POSITION_AT(pixel) LateSurfaceAt(pixel).position
#else
RWTexture2D<unorm float> visibility : register(u0);
RWTexture2D<float2> sun_rays : register(u2);
#define POSITION_AT(pixel) positions[pixel]
#endif

static const int SEARCH_RADIUS = 8;
static const float MAX_RADIUS = 16.f;

// What the search of a group's 8 x 8 pixels reaches, read once [NV: NRD SIGMA_Blur.cs.hlsl Preload, the neighbours in group memory], then
// the sums along its rows: every pixel within the search is asked, none left out. x: the blockers' distance times their share, y: the share.
static const uint GROUP_SIZE = 8u;
static const uint SPAN = GROUP_SIZE + 2u * uint(SEARCH_RADIUS);
groupshared float2 reached[SPAN * SPAN];
groupshared float2 row_sums[SPAN * GROUP_SIZE];

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group_id : SV_GroupID, uint3 place : SV_GroupThreadID, uint group_index : SV_GroupIndex) {
  const int2 last = int2(width, height) - 1;
  [loop]
  for (uint texel = group_index; texel < SPAN * SPAN; texel += GROUP_SIZE * GROUP_SIZE) {
    const float2 ray = sun_rays[clamp(int2(group_id.xy * GROUP_SIZE + uint2(texel % SPAN, texel / SPAN)) - SEARCH_RADIUS, 0, last)];
    // Every blocker found counts, once a ray [Fernando 2005]: a pixel's mean of several rays by the share of light they took, or a thing
    // thinner than half a pixel, which dims no pixel past a half, had none. Cloth counts as often as it would stop a ray by chance
    // [NVIDIA: Enderton et al., I3D 2010, stochastic transparency]. A share without a distance came through smoke alone: no blocker
    // (rt_sun_pixel.hlsli); smoke before a blocker adds to that pixel's share, the two numbers kept do not tell them apart.
#if defined(CONTROL_SOFT_MOSTLY_BLOCKED)  // tests only: the pixels mostly in shadow alone, each once
    const float share = (ray.x < 0.5f && ray.y > 0.f) ? 1.f : 0.f;
#else
    const float share = (ray.y > 0.f) ? 1.f - ray.x : 0.f;
#endif
    reached[texel] = float2(ray.y * share, share);
  }
  GroupMemoryBarrierWithGroupSync();
  [loop]
  for (uint cell = group_index; cell < SPAN * GROUP_SIZE; cell += GROUP_SIZE * GROUP_SIZE) {
    float2 row_sum = 0.f;
    [loop]
    for (uint x = 0u; x <= 2u * uint(SEARCH_RADIUS); ++x) row_sum += reached[cell / GROUP_SIZE * SPAN + cell % GROUP_SIZE + x];
    row_sums[cell] = row_sum;
  }
  GroupMemoryBarrierWithGroupSync();
  if (id.x >= width || id.y >= height) return;
  const int2 pixel = int2(id.xy);
  const float4 position = POSITION_AT(pixel);
  const float2 center = sun_rays[pixel];
  if (position.w <= 0.f) {
    visibility[pixel] = 1.f;
    return;
  }
  float2 blockers = 0.f;
  [loop]
  for (uint row = 0u; row <= 2u * uint(SEARCH_RADIUS); ++row) blockers += row_sums[(place.y + row) * GROUP_SIZE + place.x];
  if (blockers.y == 0.f) {
    visibility[pixel] = center.x;
    return;
  }
  const float4 right = POSITION_AT(clamp(pixel + int2(1, 0), 0, last));
  const float4 below = POSITION_AT(clamp(pixel + int2(0, 1), 0, last));
  const float4 left = POSITION_AT(clamp(pixel - int2(1, 0), 0, last));
  const float pixel_size = max(min(min(distance(right.xyz, position.xyz), distance(left.xyz, position.xyz)),
                                   distance(below.xyz, position.xyz)),
                               1.0001425e-3f * position.w);
  const float radius = min(blockers.x / blockers.y * sun_cone / pixel_size, MAX_RADIUS);
  if (radius < 0.5f) {
    visibility[pixel] = center.x;
    return;
  }
#if defined(LATE_SURFACE)
  const float3 normal = LateSurfaceAt(pixel).normal;
#else
  const float3 normal = SurfaceNormal(pixel, position);
#endif
  const float plane_tolerance = 0.020002294f + 0.02f * position.w;
  const int reach = (int)ceil(radius);
  const int step = max(reach / 4, 1);
  float sum = 0.f;
  float weights = 0.f;
  [loop]
  for (int y = -reach; y <= reach; y += step) {
    [loop]
    for (int x = -reach; x <= reach; x += step) {
      const int2 sample_pixel = clamp(pixel + int2(x, y), 0, last);
      const float4 sample_position = POSITION_AT(sample_pixel);
      if (sample_position.w <= 0.f) continue;
      const float tent = saturate(1.f - length(float2(x, y)) / (radius + 1.f));
      const float weight = tent * saturate(1.f - abs(dot(sample_position.xyz - position.xyz, normal)) / plane_tolerance);
      sum += sun_rays[sample_pixel].x * weight;
      weights += weight;
    }
  }
  visibility[pixel] = (weights > 0.f) ? sum / weights : center.x;
}
